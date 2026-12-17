#pragma once
// src/stdlib_registry.hpp — Authoritative Registry & Doc Extractor for `.cf`-Implemented Stdlib Modules

#include "ast.hpp"
#include "parser.hpp"
#include "docgen/catalog_types.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__linux__)
#include <unistd.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cfire {

enum class StdlibOrigin : std::uint8_t {
    CppHeader,
    CfPure,
    CfOverCabi,
    ManifestStub,
};

struct StdlibModuleEntry {
    std::string import_path{};   // e.g. "core:net/url"
    std::string ns_alias{};      // e.g. "url"
    std::string pkg_tag{};       // e.g. "core_net_url"
    StdlibOrigin origin = StdlibOrigin::CfPure;
    std::filesystem::path std_dir{};
    std::vector<std::filesystem::path> cf_files{};
    std::vector<std::string> runtime_archives{};
    cfire::doc::StdModuleDoc doc{};
};

namespace stdlib_reg_detail {

[[nodiscard]] inline auto trim_sv(std::string_view sv) -> std::string {
    std::size_t b = 0;
    while (b < sv.size() && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r' || sv[b] == '\n')) ++b;
    std::size_t e = sv.size();
    while (e > b && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) --e;
    return std::string(sv.substr(b, e - b));
}

inline void split_doc_summary_and_example(
    std::string_view doc,
    std::string& out_summary,
    std::string& out_example
) {
    out_summary.clear();
    out_example.clear();
    if (doc.empty()) return;

    auto fence_pos = doc.find("```");
    if (fence_pos == std::string_view::npos) {
        out_summary = trim_sv(doc);
        return;
    }

    std::string before = trim_sv(doc.substr(0, fence_pos));
    if (before.ends_with("Example:") || before.ends_with("example:")) {
        before.erase(before.size() - 8);
        before = trim_sv(before);
    }
    out_summary = std::move(before);

    auto line_end = doc.find('\n', fence_pos + 3);
    if (line_end == std::string_view::npos) return;
    auto close_pos = doc.find("```", line_end + 1);
    if (close_pos == std::string_view::npos) {
        out_example = trim_sv(doc.substr(line_end + 1));
    } else {
        out_example = trim_sv(doc.substr(line_end + 1, close_pos - (line_end + 1)));
    }
}

struct ParsedDocDirectives {
    std::string summary;
    std::string example;
    std::string guarantees;
    std::string cpp_lowering;
    std::unordered_map<std::string, std::pair<std::string, std::string>> param_docs;
};

[[nodiscard]] inline auto parse_fn_doc_directives(std::string_view doc) -> ParsedDocDirectives {
    ParsedDocDirectives res;
    if (doc.empty()) return res;

    std::string clean_doc;
    {
        std::istringstream iss{std::string(doc)};
        std::string line;
        bool in_fence = false;
        while (std::getline(iss, line)) {
            std::string trimmed = trim_sv(line);
            if (trimmed.starts_with("```")) {
                in_fence = !in_fence;
                clean_doc += line + "\n";
                continue;
            }
            if (!in_fence) {
                if (trimmed.starts_with("- param ")) {
                    std::string rest = trim_sv(trimmed.substr(8));
                    std::size_t colon = std::string::npos;
                    if (auto rb = rest.find(']'); rb != std::string::npos) {
                        if (auto lb = rest.find('['); lb != std::string::npos && lb < rb) {
                            colon = rest.find(':', rb + 1);
                        }
                    }
                    if (colon == std::string::npos) colon = rest.find(':');
                    if (colon != std::string::npos) {
                        std::string lhs = trim_sv(rest.substr(0, colon));
                        std::string psum = trim_sv(rest.substr(colon + 1));
                        std::string pname = lhs;
                        std::string pgroup;
                        if (auto lb = lhs.find('['); lb != std::string::npos) {
                            if (auto rb = lhs.find(']', lb); rb != std::string::npos) {
                                pname = trim_sv(lhs.substr(0, lb));
                                pgroup = trim_sv(lhs.substr(lb + 1, rb - lb - 1));
                            }
                        }
                        if (!pname.empty()) res.param_docs[pname] = {psum, pgroup};
                    }
                    continue;
                }
                if (trimmed.starts_with("- guarantees:")) {
                    res.guarantees = trim_sv(trimmed.substr(13));
                    continue;
                }
                if (trimmed.starts_with("- cpp:")) {
                    res.cpp_lowering = trim_sv(trimmed.substr(6));
                    continue;
                }
            }
            clean_doc += line + "\n";
        }
    }
    split_doc_summary_and_example(clean_doc, res.summary, res.example);
    return res;
}

[[nodiscard]] inline auto format_typeref_doc(const frontend::TypeRef& tr) -> std::string {
    std::string out;
    if (tr.is_mut_borrow) out += "&mut ";
    else if (tr.is_borrow) out += "&";
    if (tr.is_mut_ptr) out += "*mut ";
    else if (tr.is_ptr) out += "*";
    if (!tr.smart_wrap.empty() && tr.elem_type) {
        out += tr.smart_wrap + "[" + format_typeref_doc(*tr.elem_type) + "]";
    } else if (tr.is_slice && tr.elem_type) {
        out += "[]" + format_typeref_doc(*tr.elem_type);
    } else if (tr.is_array && tr.elem_type) {
        out += "[" + (tr.array_len.empty() ? std::string() : tr.array_len) + "]" + format_typeref_doc(*tr.elem_type);
    } else if (tr.is_map && tr.key_type && tr.elem_type) {
        out += "collections.Map[" + format_typeref_doc(*tr.key_type) + ", " + format_typeref_doc(*tr.elem_type) + "]";
    } else if (tr.is_tuple) {
        out += "(";
        for (std::size_t i = 0; i < tr.tuple_types.size(); ++i) {
            if (i > 0) out += ", ";
            out += format_typeref_doc(tr.tuple_types[i]);
        }
        out += ")";
    } else if (tr.is_fn) {
        out += "fn(";
        for (std::size_t i = 0; i < tr.fn_params.size(); ++i) {
            if (i > 0) out += ", ";
            if (i < tr.fn_param_intents.size() && !tr.fn_param_intents[i].empty() && tr.fn_param_intents[i] != "in") {
                out += tr.fn_param_intents[i] + " ";
            }
            out += format_typeref_doc(tr.fn_params[i]);
        }
        out += ")";
        if (tr.fn_ret && !tr.fn_ret->name.empty() &&
            (tr.fn_ret->name != "void" || tr.fn_ret->is_fallible || tr.fn_ret->is_optional)) {
            out += " -> " + format_typeref_doc(*tr.fn_ret);
        }
    } else {
        out += !tr.raw_name.empty() ? tr.raw_name : tr.name;
        if (!tr.type_args.empty()) {
            out += "[";
            for (std::size_t i = 0; i < tr.type_args.size(); ++i) {
                if (i > 0) out += ", ";
                out += format_typeref_doc(tr.type_args[i]);
            }
            out += "]";
        }
    }
    if (tr.is_optional) out += "?";
    if (tr.is_fallible) out += "!";
    return out;
}

[[nodiscard]] inline auto format_expr_short_doc(const frontend::ExprPtr& e) -> std::string {
    if (!e) return "";
    return std::visit([](const auto& ex) -> std::string {
        using T = std::decay_t<decltype(ex)>;
        if constexpr (std::is_same_v<T, frontend::LiteralExpr>) {
            if (ex.kind == frontend::TokenKind::String) return "\"" + ex.value + "\"";
            if (ex.kind == frontend::TokenKind::RawString) return "`" + ex.value + "`";
            if (ex.kind == frontend::TokenKind::Char) return "'" + ex.value + "'";
            return ex.value;
        } else if constexpr (std::is_same_v<T, frontend::IdentExpr>) {
            return ex.name;
        } else if constexpr (std::is_same_v<T, frontend::ArrayLitExpr>) {
            if (ex.elements.empty()) return "[]";
            std::string s = "[";
            for (std::size_t i = 0; i < ex.elements.size(); ++i) {
                if (i > 0) s += ", ";
                s += format_expr_short_doc(ex.elements[i]);
            }
            s += "]";
            return s;
        } else if constexpr (std::is_same_v<T, frontend::StructLitExpr>) {
            if (ex.type_name.empty() && ex.fields.empty()) return "{}";
        } else if constexpr (std::is_same_v<T, frontend::UnaryExpr>) {
            return ex.op + format_expr_short_doc(ex.operand);
        }
        return "...";
    }, e->node);
}

[[nodiscard]] inline auto format_fn_sig_doc(const frontend::FnDecl& fn) -> std::string {
    std::string sig = "fn ";
    if (fn.receiver) {
        sig += "(";
        if (!fn.receiver->intent.empty() && fn.receiver->intent != "in") sig += fn.receiver->intent + " ";
        sig += fn.receiver->name + ": " + format_typeref_doc(fn.receiver->type) + ") ";
    } else if (!fn.ctor_type.empty()) {
        sig += "(" + fn.ctor_type;
        if (!fn.owner_type_params.empty()) {
            sig += "[";
            for (std::size_t i = 0; i < fn.owner_type_params.size(); ++i) {
                if (i > 0) sig += ", ";
                sig += fn.owner_type_params[i].name;
            }
            sig += "]";
        }
        sig += ") ";
    }
    if (!fn.ctor_type.empty() && !fn.is_static_method && fn.name.starts_with("cfire_ctor_")) {
        sig += "make";
    } else {
        sig += fn.name;
    }
    if (!fn.type_params.empty()) {
        sig += "[";
        for (std::size_t i = 0; i < fn.type_params.size(); ++i) {
            if (i > 0) sig += ", ";
            sig += fn.type_params[i].name;
            if (!fn.type_params[i].constraints.empty()) {
                sig += ": ";
                for (std::size_t c = 0; c < fn.type_params[i].constraints.size(); ++c) {
                    if (c > 0) sig += " + ";
                    sig += fn.type_params[i].constraints[c];
                }
            }
        }
        sig += "]";
    }
    sig += "(";
    for (std::size_t i = 0; i < fn.params.size(); ++i) {
        if (i > 0) sig += ", ";
        const auto& p = fn.params[i];
        if (!p.intent.empty() && p.intent != "in") sig += p.intent + " ";
        if (p.is_variadic) sig += "...";
        sig += p.name + ": " + format_typeref_doc(p.type);
        if (p.default_val) {
            std::string dv = format_expr_short_doc(p.default_val);
            if (!dv.empty()) sig += " = " + dv;
        }
    }
    sig += ")";
    const std::string ret_s = format_typeref_doc(fn.return_type);
    if (!ret_s.empty() && ret_s != "void") {
        sig += " -> " + ret_s;
    } else if (fn.return_type.is_fallible) {
        sig += " -> void!";
    }
    return sig;
}

[[nodiscard]] inline auto read_text_file(const std::filesystem::path& p, std::string& out) -> bool {
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

[[nodiscard]] inline auto probe_runtime_dir_candidates() -> std::filesystem::path {
    std::error_code ec;
    auto is_valid_rt = [&](const std::filesystem::path& p) -> bool {
        return !p.empty() &&
               std::filesystem::exists(p / "std" / "core", ec) &&
               std::filesystem::is_directory(p / "std" / "core", ec);
    };
    if (const char* env_rt = std::getenv("CFIRE_RUNTIME_DIR"); env_rt && *env_rt) {
        std::filesystem::path p(env_rt);
        if (is_valid_rt(p)) return std::filesystem::weakly_canonical(p, ec);
    }
    std::filesystem::path exe_p;
#if defined(__APPLE__)
    char buf[1024];
    std::uint32_t sz = sizeof(buf);
    if (_NSGetExecutablePath(buf, &sz) == 0) exe_p = buf;
#elif defined(__linux__)
    char buf[1024];
    ssize_t len = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0) {
        buf[len] = '\0';
        exe_p = buf;
    }
#elif defined(_WIN32)
    wchar_t buf[4096];
    DWORD len = ::GetModuleFileNameW(nullptr, buf, 4096);
    if (len > 0 && len < 4096) exe_p = std::wstring_view(buf, len);
#endif
    if (!exe_p.empty()) {
        auto can_exe = std::filesystem::weakly_canonical(exe_p, ec);
        auto dir = can_exe.parent_path();
        for (const auto& cand : {
                 dir / "runtime",
                 dir.parent_path() / "runtime",
                 dir.parent_path() / "share" / "cfire" / "runtime"}) {
            if (is_valid_rt(cand)) return std::filesystem::weakly_canonical(cand, ec);
        }
    }
    auto cur = std::filesystem::current_path(ec);
    for (int depth = 0; depth < 6 && !cur.empty(); ++depth) {
        auto cand = cur / "runtime";
        if (is_valid_rt(cand)) return std::filesystem::weakly_canonical(cand, ec);
        if (cur == cur.parent_path()) break;
        cur = cur.parent_path();
    }
    return {};
}

} // namespace stdlib_reg_detail

class StdlibRegistry {
public:
    static auto instance() -> StdlibRegistry& {
        static StdlibRegistry inst;
        return inst;
    }

    void init(const std::filesystem::path& runtime_dir) {
        std::lock_guard<std::mutex> lk(mu_);
        if (runtime_dir.empty()) return;
        std::error_code ec;
        std::filesystem::path canon = std::filesystem::weakly_canonical(runtime_dir, ec);
        if (ec || canon.empty()) canon = runtime_dir;
        if (initialized_ && canon == runtime_dir_) return;
        if (!std::filesystem::exists(canon / "std" / "core", ec) || ec) {
            if (!initialized_) {
                runtime_dir_ = canon;
                initialized_ = true;
            }
            return;
        }
        scan_locked(canon);
    }

    void ensure_initialized() {
        std::lock_guard<std::mutex> lk(mu_);
        if (initialized_) return;
        std::filesystem::path found = stdlib_reg_detail::probe_runtime_dir_candidates();
        if (!found.empty()) {
            scan_locked(found);
        } else {
            initialized_ = true;
        }
    }

    [[nodiscard]] auto runtime_dir() -> std::filesystem::path {
        ensure_initialized();
        std::lock_guard<std::mutex> lk(mu_);
        return runtime_dir_;
    }

    [[nodiscard]] auto find(std::string_view import_path) -> const StdlibModuleEntry* {
        ensure_initialized();
        std::lock_guard<std::mutex> lk(mu_);
        if (auto it = by_import_.find(std::string(import_path)); it != by_import_.end()) {
            return &entries_[it->second];
        }
        return nullptr;
    }

    [[nodiscard]] auto find_by_pkg_tag(std::string_view pkg_tag) -> const StdlibModuleEntry* {
        ensure_initialized();
        std::lock_guard<std::mutex> lk(mu_);
        if (auto it = by_pkg_tag_.find(std::string(pkg_tag)); it != by_pkg_tag_.end()) {
            return &entries_[it->second];
        }
        return nullptr;
    }

    [[nodiscard]] auto find_by_ns(std::string_view ns) -> const StdlibModuleEntry* {
        ensure_initialized();
        std::lock_guard<std::mutex> lk(mu_);
        if (auto it = by_ns_.find(std::string(ns)); it != by_ns_.end()) {
            return &entries_[it->second];
        }
        return nullptr;
    }

    [[nodiscard]] auto is_cf_implemented(std::string_view import_path) -> bool {
        const auto* e = find(import_path);
        return e != nullptr &&
               (e->origin == StdlibOrigin::CfPure || e->origin == StdlibOrigin::CfOverCabi);
    }

    [[nodiscard]] auto all_entries() -> std::vector<StdlibModuleEntry> {
        ensure_initialized();
        std::lock_guard<std::mutex> lk(mu_);
        return entries_;
    }

    [[nodiscard]] auto all_cf_docs() -> std::vector<cfire::doc::StdModuleDoc> {
        ensure_initialized();
        std::lock_guard<std::mutex> lk(mu_);
        std::vector<cfire::doc::StdModuleDoc> out;
        out.reserve(entries_.size());
        for (const auto& e : entries_) {
            out.push_back(e.doc);
        }
        return out;
    }

private:
    StdlibRegistry() = default;

    void scan_locked(const std::filesystem::path& rt_dir) {
        runtime_dir_ = rt_dir;
        initialized_ = true;
        entries_.clear();
        by_import_.clear();
        by_pkg_tag_.clear();
        by_ns_.clear();

        std::error_code ec;
        struct StdRootSpec {
            std::filesystem::path dir;
            std::string_view import_prefix;
            std::string_view pkg_prefix;
        };
        const std::array<StdRootSpec, 2> roots = {{
            {rt_dir / "std" / "core", "core:", "core_"},
            {rt_dir / "std" / "ext",  "ext:",  "ext_"},
        }};

        for (const auto& root_spec : roots) {
            if (!std::filesystem::exists(root_spec.dir, ec) || !std::filesystem::is_directory(root_spec.dir, ec)) {
                continue;
            }

            std::map<std::string, std::vector<std::filesystem::path>> dir_to_files;
            for (std::filesystem::recursive_directory_iterator it(root_spec.dir, ec), end;
                 !ec && it != end; ++it) {
                if (!it->is_regular_file(ec)) continue;
                const auto& p = it->path();
                if (p.extension() != ".cf") continue;
                const std::string fname = p.filename().string();
                if (fname.ends_with("_test.cf")) continue;
                auto rel_dir = std::filesystem::relative(p.parent_path(), root_spec.dir, ec);
                if (ec || rel_dir.empty() || rel_dir == ".") continue;
                const std::string rel_str = rel_dir.generic_string();
                if (fname == "build.cf" && !(root_spec.import_prefix == "core:" && rel_str == "build")) continue;
                dir_to_files[rel_str].push_back(p);
            }

            for (auto& [rel_str, files] : dir_to_files) {
                std::sort(files.begin(), files.end());
                StdlibModuleEntry entry;
                entry.import_path = std::string(root_spec.import_prefix) + rel_str;
                entry.std_dir = root_spec.dir / rel_str;
                entry.cf_files = files;
                if (auto slash = rel_str.rfind('/'); slash != std::string::npos) {
                    entry.ns_alias = rel_str.substr(slash + 1);
                } else {
                    entry.ns_alias = rel_str;
                }
                entry.pkg_tag = std::string(root_spec.pkg_prefix);
                for (char c : rel_str) {
                    entry.pkg_tag.push_back((c == '/' || c == ':' || c == '-') ? '_' : c);
                }

            bool uses_extern_c = false;
            bool header_backed = false;
            bool manifest_only = false;
            std::string explicit_link_flags;
            std::string cpp_ns;
            cfire::doc::StdModuleDoc mdoc;
            mdoc.import_path = entry.import_path;
            mdoc.ns_alias = entry.ns_alias;
            mdoc.core_key = "";
            mdoc.std_dir = entry.std_dir.string();
            mdoc.is_cf_implemented = true;

            auto parse_csv_into = [](std::string_view sv, std::vector<std::string>& dst) {
                std::size_t pos = 0;
                while (pos < sv.size()) {
                    auto comma = sv.find(',', pos);
                    std::string item = stdlib_reg_detail::trim_sv(
                        comma == std::string_view::npos ? sv.substr(pos) : sv.substr(pos, comma - pos));
                    if (!item.empty()) dst.push_back(std::move(item));
                    if (comma == std::string_view::npos) break;
                    pos = comma + 1;
                }
            };

            std::unordered_set<std::string> seen_types;
            for (const auto& cf_file : files) {
                std::string text;
                if (!stdlib_reg_detail::read_text_file(cf_file, text)) continue;
                auto pres = cfire::frontend::parse_source_resilient(cf_file.string(), text);
                const auto& ast = pres.ast;

                if (!ast.module_doc.empty() && mdoc.overview.empty()) {
                    std::string mod_doc = ast.module_doc;
                    std::istringstream iss(mod_doc);
                    std::string line;
                    std::string first_heading;
                    std::ostringstream rest_ss;
                    bool consumed_heading = false;
                    while (std::getline(iss, line)) {
                        std::string trimmed = stdlib_reg_detail::trim_sv(line);
                        if (!consumed_heading && trimmed.starts_with("# ")) {
                            first_heading = stdlib_reg_detail::trim_sv(trimmed.substr(2));
                            consumed_heading = true;
                            continue;
                        }
                        if (trimmed.starts_with("# Archive:") || trimmed.starts_with("Archive:")) {
                            auto colon = trimmed.find(':');
                            std::string ar = stdlib_reg_detail::trim_sv(trimmed.substr(colon + 1));
                            if (!ar.empty()) entry.runtime_archives.push_back(ar);
                            continue;
                        }
                        if (trimmed.starts_with("# CoreKey:") || trimmed.starts_with("CoreKey:")) {
                            auto colon = trimmed.find(':');
                            std::string ck = stdlib_reg_detail::trim_sv(trimmed.substr(colon + 1));
                            if (!ck.empty()) mdoc.core_key = std::move(ck);
                            continue;
                        }
                        if (trimmed.starts_with("# HeaderBacked:") || trimmed.starts_with("HeaderBacked:")) {
                            auto colon = trimmed.find(':');
                            std::string val = stdlib_reg_detail::trim_sv(trimmed.substr(colon + 1));
                            header_backed = (val == "true" || val == "1" || val == "yes");
                            continue;
                        }
                        if (trimmed.starts_with("# ManifestOnly:") || trimmed.starts_with("ManifestOnly:")) {
                            auto colon = trimmed.find(':');
                            std::string val = stdlib_reg_detail::trim_sv(trimmed.substr(colon + 1));
                            manifest_only = (val == "true" || val == "1" || val == "yes");
                            continue;
                        }
                        if (trimmed.starts_with("# LinkFlags:") || trimmed.starts_with("LinkFlags:")) {
                            auto colon = trimmed.find(':');
                            explicit_link_flags = stdlib_reg_detail::trim_sv(trimmed.substr(colon + 1));
                            continue;
                        }
                        if (trimmed.starts_with("# Header:") || trimmed.starts_with("Header:")) {
                            auto colon = trimmed.find(':');
                            mdoc.header_path = stdlib_reg_detail::trim_sv(trimmed.substr(colon + 1));
                            continue;
                        }
                        if (trimmed.starts_with("# CppNamespace:") || trimmed.starts_with("CppNamespace:")) {
                            auto colon = trimmed.find(':');
                            cpp_ns = stdlib_reg_detail::trim_sv(trimmed.substr(colon + 1));
                            continue;
                        }
                        if (trimmed.starts_with("# ExtraCoreKeys:") || trimmed.starts_with("ExtraCoreKeys:")) {
                            auto colon = trimmed.find(':');
                            parse_csv_into(trimmed.substr(colon + 1), mdoc.extra_core_keys);
                            continue;
                        }
                        if (trimmed.starts_with("# Defines:") || trimmed.starts_with("Defines:")) {
                            auto colon = trimmed.find(':');
                            std::string df = stdlib_reg_detail::trim_sv(trimmed.substr(colon + 1));
                            if (!df.empty()) mdoc.defines.push_back(std::move(df));
                            continue;
                        }
                        if (trimmed.starts_with("# LinkTags:") || trimmed.starts_with("LinkTags:")) {
                            auto colon = trimmed.find(':');
                            parse_csv_into(trimmed.substr(colon + 1), mdoc.link_tags);
                            continue;
                        }
                        if (trimmed.starts_with("# Aliases:") || trimmed.starts_with("Aliases:")) {
                            auto colon = trimmed.find(':');
                            parse_csv_into(trimmed.substr(colon + 1), mdoc.aliases);
                            continue;
                        }
                        if (!consumed_heading && !trimmed.empty()) {
                            consumed_heading = true;
                        }
                        rest_ss << line << '\n';
                    }
                    mdoc.title = first_heading.empty()
                        ? std::format("Standard Module ({})", entry.import_path)
                        : first_heading;
                    mdoc.overview = stdlib_reg_detail::trim_sv(rest_ss.str());
                }

                for (const auto& st : ast.structs) {
                    if (!st.is_pub) continue;
                    if (seen_types.insert(st.name).second) mdoc.types.push_back(st.name);
                    cfire::doc::StdTypeDoc td;
                    td.name = st.name;
                    if (!st.type_params.empty()) {
                        td.name += "[";
                        for (std::size_t ti = 0; ti < st.type_params.size(); ++ti) {
                            if (ti > 0) td.name += ", ";
                            td.name += st.type_params[ti].name;
                        }
                        td.name += "]";
                    }
                    td.kind = "struct";
                    auto sdoc = stdlib_reg_detail::parse_fn_doc_directives(st.doc);
                    td.summary = std::move(sdoc.summary);
                    td.guarantees = std::move(sdoc.guarantees);
                    for (const auto& fld : st.fields) {
                        if (fld.name.starts_with('_')) continue;
                        std::string fsum, fex;
                        stdlib_reg_detail::split_doc_summary_and_example(fld.doc, fsum, fex);
                        td.fields.push_back({fld.name, stdlib_reg_detail::format_typeref_doc(fld.type), fsum});
                    }
                    mdoc.type_docs.push_back(std::move(td));
                }

                for (const auto& en : ast.enums) {
                    if (!en.is_pub) continue;
                    if (seen_types.insert(en.name).second) mdoc.types.push_back(en.name);
                    cfire::doc::StdTypeDoc td;
                    td.name = en.name;
                    td.kind = "enum";
                    std::string tex;
                    stdlib_reg_detail::split_doc_summary_and_example(en.doc, td.summary, tex);
                    for (const auto& v : en.variants) {
                        td.variants.push_back(v.name);
                    }
                    mdoc.type_docs.push_back(std::move(td));
                }

                for (const auto& ta : ast.type_aliases) {
                    if (!ta.is_pub) continue;
                    if (seen_types.insert(ta.name).second) mdoc.types.push_back(ta.name);
                    cfire::doc::StdTypeDoc td;
                    td.name = ta.name;
                    td.kind = "struct";
                    td.alias_target = stdlib_reg_detail::format_typeref_doc(ta.target);
                    std::string tex;
                    stdlib_reg_detail::split_doc_summary_and_example(ta.doc, td.summary, tex);
                    if (td.summary.empty()) {
                        td.summary = std::format("Alias for `{}`.", stdlib_reg_detail::format_typeref_doc(ta.target));
                    }
                    mdoc.type_docs.push_back(std::move(td));
                }

                for (const auto& gv : ast.global_vars) {
                    if (!gv.is_pub) continue;
                    cfire::doc::StdFnDoc gd;
                    gd.name = gv.name;
                    std::string tname = gv.type ? stdlib_reg_detail::format_typeref_doc(*gv.type) : std::string("any");
                    gd.cf_sig = std::format("{} {}: {}", gv.is_mut ? "mut" : "const", gv.name, tname);
                    gd.cpp_lowering = std::format("cfire_std_{}__{}", entry.pkg_tag, gv.name);
                    stdlib_reg_detail::split_doc_summary_and_example(gv.doc, gd.summary, gd.example);
                    mdoc.functions.push_back(std::move(gd));
                }

                for (const auto& fn : ast.functions) {
                    if (fn.is_extern_c) {
                        uses_extern_c = true;
                        continue;
                    }
                    std::string recv_base;
                    if (fn.receiver) {
                        recv_base = fn.receiver->type.raw_name.empty()
                            ? fn.receiver->type.name
                            : fn.receiver->type.raw_name;
                        if (auto lb = recv_base.find('['); lb != std::string::npos) recv_base.erase(lb);
                    } else if (!fn.ctor_type.empty()) {
                        recv_base = fn.ctor_type;
                        if (auto lb = recv_base.find('['); lb != std::string::npos) recv_base.erase(lb);
                    }
                    if (!fn.is_pub && !((fn.receiver || !fn.ctor_type.empty()) && seen_types.contains(recv_base))) continue;
                    if ((fn.receiver || !fn.ctor_type.empty()) && (fn.name == "drop" || fn.name.starts_with('_'))) continue;
                    {
                        bool uses_abi_sig = stdlib_reg_detail::format_typeref_doc(fn.return_type).contains("abi.");
                        for (const auto& p : fn.params) {
                            if (stdlib_reg_detail::format_typeref_doc(p.type).contains("abi.")) { uses_abi_sig = true; break; }
                        }
                        if (uses_abi_sig) continue;
                    }
                    cfire::doc::StdFnDoc fd;
                    if (fn.receiver) {
                        fd.name = recv_base + "." + fn.name;
                        fd.cpp_lowering = std::format("{}.{}()", fn.receiver->name, fn.name);
                    } else if (!fn.ctor_type.empty()) {
                        std::string mname = (!fn.is_static_method && fn.name.starts_with("cfire_ctor_")) ? std::string("make") : fn.name;
                        fd.name = recv_base + "." + mname;
                        fd.cpp_lowering = std::format("cfire_std_{}__{}(...)", entry.pkg_tag, fn.name);
                    } else {
                        fd.name = fn.name;
                        fd.cpp_lowering = std::format("cfire_std_{}__{}(...)", entry.pkg_tag, fn.name);
                    }
                    fd.cf_sig = stdlib_reg_detail::format_fn_sig_doc(fn);
                    auto pdoc = stdlib_reg_detail::parse_fn_doc_directives(fn.doc);
                    fd.summary = std::move(pdoc.summary);
                    fd.example = std::move(pdoc.example);
                    fd.guarantees = std::move(pdoc.guarantees);
                    if (!pdoc.cpp_lowering.empty()) {
                        fd.cpp_lowering = std::move(pdoc.cpp_lowering);
                    } else if (manifest_only) {
                        fd.cpp_lowering = "(buildsys manifest)";
                    } else if (header_backed && !cpp_ns.empty() && !fn.receiver && fn.ctor_type.empty()) {
                        fd.cpp_lowering = std::format("{}::{}(...)", cpp_ns, fn.name);
                    }
                    for (const auto& p : fn.params) {
                        std::string pt = (p.is_variadic ? std::string("...") : std::string()) +
                                         stdlib_reg_detail::format_typeref_doc(p.type);
                        std::string dv = p.default_val ? stdlib_reg_detail::format_expr_short_doc(p.default_val) : "";
                        std::string ps, pg;
                        if (auto pd = pdoc.param_docs.find(p.name); pd != pdoc.param_docs.end()) {
                            ps = pd->second.first;
                            pg = pd->second.second;
                        }
                        fd.params.push_back({p.name, std::move(pt), std::move(dv), std::move(ps), std::move(pg)});
                    }
                    mdoc.functions.push_back(std::move(fd));
                }
            }

            if (entry.import_path == "core:cli") {
                bool has_parse = false;
                for (const auto& f : mdoc.functions) {
                    if (f.name == "parse") { has_parse = true; break; }
                }
                if (!has_parse) {
                    cfire::doc::StdFnDoc parse_doc;
                    parse_doc.name = "parse";
                    parse_doc.cf_sig = "fn parse[T](args: []str = []) -> T!";
                    parse_doc.cpp_lowering = "cfire::cli::parse<T>(argc, argv)";
                    parse_doc.summary = "Parses and validates CLI flags (`str`, `i64`, `i32`, `u16`, `f64`, `bool`) into a tagged struct `T`, returning an `Error` if any numeric or boolean flag argument is invalid.";
                    parse_doc.example = "args := try cli.parse[Args]()";
                    parse_doc.guarantees = "Uses compile-time `cli:` / `help:` / `default:` struct tags; prints formatted usage on `--help` / `-h` and returns `Error` on unknown flags or invalid numeric/bool values.";
                    mdoc.functions.insert(mdoc.functions.begin(), std::move(parse_doc));
                }
            }

            if (manifest_only) {
                for (auto& td : mdoc.type_docs) td.kind = "manifest";
                entry.origin = StdlibOrigin::ManifestStub;
                mdoc.is_cf_implemented = false;
                mdoc.link_flags = !explicit_link_flags.empty() ? explicit_link_flags : "(compiler-integrated)";
            } else if (header_backed) {
                entry.origin = StdlibOrigin::CppHeader;
                mdoc.is_cf_implemented = false;
                mdoc.link_flags = !explicit_link_flags.empty() ? explicit_link_flags : "(header-only)";
            } else {
                entry.origin = uses_extern_c ? StdlibOrigin::CfOverCabi : StdlibOrigin::CfPure;
                mdoc.link_flags = !explicit_link_flags.empty()
                    ? explicit_link_flags
                    : ((entry.origin == StdlibOrigin::CfPure) ? "(pure .cf stdlib)" : "(c-abi + .cf stdlib)");
            }
            if (mdoc.title.empty()) mdoc.title = std::format("Standard Module ({})", entry.import_path);
            entry.doc = std::move(mdoc);

            const std::size_t idx = entries_.size();
            by_import_[entry.import_path] = idx;
            by_pkg_tag_[entry.pkg_tag] = idx;
            by_ns_[entry.ns_alias] = idx;
            entries_.push_back(std::move(entry));
            }
        }
    }

    mutable std::mutex mu_;
    bool initialized_ = false;
    std::filesystem::path runtime_dir_{};
    std::vector<StdlibModuleEntry> entries_{};
    std::unordered_map<std::string, std::size_t> by_import_{};
    std::unordered_map<std::string, std::size_t> by_pkg_tag_{};
    std::unordered_map<std::string, std::size_t> by_ns_{};
};

} // namespace cfire
