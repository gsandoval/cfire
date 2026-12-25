namespace c11_detail {

[[nodiscard]] inline auto fnv1a64_hex12(std::string_view raw) -> std::string {
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : raw) {
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return std::format("{:012x}", h & 0xFFFFFFFFFFFFULL);
}

[[nodiscard]] inline auto c_ident(std::string_view raw) -> std::string {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    if (out.empty()) out = "_sym";
    if (out[0] >= '0' && out[0] <= '9') out.insert(out.begin(), '_');
    static const std::unordered_set<std::string_view> kC11Reserved = {
        // C11 keywords & operator/type macros
        "auto", "break", "case", "char", "const", "continue", "default", "do",
        "double", "else", "enum", "extern", "float", "for", "goto", "if",
        "inline", "int", "long", "register", "restrict", "return", "short",
        "signed", "sizeof", "static", "struct", "switch", "typedef", "union",
        "unsigned", "void", "volatile", "while",
        "bool", "true", "false", "alignas", "alignof", "noreturn", "static_assert",
        "thread_local", "complex", "imaginary", "atomic", "generic",
        // Common C++ / keyword collisions users may use as field/param names
        "export",
        // Standard C library macros & Windows header macros
        "stdin", "stdout", "stderr", "errno", "NULL", "EOF", "NAN", "INFINITY",
        "offsetof", "va_list", "near", "far", "interface", "small", "DELETE",
        "ERROR", "IN", "OUT", "size_t", "ssize_t", "ptrdiff_t", "wchar_t",
        "FILE", "DIR"
    };
    if (kC11Reserved.contains(out)) {
        out += "_cf";
    }
    return out;
}

[[nodiscard]] inline auto c_escape_string(std::string_view s) -> std::string {
    std::string out;
    out.reserve(s.size() + 8);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u || c == 0x7fu) {
                    out += std::format("\\{:03o}", static_cast<unsigned>(c));
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

[[nodiscard]] inline auto parse_mir_const_int_u64(std::string_view raw) -> std::optional<std::uint64_t> {
    if (raw.empty() || raw.starts_with('-')) return std::nullopt;
    if (raw.starts_with('+')) raw.remove_prefix(1);
    int base = 10;
    if (raw.starts_with("0x") || raw.starts_with("0X")) {
        base = 16;
        raw.remove_prefix(2);
    } else if (raw.starts_with("0b") || raw.starts_with("0B")) {
        base = 2;
        raw.remove_prefix(2);
    } else if (raw.starts_with("0o") || raw.starts_with("0O")) {
        base = 8;
        raw.remove_prefix(2);
    }
    std::string digits;
    digits.reserve(raw.size());
    for (char c : raw) {
        if (c != '_') digits.push_back(c);
    }
    if (digits.empty()) return std::nullopt;
    std::uint64_t val = 0;
    const char* p = digits.data();
    const char* end = p + digits.size();
    auto [ptr, ec] = std::from_chars(p, end, val, base);
    if (ec != std::errc{} || ptr != end) return std::nullopt;
    return val;
}

[[nodiscard]] inline auto format_mir_signed_int_literal(std::string_view raw) -> std::string {
    std::string clean;
    clean.reserve(raw.size() + 2);
    for (char c : raw) {
        if (c != '_') clean.push_back(c);
    }
    if (clean.starts_with("-0o") || clean.starts_with("-0O")) {
        std::string rest = clean.substr(3);
        return rest.empty() ? "0" : ("-0" + rest);
    }
    if (clean.starts_with("0o") || clean.starts_with("0O")) {
        std::string rest = clean.substr(2);
        return rest.empty() ? "0" : ("0" + rest);
    }
    return clean.empty() ? "0" : clean;
}

[[nodiscard]] inline auto decode_cfire_str(std::string_view raw, bool is_raw) -> std::string {
    if (is_raw) return std::string(raw);
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size();) {
        if (raw[i] != '\\' || i + 1 >= raw.size()) {
            out.push_back(raw[i++]);
            continue;
        }
        char esc = raw[i + 1];
        if (esc == '0') { out.push_back('\0'); i += 2; }
        else if (esc == 'n') { out.push_back('\n'); i += 2; }
        else if (esc == 't') { out.push_back('\t'); i += 2; }
        else if (esc == 'r') { out.push_back('\r'); i += 2; }
        else if (esc == 'b') { out.push_back('\b'); i += 2; }
        else if (esc == 'f') { out.push_back('\f'); i += 2; }
        else if (esc == 'v') { out.push_back('\v'); i += 2; }
        else if (esc == 'a') { out.push_back('\a'); i += 2; }
        else if (esc == '\\') { out.push_back('\\'); i += 2; }
        else if (esc == '"') { out.push_back('"'); i += 2; }
        else if (esc == '\'') { out.push_back('\''); i += 2; }
        else if (esc == '{' || esc == '}') { out.push_back(esc); i += 2; }
        else if (esc == 'x' && i + 3 < raw.size() &&
                 std::isxdigit(static_cast<unsigned char>(raw[i + 2])) &&
                 std::isxdigit(static_cast<unsigned char>(raw[i + 3]))) {
            unsigned b = 0;
            std::from_chars(raw.data() + i + 2, raw.data() + i + 4, b, 16);
            out.push_back(static_cast<char>(static_cast<unsigned char>(b)));
            i += 4;
        } else if (esc == 'u' && i + 2 < raw.size() && raw[i + 2] == '{') {
            std::size_t j = i + 3;
            while (j < raw.size() && raw[j] != '}') ++j;
            if (j < raw.size() && j > i + 3) {
                std::uint32_t cp = 0;
                auto [ptr, ec] = std::from_chars(raw.data() + i + 3, raw.data() + j, cp, 16);
                if (ec == std::errc{} && ptr == raw.data() + j) {
                    auto append_cp = [&](std::uint32_t c) {
                        if (c <= 0x7Fu) { out.push_back(static_cast<char>(c)); }
                        else if (c <= 0x7FFu) {
                            out.push_back(static_cast<char>(0xC0u | ((c >> 6) & 0x1Fu)));
                            out.push_back(static_cast<char>(0x80u | (c & 0x3Fu)));
                        } else if (c <= 0xFFFFu) {
                            out.push_back(static_cast<char>(0xE0u | ((c >> 12) & 0x0Fu)));
                            out.push_back(static_cast<char>(0x80u | ((c >> 6) & 0x3Fu)));
                            out.push_back(static_cast<char>(0x80u | (c & 0x3Fu)));
                        } else {
                            out.push_back(static_cast<char>(0xF0u | ((c >> 18) & 0x07u)));
                            out.push_back(static_cast<char>(0x80u | ((c >> 12) & 0x3Fu)));
                            out.push_back(static_cast<char>(0x80u | ((c >> 6) & 0x3Fu)));
                            out.push_back(static_cast<char>(0x80u | (c & 0x3Fu)));
                        }
                    };
                    append_cp(cp);
                    i = j + 1;
                    continue;
                }
            }
            out.push_back(raw[i]);
            out.push_back(esc);
            i += 2;
        } else if (esc == 'u' && i + 5 < raw.size()) {
            std::uint32_t cp = 0;
            auto [ptr, ec] = std::from_chars(raw.data() + i + 2, raw.data() + i + 6, cp, 16);
            if (ec == std::errc{} && ptr == raw.data() + i + 6) {
                if (cp <= 0x7Fu) { out.push_back(static_cast<char>(cp)); }
                else if (cp <= 0x7FFu) {
                    out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
                    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                } else {
                    out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
                    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
                i += 6;
            } else {
                out.push_back(raw[i]);
                out.push_back(esc);
                i += 2;
            }
        } else {
            out.push_back(raw[i]);
            out.push_back(esc);
            i += 2;
        }
    }
    return out;
}

[[nodiscard]] inline auto is_header_backed_import(std::string_view path) -> bool {
    if (path == "ext:db/sqlite" || path == "core:json" || path == "core:encoding/json" ||
        path == "core:sync" || path == "core:collections" ||
        path == "core:net/http" || path == "core:net/websocket" ||
        path == "ext:webui" || path == "ext:ai" || path.starts_with("ext:ai/") ||
        path == "ext:tako") return false;
    if (const auto* entry = cfire::StdlibRegistry::instance().find(path)) {
        if (entry->origin == cfire::StdlibOrigin::CppHeader ||
            entry->origin == cfire::StdlibOrigin::ManifestStub) {
            return true;
        }
    }
    if (path == "core:build") {
        return true;
    }
    return false;
}

[[nodiscard]] inline auto type_head_name(const frontend::TypeTable& tt, frontend::TypeId tid) -> std::string_view {
    if (!tid.is_valid() || tid.is_unknown()) return {};
    const auto& td = tt.get(tid);
    if (td.kind != frontend::TypeKind::NominalStruct &&
        td.kind != frontend::TypeKind::NominalEnum &&
        td.kind != frontend::TypeKind::GenericInst) {
        return {};
    }
    if (!td.base_name.empty()) return td.base_name;
    std::string_view s = td.name;
    auto bpos = s.find('[');
    return bpos != std::string_view::npos ? s.substr(0, bpos) : s;
}

[[nodiscard]] inline auto sync_generic_arg(const frontend::TypeTable& tt, frontend::TypeId tid) -> frontend::TypeId {
    if (!tid.is_valid() || tid.is_unknown()) return frontend::TypeId::Void();
    const auto& td = tt.get(tid);
    if (!td.type_args.empty() && td.type_args[0].is_valid()) return td.type_args[0];
    if (td.elem_type.is_valid() && !td.elem_type.is_unknown()) return td.elem_type;
    return frontend::TypeId::Void();
}

[[nodiscard]] inline auto is_sync_channel_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return h == "sync.Channel" || h == "sync::Channel" || h == "cfire::sync::Channel";
}

[[nodiscard]] inline auto is_sync_mutex_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return h == "sync.Mutex" || h == "sync::Mutex" || h == "cfire::sync::Mutex" || h == "sync.MutexT";
}

[[nodiscard]] inline auto is_sync_mutex_guard_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return h == "sync.MutexGuard" || h == "sync::MutexGuard" || h == "cfire::sync::MutexGuard";
}

[[nodiscard]] inline auto is_sync_atomic_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return h == "sync.Atomic" || h == "sync::Atomic" || h == "cfire::sync::Atomic";
}

[[nodiscard]] inline auto is_async_task_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return h == "async.Task" || h == "async::Task" || h == "cfire::async::Task";
}

[[nodiscard]] inline auto is_sync_or_task_handle_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    return is_sync_channel_type(tt, tid) || is_sync_mutex_type(tt, tid) ||
           is_sync_mutex_guard_type(tt, tid) || is_sync_atomic_type(tt, tid) ||
           is_async_task_type(tt, tid);
}

[[nodiscard]] inline auto is_sync_context_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return h == "context.Context" || h == "sync.Context" || h == "context::Context" || h == "sync::Context";
}

[[nodiscard]] inline auto canonical_col_leaf(
    const frontend::TypeTable& tt,
    frontend::TypeId tid,
    const frontend::CheckedFile* cf = nullptr
) -> std::string_view {
    std::string_view h = type_head_name(tt, tid);
    if (h.empty()) return {};
    if (auto dc = h.rfind("::"); dc != std::string_view::npos) {
        std::string_view ns = h.substr(0, dc);
        return (ns == "collections" || ns == "cfire::collections") ? h.substr(dc + 2) : std::string_view{};
    }
    if (auto dot = h.find('.'); dot != std::string_view::npos) {
        std::string_view ns = h.substr(0, dot);
        if (ns == "collections") return h.substr(dot + 1);
        if (cf) {
            if (auto it = cf->core_aliases.find(std::string(ns));
                it != cf->core_aliases.end() && it->second == "collections") {
                return h.substr(dot + 1);
            }
        }
        return {};
    }
    return h;
}

[[nodiscard]] inline auto is_col_set_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return (h.find('.') != std::string_view::npos || h.find("::") != std::string_view::npos) &&
           canonical_col_leaf(tt, tid, cf) == "Set";
}

[[nodiscard]] inline auto is_col_map_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    if (!tid.is_valid() || tid.is_unknown()) return false;
    if (tt.get(tid).kind == frontend::TypeKind::Map) return true;
    std::string_view h = type_head_name(tt, tid);
    return (h.find('.') != std::string_view::npos || h.find("::") != std::string_view::npos) &&
           canonical_col_leaf(tt, tid, cf) == "Map";
}

[[nodiscard]] inline auto is_col_sorted_set_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return (h.find('.') != std::string_view::npos || h.find("::") != std::string_view::npos) &&
           canonical_col_leaf(tt, tid, cf) == "SortedSet";
}

[[nodiscard]] inline auto is_col_sorted_map_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return (h.find('.') != std::string_view::npos || h.find("::") != std::string_view::npos) &&
           canonical_col_leaf(tt, tid, cf) == "SortedMap";
}

[[nodiscard]] inline auto is_col_pq_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return (h.find('.') != std::string_view::npos || h.find("::") != std::string_view::npos) &&
           canonical_col_leaf(tt, tid, cf) == "PriorityQueue";
}

[[nodiscard]] inline auto is_col_minq_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return (h.find('.') != std::string_view::npos || h.find("::") != std::string_view::npos) &&
           canonical_col_leaf(tt, tid, cf) == "MinQueue";
}

[[nodiscard]] inline auto is_col_deque_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view h = type_head_name(tt, tid);
    return (h.find('.') != std::string_view::npos || h.find("::") != std::string_view::npos) &&
           canonical_col_leaf(tt, tid, cf) == "Deque";
}

[[nodiscard]] inline auto is_col_container_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    return is_col_set_type(tt, tid, cf) || is_col_map_type(tt, tid, cf) ||
           is_col_sorted_set_type(tt, tid, cf) || is_col_sorted_map_type(tt, tid, cf) ||
           is_col_pq_type(tt, tid, cf) || is_col_minq_type(tt, tid, cf) ||
           is_col_deque_type(tt, tid, cf);
}

[[nodiscard]] inline auto is_map_entry_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    if (!tid.is_valid() || tid.is_unknown()) return false;
    const auto& td = tt.get(tid);
    if (td.type_args.size() < 2) return false;
    return canonical_col_leaf(tt, tid, cf) == "MapEntry";
}

[[nodiscard]] inline auto canonical_http_ws(
    const frontend::TypeTable& tt,
    frontend::TypeId tid,
    const frontend::CheckedFile* cf,
    std::string& ns_out,
    std::string_view& leaf_out
) -> bool {
    std::string_view h = type_head_name(tt, tid);
    if (h.empty()) return false;
    std::string_view ns;
    if (auto dc = h.rfind("::"); dc != std::string_view::npos) {
        ns = h.substr(0, dc);
        leaf_out = h.substr(dc + 2);
    } else if (auto dot = h.find('.'); dot != std::string_view::npos) {
        ns = h.substr(0, dot);
        leaf_out = h.substr(dot + 1);
    } else {
        return false;
    }
    if (ns == "http" || ns == "cfire::http") { ns_out = "http"; return true; }
    if (ns == "websocket" || ns == "cfire::websocket") { ns_out = "websocket"; return true; }
    if (cf) {
        if (auto it = cf->core_aliases.find(std::string(ns));
            it != cf->core_aliases.end() &&
            (it->second == "http" || it->second == "websocket")) {
            ns_out = it->second;
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline auto is_http_router_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "http" && lf == "Router";
}
[[nodiscard]] inline auto is_http_server_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "http" && (lf == "HttpServer" || lf == "Server");
}
[[nodiscard]] inline auto is_http_request_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "http" && lf == "Request";
}
[[nodiscard]] inline auto is_http_response_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "http" && lf == "Response";
}
[[nodiscard]] inline auto is_http_sse_event_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "http" && lf == "SseEvent";
}
[[nodiscard]] inline auto is_http_server_limits_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "http" && lf == "ServerLimits";
}
[[nodiscard]] inline auto is_http_ws_tls_config_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && (ns == "http" || ns == "websocket") && lf == "TlsConfig";
}
[[nodiscard]] inline auto is_ws_conn_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "websocket" && (lf == "Conn" || lf == "WebSocket");
}
[[nodiscard]] inline auto is_ws_server_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "websocket" && lf == "Server";
}
[[nodiscard]] inline auto is_ws_server_limits_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string ns; std::string_view lf;
    return canonical_http_ws(tt, tid, cf, ns, lf) && ns == "websocket" && lf == "ServerLimits";
}
[[nodiscard]] inline auto is_http_ws_handle_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    return is_http_router_type(tt, tid, cf) || is_http_server_type(tt, tid, cf) ||
           is_ws_conn_type(tt, tid, cf) || is_ws_server_type(tt, tid, cf);
}
[[nodiscard]] inline auto is_http_ws_value_struct_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    return is_http_request_type(tt, tid, cf) || is_http_response_type(tt, tid, cf) ||
           is_http_sse_event_type(tt, tid, cf) || is_http_server_limits_type(tt, tid, cf) ||
           is_http_ws_tls_config_type(tt, tid, cf) || is_ws_server_limits_type(tt, tid, cf);
}
[[nodiscard]] inline auto is_http_ws_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    return is_http_ws_handle_type(tt, tid, cf) || is_http_ws_value_struct_type(tt, tid, cf);
}

[[nodiscard]] inline auto split_http_ws_direct_sym(
    const frontend::CheckedFile* cf,
    std::string_view sym,
    std::string& ns_out,
    std::string_view& fn_out
) -> bool {
    if (auto bp = sym.find('['); bp != std::string_view::npos) sym = sym.substr(0, bp);
    if (sym.starts_with("cfire::http::")) { ns_out = "http"; fn_out = sym.substr(13); return true; }
    if (sym.starts_with("cfire::websocket::")) { ns_out = "websocket"; fn_out = sym.substr(18); return true; }
    std::string_view pfx;
    std::string_view rest;
    if (auto dc = sym.find("::"); dc != std::string_view::npos) {
        pfx = sym.substr(0, dc);
        rest = sym.substr(dc + 2);
    } else if (auto dot = sym.find('.'); dot != std::string_view::npos) {
        pfx = sym.substr(0, dot);
        rest = sym.substr(dot + 1);
    } else {
        return false;
    }
    if (pfx == "http" || pfx == "websocket") {
        ns_out = std::string(pfx);
        fn_out = rest;
        return true;
    }
    if (cf) {
        if (auto it = cf->core_aliases.find(std::string(pfx));
            it != cf->core_aliases.end() && (it->second == "http" || it->second == "websocket")) {
            ns_out = it->second;
            fn_out = rest;
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline auto is_http_ws_direct_fn(const frontend::CheckedFile* cf, std::string_view sym) -> bool {
    std::string ns; std::string_view lf;
    if (!split_http_ws_direct_sym(cf, sym, ns, lf)) return false;
    if (ns == "http") {
        return lf == "get" || lf == "post" || lf == "put" || lf == "delete_" || lf == "patch" ||
               lf == "request" || lf == "post_sse" || lf == "serve_in_background" || lf == "parse_request" ||
               lf == "Response::text" || lf == "Response::json" || lf == "Response::html" || lf == "Response::bytes" || lf == "Response::redirect" ||
               lf == "Response.text" || lf == "Response.json" || lf == "Response.html" || lf == "Response.bytes" || lf == "Response.redirect" ||
               lf == "Router::make" || lf == "Router.make" ||
               lf == "HttpServer::make" || lf == "HttpServer.make" || lf == "Server::make" || lf == "Server.make";
    }
    if (ns == "websocket") {
        return lf == "connect" || lf == "upgrade" || lf == "pair" ||
               lf == "Server::make" || lf == "Server.make";
    }
    return false;
}

[[nodiscard]] inline auto is_webui_app_type(
    const frontend::TypeTable& tt,
    frontend::TypeId tid,
    const frontend::CheckedFile* cf = nullptr
) -> bool {
    std::string_view h = type_head_name(tt, tid);
    if (h.empty()) return false;
    std::string_view ns;
    std::string_view lf;
    if (auto dc = h.rfind("::"); dc != std::string_view::npos) {
        ns = h.substr(0, dc);
        lf = h.substr(dc + 2);
    } else if (auto dot = h.find('.'); dot != std::string_view::npos) {
        ns = h.substr(0, dot);
        lf = h.substr(dot + 1);
    } else {
        return false;
    }
    if (lf != "App") return false;
    if (ns == "webui" || ns == "cfire::webui") return true;
    if (cf) {
        if (auto it = cf->core_aliases.find(std::string(ns));
            it != cf->core_aliases.end() && it->second == "webui") {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline auto split_webui_direct_sym(
    const frontend::CheckedFile* cf,
    std::string_view sym,
    std::string_view& fn_out
) -> bool {
    if (auto bp = sym.find('['); bp != std::string_view::npos) sym = sym.substr(0, bp);
    if (sym.starts_with("cfire::webui::")) { fn_out = sym.substr(14); return true; }
    std::string_view pfx;
    std::string_view rest;
    if (auto dc = sym.find("::"); dc != std::string_view::npos) {
        pfx = sym.substr(0, dc);
        rest = sym.substr(dc + 2);
    } else if (auto dot = sym.find('.'); dot != std::string_view::npos) {
        pfx = sym.substr(0, dot);
        rest = sym.substr(dot + 1);
    } else {
        return false;
    }
    if (pfx == "webui") { fn_out = rest; return true; }
    if (cf) {
        if (auto it = cf->core_aliases.find(std::string(pfx));
            it != cf->core_aliases.end() && it->second == "webui") {
            fn_out = rest;
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline auto is_webui_direct_fn(const frontend::CheckedFile* cf, std::string_view sym) -> bool {
    std::string_view lf;
    if (!split_webui_direct_sym(cf, sym, lf)) return false;
    return lf == "new_app" || lf == "App::make" || lf == "App.make" ||
           lf == "clipboard_get" || lf == "clipboard_set" ||
           lf == "clipboard_set_secret" || lf == "monospace_fonts" ||
           lf == "runtime_version";
}

[[nodiscard]] inline auto canonical_ai(
    const frontend::TypeTable& tt,
    frontend::TypeId tid,
    const frontend::CheckedFile* cf,
    std::string_view& leaf_out
) -> bool {
    std::string_view h = type_head_name(tt, tid);
    if (h.empty()) return false;
    std::string_view ns;
    if (auto dc = h.rfind("::"); dc != std::string_view::npos) {
        ns = h.substr(0, dc);
        leaf_out = h.substr(dc + 2);
    } else if (auto dot = h.find('.'); dot != std::string_view::npos) {
        ns = h.substr(0, dot);
        leaf_out = h.substr(dot + 1);
    } else {
        return false;
    }
    if (ns == "ai" || ns == "cfire::ai") return true;
    if (cf) {
        if (auto it = cf->core_aliases.find(std::string(ns));
            it != cf->core_aliases.end() && it->second == "ai") {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline auto is_ai_client_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "Client";
}
[[nodiscard]] inline auto is_ai_agent_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "Agent";
}
[[nodiscard]] inline auto is_ai_mcp_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "McpServer";
}
[[nodiscard]] inline auto is_ai_handle_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf;
    return canonical_ai(tt, tid, cf, lf) && (lf == "Client" || lf == "Agent" || lf == "McpServer");
}
[[nodiscard]] inline auto is_ai_provider_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "Provider";
}
[[nodiscard]] inline auto is_ai_attachment_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "Attachment";
}
[[nodiscard]] inline auto is_ai_tool_call_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "ToolCall";
}
[[nodiscard]] inline auto is_ai_message_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "Message";
}
[[nodiscard]] inline auto is_ai_tool_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "Tool";
}
[[nodiscard]] inline auto is_ai_chat_response_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "ChatResponse";
}
[[nodiscard]] inline auto is_ai_doc_section_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "DocumentSection";
}
[[nodiscard]] inline auto is_ai_document_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "Document";
}
[[nodiscard]] inline auto is_ai_zip_entry_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf; return canonical_ai(tt, tid, cf, lf) && lf == "ZipEntry";
}
[[nodiscard]] inline auto is_ai_value_struct_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf;
    return canonical_ai(tt, tid, cf, lf) &&
           (lf == "Attachment" || lf == "ToolCall" || lf == "Message" || lf == "Tool" ||
            lf == "ChatResponse" || lf == "DocumentSection" || lf == "Document" || lf == "ZipEntry");
}
[[nodiscard]] inline auto is_ai_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    return is_ai_handle_type(tt, tid, cf) || is_ai_provider_type(tt, tid, cf) || is_ai_value_struct_type(tt, tid, cf);
}

[[nodiscard]] inline auto split_ai_direct_sym(
    const frontend::CheckedFile* cf,
    std::string_view sym,
    std::string_view& fn_out
) -> bool {
    if (auto bp = sym.find('['); bp != std::string_view::npos) sym = sym.substr(0, bp);
    if (sym.starts_with("cfire::ai::")) { fn_out = sym.substr(11); return true; }
    std::string_view pfx;
    std::string_view rest;
    if (auto dc = sym.find("::"); dc != std::string_view::npos) {
        pfx = sym.substr(0, dc);
        rest = sym.substr(dc + 2);
    } else if (auto dot = sym.find('.'); dot != std::string_view::npos) {
        pfx = sym.substr(0, dot);
        rest = sym.substr(dot + 1);
    } else {
        return false;
    }
    if (pfx == "ai") { fn_out = rest; return true; }
    if (cf) {
        if (auto it = cf->core_aliases.find(std::string(pfx));
            it != cf->core_aliases.end() && it->second == "ai") {
            fn_out = rest;
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline auto is_ai_direct_fn(const frontend::CheckedFile* cf, std::string_view sym) -> bool {
    std::string_view lf;
    if (!split_ai_direct_sym(cf, sym, lf)) return false;
    static const std::unordered_set<std::string_view> kAiDirectFns = {
        "local", "apple", "apple_available", "apple_prewarm",
        "openai", "anthropic", "gemini", "ollama", "openai_compatible",
        "mock", "mock_sequence",
        "user", "user_with_file", "user_with_attachment", "system", "assistant",
        "assistant_tool_calls", "tool_result", "tool_def",
        "load_attachment", "make_attachment", "detect_mime_type",
        "load_document", "parse_document", "chunk_document", "chunk_text", "create_zip",
        "cosine_similarity", "l2_distance", "dot_product", "normalize",
        "ocr", "ocr_bytes", "embed", "embed_image", "embed_image_bytes", "detect_language",
        "make_agent", "make_mcp_server", "Agent::make", "Agent.make", "McpServer::make", "McpServer.make"
    };
    return kAiDirectFns.contains(lf);
}

[[nodiscard]] inline auto canonical_tako(
    const frontend::TypeTable& tt,
    frontend::TypeId tid,
    const frontend::CheckedFile* cf,
    std::string_view& leaf_out
) -> bool {
    std::string_view h = type_head_name(tt, tid);
    if (h.empty()) return false;
    std::string_view ns;
    std::string_view lf;
    if (auto dc = h.rfind("::"); dc != std::string_view::npos) {
        ns = h.substr(0, dc);
        lf = h.substr(dc + 2);
    } else if (auto dot = h.find('.'); dot != std::string_view::npos) {
        ns = h.substr(0, dot);
        lf = h.substr(dot + 1);
    } else {
        return false;
    }
    if (ns == "tako" || ns == "cfire::tako" || ns == "cfire::core::tako") {
        leaf_out = lf;
        return true;
    }
    if (cf) {
        if (auto it = cf->core_aliases.find(std::string(ns));
            it != cf->core_aliases.end() && it->second == "tako") {
            leaf_out = lf;
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline auto is_tako_leaf(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf, std::string_view want) -> bool {
    std::string_view lf;
    return canonical_tako(tt, tid, cf, lf) && lf == want;
}
[[nodiscard]] inline auto is_tako_entity_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Entity"); }
[[nodiscard]] inline auto is_tako_tx_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Tx"); }
[[nodiscard]] inline auto is_tako_query_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Query"); }
[[nodiscard]] inline auto is_tako_bucket_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Bucket"); }
[[nodiscard]] inline auto is_tako_disk_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Disk"); }
[[nodiscard]] inline auto is_tako_queue_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Queue"); }
[[nodiscard]] inline auto is_tako_topic_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Topic"); }
[[nodiscard]] inline auto is_tako_job_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Job"); }
[[nodiscard]] inline auto is_tako_cache_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Cache"); }
[[nodiscard]] inline auto is_tako_lock_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Lock"); }
[[nodiscard]] inline auto is_tako_secret_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Secret"); }
[[nodiscard]] inline auto is_tako_counter_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Counter"); }
[[nodiscard]] inline auto is_tako_histogram_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Histogram"); }
[[nodiscard]] inline auto is_tako_testapp_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "TestApp"); }
[[nodiscard]] inline auto is_tako_s3_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "S3Service"); }
[[nodiscard]] inline auto is_tako_sqs_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "SQSService"); }
[[nodiscard]] inline auto is_tako_s3_object_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "S3Object"); }
[[nodiscard]] inline auto is_tako_sqs_msg_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "SQSMessage"); }
[[nodiscard]] inline auto is_tako_ctx_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Ctx"); }
[[nodiscard]] inline auto is_tako_user_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "User"); }
[[nodiscard]] inline auto is_tako_http_req_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "HttpReq"); }
[[nodiscard]] inline auto is_tako_http_res_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "HttpRes"); }
[[nodiscard]] inline auto is_tako_blob_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Blob"); }
[[nodiscard]] inline auto is_tako_webhook_req_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "WebhookReq"); }
[[nodiscard]] inline auto is_tako_html_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "HTML"); }
[[nodiscard]] inline auto is_tako_bucket_event_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "BucketEvent"); }
[[nodiscard]] inline auto is_tako_empty_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Empty"); }
[[nodiscard]] inline auto is_tako_site_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "Site"); }
[[nodiscard]] inline auto is_tako_service_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "ServiceOpts"); }
[[nodiscard]] inline auto is_tako_route_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "RouteOpts"); }
[[nodiscard]] inline auto is_tako_auth_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "AuthOpts"); }
[[nodiscard]] inline auto is_tako_cron_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "CronOpts"); }
[[nodiscard]] inline auto is_tako_queue_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "QueueOpts"); }
[[nodiscard]] inline auto is_tako_site_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "SiteOpts"); }
[[nodiscard]] inline auto is_tako_mount_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "MountOpts"); }
[[nodiscard]] inline auto is_tako_serve_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "ServeOpts"); }
[[nodiscard]] inline auto is_tako_disk_opts_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool { return is_tako_leaf(tt, tid, cf, "DiskOpts"); }

[[nodiscard]] inline auto is_tako_named_handle_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf;
    return canonical_tako(tt, tid, cf, lf) &&
           (lf == "Entity" || lf == "Bucket" || lf == "Queue" || lf == "Topic" ||
            lf == "Job" || lf == "Cache" || lf == "Lock" || lf == "Secret" ||
            lf == "Counter" || lf == "Histogram");
}

[[nodiscard]] inline auto is_tako_method_receiver_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf;
    return canonical_tako(tt, tid, cf, lf) &&
           (lf == "Entity" || lf == "Tx" || lf == "Query" || lf == "Bucket" || lf == "Disk" ||
            lf == "Queue" || lf == "Topic" || lf == "Job" || lf == "Cache" || lf == "Lock" ||
            lf == "Secret" || lf == "Counter" || lf == "Histogram" || lf == "TestApp" ||
            lf == "S3Service" || lf == "SQSService" || lf == "Ctx" || lf == "HttpReq" ||
            lf == "WebhookReq");
}

[[nodiscard]] inline auto is_tako_value_struct_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf;
    return canonical_tako(tt, tid, cf, lf) &&
           (lf == "Empty" || lf == "User" || lf == "HTML" || lf == "BucketEvent" ||
            lf == "HttpReq" || lf == "HttpRes" || lf == "Blob" || lf == "WebhookReq" ||
            lf == "Ctx" || lf == "S3Object" || lf == "SQSMessage" || lf == "ServiceOpts" ||
            lf == "RouteOpts" || lf == "AuthOpts" || lf == "CronOpts" || lf == "QueueOpts" ||
            lf == "SiteOpts" || lf == "MountOpts" || lf == "ServeOpts" || lf == "DiskOpts" ||
            lf == "Site");
}

[[nodiscard]] inline auto is_tako_type(const frontend::TypeTable& tt, frontend::TypeId tid, const frontend::CheckedFile* cf = nullptr) -> bool {
    std::string_view lf;
    return canonical_tako(tt, tid, cf, lf) &&
           (is_tako_named_handle_type(tt, tid, cf) || is_tako_method_receiver_type(tt, tid, cf) ||
            is_tako_value_struct_type(tt, tid, cf));
}

[[nodiscard]] inline auto split_tako_direct_sym(
    const frontend::CheckedFile* cf,
    std::string_view sym,
    std::string_view& fn_out
) -> bool {
    if (auto bp = sym.find('['); bp != std::string_view::npos) sym = sym.substr(0, bp);
    if (sym.starts_with("cfire::tako::")) { fn_out = sym.substr(13); return true; }
    if (sym.starts_with("cfire::core::tako::")) { fn_out = sym.substr(19); return true; }
    std::string_view pfx;
    std::string_view rest;
    if (auto dc = sym.find("::"); dc != std::string_view::npos) {
        pfx = sym.substr(0, dc);
        rest = sym.substr(dc + 2);
    } else if (auto dot = sym.find('.'); dot != std::string_view::npos) {
        pfx = sym.substr(0, dot);
        rest = sym.substr(dot + 1);
    } else {
        return false;
    }
    if (pfx == "tako") { fn_out = rest; return true; }
    if (cf) {
        if (auto it = cf->core_aliases.find(std::string(pfx));
            it != cf->core_aliases.end() && it->second == "tako") {
            fn_out = rest;
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline auto is_tako_direct_fn(const frontend::CheckedFile* cf, std::string_view sym) -> bool {
    std::string_view lf;
    if (!split_tako_direct_sym(cf, sym, lf)) return false;
    static const std::unordered_set<std::string_view> kTakoDirectFns = {
        "new_entity", "entity", "bucket", "disk", "queue", "topic", "job", "cache",
        "lock", "secret", "counter", "histogram", "site", "new_test_app", "test_app",
        "new_s3_client", "new_sqs_client", "NewS3Service", "NewSQSService",
        "service", "auth", "role", "roles", "require_role", "cron",
        "alert", "alert_email", "alert_webhook", "alert_topic",
        "api", "page", "webhook", "worker", "subscribe", "subscribe_bucket",
        "runner", "singleton",
        "mount_json", "mount_json_opts", "mount_webhook", "mount_page", "mount_blob",
        "mount_site", "mount_oauth", "register_worker", "register_cron",
        "register_entity", "register_roles", "serve", "warmup", "boot",
        "ctx_from_req", "blob_res", "json_res", "page_res", "redirect",
        "bad_request", "unauthorized", "forbidden", "not_found", "conflict",
        "set_secret", "reset_local", "prepare_site_set", "render_site_set"
    };
    return kTakoDirectFns.contains(lf);
}

[[nodiscard]] inline auto col_arg0(const frontend::TypeTable& tt, frontend::TypeId tid) -> frontend::TypeId {
    if (!tid.is_valid() || tid.is_unknown()) return frontend::TypeId::Unknown();
    const auto& td = tt.get(tid);
    if (td.kind == frontend::TypeKind::Map) return td.key_type;
    if (!td.type_args.empty() && td.type_args[0].is_valid()) return td.type_args[0];
    if (td.elem_type.is_valid() && !td.elem_type.is_unknown()) return td.elem_type;
    return frontend::TypeId::Unknown();
}

[[nodiscard]] inline auto col_arg1(const frontend::TypeTable& tt, frontend::TypeId tid) -> frontend::TypeId {
    if (!tid.is_valid() || tid.is_unknown()) return frontend::TypeId::Unknown();
    const auto& td = tt.get(tid);
    if (td.kind == frontend::TypeKind::Map) return td.elem_type;
    if (td.type_args.size() >= 2 && td.type_args[1].is_valid()) return td.type_args[1];
    return frontend::TypeId::Unknown();
}

[[nodiscard]] inline auto is_sqlite_conn_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    if (!tid.is_valid() || tid.is_unknown()) return false;
    const auto& td = tt.get(tid);
    return td.name == "sqlite.Conn" || td.name == "sqlite::Conn" || td.name == "cfire::sqlite::Conn";
}

[[nodiscard]] inline auto is_json_value_type(const frontend::TypeTable& tt, frontend::TypeId tid) -> bool {
    if (!tid.is_valid() || tid.is_unknown()) return false;
    const auto& td = tt.get(tid);
    return td.name == "json.Value" || td.name == "json::Value" || td.name == "cfire::json::Value";
}

[[nodiscard]] inline auto c11_json_escape_str(std::string_view sv) -> std::string {
    return cfire::detail::json_escape(sv);
}

[[nodiscard]] inline auto is_supported_abi_named_type(std::string_view name) -> bool {
    return mir_queries::is_abi_named_type(name);
}

[[nodiscard]] inline auto abi_named_c_type(std::string_view name) -> std::string {
    std::string_view s = name.starts_with("abi.") ? name.substr(4) : (name.starts_with("abi::") ? name.substr(5) : name);
    if (s == "StrView") return "cfire_str_view";
    if (s == "OwnedStr") return "cfire_owned_str";
    if (s == "OwnedStrPtr") return "cfire_owned_str*";
    if (s == "StrViews") return "cfire_owned_vec";
    if (s == "StrViewsPtr") return "const cfire_str_view*";
    if (s == "BytesView") return "cfire_bytes_view";
    if (s == "OwnedBytes") return "cfire_owned_bytes";
    if (s == "Slice") return "cfire_slice";
    if (s == "OwnedVec") return "cfire_owned_vec";
    if (s == "KvView") return "cfire_kv_view";
    if (s == "KvOwned") return "cfire_kv_owned";
    if (s == "Error") return "cfire_error";
    if (s == "Status" || s == "StatusT") return "cfire_status_t";
    if (s == "FmtSpec") return "cfire_fmt_spec";
    if (s == "Handle" || s == "ErrorTrace" || s == "Ctx" ||
        s == "TcpConn" || s == "TcpListener" || s == "TlsConn" || s == "WsConn" ||
        s == "IpcConn" || s == "IpcServer" || s == "SqliteDb" || s == "SqliteStmt" ||
        s == "SshSession" || s == "SshChannel" || s == "WebuiApp" || s == "Proc" || s == "Poller") {
        return "cfire_handle_t";
    }
    if (s == "Ptr") return "const void*";
    if (s == "MutPtr") return "void*";
    if (s == "BytePtr") return "const uint8_t*";
    if (s == "ByteMutPtr") return "uint8_t*";
    if (s == "F32Ptr") return "const float*";
    if (s == "F32MutPtr") return "float*";
    return "cfire_handle_t";
}

[[nodiscard]] inline auto find_concrete_struct_direct(
    const ir::MirProgram& mir,
    std::string_view name,
    const std::vector<frontend::TypeId>& type_args = {}
) -> const ir::MirStructMeta* {
    if (!type_args.empty()) {
        std::string stripped = frontend::CheckedFile::strip_pkg_mangle(name);
        for (const auto& inst : mir.mono_instances) {
            if (inst.is_fn || inst.type_args != type_args) continue;
            std::string_view orig = mir.sym_name(inst.origin_sym);
            std::string ostrip = frontend::CheckedFile::strip_pkg_mangle(orig);
            if (orig == name || ostrip == stripped || ostrip == name) {
                for (const auto& sm : mir.structs) {
                    if (sm.struct_sym == inst.instance_sym) return &sm;
                }
            }
        }
    }
    std::string stripped = frontend::CheckedFile::strip_pkg_mangle(name);
    std::string q_pkg, q_leaf;
    if (name.starts_with("cfire_pkg_") || name.starts_with("cfire_std_")) {
        q_pkg = frontend::CheckedFile::extract_mangled_pkg(name);
        q_leaf = stripped;
    } else if (auto dc = name.find("::"); dc != std::string_view::npos) {
        q_pkg = std::string(name.substr(0, dc));
        q_leaf = std::string(name.substr(dc + 2));
    } else if (auto dot = name.rfind('.'); dot != std::string_view::npos) {
        q_pkg = std::string(name.substr(0, dot));
        q_leaf = std::string(name.substr(dot + 1));
    }
    auto pkg_matches = [](std::string_view a, std::string_view b) -> bool {
        if (a.empty() || b.empty()) return false;
        if (a == b) return true;
        if (a.size() > b.size() && a.ends_with(b) && a[a.size() - b.size() - 1] == '_') return true;
        if (b.size() > a.size() && b.ends_with(a) && b[b.size() - a.size() - 1] == '_') return true;
        return false;
    };
    for (const auto& sm : mir.structs) {
        if (sm.is_generic_template) continue;
        std::string_view sym_s = mir.sym_name(sm.struct_sym);
        if (sym_s == name || sm.name == name ||
            (!sm.package_name.empty() && ((sm.package_name + "." + sm.name) == name ||
             (sm.package_name + "::" + sm.name) == name ||
             (sm.package_name + "." + frontend::CheckedFile::strip_pkg_mangle(sm.name)) == name ||
             (sm.package_name + "::" + frontend::CheckedFile::strip_pkg_mangle(sm.name)) == name))) {
            return &sm;
        }
        if (!q_pkg.empty() && !q_leaf.empty()) {
            std::string sm_leaf = frontend::CheckedFile::strip_pkg_mangle(sm.name);
            std::string sym_leaf = frontend::CheckedFile::strip_pkg_mangle(sym_s);
            if (sm_leaf == q_leaf || sym_leaf == q_leaf) {
                std::string sm_mpkg = frontend::CheckedFile::extract_mangled_pkg(sm.name);
                if (pkg_matches(sm.package_name, q_pkg) || pkg_matches(sm_mpkg, q_pkg)) {
                    return &sm;
                }
            }
        }
    }
    if (!name.starts_with("cfire_pkg_") && name.find('.') == std::string_view::npos) {
        for (const auto& sm : mir.structs) {
            if (sm.is_generic_template) continue;
            if (sm.name == stripped || frontend::CheckedFile::strip_pkg_mangle(sm.name) == stripped) {
                return &sm;
            }
        }
    }
    return nullptr;
}

[[nodiscard]] inline auto find_concrete_struct(
    const ir::MirProgram& mir,
    std::string_view name,
    const std::vector<frontend::TypeId>& type_args = {}
) -> const ir::MirStructMeta* {
    if (const auto* sm = find_concrete_struct_direct(mir, name, type_args)) return sm;
    std::string resolved = ir::resolve_alias_target_name(mir.cf_types, name);
    if (resolved != name) {
        return find_concrete_struct_direct(mir, resolved, type_args);
    }
    return nullptr;
}

[[nodiscard]] inline auto find_concrete_enum_direct(
    const ir::MirProgram& mir,
    std::string_view name,
    const std::vector<frontend::TypeId>& type_args = {}
) -> const ir::MirEnumMeta* {
    if (!type_args.empty()) {
        std::string stripped = frontend::CheckedFile::strip_pkg_mangle(name);
        for (const auto& inst : mir.mono_instances) {
            if (inst.is_fn || inst.type_args != type_args) continue;
            std::string_view orig = mir.sym_name(inst.origin_sym);
            std::string ostrip = frontend::CheckedFile::strip_pkg_mangle(orig);
            if (orig == name || ostrip == stripped || ostrip == name) {
                for (const auto& em : mir.enums) {
                    if (em.enum_sym == inst.instance_sym) return &em;
                }
            }
        }
    }
    std::string stripped = frontend::CheckedFile::strip_pkg_mangle(name);
    std::string q_pkg, q_leaf;
    if (name.starts_with("cfire_pkg_") || name.starts_with("cfire_std_")) {
        q_pkg = frontend::CheckedFile::extract_mangled_pkg(name);
        q_leaf = stripped;
    } else if (auto dc = name.find("::"); dc != std::string_view::npos) {
        q_pkg = std::string(name.substr(0, dc));
        q_leaf = std::string(name.substr(dc + 2));
    } else if (auto dot = name.rfind('.'); dot != std::string_view::npos) {
        q_pkg = std::string(name.substr(0, dot));
        q_leaf = std::string(name.substr(dot + 1));
    }
    auto pkg_matches = [](std::string_view a, std::string_view b) -> bool {
        if (a.empty() || b.empty()) return false;
        if (a == b) return true;
        if (a.size() > b.size() && a.ends_with(b) && a[a.size() - b.size() - 1] == '_') return true;
        if (b.size() > a.size() && b.ends_with(a) && b[b.size() - a.size() - 1] == '_') return true;
        return false;
    };
    for (const auto& em : mir.enums) {
        if (em.is_generic_template) continue;
        std::string_view sym_s = mir.sym_name(em.enum_sym);
        if (sym_s == name || em.name == name ||
            (!em.package_name.empty() && ((em.package_name + "." + em.name) == name ||
             (em.package_name + "::" + em.name) == name ||
             (em.package_name + "." + frontend::CheckedFile::strip_pkg_mangle(em.name)) == name ||
             (em.package_name + "::" + frontend::CheckedFile::strip_pkg_mangle(em.name)) == name))) {
            return &em;
        }
        if (!q_pkg.empty() && !q_leaf.empty()) {
            std::string em_leaf = frontend::CheckedFile::strip_pkg_mangle(em.name);
            std::string sym_leaf = frontend::CheckedFile::strip_pkg_mangle(sym_s);
            if (em_leaf == q_leaf || sym_leaf == q_leaf) {
                std::string em_mpkg = frontend::CheckedFile::extract_mangled_pkg(em.name);
                if (pkg_matches(em.package_name, q_pkg) || pkg_matches(em_mpkg, q_pkg)) {
                    return &em;
                }
            }
        }
    }
    if (!name.starts_with("cfire_pkg_") && name.find('.') == std::string_view::npos) {
        for (const auto& em : mir.enums) {
            if (em.is_generic_template) continue;
            if (em.name == stripped || frontend::CheckedFile::strip_pkg_mangle(em.name) == stripped) {
                return &em;
            }
        }
    }
    return nullptr;
}

[[nodiscard]] inline auto find_concrete_enum(
    const ir::MirProgram& mir,
    std::string_view name,
    const std::vector<frontend::TypeId>& type_args = {}
) -> const ir::MirEnumMeta* {
    if (const auto* em = find_concrete_enum_direct(mir, name, type_args)) return em;
    std::string resolved = ir::resolve_alias_target_name(mir.cf_types, name);
    if (resolved != name) {
        return find_concrete_enum_direct(mir, resolved, type_args);
    }
    return nullptr;
}

[[nodiscard]] inline auto find_fn_by_sym(const ir::MirProgram& mir, ir::SymId sym) -> const ir::MirFn* {
    for (const auto& fn : mir.functions) {
        if (fn.sym == sym) return &fn;
    }
    return nullptr;
}

[[nodiscard]] inline auto is_scalar_ctor_name(std::string_view s) -> bool {
    static const std::unordered_set<std::string_view> kScalarCtors = {
        "i8", "i16", "i32", "i64", "isize",
        "u8", "u16", "u32", "u64", "usize",
        "f32", "f64", "bool", "byte", "char"
    };
    return kScalarCtors.contains(s);
}

[[nodiscard]] inline auto is_supported_abi_intrinsic(std::string_view sym) -> bool {
    static const std::unordered_set<std::string_view> kAbiFns = {
        "cfire::abi::empty_error", "cfire::abi::error", "cfire::abi::ok",
        "cfire::abi::take_err", "cfire::abi::view", "cfire::abi::str_view",
        "cfire::abi::bytes_view", "cfire::abi::bytes_mut_ptr",
        "cfire::abi::owned_str_empty", "cfire::abi::owned_bytes_empty",
        "cfire::abi::take_str", "cfire::abi::take_bytes",
        "cfire::abi::null_handle", "cfire::abi::is_null", "cfire::abi::borrow_handle",
        "cfire::abi::to_str", "cfire::abi::to_sv", "cfire::abi::null_owned_str_ptr",
        "cfire::abi::slice_data", "cfire::abi::slice_len",
        "cfire::abi::str_slice", "cfire::abi::bytes_slice",
        "cfire::abi::str_views", "cfire::abi::str_views_ptr",
        "cfire::abi::app_version", "cfire::abi::app_build",
        "cfire::abi::f32_ptr", "cfire::abi::f32_mut_ptr",
        "cfire::abi::take_f32_from_bytes", "cfire::abi::unpack_str_list",
        "cfire::abi::fs_stat_into", "cfire::abi::take_owned_str_array",
        "cfire::abi::os_exit", "cfire::abi::pipe_open",
        "cfire::abi::time_cal_field", "cfire::abi::register_signal",
        "cfire::abi::ctx_on_cancel", "cfire::abi::surface_run",
        "cfire::abi::write_f32_rgba", "cfire::abi::surface_set_custom_cpu_fallback",
        "cfire::str_from_utf8", "cfire::str_from_utf8_lossy", "cfire::str_from_bytes_unchecked"
    };
    return kAbiFns.contains(sym);
}

[[nodiscard]] inline auto is_supported_builtin_method_name(std::string_view m, bool include_static_utf8) -> bool {
    if (include_static_utf8 && (m == "from_utf8" || m == "from_utf8_lossy" || m == "from_bytes_unchecked")) return true;
    static const std::unordered_set<std::string_view> kBm = {
        "length", "is_empty", "bytes", "char_at", "contains",
        "starts_with", "ends_with", "trim", "trim_start", "trim_end",
        "strip_prefix", "strip_suffix", "split", "split_n", "lines",
        "replace", "replace_all", "replace_range", "repeat",
        "to_upper", "to_lower", "chars", "index_of", "last_index_of",
        "is_ascii", "is_whitespace", "is_alphabetic", "is_digit", "is_alphanumeric", "len_utf8",
        "get", "first", "last", "reverse", "reversed", "sort", "sorted", "sort_by", "sorted_by", "sort_by_key", "sorted_by_key",
        "push", "pop", "insert", "upsert", "remove", "swap_remove", "truncate", "extend", "clear", "to_string",
        "keys", "values", "entries", "union", "intersection", "difference", "symmetric_difference",
        "is_subset", "is_superset", "is_disjoint", "to_slice", "first", "last",
        "peek", "top", "push_back", "push_front", "pop_back", "pop_front", "front", "back", "len", "size",
        "abs", "min", "max", "clamp", "signum", "pow",
        "count_ones", "leading_zeros", "trailing_zeros", "is_power_of_two",
        "div_euclid", "rem_euclid",
        "checked_add", "checked_sub", "checked_mul", "checked_div", "checked_neg", "checked_abs",
        "wrapping_add", "wrapping_sub", "wrapping_mul", "wrapping_div", "wrapping_neg", "wrapping_abs",
        "saturating_add", "saturating_sub", "saturating_mul", "saturating_div", "saturating_neg",
        "floor", "ceil", "round", "trunc", "fract", "sqrt", "cbrt", "powi",
        "exp", "ln", "log2", "log10", "sin", "cos", "tan", "asin", "acos", "atan",
        "sinh", "cosh", "tanh", "to_degrees", "to_radians", "is_nan", "is_inf", "is_finite",
        "is_some", "is_none", "unwrap", "unwrap_or",
        "is_ok", "is_err", "message", "code", "file", "line", "trace",
        "binary_search", "is_sorted", "string",
        "filter", "map", "sum", "fold", "count", "any", "all", "collect",
        "delete_", "patch", "all", "ws", "use", "not_found", "dispatch",
        "set_header", "header", "query", "param",
        "set_limits", "enable_tls_files", "enable_tls_pem", "serve_once",
        "serve_in_background", "listen_and_serve", "stop", "port", "is_tls",
        "sessions", "websocket_sessions", "send_text", "send_binary",
        "recv_text", "recv_binary", "ping", "pong", "close",
        "set_timeout_ms", "set_max_frame_size", "is_open", "accept",
        "bind", "bind_async", "bind_action", "bind_action_async", "bind_raw",
        "on", "emit", "emit_bytes", "clear_history", "set_max_history",
        "clipboard_set", "clipboard_set_secret", "is_clipboard_concealed",
        "clipboard_get", "monospace_fonts", "set_icon", "set_tray",
        "add_tray_item", "tray_shown", "set_tray_item_title",
        "hide_window", "show_window", "set_hide_on_close", "add_menu_item",
        "set_state", "get_state", "set_html", "embed_asset", "serve_dir", "eval",
        "set_title", "set_size", "set_min_size", "set_max_size",
        "set_frameless", "set_transparent", "set_dark_mode", "set_always_on_top",
        "set_devtools", "devtools_enabled", "set_context_menu", "context_menu_enabled",
        "set_browser_keys", "browser_keys_enabled", "set_autofill", "autofill_enabled",
        "fullscreen", "set_fullscreen", "is_fullscreen", "minimize", "maximize", "center",
        "open_file_dialog", "save_file_dialog", "allow_navigation_origin", "initial_url",
        "call_rpc", "dispatch_event", "resolve_asset_mime", "emitted_events_count",
        "last_emitted_payload", "last_emitted_topic", "run_webview_test", "run", "quit",
        "handle_ipc", "resolve_asset_content", "title", "icon", "menu_items_count",
        "has_tray", "tray_tooltip", "tray_items_count", "is_window_hidden", "hide_on_close",
        "native_window_handle", "native_webview_handle", "native_controller_handle", "native_view_controller_handle",
        "set_model", "model", "ask", "ask_with_file", "chat", "chat_with_tools", "stream",
        "generate_struct", "generate_struct_once", "generate_struct_from_file", "embed", "embed_image", "ocr", "detect_language",
        "add_tool", "register_tool", "register_tool_action", "use_mcp", "set_max_steps", "set_max_retries",
        "max_steps", "max_retries", "run_messages", "run_struct", "run_struct_validated", "history", "handle_jsonrpc", "serve_stdio",
        "CreateBucket", "PutObject", "GetObject", "CreateQueue", "SendMessage", "ReceiveMessages",
        "sign_in", "set_secret", "set_host", "advance", "advance_cron", "fail_next", "clear_faults",
        "drain", "drain_queues", "ctx", "host", "req_header", "user", "now_unix", "log_info",
        "path_string", "query_string", "query_bool", "query_i64", "query_f64", "form_string", "header_string",
        "tx", "where", "order_by", "limit", "del", "delete_entity", "signed_url",
        "path", "read_file", "write_file", "publish", "start", "set", "with_lease", "value", "inc", "observe", "request"
    };
    return kBm.contains(m);
}

[[nodiscard]] inline auto is_supported_builtin_op(const ir::MirCallBuiltin& cb) -> bool {
    using Op = ir::IrBuiltinOp;
    switch (cb.op) {
        case Op::Println:
        case Op::Print:
        case Op::Eprintln:
        case Op::Eprint:
        case Op::Format:
        case Op::Panic:
        case Op::Assert:
        case Op::AssertEq:
        case Op::AssertNe:
        case Op::BoolCast:
        case Op::ByteCast:
        case Op::CharCast:
        case Op::StrCast:
        case Op::ByteSliceCast:
        case Op::U8SliceCast:
        case Op::MakeError:
        case Op::OrError:
        case Op::IgnoreError:
        case Op::PrimitiveParse:
        case Op::WrappingShl:
        case Op::WrappingShr:
        case Op::CheckedShl:
        case Op::CheckedShr:
        case Op::WrappingAs:
        case Op::SaturatingAs:
        case Op::TryAs:
        case Op::StrBytePtr:
        case Op::DataPtr:
        case Op::BlackBox:
        case Op::SqliteTx:
        case Op::ScopeSpawn:
        case Op::OwnFromRaw:
        case Op::CliParse:
        case Op::CliTryParse:
            return true;
        case Op::BuiltinMethod:
            return is_supported_builtin_method_name(cb.name, true);
        default:
            return false;
    }
}

