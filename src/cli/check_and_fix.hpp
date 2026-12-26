#pragma once
#include "../refactor.hpp"
// src/cli/check_and_fix.hpp — `cfire fix` & `cfire check` Subcommands

#include "../analysis.hpp"
#include "usage.hpp"

namespace cfire::cli {

[[nodiscard]] inline auto run_fix_subcommand(
    std::string_view sub,
    const std::filesystem::path& target,
    bool json_mode,
    bool dry_run,
    std::string_view only_codes = {}
) -> int {
        // `--only a,b`: restrict fixes to these diagnostic codes (`cfire/RETIRED-API` runs only the 0.16 migration).
        std::vector<std::string> only;
        for (std::string_view rest = only_codes; !rest.empty();) {
            auto comma = rest.find(',');
            std::string code(rest.substr(0, comma));
            if (!code.empty() && !code.starts_with("cfire/")) code = "cfire/" + code;
            if (!code.empty()) only.push_back(std::move(code));
            if (comma == std::string_view::npos) break;
            rest.remove_prefix(comma + 1);
        }
        auto wanted = [&](std::string_view code) {
            return only.empty() || std::find(only.begin(), only.end(), code) != only.end();
        };
        std::vector<std::filesystem::path> fix_files;
        std::error_code fix_ec;
        if (std::filesystem::is_directory(target, fix_ec)) {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(target, fix_ec)) {
                if (!entry.is_regular_file() || entry.path().extension() != ".cf") continue;
                if (entry.path().filename() == "build.cf") continue;
                if (is_ignored_walk_dir(entry.path())) continue;
                fix_files.push_back(entry.path());
            }
            std::sort(fix_files.begin(), fix_files.end());
        } else {
            fix_files.push_back(target);
        }

        std::size_t grand_total_fixes = 0;
        std::vector<std::string> file_jsons;
        bool any_read_error = false;

        struct FixFileState {
            std::filesystem::path path;
            std::string canon;
            std::string canon_dir;
            std::string pkg_name;
            std::string current_text;
            std::vector<cfire::diag::FixItEdit> total_applied;
            bool read_ok = false;
            bool is_test = false;
            bool has_syntax_errors = false;
            bool groupable = false;
            bool rewrote_import_path = false;
            bool dirty = false;
        };
        std::vector<FixFileState> states(fix_files.size());
        std::unordered_map<std::string, std::vector<std::size_t>> pkg_groups;
        std::unordered_map<std::string, bool> pkg_group_has_syntax_err;
        cfire::build::BuildPlan fix_plat_plan;

        for (std::size_t i = 0; i < fix_files.size(); ++i) {
            auto& st = states[i];
            st.path = fix_files[i];
            auto raw_txt = cfire::build::read_file_text(st.path);
            if (!raw_txt) {
                any_read_error = true;
                if (json_mode && fix_files.size() == 1) {
                    std::println("{{\"success\": false, \"file\": \"{}\", \"applied_fixes\": 0, \"edits\": []}}",
                        cfire::diag::json_escape(st.path.string()));
                    return 1;
                } else if (!json_mode) {
                    std::println(stderr, "error reading '{}': {}", st.path.string(), raw_txt.error());
                }
                continue;
            }
            st.read_ok = true;
            st.current_text = std::move(*raw_txt);
            std::error_code fcan_ec;
            auto cp = std::filesystem::weakly_canonical(st.path, fcan_ec);
            st.canon = (!fcan_ec && !cp.empty()) ? cp.string() : st.path.lexically_normal().string();
            auto pdir = st.path.parent_path().empty() ? std::filesystem::path(".") : st.path.parent_path();
            std::error_code dec;
            auto dcp = std::filesystem::weakly_canonical(pdir, dec);
            st.canon_dir = (!dec && !dcp.empty()) ? dcp.string() : pdir.lexically_normal().string();
            st.is_test = st.path.filename().string().ends_with("_test.cf");

            if (fix_files.size() > 1) {
                auto pres = cfire::frontend::parse_source_resilient(st.path.string(), st.current_text);
                st.pkg_name = pres.ast.package_name;
                st.has_syntax_errors = !pres.source_errors.empty();
                st.groupable = !st.pkg_name.empty() &&
                               st.pkg_name != "main" &&
                               st.pkg_name != "build" &&
                               cfire::build::is_platform_file_enabled(st.path, fix_plat_plan);
                if (st.groupable) {
                    std::string gkey = st.canon_dir + "::" + st.pkg_name;
                    pkg_groups[gkey].push_back(i);
                    if (st.has_syntax_errors) pkg_group_has_syntax_err[gkey] = true;
                }
            }
        }

        auto is_unresolved_code = [](std::string_view code) -> bool {
            return code == "cfire/UNRESOLVED-PACKAGE" || code == "cfire/UNKNOWN-MODULE" ||
                   code == "cfire/INVALID-IMPORT" || code == "cfire/UNDECLARED-TYPE" ||
                   code == "cfire/UNDECLARED-IDENT" || code == "cfire/UNKNOWN-METHOD" ||
                   code == "cfire/UNKNOWN-FIELD" || code == "cfire/UNKNOWN-STDLIB-FN" ||
                   code == "cfire/UNKNOWN-STDLIB-TYPE" || code == "cfire/SYNTAX";
        };
        auto is_token_removal_fix_code = [](std::string_view code) -> bool {
            return code == "cfire/REDUNDANT-TRY" || code == "cfire/REDUNDANT-OR" ||
                   code == "cfire/REDUNDANT-CALLSITE-INTENT" || code == "cfire/UNUSED-IMPORT";
        };

        auto run_fix_batch = [&](const std::vector<std::size_t>& batch) {
            if (batch.empty()) return;
            std::unordered_map<std::string, std::size_t> batch_file_map;
            for (std::size_t idx : batch) {
                batch_file_map[states[idx].path.string()] = idx;
                batch_file_map[states[idx].path.lexically_normal().string()] = idx;
                batch_file_map[states[idx].canon] = idx;
            }
            auto find_batch_member = [&](std::string_view df) -> std::optional<std::size_t> {
                if (df.empty()) return batch.front();
                std::string s(df);
                if (auto it = batch_file_map.find(s); it != batch_file_map.end()) return it->second;
                std::string norm = std::filesystem::path(s).lexically_normal().string();
                if (auto it = batch_file_map.find(norm); it != batch_file_map.end()) return it->second;
                std::error_code dec;
                auto dc = std::filesystem::weakly_canonical(std::filesystem::path(s), dec);
                if (!dec && !dc.empty()) {
                    if (auto it = batch_file_map.find(dc.string()); it != batch_file_map.end()) return it->second;
                }
                return std::nullopt;
            };

            const std::size_t rep_idx = batch.front();
            for (int pass = 0; pass < 8; ++pass) {
                std::unordered_map<std::size_t, std::vector<cfire::diag::FixItEdit>> pass_edits_by_idx;
                std::unordered_map<std::size_t, bool> has_batch_import_fix;
                std::unordered_map<std::size_t, bool> queued_map_rewrite;

                // 1. Missing stdlib imports (only parse each member when requested)
                if (wanted("cfire/MISSING-IMPORT")) {
                    for (std::size_t idx : batch) {
                        auto& st = states[idx];
                        auto pres = cfire::frontend::parse_source_resilient(st.path.string(), st.current_text);
                        auto lines = cfire::diag::split_lines(st.current_text);
                        auto import_fixes = cfire::diag::detect_missing_stdlib_imports(pres.ast, lines);
                        has_batch_import_fix[idx] = !import_fixes.empty();
                        for (auto& f : import_fixes) {
                            if (only.empty() && f.applicability != cfire::diag::FixApplicability::MachineApplicable) continue;
                            st.rewrote_import_path = true;
                            pass_edits_by_idx[idx].push_back(std::move(f));
                        }
                    }
                }

                // 2. Package-aware parse + Sema diagnostics (no IR lowering, no Clang subprocess, strip external bodies)
                cfire::analysis::CheckOptions fix_opts;
                fix_opts.verify_cpp_backend = false;
                fix_opts.verify_ir = false;
                fix_opts.skip_stdlib_bodies = true;
                fix_opts.strip_external_pkg_bodies = true;
                fix_opts.resolve_sibling_packages = true;
                for (std::size_t idx : batch) {
                    const auto& st = states[idx];
                    fix_opts.source_overlays[st.path.string()] = st.current_text;
                    fix_opts.source_overlays[st.path.lexically_normal().string()] = st.current_text;
                    fix_opts.source_overlays[st.canon] = st.current_text;
                }
                auto all_diags = cfire::analysis::check_source(
                    states[rep_idx].path.string(), states[rep_idx].current_text, fix_opts);

                std::unordered_map<std::size_t, bool> has_unresolved_by_idx;
                for (const auto& d : all_diags) {
                    if (d.severity == "error" && is_unresolved_code(d.code)) {
                        if (auto mi = find_batch_member(d.file)) {
                            has_unresolved_by_idx[*mi] = true;
                        }
                    }
                }

                for (auto& d : all_diags) {
                    auto mi = find_batch_member(d.file);
                    if (!mi) continue;
                    const std::size_t idx = *mi;
                    auto& st = states[idx];
                    if (d.severity == "error" && has_batch_import_fix[idx] && d.code == "cfire/MISSING-IMPORT") continue;
                    if (!wanted(d.code)) continue;
                    if (has_unresolved_by_idx[idx] && is_token_removal_fix_code(d.code)) continue;
                    if (only.empty() && st.rewrote_import_path && d.code == "cfire/UNUSED-IMPORT") continue;
                    for (auto& fix : d.fixits) {
                        if (only.empty()) {
                            if (fix.is_preferred && fix.applicability == cfire::diag::FixApplicability::MachineApplicable) {
                                if (d.code == "cfire/INVALID-IMPORT" || d.code == "cfire/RETIRED-API" ||
                                    d.code == "cfire/MISSING-IMPORT" || d.code == "cfire/DEPRECATED-MAP-TYPE") {
                                    st.rewrote_import_path = true;
                                }
                                if (d.code == "cfire/DEPRECATED-MAP-TYPE") queued_map_rewrite[idx] = true;
                                pass_edits_by_idx[idx].push_back(std::move(fix));
                                break;
                            }
                        } else {
                            if (fix.is_preferred || fix.applicability == cfire::diag::FixApplicability::EditorOnly) {
                                if (d.code == "cfire/DEPRECATED-MAP-TYPE") queued_map_rewrite[idx] = true;
                                pass_edits_by_idx[idx].push_back(std::move(fix));
                                break;
                            }
                        }
                    }
                }

                bool any_changed = false;
                for (std::size_t idx : batch) {
                    auto eit = pass_edits_by_idx.find(idx);
                    if (eit == pass_edits_by_idx.end() || eit->second.empty()) continue;
                    auto& st = states[idx];
                    auto [new_text, applied] = cfire::diag::apply_fixits(st.current_text, eit->second);
                    if (applied.empty() || new_text == st.current_text) continue;

                    if (queued_map_rewrite[idx] && new_text.find("\"core:collections\"") == std::string::npos) {
                        auto nlines = cfire::diag::split_lines(new_text);
                        std::size_t insert_after = 0;
                        bool found_anchor = false;
                        for (std::size_t li = 0; li < nlines.size(); ++li) {
                            std::string_view tv = nlines[li];
                            while (!tv.empty() && (tv.front() == ' ' || tv.front() == '\t')) tv.remove_prefix(1);
                            if (tv.starts_with("import ")) {
                                insert_after = li + 1;
                                found_anchor = true;
                            } else if (!found_anchor && tv.starts_with("package ")) {
                                insert_after = li + 1;
                                found_anchor = true;
                            }
                        }
                        cfire::diag::FixItEdit imp_ed;
                        imp_ed.title = "Add missing 'import \"core:collections\"' (cfire/DEPRECATED-MAP-TYPE)";
                        if (insert_after == 0) {
                            imp_ed.start_line = 1;
                            imp_ed.start_col = 1;
                            imp_ed.end_line = 1;
                            imp_ed.end_col = 1;
                            imp_ed.replacement = "import \"core:collections\"\n";
                        } else {
                            const int eol_col = static_cast<int>(nlines[insert_after - 1].size()) + 1;
                            imp_ed.start_line = static_cast<int>(insert_after);
                            imp_ed.start_col = eol_col;
                            imp_ed.end_line = static_cast<int>(insert_after);
                            imp_ed.end_col = eol_col;
                            imp_ed.replacement = "\nimport \"core:collections\"";
                        }
                        auto [with_imp, imp_applied] = cfire::diag::apply_fixits(new_text, {imp_ed});
                        if (!imp_applied.empty()) {
                            new_text = std::move(with_imp);
                            applied.push_back(std::move(imp_applied[0]));
                            st.rewrote_import_path = true;
                        }
                    }

                    for (auto& a : applied) st.total_applied.push_back(std::move(a));
                    st.current_text = std::move(new_text);
                    st.dirty = true;
                    any_changed = true;
                }
                if (!any_changed) break;
            }
        };

        std::unordered_map<std::string, FixFileState*> canon_to_state;
        if (dry_run) {
            for (auto& st : states) {
                if (st.read_ok) canon_to_state[st.canon] = &st;
            }
        }
        std::unordered_set<std::string> global_seen_pub_targets;

        // Outer bounded convergence loop: cross-file `pub` / rename promotions can unmask
        // previously unknown-typed in-place diagnostics (e.g. `s.len()` after `lib.greet` becomes `pub`).
        for (int round = 0; round < 3; ++round) {
            bool any_cross_file_changed = false;

            std::unordered_set<std::string> handled_fix_groups;
            for (std::size_t i = 0; i < states.size(); ++i) {
                const auto& st = states[i];
                if (!st.read_ok) continue;
                if (!st.groupable || pkg_group_has_syntax_err[st.canon_dir + "::" + st.pkg_name]) {
                    run_fix_batch({i});
                    continue;
                }
                std::string gkey = st.canon_dir + "::" + st.pkg_name;
                if (!handled_fix_groups.insert(gkey).second) continue;
                std::vector<std::size_t> prod_batch;
                std::vector<std::size_t> test_batch;
                for (std::size_t idx : pkg_groups[gkey]) {
                    if (!states[idx].read_ok) continue;
                    if (states[idx].is_test) test_batch.push_back(idx);
                    else prod_batch.push_back(idx);
                }
                if (!prod_batch.empty()) run_fix_batch(prod_batch);
                if (!test_batch.empty()) run_fix_batch(test_batch);
            }

            // Phase A: Flush ALL Phase-1 in-place edits to disk before any cross-file edit runs,
            // so later files never overwrite earlier cross-file `pub ` or rename edits with stale buffers.
            if (!dry_run) {
                for (auto& st : states) {
                    if (!st.read_ok || !st.dirty) continue;
                    std::ofstream out(st.path, std::ios::binary | std::ios::trunc);
                    out << st.current_text;
                    st.dirty = false;
                }
            }

            // Phase B: Cross-file FIELD-NAME-CASE workspace renames (always reading fresh disk text).
            if (!dry_run && wanted("cfire/FIELD-NAME-CASE")) {
                for (auto& st : states) {
                    if (!st.read_ok) continue;
                    const auto& fpath = st.path;
                    auto& total_applied = st.total_applied;
                    for (int guard = 0; guard < 64; ++guard) {
                        auto txt = cfire::build::read_file_text(fpath);
                        if (!txt) break;
                        auto chk = cfire::frontend::analyze_resilient(cfire::frontend::parse_source_resilient(fpath.string(), *txt).ast);
                        auto lines = cfire::diag::split_lines(*txt);
                        bool renamed = false;
                        for (const auto& d : chk.diagnostics) {
                            if (d.code != "cfire/FIELD-NAME-CASE") continue;
                            const std::string field = cfire::diag::fact_of(d, "field");
                            const std::string to = cfire::diag::fact_of(d, "to");
                            if (to.empty() || d.line < 1 || static_cast<std::size_t>(d.line) > lines.size()) continue;
                            const std::string& ln = lines[static_cast<std::size_t>(d.line - 1)];
                            auto pos = ln.find(field);
                            if (pos == std::string::npos) continue;
                            auto plan = cfire::refactor::plan_rename(fpath, d.line, static_cast<int>(pos) + 1, to);
                            if (!plan.error.empty() || !cfire::refactor::apply_rename(plan)) continue;
                            cfire::diag::FixItEdit note;
                            note.title = std::format("Rename field '{}' to '{}' across the workspace (cfire/FIELD-NAME-CASE)", field, to);
                            total_applied.push_back(std::move(note));
                            any_cross_file_changed = true;
                            renamed = true;
                            break;
                        }
                        if (!renamed) break;
                    }
                }
            }

            // Phase C: Cross-file PRIVATE-SYMBOL (`cfire fix --only cfire/PRIVATE-SYMBOL`) promotion,
            // deduplicated run-wide and keyed by canonical target path.
            if (!only.empty() && wanted("cfire/PRIVATE-SYMBOL")) {
                for (auto& st : states) {
                    if (!st.read_ok) continue;
                    const auto& fpath = st.path;
                    cfire::analysis::CheckOptions pub_opts;
                    pub_opts.verify_cpp_backend = false;
                    pub_opts.verify_ir = false;
                    pub_opts.skip_stdlib_bodies = true;
                    pub_opts.strip_external_pkg_bodies = true;
                    pub_opts.resolve_sibling_packages = true;
                    std::optional<std::string> pub_txt;
                    if (dry_run) {
                        pub_txt = st.current_text;
                        for (const auto& ost : states) {
                            if (!ost.read_ok) continue;
                            pub_opts.source_overlays[ost.path.string()] = ost.current_text;
                            pub_opts.source_overlays[ost.path.lexically_normal().string()] = ost.current_text;
                            pub_opts.source_overlays[ost.canon] = ost.current_text;
                        }
                    } else if (auto r = cfire::build::read_file_text(fpath)) {
                        pub_txt = std::move(*r);
                        pub_opts.source_overlays[fpath.string()] = *pub_txt;
                        pub_opts.source_overlays[fpath.lexically_normal().string()] = *pub_txt;
                        pub_opts.source_overlays[st.canon] = *pub_txt;
                    }
                    if (!pub_txt) continue;

                    auto p_diags = cfire::analysis::check_source(fpath.string(), *pub_txt, pub_opts);
                    struct PubTarget {
                        std::string canon_file;
                        int line;
                        std::string symbol;
                    };
                    std::unordered_map<std::string, std::vector<PubTarget>> by_file;
                    for (const auto& pd : p_diags) {
                        if (pd.code != "cfire/PRIVATE-SYMBOL") continue;
                        std::string tf = cfire::diag::fact_of(pd, "target_file");
                        std::string tl_str = cfire::diag::fact_of(pd, "target_line");
                        std::string sym = cfire::diag::fact_of(pd, "symbol");
                        if (tf.empty() || tl_str.empty()) continue;
                        int tl = std::atoi(tl_str.c_str());
                        if (tl < 1) continue;
                        std::error_code tec;
                        auto tc = std::filesystem::weakly_canonical(std::filesystem::path(tf), tec);
                        std::string canon_tf = (!tec && !tc.empty()) ? tc.string() : tf;
                        std::string key = std::format("{}:{}", canon_tf, tl);
                        if (global_seen_pub_targets.insert(key).second) {
                            by_file[canon_tf].push_back({canon_tf, tl, sym});
                        }
                    }
                    for (auto& [canon_tf, targets] : by_file) {
                        std::optional<std::string> target_txt;
                        if (dry_run) {
                            if (auto cit = canon_to_state.find(canon_tf); cit != canon_to_state.end()) {
                                target_txt = cit->second->current_text;
                            }
                        }
                        if (!target_txt) {
                            if (auto r = cfire::build::read_file_text(canon_tf)) {
                                target_txt = std::move(*r);
                            }
                        }
                        if (!target_txt) continue;
                        auto tlines = cfire::diag::split_lines(*target_txt);
                        std::vector<cfire::diag::FixItEdit> fedits;
                        for (const auto& pt : targets) {
                            if (pt.line < 1 || static_cast<std::size_t>(pt.line - 1) >= tlines.size()) continue;
                            const std::string& ln = tlines[static_cast<std::size_t>(pt.line - 1)];
                            std::size_t indent_end = 0;
                            while (indent_end < ln.size() && (ln[indent_end] == ' ' || ln[indent_end] == '\t')) ++indent_end;
                            if (ln.compare(indent_end, 4, "pub ") == 0) continue;
                            cfire::diag::FixItEdit ed;
                            ed.title = std::format("Mark '{}' as 'pub' in {}:{} (cfire/PRIVATE-SYMBOL)", pt.symbol, pt.canon_file, pt.line);
                            ed.start_line = pt.line;
                            ed.start_col = static_cast<int>(indent_end) + 1;
                            ed.end_line = pt.line;
                            ed.end_col = static_cast<int>(indent_end) + 1;
                            ed.replacement = "pub ";
                            ed.applicability = cfire::diag::FixApplicability::EditorOnly;
                            fedits.push_back(std::move(ed));
                        }
                        if (!fedits.empty()) {
                            auto [updated, applied_pub] = cfire::diag::apply_fixits(*target_txt, fedits);
                            if (!applied_pub.empty() && updated != *target_txt) {
                                any_cross_file_changed = true;
                                if (!dry_run) {
                                    std::ofstream out(canon_tf, std::ios::binary | std::ios::trunc);
                                    out << updated;
                                } else if (auto cit = canon_to_state.find(canon_tf); cit != canon_to_state.end()) {
                                    cit->second->current_text = updated;
                                }
                                for (auto& ap : applied_pub) st.total_applied.push_back(std::move(ap));
                            }
                        }
                    }
                }
            }

            if (!any_cross_file_changed) break;
            if (!dry_run) {
                for (auto& st : states) {
                    if (!st.read_ok) continue;
                    if (auto r = cfire::build::read_file_text(st.path)) {
                        st.current_text = std::move(*r);
                    }
                    st.dirty = false;
                }
            }
        }

        // Phase D: Report summary per file.
        for (auto& st : states) {
            if (!st.read_ok) continue;
            const auto& fpath = st.path;
            auto& total_applied = st.total_applied;
            grand_total_fixes += total_applied.size();
            if (sub == "fix") {
                if (json_mode) {
                    file_jsons.push_back(cfire::diag::serialize_fix_result_json(fpath.string(), true, total_applied.size(), total_applied));
                } else if (fix_files.size() == 1 || !total_applied.empty()) {
                    if (total_applied.empty()) {
                        std::println("✓ No fixes needed for {}", fpath.string());
                    } else {
                        std::println("✓ Applied {} fix(es) to {}{}", total_applied.size(), fpath.string(), dry_run ? " (dry run)" : "");
                        for (const auto& edit : total_applied) {
                            std::println("  - {}", edit.title);
                        }
                    }
                }
            }
        }

        if (sub == "fix") {
            if (json_mode) {
                if (fix_files.size() == 1 && !file_jsons.empty()) {
                    std::println("{}", file_jsons[0]);
                } else {
                    std::string joined;
                    for (std::size_t i = 0; i < file_jsons.size(); ++i) {
                        if (i > 0) joined += ", ";
                        joined += file_jsons[i];
                    }
                    std::println("{{\"success\": {}, \"applied_fixes\": {}, \"files\": [{}]}}",
                        !any_read_error ? "true" : "false", grand_total_fixes, joined);
                }
            } else if (fix_files.size() > 1 && grand_total_fixes == 0) {
                std::println("✓ No fixes needed across {} file(s) in {}", fix_files.size(), target.string());
            }
            return any_read_error ? 1 : 0;
        }
    return 0;
}

[[nodiscard]] inline auto run_check_subcommand(
    const std::filesystem::path& target,
    const std::filesystem::path& runtime_dir,
    bool json_mode,
    const std::string& target_triple,
    const std::string& sysroot,
    const std::vector<std::string>& extra_includes,
    const std::string& web_profile,
    const std::string& subsystem,
    bool verify_cpp = false,
    bool prefer_dev_debug = true,
    const std::vector<std::string>& extra_pkg_configs = {},
    const std::vector<std::string>& extra_defines = {}
) -> int {
    cfire::analysis::CheckOptions opts;
    opts.runtime_dir = runtime_dir;
    opts.force_cpp_verify = verify_cpp;
    opts.prefer_dev_debug = prefer_dev_debug;
    opts.target_triple = target_triple;
    opts.sysroot = sysroot;
    opts.extra_includes = extra_includes;
    opts.extra_pkg_configs = extra_pkg_configs;
    opts.extra_defines = extra_defines;
    opts.web_profile = web_profile;
    opts.subsystem = subsystem;

    auto all_diags = cfire::analysis::check_path(target, opts);

    bool has_errors = false;
    for (const auto& d : all_diags) {
        if (d.severity == "error") {
            has_errors = true;
            break;
        }
    }

    if (json_mode) {
        std::println("{}", cfire::diag::serialize_diagnostics_json(target.string(), !has_errors, all_diags));
        return has_errors ? 1 : 0;
    }

    if (all_diags.empty()) {
        std::println("✓ {} checked cleanly (0 errors, 0 warnings)", target.string());
        return 0;
    }

    for (const auto& d : all_diags) {
        std::println(stderr, "{}:{}:{}: {}: {} ({})", d.file, d.line, d.col, d.severity, d.message, d.code);
        for (const auto& fix : d.fixits) {
            std::println(stderr, "  fix: {}", fix.title);
        }
    }

    if (!has_errors) {
        std::println("✓ {} checked (0 errors, {} warning{})", target.string(), all_diags.size(), all_diags.size() == 1 ? "" : "s");
    }

    return has_errors ? 1 : 0;
}

} // namespace cfire::cli
