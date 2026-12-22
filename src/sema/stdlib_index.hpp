#pragma once
// src/sema/stdlib_index.hpp — Standard Library Signature Catalog Index

#include "types.hpp"
#include "builtin_methods.hpp"
#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cfire::frontend {

struct StdParamInfo {
    std::string name{};
    std::string intent{"in"};
    std::string type_str{};
    bool has_default = false;
    bool is_variadic = false;
    std::string default_text{};  // the `.cf` default expression (`true`, `""`, `{}`, `443`)
};

struct StdFnSigInfo {
    std::string name{};
    std::string module_import{};
    std::string ns_alias{};
    bool has_receiver = false;
    std::string receiver_type{};
    std::string receiver_intent{"in"};
    std::vector<StdParamInfo> params{};
    std::size_t min_args = 0;
    std::size_t max_args = 0;
    std::string return_type{};
    bool is_fallible = false;
    bool is_optional = false;
    std::string unwrapped_return_type{};
};

// Non-throwing map lookup for Sema: a missing key yields "" instead of std::out_of_range.
template <typename Map>
[[nodiscard]] inline auto lookup_or(const Map& m, const std::string& key, std::string_view fallback) -> std::string {
    if (auto it = m.find(key); it != m.end()) return it->second;
    return std::string(fallback);
}

template <typename Map>
[[nodiscard]] inline auto lookup_or_empty(const Map& m, const std::string& key) -> std::string {
    return lookup_or(m, key, "");
}

enum class StdContainerKind {
    None = 0,
    Set,
    SortedSet,
    Map,
    SortedMap,
    Deque,
    PriorityQueue,
    MinQueue,
    Channel,
};

[[nodiscard]] inline auto classify_std_container(std::string_view type_name) -> StdContainerKind {
    while (!type_name.empty() && std::isspace(static_cast<unsigned char>(type_name.front()))) type_name.remove_prefix(1);
    while (!type_name.empty() && std::isspace(static_cast<unsigned char>(type_name.back()))) type_name.remove_suffix(1);
    if (auto br = type_name.find('['); br != std::string_view::npos) {
        type_name = type_name.substr(0, br);
    }
    std::string normalized;
    normalized.reserve(type_name.size());
    for (std::size_t i = 0; i < type_name.size(); ++i) {
        if (i + 1 < type_name.size() && type_name[i] == ':' && type_name[i + 1] == ':') {
            normalized.push_back('.');
            ++i;
        } else {
            normalized.push_back(type_name[i]);
        }
    }
    std::string_view leaf = normalized;
    if (auto dot = leaf.rfind('.'); dot != std::string_view::npos) {
        std::string_view ns = leaf.substr(0, dot);
        leaf = leaf.substr(dot + 1);
        if (ns == "sync" && leaf == "Channel") return StdContainerKind::Channel;
        if (ns == "collections" || ns == "c") {
            if (leaf == "Set") return StdContainerKind::Set;
            if (leaf == "SortedSet") return StdContainerKind::SortedSet;
            if (leaf == "Map") return StdContainerKind::Map;
            if (leaf == "SortedMap") return StdContainerKind::SortedMap;
            if (leaf == "Deque") return StdContainerKind::Deque;
            if (leaf == "PriorityQueue") return StdContainerKind::PriorityQueue;
            if (leaf == "MinQueue") return StdContainerKind::MinQueue;
        }
        return StdContainerKind::None;
    }
    if (leaf == "Set") return StdContainerKind::Set;
    if (leaf == "SortedSet") return StdContainerKind::SortedSet;
    if (leaf == "Map") return StdContainerKind::Map;
    if (leaf == "SortedMap") return StdContainerKind::SortedMap;
    if (leaf == "Deque") return StdContainerKind::Deque;
    if (leaf == "PriorityQueue") return StdContainerKind::PriorityQueue;
    if (leaf == "MinQueue") return StdContainerKind::MinQueue;
    if (leaf == "Channel") return StdContainerKind::Channel;
    return StdContainerKind::None;
}

struct StdlibCatalogIndex {
    std::unordered_map<std::string, std::string> ns_to_import{}; // "os" -> "core:os"
    std::unordered_map<std::string, std::unordered_map<std::string, StdFnSigInfo>> ns_fns{}; // "os" -> ("read_stdin_lines" -> sig)
    std::unordered_map<std::string, std::unordered_set<std::string>> ns_types_and_consts{}; // "os" -> {"ExecResult", "STDIN", ...}
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> ns_const_types{}; // "fs" -> ("ERR_EXISTS" -> "i32")
    std::unordered_map<std::string, std::unordered_map<std::string, StdFnSigInfo>> type_methods{}; // "fs.File" -> ("read_text" -> sig)
    std::unordered_map<std::string, std::vector<std::string>> type_fields{}; // "http.Response" -> {"status", "body", ...}
    std::unordered_map<std::string, std::unordered_set<std::string>> type_field_sets{}; // "http.Response" -> {"status", "body", ...}
    std::unordered_map<std::string, StdFnSigInfo> receiver_methods{}; // "fs.File.read_text" or "File.read_text" -> sig
    std::unordered_map<std::string, StdFnSigInfo> unambiguous_methods{}; // "read_text" -> sig

    [[nodiscard]] static auto parse_cf_sig(
        std::string_view mod_import,
        std::string_view ns,
        std::string_view fn_name,
        std::string_view cf_sig
    ) -> std::optional<StdFnSigInfo>;

    void register_fn(std::string_view mod_import, std::string_view ns, std::string_view fn_name, std::string_view cf_sig);

    StdlibCatalogIndex();

    [[nodiscard]] static auto instance() -> const StdlibCatalogIndex&;

    [[nodiscard]] auto has_namespace(std::string_view ns) const -> bool {
        return ns_to_import.contains(std::string(ns));
    }

    // Non-throwing lookup; returns "" for namespaces that are not stdlib modules (e.g. local packages).
    [[nodiscard]] auto import_path_for(std::string_view ns) const -> std::string {
        if (auto it = ns_to_import.find(std::string(ns)); it != ns_to_import.end()) return it->second;
        return "";
    }

    [[nodiscard]] auto find_ns_fn(std::string_view ns, std::string_view fn) const -> const StdFnSigInfo* {
        if (auto it = ns_fns.find(std::string(ns)); it != ns_fns.end()) {
            if (auto fit = it->second.find(std::string(fn)); fit != it->second.end()) {
                return &fit->second;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto is_known_ns_member(std::string_view ns, std::string_view member) const -> bool {
        if (find_ns_fn(ns, member) != nullptr) return true;
        if (auto it = ns_types_and_consts.find(std::string(ns)); it != ns_types_and_consts.end()) {
            if (it->second.contains(std::string(member))) return true;
        }
        return false;
    }

    [[nodiscard]] auto find_ns_const_type(std::string_view ns, std::string_view name) const -> std::string_view {
        if (auto it = ns_const_types.find(std::string(ns)); it != ns_const_types.end()) {
            if (auto cit = it->second.find(std::string(name)); cit != it->second.end()) {
                return cit->second;
            }
        }
        return "";
    }

    [[nodiscard]] static auto edit_distance(std::string_view a, std::string_view b) -> std::size_t {
        std::vector<std::size_t> dp(b.size() + 1);
        for (std::size_t j = 0; j <= b.size(); ++j) dp[j] = j;
        for (std::size_t i = 1; i <= a.size(); ++i) {
            std::size_t prev = dp[0];
            dp[0] = i;
            for (std::size_t j = 1; j <= b.size(); ++j) {
                std::size_t temp = dp[j];
                std::size_t cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
                dp[j] = std::min({dp[j] + 1, dp[j - 1] + 1, prev + cost});
                prev = temp;
            }
        }
        return dp[b.size()];
    }

    [[nodiscard]] auto suggest_closest_fn(std::string_view ns, std::string_view typo) const -> std::string {
        auto it = ns_fns.find(std::string(ns));
        if (it == ns_fns.end()) return "";
        std::string best;
        std::size_t best_dist = 4;
        for (const auto& [fname, _] : it->second) {
            std::size_t d = edit_distance(typo, fname);
            if (d < best_dist) {
                best_dist = d;
                best = fname;
            }
        }
        return best;
    }

    [[nodiscard]] auto has_closed_methods(std::string_view canon_base) const -> bool {
        return type_methods.contains(std::string(canon_base));
    }

    [[nodiscard]] auto has_type_field(std::string_view canon_base, std::string_view field) const -> bool {
        if (auto it = type_field_sets.find(std::string(canon_base)); it != type_field_sets.end()) {
            return it->second.contains(std::string(field));
        }
        return false;
    }

    [[nodiscard]] auto type_field_list(std::string_view canon_base) const -> std::string {
        auto it = type_fields.find(std::string(canon_base));
        if (it == type_fields.end() || it->second.empty()) return "";
        std::string out;
        for (const auto& f : it->second) out += (out.empty() ? "" : ", ") + f;
        return out;
    }

    [[nodiscard]] auto find_type_method(std::string_view canon_base, std::string_view method) const -> const StdFnSigInfo* {
        if (auto it = type_methods.find(std::string(canon_base)); it != type_methods.end()) {
            if (auto mit = it->second.find(std::string(method)); mit != it->second.end()) {
                return &mit->second;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto suggest_closest_method(std::string_view canon_base, std::string_view typo) const -> std::string {
        if (canon_base == "collections.Set" || canon_base == "collections.SortedSet") {
            if (typo == "push" || typo == "push_back" || typo == "push_front" || typo == "add" || typo == "append") return "insert";
            if (typo == "erase" || typo == "delete" || typo == "pop") return "remove";
        } else if (canon_base == "collections.Deque") {
            if (typo == "push" || typo == "append" || typo == "insert") return "push_back";
            if (typo == "pop") return "pop_front";
        } else if (canon_base == "collections.PriorityQueue" || canon_base == "collections.MinQueue") {
            if (typo == "insert" || typo == "push_back" || typo == "add" || typo == "append") return "push";
        }
        auto it = type_methods.find(std::string(canon_base));
        if (it == type_methods.end()) return "";
        std::string best;
        std::size_t best_dist = 4;
        for (const auto& [mname, _] : it->second) {
            std::size_t d = edit_distance(typo, mname);
            if (d < best_dist) {
                best_dist = d;
                best = mname;
            }
        }
        return best;
    }
};

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_STDLIB_INDEX_IMPL)
#if defined(CFIRE_SPLIT_TUS)
#define CFIRE_STDLIB_IDX_INLINE
#else
#define CFIRE_STDLIB_IDX_INLINE inline
#endif

[[nodiscard]] CFIRE_STDLIB_IDX_INLINE auto StdlibCatalogIndex::parse_cf_sig(
    std::string_view mod_import,
    std::string_view ns,
    std::string_view fn_name,
    std::string_view cf_sig
) -> std::optional<StdFnSigInfo> {
    std::string_view s = cf_sig;
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    if (!s.starts_with("fn ")) return std::nullopt;
    s.remove_prefix(3);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);

    StdFnSigInfo info;
    info.name = std::string(fn_name);
    info.module_import = std::string(mod_import);
    info.ns_alias = std::string(ns);

    if (!s.empty() && s.front() == '(') {
        auto rp = s.find(')');
        if (rp != std::string_view::npos) {
            std::string_view recv_sv = s.substr(1, rp - 1);
            if (recv_sv.find(':') != std::string_view::npos) {
                info.has_receiver = true;
                if (recv_sv.starts_with("mut ")) {
                    info.receiver_intent = "mut";
                    recv_sv.remove_prefix(4);
                }
                if (auto col = recv_sv.find(':'); col != std::string_view::npos) {
                    std::string rtype = trim_str(recv_sv.substr(col + 1));
                    if (auto br = rtype.find('['); br != std::string::npos) rtype.erase(br);
                    info.receiver_type = std::move(rtype);
                }
            }
            s.remove_prefix(rp + 1);
        }
    }
    if (auto dot = fn_name.find('.'); dot != std::string_view::npos) {
        std::string_view prefix = fn_name.substr(0, dot);
        std::string_view suffix = fn_name.substr(dot + 1);
        // `Type.make`, `Response.*`, `Duration.from_*`, `ServerContext.from_*` are static/associated fns, not receiver methods.
        if (prefix != "Response" && prefix != "Duration" && suffix != "make" && !suffix.starts_with("from_")) {
            info.has_receiver = true;
            if (info.receiver_type.empty()) info.receiver_type = std::string(prefix);
        }
    }

    // Find parameter list '(' ... ')'
    int bracket_depth = 0;
    std::size_t lp = std::string_view::npos;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '[') ++bracket_depth;
        else if (s[i] == ']') --bracket_depth;
        else if (s[i] == '(' && bracket_depth == 0) {
            lp = i;
            break;
        }
    }
    if (lp == std::string_view::npos) return std::nullopt;

    int paren_depth = 0;
    std::size_t rp = std::string_view::npos;
    for (std::size_t i = lp; i < s.size(); ++i) {
        if (s[i] == '(') ++paren_depth;
        else if (s[i] == ')') {
            --paren_depth;
            if (paren_depth == 0) {
                rp = i;
                break;
            }
        }
    }
    if (rp == std::string_view::npos) return std::nullopt;

    std::string_view params_sv = s.substr(lp + 1, rp - lp - 1);
    std::string_view tail_sv = s.substr(rp + 1);
    if (auto arrow = tail_sv.find("->"); arrow != std::string_view::npos) {
        info.return_type = trim_str(tail_sv.substr(arrow + 2));
        if (info.return_type.ends_with('!')) {
            info.is_fallible = true;
            info.unwrapped_return_type = info.return_type.substr(0, info.return_type.size() - 1);
        } else if (info.return_type.ends_with('?')) {
            info.is_optional = true;
            info.unwrapped_return_type = info.return_type.substr(0, info.return_type.size() - 1);
        } else {
            info.unwrapped_return_type = info.return_type;
        }
    }

    // Split parameters at top-level commas
    std::size_t p_start = 0;
    int p_depth = 0;
    bool in_q = false;
    for (std::size_t i = 0; i <= params_sv.size(); ++i) {
        if (i < params_sv.size()) {
            char c = params_sv[i];
            if (c == '"' && (i == 0 || params_sv[i - 1] != '\\')) in_q = !in_q;
            else if (!in_q) {
                if (c == '(' || c == '[' || c == '{') ++p_depth;
                else if (c == ')' || c == ']' || c == '}') --p_depth;
            }
        }
        if ((i == params_sv.size() || (params_sv[i] == ',' && p_depth == 0 && !in_q))) {
            std::string p_tok = trim_str(params_sv.substr(p_start, i - p_start));
            p_start = i + 1;
            if (p_tok.empty()) continue;

            StdParamInfo pinfo;
            if (p_tok.contains("...")) {
                pinfo.is_variadic = true;
            }
            // Check for top-level '=' default
            int d_depth = 0;
            bool d_q = false;
            std::size_t eq_pos = std::string::npos;
            for (std::size_t k = 0; k < p_tok.size(); ++k) {
                char c = p_tok[k];
                if (c == '"' && (k == 0 || p_tok[k - 1] != '\\')) d_q = !d_q;
                else if (!d_q) {
                    if (c == '(' || c == '[' || c == '{') ++d_depth;
                    else if (c == ')' || c == ']' || c == '}') --d_depth;
                    else if (c == '=' && d_depth == 0) {
                        eq_pos = k;
                        break;
                    }
                }
            }
            if (eq_pos != std::string::npos) {
                pinfo.has_default = true;
                pinfo.default_text = trim_str(std::string_view(p_tok).substr(eq_pos + 1));
                p_tok = trim_str(std::string_view(p_tok).substr(0, eq_pos));
            }
            if (auto col = p_tok.find(':'); col != std::string::npos) {
                std::string lhs = trim_str(std::string_view(p_tok).substr(0, col));
                pinfo.type_str = trim_str(std::string_view(p_tok).substr(col + 1));
                if (lhs.starts_with("mut ")) {
                    pinfo.intent = "mut";
                    pinfo.name = trim_str(std::string_view(lhs).substr(4));
                } else if (lhs.starts_with("move ")) {
                    pinfo.intent = "move";
                    pinfo.name = trim_str(std::string_view(lhs).substr(5));
                } else {
                    if (lhs.starts_with("...")) lhs.erase(0, 3);
                    pinfo.name = std::move(lhs);
                }
            } else {
                pinfo.name = std::move(p_tok);
            }
            info.params.push_back(std::move(pinfo));
        }
    }

    bool any_variadic = false;
    std::size_t min_c = 0;
    for (const auto& p : info.params) {
        if (p.is_variadic) any_variadic = true;
        else if (!p.has_default) ++min_c;
    }
    info.min_args = min_c;
    info.max_args = any_variadic ? static_cast<std::size_t>(1024) : info.params.size();

    // Runtime parity overrides:
    if (ns == "ai" && fn_name == "Client.ask") {
        info.min_args = 1;
        info.max_args = 3;
    }
    if (ns == "ai" && fn_name == "Client.ask_with_file") {
        info.min_args = 2;
        info.max_args = 4;
    }
    if (ns == "ai" && fn_name == "Client.chat") {
        info.min_args = 1;
        info.max_args = 3;
    }
    if (ns == "ai" && fn_name == "Client.chat_with_tools") {
        info.min_args = 2;
        info.max_args = 4;
    }
    if (ns == "ai" && fn_name == "Client.generate_struct") {
        info.min_args = 1;
        info.max_args = 4;
    }
    if (ns == "ai" && fn_name == "Client.generate_struct_from_file") {
        info.min_args = 2;
        info.max_args = 5;
    }
    if (ns == "ai" && fn_name == "Client.embed") {
        info.min_args = 1;
        info.max_args = 2;
    }
    if (ns == "ai" && fn_name == "Client.embed_image") {
        info.min_args = 1;
        info.max_args = 2;
    }
    if (ns == "ai" && fn_name == "Client.stream") {
        info.min_args = 2;
        info.max_args = 3;
    }
    return info;
}

CFIRE_STDLIB_IDX_INLINE void StdlibCatalogIndex::register_fn(
    std::string_view mod_import, std::string_view ns, std::string_view fn_name, std::string_view cf_sig
) {
    auto parsed = parse_cf_sig(mod_import, ns, fn_name, cf_sig);
    if (!parsed) {
        ns_types_and_consts[std::string(ns)].insert(std::string(fn_name));
        std::string_view sv = cf_sig;
        while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
        if (sv.starts_with("const ")) {
            if (auto col = sv.find(':'); col != std::string_view::npos) {
                std::string ctype = trim_str(sv.substr(col + 1));
                if (!ctype.empty()) {
                    ns_const_types[std::string(ns)][std::string(fn_name)] = std::move(ctype);
                }
            }
        }
        return;
    }
    if (parsed->has_receiver) {
        auto dot = fn_name.find('.');
        std::string type_part = (dot != std::string_view::npos) ? std::string(fn_name.substr(0, dot)) : parsed->receiver_type;
        if (auto br = type_part.find('['); br != std::string::npos) type_part.erase(br);
        std::string short_m = (dot != std::string_view::npos) ? std::string(fn_name.substr(dot + 1)) : std::string(fn_name);
        if (!type_part.empty()) {
            type_methods[std::string(ns) + "." + type_part][short_m] = *parsed;
            if (ns == "http" && type_part == "HttpServer") {
                type_methods["http.Server"][short_m] = *parsed;
            } else if (ns == "websocket" && type_part == "Conn") {
                type_methods["websocket.WebSocket"][short_m] = *parsed;
            } else if (ns == "sqlite" && (type_part == "Db" || type_part == "Conn")) {
                type_methods["sqlite.Database"][short_m] = *parsed;
                type_methods["sqlite.Db"][short_m] = *parsed;
                type_methods["sqlite.Conn"][short_m] = *parsed;
            } else if (ns == "context" && type_part == "Context") {
                type_methods["sync.Context"][short_m] = *parsed;
                receiver_methods["sync.Context." + short_m] = *parsed;
            }
        }
        receiver_methods[std::string(ns) + "." + std::string(fn_name)] = *parsed;
        receiver_methods[std::string(fn_name)] = *parsed;
        if (ns == "websocket" && type_part == "Conn") {
            receiver_methods["websocket.WebSocket." + short_m] = *parsed;
            receiver_methods["WebSocket." + short_m] = *parsed;
        }
        if (parsed->receiver_type == "Db" || type_part == "Conn") {
            if (ns == "sqlite") {
                receiver_methods["sqlite.Database." + short_m] = *parsed;
                receiver_methods["Database." + short_m] = *parsed;
            }
        }
        unambiguous_methods.try_emplace(short_m, *parsed);
        if (!parsed->receiver_type.empty()) {
            ns_types_and_consts[std::string(ns)].insert(parsed->receiver_type);
        }
    } else {
        ns_fns[std::string(ns)][std::string(fn_name)] = std::move(*parsed);
    }
}

CFIRE_STDLIB_IDX_INLINE StdlibCatalogIndex::StdlibCatalogIndex() {
    for (const auto& mod : cfire::doc::stdlib_catalog()) {
        ns_to_import[mod.ns_alias] = mod.import_path;
        for (const auto& a : mod.aliases) {
            auto colon = a.rfind(':');
            auto slash = a.rfind('/');
            std::size_t sep = std::string::npos;
            if (colon != std::string::npos && slash != std::string::npos) sep = std::max(colon, slash);
            else if (colon != std::string::npos) sep = colon;
            else sep = slash;
            std::string alias_ns = (sep == std::string::npos) ? a : a.substr(sep + 1);
            if (!ns_to_import.contains(alias_ns)) {
                ns_to_import[alias_ns] = a;
            }
        }
        for (const auto& t : mod.types) {
            ns_types_and_consts[mod.ns_alias].insert(t);
            std::string base_t = t;
            if (auto br = base_t.find('['); br != std::string::npos) {
                base_t.erase(br);
            }
            if (!base_t.empty()) {
                ns_types_and_consts[mod.ns_alias].insert(base_t);
                if (mod.ns_alias != "build") {
                    (void)type_methods[mod.ns_alias + "." + base_t];
                }
            }
        }
        for (const auto& fn : mod.functions) {
            register_fn(mod.import_path, mod.ns_alias, fn.name, fn.cf_sig);
        }
    }
    auto add_field = [&](const std::string& key, const std::string& fname) {
        if (key.empty() || fname.empty()) return;
        if (type_field_sets[key].insert(fname).second) {
            type_fields[key].push_back(fname);
        }
    };
    const auto& all_mods = cfire::doc::stdlib_catalog();
    auto collect_doc_fields = [&](auto& self, std::string_view ns, std::string_view tname, const std::string& target_key, int depth) -> void {
        if (depth > 4) return;
        for (const auto& mod : all_mods) {
            if (mod.ns_alias != ns) continue;
            for (const auto& td : mod.type_docs) {
                if (td.bare_name() != tname) continue;
                for (const auto& f : td.fields) add_field(target_key, f.name);
                if (td.fields.empty() && !td.alias_target.empty()) {
                    std::string tgt = td.alias_target;
                    if (auto lb = tgt.find('['); lb != std::string::npos) tgt.erase(lb);
                    if (auto dot = tgt.find('.'); dot != std::string::npos) {
                        self(self, tgt.substr(0, dot), tgt.substr(dot + 1), target_key, depth + 1);
                    } else {
                        self(self, ns, tgt, target_key, depth + 1);
                    }
                }
            }
        }
    };
    for (const auto& mod : all_mods) {
        if (mod.ns_alias == "build") continue;
        for (const auto& td : mod.type_docs) {
            std::string base_t = std::string(td.bare_name());
            if (auto br = base_t.find('['); br != std::string::npos) base_t.erase(br);
            if (!base_t.empty()) {
                collect_doc_fields(collect_doc_fields, mod.ns_alias, base_t, mod.ns_alias + "." + base_t, 0);
            }
        }
    }
    for (const auto& st : kStdlibStructs) {
        if (st.ns == "build") continue;
        const std::string key = std::string(st.ns) + "." + std::string(st.name);
        for (const auto& sf : stdlib_struct_fields(st)) {
            add_field(key, std::string(sf.name));
        }
    }
}

[[nodiscard]] CFIRE_STDLIB_IDX_INLINE auto StdlibCatalogIndex::instance() -> const StdlibCatalogIndex& {
    static const StdlibCatalogIndex idx;
    return idx;
}

#undef CFIRE_STDLIB_IDX_INLINE
#endif // !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_STDLIB_INDEX_IMPL)

} // namespace cfire::frontend
