namespace llvm_detail {

inline auto fnv1a64_hex12(std::string_view raw) -> std::string {
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : raw) {
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return std::format("{:012x}", h & 0xFFFFFFFFFFFFULL);
}

inline auto sanitize_sym(std::string_view raw) -> std::string {
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c == '_') out.push_back(ch);
        else out.push_back('_');
    }
    if (out.empty()) return "anon";
    return out;
}

inline auto decode_cfire_str_ll(std::string_view raw, bool is_raw) -> std::string {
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
                    if (cp <= 0x7Fu) out.push_back(static_cast<char>(cp));
                    else if (cp <= 0x7FFu) {
                        out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
                        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                    } else if (cp <= 0xFFFFu) {
                        out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
                        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                    } else {
                        out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
                        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                    }
                    i = j + 1;
                    continue;
                }
            }
            out.push_back(raw[i++]);
        } else {
            out.push_back(raw[i + 1]);
            i += 2;
        }
    }
    return out;
}

inline auto escape_llvm_str_bytes(std::string_view s) -> std::string {
    std::string out;
    out.reserve(s.size() + 8);
    for (char ch : s) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c >= 0x20 && c < 0x7F && c != '"' && c != '\\') {
            out.push_back(static_cast<char>(c));
        } else {
            out += std::format("\\{:02X}", static_cast<unsigned>(c));
        }
    }
    return out;
}

inline auto escape_di_str(std::string_view s) -> std::string {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch == '"' || ch == '\\') {
            out.push_back('\\');
            out.push_back(ch);
        } else if (ch == '\n') {
            out += "\\n";
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

inline auto is_builtin_scalar_supported_for_llvm(frontend::TypeId t, const frontend::TypeTable& tt) -> bool {
    if (!t.is_valid()) return false;
    const auto k = tt.get(t).kind;
    switch (k) {
        case frontend::TypeKind::Void:
        case frontend::TypeKind::Never:
        case frontend::TypeKind::Bool:
        case frontend::TypeKind::Int8:
        case frontend::TypeKind::Int16:
        case frontend::TypeKind::Int32:
        case frontend::TypeKind::Int64:
        case frontend::TypeKind::Uint8:
        case frontend::TypeKind::Uint16:
        case frontend::TypeKind::Uint32:
        case frontend::TypeKind::Uint64:
        case frontend::TypeKind::Isize:
        case frontend::TypeKind::Usize:
        case frontend::TypeKind::Float32:
        case frontend::TypeKind::Float64:
        case frontend::TypeKind::Char:
        case frontend::TypeKind::Byte:
            return true;
        default:
            return false;
    }
}

inline auto is_signed_int_kind(frontend::TypeKind k) -> bool {
    return k == frontend::TypeKind::Int8 || k == frontend::TypeKind::Int16 ||
           k == frontend::TypeKind::Int32 || k == frontend::TypeKind::Int64 ||
           k == frontend::TypeKind::Isize;
}

inline auto is_unsigned_int_kind(frontend::TypeKind k) -> bool {
    return k == frontend::TypeKind::Uint8 || k == frontend::TypeKind::Uint16 ||
           k == frontend::TypeKind::Uint32 || k == frontend::TypeKind::Uint64 ||
           k == frontend::TypeKind::Usize || k == frontend::TypeKind::Byte ||
           k == frontend::TypeKind::Char;
}

inline auto is_int_kind(frontend::TypeKind k) -> bool {
    return is_signed_int_kind(k) || is_unsigned_int_kind(k);
}

inline auto is_float_kind(frontend::TypeKind k) -> bool {
    return k == frontend::TypeKind::Float32 || k == frontend::TypeKind::Float64;
}

inline auto int_bits(frontend::TypeKind k, unsigned ptr_bits) -> unsigned {
    switch (k) {
        case frontend::TypeKind::Bool: return 1;
        case frontend::TypeKind::Int8:
        case frontend::TypeKind::Uint8:
        case frontend::TypeKind::Byte: return 8;
        case frontend::TypeKind::Int16:
        case frontend::TypeKind::Uint16: return 16;
        case frontend::TypeKind::Int32:
        case frontend::TypeKind::Uint32:
        case frontend::TypeKind::Char: return 32;
        case frontend::TypeKind::Int64:
        case frontend::TypeKind::Uint64: return 64;
        case frontend::TypeKind::Isize:
        case frontend::TypeKind::Usize: return ptr_bits;
        default: return 64;
    }
}

inline auto parse_int_literal(std::string_view raw) -> std::int64_t {
    std::string cleaned;
    cleaned.reserve(raw.size());
    for (char c : raw) {
        if (c != '_') cleaned.push_back(c);
    }
    if (cleaned.empty()) return 0;
    try {
        std::size_t idx = 0;
        if (cleaned.size() > 2 && cleaned[0] == '0' && (cleaned[1] == 'x' || cleaned[1] == 'X')) {
            return static_cast<std::int64_t>(std::stoull(cleaned.substr(2), &idx, 16));
        }
        if (cleaned.size() > 2 && cleaned[0] == '0' && (cleaned[1] == 'b' || cleaned[1] == 'B')) {
            return static_cast<std::int64_t>(std::stoull(cleaned.substr(2), &idx, 2));
        }
        if (cleaned.size() > 2 && cleaned[0] == '0' && (cleaned[1] == 'o' || cleaned[1] == 'O')) {
            return static_cast<std::int64_t>(std::stoull(cleaned.substr(2), &idx, 8));
        }
        if (cleaned[0] == '-') {
            return std::stoll(cleaned, &idx, 10);
        }
        return static_cast<std::int64_t>(std::stoull(cleaned, &idx, 10));
    } catch (...) {
        return 0;
    }
}

inline auto parse_char_literal_cp(std::string_view raw) -> std::uint32_t {
    std::string_view s = raw;
    if (s.starts_with("b'") && s.ends_with('\'') && s.size() >= 3) {
        s = s.substr(2, s.size() - 3);
    } else if (s.starts_with('\'') && s.ends_with('\'') && s.size() >= 2) {
        s = s.substr(1, s.size() - 2);
    }
    if (s.empty()) return 0;
    if (s[0] == '\\' && s.size() >= 2) {
        switch (s[1]) {
            case 'n': return '\n';
            case 'r': return '\r';
            case 't': return '\t';
            case '\\': return '\\';
            case '\'': return '\'';
            case '"': return '"';
            case '0': return 0;
            case 'x':
                if (s.size() >= 4) {
                    try { return static_cast<std::uint32_t>(std::stoul(std::string(s.substr(2)), nullptr, 16)); }
                    catch (...) { return 0; }
                }
                return 0;
            case 'u':
                if (s.size() >= 4 && s[2] == '{') {
                    auto end = s.find('}', 3);
                    if (end != std::string_view::npos) {
                        try { return static_cast<std::uint32_t>(std::stoul(std::string(s.substr(3, end - 3)), nullptr, 16)); }
                        catch (...) { return 0; }
                    }
                }
                return 0;
            default: return static_cast<unsigned char>(s[1]);
        }
    }
    unsigned char b0 = static_cast<unsigned char>(s[0]);
    if (b0 < 0x80) return b0;
    if ((b0 & 0xE0) == 0xC0 && s.size() >= 2) {
        return ((b0 & 0x1Fu) << 6) | (static_cast<unsigned char>(s[1]) & 0x3Fu);
    }
    if ((b0 & 0xF0) == 0xE0 && s.size() >= 3) {
        return ((b0 & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[1]) & 0x3Fu) << 6) |
               (static_cast<unsigned char>(s[2]) & 0x3Fu);
    }
    if ((b0 & 0xF8) == 0xF0 && s.size() >= 4) {
        return ((b0 & 0x07u) << 18) | ((static_cast<unsigned char>(s[1]) & 0x3Fu) << 12) |
               ((static_cast<unsigned char>(s[2]) & 0x3Fu) << 6) | (static_cast<unsigned char>(s[3]) & 0x3Fu);
    }
    return b0;
}

inline auto format_llvm_float(std::string_view raw, bool is_f32) -> std::string {
    std::string cleaned;
    cleaned.reserve(raw.size());
    for (char c : raw) {
        if (c != '_') cleaned.push_back(c);
    }
    double val = 0.0;
    try {
        val = std::stod(cleaned);
    } catch (...) {
        val = 0.0;
    }
    if (is_f32) {
        // LLVM requires float constants to be representable as exact doubles.
        float fv = static_cast<float>(val);
        val = static_cast<double>(fv);
    }
    std::uint64_t bits = 0;
    std::memcpy(&bits, &val, sizeof(bits));
    return std::format("0x{:016X}", bits);
}

inline auto is_cursor_type_name(std::string_view name) -> bool { return mir_queries::is_cursor_type_name(name); }
inline auto is_fmt_buf_type_name(std::string_view name) -> bool { return mir_queries::is_fmt_buf_type_name(name); }
inline auto is_async_scope_type_name(std::string_view name) -> bool { return mir_queries::is_async_scope_type_name(name); }
inline auto is_async_task_type_name(std::string_view name) -> bool { return mir_queries::is_async_task_type_name(name); }
inline auto is_abi_named_type(std::string_view name) -> bool { return mir_queries::is_abi_named_type(name); }
inline auto abi_named_short(std::string_view name) -> std::string_view { return mir_queries::abi_named_short(name); }

inline auto is_abi_intrinsic_name(std::string_view sn) -> bool {
    static const std::unordered_set<std::string_view> kIntrinsics = {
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
        "cfire::abi::time_cal_field", "cfire::abi::write_f32_rgba",
        "cfire::abi::register_signal",
        "cfire::abi::ctx_on_cancel", "cfire::abi::surface_run",
        "cfire::abi::surface_set_custom_cpu_fallback",
        "cfire::str_from_utf8", "cfire::str_from_utf8_lossy", "cfire::str_from_bytes_unchecked"
    };
    return kIntrinsics.contains(sn);
}

inline auto is_llvm_supported_stdlib_module(std::string_view path) -> bool {
    if (path == "core:math" || path == "core:fs" || path == "core:os" || path == "core:time" ||
        path == "core:crypto" || path.starts_with("core:crypto/") ||
        path == "core:encoding" || path == "core:encoding/hex" || path == "core:encoding/base64" ||
        path == "core:encoding/csv" || path == "core:encoding/toml" || path == "core:encoding/ini" ||
        path == "core:encoding/xml" ||
        path == "core:fmt" || path == "core:strings" || path == "core:bytes" ||
        path == "core:path" || path == "core:slices" || path == "core:sort" ||
        path == "core:regex" || path == "core:net/url" || path == "core:log" ||
        path == "core:sync" || path == "core:sync/context" ||
        path == "core:cli" || path == "core:keychain" || path == "core:rand" ||
        path == "core:unicode" || path == "core:net" || path == "core:net/ipc" ||
        path == "core:net/tls" ||
        path == "ext:audio" || path == "ext:audio/synth" || path == "ext:compress/zstd" || path == "ext:crypto/sodium" ||
        path == "ext:gfx/raster" || path == "ext:gfx/surface" || path == "ext:haptics" ||
        path == "ext:net/ssh" || path == "ext:platform" ||
        path == "core:collections" || path == "core:json" ||
        path == "ext:db/sqlite") {
        return true;
    }
    return false;
}

inline auto sync_type_head(const frontend::TypeTable& tt, frontend::TypeId tid) -> std::string_view {
    if (!tid.is_valid() || tid.is_unknown()) return {};
    const auto& td = tt.get(tid);
    std::string_view raw = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
    if (auto br = raw.find('['); br != std::string_view::npos) raw = raw.substr(0, br);
    return raw;
}

inline auto is_sync_channel_type_name(std::string_view h) -> bool { return mir_queries::is_sync_channel_type_name(h); }
inline auto is_sync_mutex_type_name(std::string_view h) -> bool { return mir_queries::is_sync_mutex_type_name(h); }
inline auto is_sync_mutex_guard_type_name(std::string_view h) -> bool { return mir_queries::is_sync_mutex_guard_type_name(h); }
inline auto is_sync_atomic_type_name(std::string_view h) -> bool { return mir_queries::is_sync_atomic_type_name(h); }
inline auto is_sync_context_type_name(std::string_view h) -> bool { return mir_queries::is_sync_context_type_name(h); }
inline auto is_col_set_type_name(std::string_view h) -> bool { return mir_queries::is_col_set_type_name(h); }
inline auto is_col_map_type_name(std::string_view h) -> bool { return mir_queries::is_col_map_type_name(h); }
inline auto is_col_sorted_set_type_name(std::string_view h) -> bool { return mir_queries::is_col_sorted_set_type_name(h); }
inline auto is_col_sorted_map_type_name(std::string_view h) -> bool { return mir_queries::is_col_sorted_map_type_name(h); }
inline auto is_col_pq_type_name(std::string_view h) -> bool { return mir_queries::is_col_pq_type_name(h); }
inline auto is_col_minq_type_name(std::string_view h) -> bool { return mir_queries::is_col_minq_type_name(h); }
inline auto is_col_deque_type_name(std::string_view h) -> bool { return mir_queries::is_col_deque_type_name(h); }
inline auto is_map_entry_type_name(std::string_view h) -> bool { return mir_queries::is_map_entry_type_name(h); }
inline auto is_json_value_type_name(std::string_view h) -> bool { return mir_queries::is_json_value_type_name(h); }
inline auto is_sqlite_conn_type_name(std::string_view h) -> bool { return mir_queries::is_sqlite_conn_type_name(h); }
inline auto llvm_json_escape_str(std::string_view s) -> std::string { return cfire::detail::json_escape(s); }

enum class LlvmTargetAbi {
    DarwinArm64, // Also covers aarch64-linux for 2-word ([2 x i64]) & 3+ word (ptr / sret)
    SysV,        // x86_64 SysV (2-word split ptr, i64 / {ptr, i64}; 3+ word byval / sret)
    Win64,       // x86_64 Windows (2+ word ptr / sret)
    Wasm32,      // wasm32-unknown-unknown (2+ word byval align 4 / sret align 4)
};

inline auto detect_llvm_target_abi(std::string_view triple) -> LlvmTargetAbi {
    if (triple.contains("wasm32")) return LlvmTargetAbi::Wasm32;
    if (triple.contains("windows") || triple.contains("mingw") || triple.contains("msvc")) {
        return LlvmTargetAbi::Win64;
    }
    if (triple.contains("arm64") || triple.contains("aarch64")) {
        return LlvmTargetAbi::DarwinArm64;
    }
    if (!triple.empty()) return LlvmTargetAbi::SysV;
#if defined(_WIN32)
    return LlvmTargetAbi::Win64;
#elif defined(__EMSCRIPTEN__) || defined(__wasm32__)
    return LlvmTargetAbi::Wasm32;
#elif defined(__aarch64__) || defined(__arm64__)
    return LlvmTargetAbi::DarwinArm64;
#else
    return LlvmTargetAbi::SysV;
#endif
}

// ---------------------------------------------------------------------------
// Eligibility Checker (`check_llvm_eligibility`)
// ---------------------------------------------------------------------------

