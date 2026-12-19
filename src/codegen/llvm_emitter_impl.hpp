#pragma once
// src/codegen/llvm_emitter_impl.hpp — Sound Eligibility Checker & Direct Opaque-Pointer LLVM IR Emitter
//
// Phase 8 Wave 8A (`--backend=llvm`, `Q84`):
// - Lowers Stage 3C MIR directly to modern opaque-pointer (`ptr`) LLVM IR (`.ll`).
// - Calls precompiled pointer-and-scalar `cfire_ll_*` C-ABI helpers in `libcfire_rt_core.a`
//   (zero struct-by-value cross-ABI exposure across SysV / Win64 / DarwinArm64 / Wasm32).
// - Emits native `.cf` DWARF `LineTablesOnly` metadata (`!DICompileUnit`, `!DIFile`,
//   `!DISubprogram`, `!DILocation`).
// - Compiles & links directly via system `clang -x ir -Wno-override-module`.

#include "../build/pch.hpp"
#include "../ir/layout.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace cfire::codegen {

namespace llvm_detail {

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

inline auto is_cursor_type_name(std::string_view name) -> bool {
    return name.starts_with("__mir_cursor");
}

inline auto is_fmt_buf_type_name(std::string_view name) -> bool {
    return name == "__mir_fmt_buf";
}

inline auto is_async_scope_type_name(std::string_view name) -> bool {
    return name == "__mir_async_scope" || name == "async.Scope" ||
           name == "async::Scope" || name == "cfire::async::Scope";
}

inline auto is_async_task_type_name(std::string_view name) -> bool {
    return name == "async.Task" || name == "async::Task" || name == "cfire::async::Task";
}

inline auto is_abi_named_type(std::string_view name) -> bool {
    if (!name.starts_with("abi.") && !name.starts_with("abi::")) return false;
    std::string_view s = name.starts_with("abi.") ? name.substr(4) : name.substr(5);
    static const std::unordered_set<std::string_view> kAbiNames = {
        "StrView", "OwnedStr", "OwnedStrPtr", "StrViews", "StrViewsPtr",
        "BytesView", "OwnedBytes", "Slice", "OwnedVec",
        "KvView", "KvOwned", "Error", "Status", "StatusT",
        "FmtSpec", "Handle", "Ptr", "MutPtr", "ByteMutPtr", "BytePtr",
        "F32Ptr", "F32MutPtr", "ErrorTrace", "Ctx",
        "TcpConn", "TcpListener", "TlsConn", "WsConn", "IpcConn", "IpcServer",
        "SqliteDb", "SqliteStmt", "SshSession", "SshChannel", "WebuiApp", "Proc", "Poller"
    };
    return kAbiNames.contains(s);
}

inline auto abi_named_short(std::string_view name) -> std::string_view {
    if (name.starts_with("abi.")) return name.substr(4);
    if (name.starts_with("abi::")) return name.substr(5);
    return name;
}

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
        "cfire::str_from_utf8", "cfire::str_from_utf8_lossy"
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
        path == "ext:audio" || path == "ext:compress/zstd" || path == "ext:crypto/sodium" ||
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

inline auto is_sync_channel_type_name(std::string_view h) -> bool {
    return h == "Channel" || h == "sync.Channel" || h == "sync::Channel" || h == "core:sync.Channel" ||
           h == "cfire::sync::Channel" || h.ends_with("__Channel") || h.ends_with(".Channel");
}
inline auto is_sync_mutex_type_name(std::string_view h) -> bool {
    return h == "Mutex" || h == "sync.Mutex" || h == "sync::Mutex" || h == "core:sync.Mutex" ||
           h == "cfire::sync::Mutex" || h.ends_with("__Mutex") || h.ends_with(".Mutex");
}
inline auto is_sync_mutex_guard_type_name(std::string_view h) -> bool {
    return h == "MutexGuard" || h == "sync.MutexGuard" || h == "sync::MutexGuard" || h == "core:sync.MutexGuard" ||
           h == "cfire::sync::MutexGuard" || h.ends_with("__MutexGuard") || h.ends_with(".MutexGuard");
}
inline auto is_sync_atomic_type_name(std::string_view h) -> bool {
    return h == "Atomic" || h == "sync.Atomic" || h == "sync::Atomic" || h == "core:sync.Atomic" ||
           h == "cfire::sync::Atomic" || h.ends_with("__Atomic") || h.ends_with(".Atomic");
}
inline auto is_sync_context_type_name(std::string_view h) -> bool {
    return h == "sync.Context" || h == "sync::Context" || h == "core:sync.Context" ||
           h == "context.Context" || h == "context::Context" || h == "core:sync/context.Context" ||
           h == "cfire::sync::Context" || h.ends_with("__Context");
}
inline auto is_col_set_type_name(std::string_view h) -> bool {
    return h == "Set" || h == "collections.Set" || h == "collections::Set" ||
           h == "core:collections.Set" || h == "cfire::collections::Set" ||
           h.ends_with("__Set") || h.ends_with(".Set");
}
inline auto is_col_map_type_name(std::string_view h) -> bool {
    return h == "Map" || h == "collections.Map" || h == "collections::Map" ||
           h == "core:collections.Map" || h == "cfire::collections::Map" ||
           h.ends_with("__Map") || h.ends_with(".Map");
}
inline auto is_col_sorted_set_type_name(std::string_view h) -> bool {
    return h == "SortedSet" || h == "collections.SortedSet" || h == "collections::SortedSet" ||
           h == "core:collections.SortedSet" || h == "cfire::collections::SortedSet" ||
           h.ends_with("__SortedSet") || h.ends_with(".SortedSet");
}
inline auto is_col_sorted_map_type_name(std::string_view h) -> bool {
    return h == "SortedMap" || h == "collections.SortedMap" || h == "collections::SortedMap" ||
           h == "core:collections.SortedMap" || h == "cfire::collections::SortedMap" ||
           h.ends_with("__SortedMap") || h.ends_with(".SortedMap");
}
inline auto is_col_pq_type_name(std::string_view h) -> bool {
    return h == "PriorityQueue" || h == "collections.PriorityQueue" || h == "collections::PriorityQueue" ||
           h == "core:collections.PriorityQueue" || h == "cfire::collections::PriorityQueue" ||
           h.ends_with("__PriorityQueue") || h.ends_with(".PriorityQueue");
}
inline auto is_col_minq_type_name(std::string_view h) -> bool {
    return h == "MinQueue" || h == "collections.MinQueue" || h == "collections::MinQueue" ||
           h == "core:collections.MinQueue" || h == "cfire::collections::MinQueue" ||
           h.ends_with("__MinQueue") || h.ends_with(".MinQueue");
}
inline auto is_col_deque_type_name(std::string_view h) -> bool {
    return h == "Deque" || h == "collections.Deque" || h == "collections::Deque" ||
           h == "core:collections.Deque" || h == "cfire::collections::Deque" ||
           h.ends_with("__Deque") || h.ends_with(".Deque");
}
inline auto is_map_entry_type_name(std::string_view h) -> bool {
    return h == "MapEntry" || h == "collections.MapEntry" || h == "collections::MapEntry" ||
           h == "cfire::collections::MapEntry" ||
           h.ends_with("__MapEntry") || h.ends_with(".MapEntry");
}
inline auto is_json_value_type_name(std::string_view h) -> bool {
    return h == "json.Value" || h == "json::Value" || h == "cfire::json::Value" ||
           h == "core:json.Value" || h.ends_with("json__Value");
}
inline auto is_sqlite_conn_type_name(std::string_view h) -> bool {
    return h == "sqlite.Conn" || h == "sqlite::Conn" || h == "cfire::sqlite::Conn" ||
           h == "ext:db/sqlite.Conn" || h.ends_with("sqlite__Conn");
}
inline auto llvm_json_escape_str(std::string_view s) -> std::string {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) out += std::format("\\u{:04x}", c);
                else out.push_back(static_cast<char>(c));
                break;
        }
    }
    return out;
}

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

class LlvmEligibilityChecker {
public:
    LlvmEligibilityChecker(
        const ir::IrProgram& hir,
        const ir::MirProgram& mir,
        const build::BuildPlan& plan,
        bool collect_all
    ) : hir_(hir), mir_(mir), plan_(plan), collect_all_(collect_all) {}

    [[nodiscard]] auto run() -> LlvmEligibility {
        auto record = [&](std::string msg) -> bool {
            if (std::find(reasons_.begin(), reasons_.end(), msg) == reasons_.end()) {
                reasons_.push_back(std::move(msg));
            }
            return !collect_all_ || reasons_.size() >= 24;
        };
        auto finish = [&]() -> LlvmEligibility {
            if (reasons_.empty()) return {true, {}, {}};
            return {false, reasons_.front(), std::move(reasons_)};
        };

        if (mir_.has_cpp_interop || plan_.has_cpp_interop) {
            if (record("uses C++ interop (import cpp)")) return finish();
        }
        if (plan_.uses_objc) {
            if (record("uses Objective-C++ interop")) return finish();
        }
        if (mir_.test_mode) {
            for (const auto& td : hir_.tests) {
                if (td.ast.is_fuzz || td.ast.is_bench || !td.param_types.empty() || !td.bench_variations.empty()) {
                    if (record("fuzz/bench/parameterized test harnesses not yet supported on --backend=llvm (Wave 8B-2b)")) return finish();
                    break;
                }
            }
        }
        auto check_import = [&](const auto& imp) -> bool {
            if (imp.is_cpp) {
                return record(std::format("imports C++ header '{}'", imp.path));
            }
            if (imp.is_c) {
                return false;
            }
            if (imp.path == "core:build") {
                return record("imports manifest-only module 'core:build'");
            }
            if (imp.path.starts_with("core:") || imp.path.starts_with("ext:") || imp.path.starts_with("vendor:")) {
                if (!is_llvm_supported_stdlib_module(imp.path)) {
                    return record(std::format("imports stdlib/vendor module '{}' (Wave 8B-2 on --backend=llvm)", imp.path));
                }
            }
            return false;
        };
        if (hir_.cf) {
            for (const auto& imp : hir_.cf->ast.imports) {
                if (check_import(imp)) return finish();
            }
            for (const auto& imp : hir_.cf->ast.file_imports) {
                if (check_import(imp)) return finish();
            }
        }
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.is_extern_c) continue;
            for (const auto& bb : fn.blocks) {
                for (const auto& st : bb.stmts) {
                    if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                        if (const auto* mc = std::get_if<ir::MirRvMakeContainer>(&asg->rvalue)) {
                            const auto& tt = mir_.cf_types ? mir_.cf_types->type_table : fallback_tt_;
                            std::string_view th = sync_type_head(tt, mc->target_type);
                            bool is_sync_ctor = (mc->kind == ir::IrMakeKind::UserCtor || mc->kind == ir::IrMakeKind::StdlibCtor) &&
                                (is_sync_channel_type_name(th) || is_sync_mutex_type_name(th) || is_sync_atomic_type_name(th));
                            if (mc->kind == ir::IrMakeKind::StdlibCtor && mc->args.empty() && mc->target_type.is_valid() && !mc->target_type.is_unknown()) {
                                const auto& utd = tt.get(mc->target_type);
                                std::string_view qn = utd.base_name.empty() ? std::string_view(utd.name) : std::string_view(utd.base_name);
                                for (const auto& sm : mir_.structs) {
                                    if (sm.name == qn || sm.name.ends_with("." + std::string(qn)) || sm.name.ends_with("__" + std::string(qn))) {
                                        is_sync_ctor = true;
                                        break;
                                    }
                                }
                            }
                            if (mc->kind != ir::IrMakeKind::Slice && mc->kind != ir::IrMakeKind::Array &&
                                mc->kind != ir::IrMakeKind::Own && mc->kind != ir::IrMakeKind::Shared &&
                                mc->kind != ir::IrMakeKind::Set && mc->kind != ir::IrMakeKind::Map &&
                                mc->kind != ir::IrMakeKind::SortedSet && mc->kind != ir::IrMakeKind::SortedMap &&
                                mc->kind != ir::IrMakeKind::PriorityQueue && mc->kind != ir::IrMakeKind::MinQueue &&
                                mc->kind != ir::IrMakeKind::Deque &&
                                !is_sync_ctor) {
                                if (record("uses non-slice container make(...) (Wave 8B-2c on --backend=llvm)")) return finish();
                            }
                        } else if (std::holds_alternative<ir::MirRvOpaqueForeign>(asg->rvalue)) {
                            if (record("uses foreign expression (Wave 8B-2b on --backend=llvm)")) return finish();
                        }
                    }
                }
                if (const auto* mc = std::get_if<ir::MirTermCall>(&bb.terminator)) {
                    if (const auto* cf = std::get_if<ir::MirCallForeign>(&mc->callee)) {
                        if (!cf->is_c_import) {
                            if (record("calls non-C foreign function (Wave 8B-2b on --backend=llvm)")) return finish();
                        }
                    }
                }
            }
        }
        return finish();
    }

private:
    [[maybe_unused]] const ir::IrProgram& hir_;
    const ir::MirProgram& mir_;
    const build::BuildPlan& plan_;
    frontend::TypeTable fallback_tt_{};
    bool collect_all_ = false;
    std::vector<std::string> reasons_{};
};

// ---------------------------------------------------------------------------
// Direct Opaque-Pointer LLVM IR Emitter
// ---------------------------------------------------------------------------

class LlvmEmitter {
public:
    LlvmEmitter(
        const ir::IrProgram& hir,
        const ir::MirProgram& mir,
        const build::BuildPlan& plan
    ) : hir_(hir),
        mir_(mir),
        plan_(plan),
        tt_(mir.cf_types ? mir.cf_types->type_table : fallback_tt_),
        ptr_bits_(mir.target_abi == ir::MirTargetAbi::Wasm32 ? 32u : 64u),
        size_ty_(ptr_bits_ == 32u ? "i32" : "i64"),
        target_abi_(detect_llvm_target_abi(plan.target_triple)),
        trap_overflow_(build::is_dev_debug_profile() && !build::g_no_trap) {}

    [[nodiscard]] auto emit() -> std::expected<std::string, std::string> {
        index_metadata();
        collect_debug_files();

        // Pre-emit closure environment struct types & drop helpers
        emit_closure_env_defs_and_drops();

        // Emit all concrete user, lifted-closure, and stdlib functions into body_ss_.
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.is_extern_c) continue;
            if (!fn.type_params.empty()) continue;
            emit_function(fn, {}, fn_ir_name(fn.sym));
        }

        // Drain monomorphized generic function instantiations on demand.
        while (!pending_mono_fns_.empty()) {
            auto req = std::move(pending_mono_fns_.back());
            pending_mono_fns_.pop_back();
            emit_function(*req.tmpl, req.tparam_map, req.ir_name);
        }

        // Emit global initializers & C-ABI @main wrapper
        emit_global_init_and_main();

        // Drain any helper format/drop functions requested during emission
        while (!pending_fmt_types_.empty()) {
            auto [ty, helper_name] = std::move(pending_fmt_types_.back());
            pending_fmt_types_.pop_back();
            emit_composite_fmt_helper(ty, helper_name);
        }
        while (!pending_drop_types_.empty() || !pending_clone_types_.empty() ||
               !pending_fmt_types_.empty() ||
               !pending_json_parse_types_.empty() || !pending_json_str_types_.empty()) {
            while (!pending_json_parse_types_.empty()) {
                auto [ty, helper_name] = std::move(pending_json_parse_types_.back());
                pending_json_parse_types_.pop_back();
                emit_json_parse_helper(ty, helper_name);
            }
            while (!pending_json_str_types_.empty()) {
                auto [ty, helper_name] = std::move(pending_json_str_types_.back());
                pending_json_str_types_.pop_back();
                emit_json_stringify_helper(ty, helper_name);
            }
            while (!pending_fmt_types_.empty()) {
                auto [ty, helper_name] = std::move(pending_fmt_types_.back());
                pending_fmt_types_.pop_back();
                emit_composite_fmt_helper(ty, helper_name);
            }
            while (!pending_drop_types_.empty()) {
                auto [ty, helper_name] = std::move(pending_drop_types_.back());
                pending_drop_types_.pop_back();
                emit_composite_drop_helper(ty, helper_name);
            }
            while (!pending_clone_types_.empty()) {
                auto [ty, helper_name] = std::move(pending_clone_types_.back());
                pending_clone_types_.pop_back();
                emit_composite_clone_helper(ty, helper_name);
            }
        }

        // Assemble final .ll text
        std::ostringstream out;
        std::string src_name = plan_.entry_file.empty() ? "module.cf" : plan_.entry_file;
        out << "; Generated by cfire --backend=llvm (Direct Opaque-Pointer LLVM IR)\n";
        out << std::format("source_filename = \"{}\"\n", escape_di_str(src_name));
        if (plan_.target_triple == "wasm32-unknown-unknown" || plan_.target_triple == "wasm32" ||
            plan_.target_triple == "wasm-standalone") {
            out << "target triple = \"wasm32-unknown-unknown\"\n";
        }
        out << "\n";

        // Canonical runtime struct types
        out << std::format("%cfire.str = type {{ ptr, {}, {} }}\n", size_ty_, size_ty_);
        out << std::format("%cfire.str_view = type {{ ptr, {} }}\n", size_ty_);
        out << std::format("%cfire.vec = type {{ ptr, {}, {} }}\n", size_ty_, size_ty_);
        out << "%cfire.error = type { i32, i32, %cfire.str, ptr }\n";
        out << "%cfire.closure = type { ptr, ptr, ptr }\n";
        out << "%cfire.kv_view = type { %cfire.str_view, %cfire.str_view }\n";
        out << "%cfire.kv_owned = type { %cfire.str, %cfire.str }\n";
        out << "%cfire.fs_stat_info = type { i64, i64, i32, i8, i8, [2 x i8] }\n";
        out << "%cfire.time_calendar = type { i32, i32, i32, i32, i32, i32, i32, i32 }\n";
        out << "%cfire.test_entry = type { ptr, ptr, i32, i8, ptr }\n";
        out << std::format("%cfire.fmt_buf = type {{ ptr, {}, {} }}\n", size_ty_, size_ty_);
        out << "%cfire.cursor.range = type { i64, i64, i8, i8 }\n";
        out << std::format("%cfire.cursor.slice = type {{ ptr, {}, {} }}\n", size_ty_, size_ty_);
        out << std::format("%cfire.cursor.str = type {{ ptr, {}, {}, {} }}\n", size_ty_, size_ty_, size_ty_);
        out << std::format("%cfire.col_ops = type {{ {}, {}, ptr, ptr, ptr }}\n", size_ty_, size_ty_);
        out << "%cfire.col_pred = type { ptr, %cfire.closure }\n";
        out << std::format("%cfire.cursor.deque = type {{ ptr, {}, {} }}\n", size_ty_, size_ty_);

        // User named struct / tagged-enum types
        for (const auto& def : type_defs_) {
            out << def << "\n";
        }
        out << "\n";

        // Module globals
        for (const auto& g : mir_.globals) {
            std::string gt = llvm_type(g.type);
            if (gt == "void") gt = "i8";
            out << std::format("{} = internal global {} zeroinitializer\n", global_ir_name(g.sym), gt);
        }
        if (!mir_.globals.empty()) out << "\n";

        // String constant pool
        for (const auto& sc : str_consts_) {
            std::string esc = escape_llvm_str_bytes(sc.value);
            std::size_t n = sc.value.size() + 1;
            out << std::format("{} = private unnamed_addr constant [{} x i8] c\"{}\\00\", align 1\n",
                               sc.name, n, esc);
        }
        if (!str_consts_.empty()) out << "\n";

        // Extra module-level constants (e.g. test entry table)
        for (const auto& eg : extra_globals_) {
            out << eg << "\n";
        }
        if (!extra_globals_.empty()) out << "\n";

        // Runtime & intrinsic declarations
        emit_runtime_declarations(out);

        // Emitted functions & helpers
        out << body_ss_.str();

        // DWARF LineTablesOnly metadata
        emit_dwarf_metadata(out);

        if (!errors_.empty()) {
            return std::unexpected(errors_.front());
        }
        return out.str();
    }

private:
    struct StrConst {
        std::string name;
        std::string value;
    };

    struct MonoFnReq {
        const ir::MirFn* tmpl = nullptr;
        std::unordered_map<std::string, frontend::TypeId> tparam_map;
        std::string ir_name;
    };

    struct LocalInfo {
        frontend::TypeId type{};
        std::string ll_type{};
        bool is_param_ptr = false; // mut param passed as ptr directly
        bool is_closure_env = false;
        std::uint32_t closure_env_id = 0;
        bool is_cursor = false;
        ir::IrForKind cursor_kind = ir::IrForKind::Range;
        frontend::TypeId cursor_iter_type{};
        bool cursor_is_indexed = false;
        std::string alloca_name{};
    };

    struct PendingStructFields {
        std::string ir_name;
        std::vector<std::pair<std::string, frontend::TypeId>> fields;
    };

    [[maybe_unused]] const ir::IrProgram& hir_;
    const ir::MirProgram& mir_;
    const build::BuildPlan& plan_;
    frontend::TypeTable fallback_tt_{};
    const frontend::TypeTable& tt_;
    unsigned ptr_bits_ = 64u;
    std::string size_ty_ = "i64";
    LlvmTargetAbi target_abi_ = LlvmTargetAbi::SysV;
    bool trap_overflow_ = false;
    std::map<std::string, std::string> extern_c_decls_;
    std::unordered_map<std::uint32_t, std::pair<std::size_t, std::size_t>> closure_env_layouts_;
    std::vector<std::string> extra_globals_;
    std::unordered_set<std::uint64_t> emitted_task_tramps_;
    std::unordered_map<ir::LocalId, ir::ClosureId> cur_closure_locals_;

    std::ostringstream body_ss_;
    std::vector<std::string> errors_;

    // Metadata indices
    std::unordered_map<ir::SymId, const ir::MirStructMeta*> structs_by_sym_;
    std::unordered_map<std::string, const ir::MirStructMeta*> structs_by_name_;
    std::unordered_map<ir::SymId, const ir::MirEnumMeta*> enums_by_sym_;
    std::unordered_map<std::string, const ir::MirEnumMeta*> enums_by_name_;
    std::unordered_map<ir::SymId, const ir::MirFn*> fns_by_sym_;
    std::unordered_map<ir::SymId, std::string> fn_ir_names_;
    std::unordered_map<ir::SymId, std::string> global_ir_names_;
    std::unordered_map<std::uint32_t, std::string> struct_ir_types_;
    std::unordered_map<std::string, std::string> named_type_cache_;
    std::vector<std::string> type_defs_;

    // Monomorphization caches
    std::unordered_set<std::string> instantiated_mono_fns_;
    std::vector<MonoFnReq> pending_mono_fns_;
    std::unordered_map<std::uint32_t, std::vector<std::pair<std::string, frontend::TypeId>>> struct_fields_cache_;

    // Helpers
    std::unordered_map<std::uint32_t, std::string> fmt_helper_cache_;
    std::vector<std::pair<frontend::TypeId, std::string>> pending_fmt_types_;
    std::unordered_map<std::uint32_t, std::string> drop_helper_cache_;
    std::vector<std::pair<frontend::TypeId, std::string>> pending_drop_types_;
    std::unordered_map<std::uint32_t, std::string> clone_helper_cache_;
    std::vector<std::pair<frontend::TypeId, std::string>> pending_clone_types_;
    std::unordered_map<std::uint32_t, std::string> json_parse_helper_cache_;
    std::vector<std::pair<frontend::TypeId, std::string>> pending_json_parse_types_;
    std::unordered_map<std::uint32_t, std::string> json_str_helper_cache_;
    std::vector<std::pair<frontend::TypeId, std::string>> pending_json_str_types_;
    std::unordered_set<std::string> col_helper_emitted_;

    // String pool
    std::vector<StrConst> str_consts_;
    std::unordered_map<std::string, std::string> str_const_map_;

    // Intrinsics used
    std::set<std::string> used_intrinsics_;

    // DWARF state
    std::map<std::string, unsigned> di_file_ids_;
    std::vector<std::pair<std::string, std::string>> di_files_; // (filename, directory)
    std::vector<std::string> di_nodes_;
    unsigned next_di_id_ = 2;
    unsigned cu_id_ = 0;
    unsigned current_sp_id_ = 0;
    std::unordered_map<std::string, unsigned> di_loc_cache_;

    // Current function state
    const ir::MirFn* cur_fn_ = nullptr;
    std::unordered_map<std::string, frontend::TypeId> cur_tparams_;
    std::unordered_map<ir::LocalId, LocalInfo> cur_locals_;
    int next_reg_ = 0;
    int next_lbl_ = 0;
    std::string cur_bb_term_guard_;
    bool cur_block_terminated_ = false;
    std::ostringstream fn_allocas_;
    std::ostringstream fn_body_;

    // -----------------------------------------------------------------------
    // Helpers: Naming & Type Resolution
    // -----------------------------------------------------------------------

    void record_error(std::string msg) {
        errors_.push_back(std::move(msg));
    }

    auto fresh_reg(std::string_view pfx = "t") -> std::string {
        return std::format("%{}.{}", pfx, next_reg_++);
    }

    auto fresh_lbl(std::string_view pfx = "l") -> std::string {
        return std::format("{}.{}", pfx, next_lbl_++);
    }

    auto intern_str(std::string_view s) -> std::string {
        std::string key(s);
        if (auto it = str_const_map_.find(key); it != str_const_map_.end()) return it->second;
        std::string name = std::format("@.str.{}", str_consts_.size());
        str_const_map_[key] = name;
        str_consts_.push_back(StrConst{name, std::move(key)});
        return name;
    }

    auto str_ptr_const(std::string_view s) -> std::string {
        return intern_str(s);
    }

    auto global_ir_name(ir::SymId sym) -> std::string {
        if (auto it = global_ir_names_.find(sym); it != global_ir_names_.end()) return it->second;
        std::string nm = std::format("@__cf_g_{}_{}", sym, sanitize_sym(mir_.sym_name(sym)));
        global_ir_names_[sym] = nm;
        return nm;
    }

    auto fn_ir_name(ir::SymId sym) -> std::string {
        if (auto it = fn_ir_names_.find(sym); it != fn_ir_names_.end()) return it->second;
        auto itf = fns_by_sym_.find(sym);
        std::string raw = itf != fns_by_sym_.end() ? itf->second->debug_name : std::string(mir_.sym_name(sym));
        std::string nm = (itf != fns_by_sym_.end() && itf->second->is_main)
            ? std::string("@__cf_user_main")
            : std::format("@__cf_fn_{}_{}", sym, sanitize_sym(raw));
        fn_ir_names_[sym] = nm;
        return nm;
    }

    auto resolve_type(frontend::TypeId t) const -> frontend::TypeId {
        if (!t.is_valid()) return t;
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::TypeParam) {
            if (auto it = cur_tparams_.find(td.name); it != cur_tparams_.end()) return it->second;
            return t;
        }
        if (td.kind == frontend::TypeKind::GenericInst && !cur_tparams_.empty()) {
            std::vector<frontend::TypeId> sub_args;
            bool changed = false;
            for (auto a : td.type_args) {
                auto ra = resolve_type(a);
                if (ra != a) changed = true;
                sub_args.push_back(ra);
            }
            if (changed) {
                frontend::TypeDesc nd = td;
                nd.type_args = std::move(sub_args);
                nd.name.clear();
                return tt_.intern(std::move(nd));
            }
        }
        if (!cur_tparams_.empty()) {
            if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView ||
                td.kind == frontend::TypeKind::Array || td.kind == frontend::TypeKind::Optional ||
                td.kind == frontend::TypeKind::Fallible || td.kind == frontend::TypeKind::Own ||
                td.kind == frontend::TypeKind::Shared || td.kind == frontend::TypeKind::Borrow ||
                td.kind == frontend::TypeKind::MutBorrow) {
                auto re = resolve_type(td.elem_type);
                if (re != td.elem_type) {
                    frontend::TypeDesc nd = td;
                    nd.elem_type = re;
                    nd.name.clear();
                    return tt_.intern(std::move(nd));
                }
            }
            if (td.kind == frontend::TypeKind::Tuple) {
                std::vector<frontend::TypeId> sub;
                bool changed = false;
                for (auto p : td.param_types) {
                    auto rp = resolve_type(p);
                    if (rp != p) changed = true;
                    sub.push_back(rp);
                }
                if (changed) {
                    frontend::TypeDesc nd = td;
                    nd.param_types = std::move(sub);
                    nd.name.clear();
                    return tt_.intern(std::move(nd));
                }
            }
        }
        return t;
    }

    auto find_struct_meta_direct(std::string_view name) const -> const ir::MirStructMeta* {
        if (auto it = structs_by_name_.find(std::string(name)); it != structs_by_name_.end()) return it->second;
        std::string stripped = frontend::CheckedFile::strip_pkg_mangle(name);
        if (auto it = structs_by_name_.find(stripped); it != structs_by_name_.end()) return it->second;
        if (auto br = stripped.find('['); br != std::string::npos) {
            std::string base = stripped.substr(0, br);
            if (auto it = structs_by_name_.find(base); it != structs_by_name_.end()) return it->second;
        }
        if (auto dot = stripped.rfind('.'); dot != std::string::npos) {
            std::string tail = stripped.substr(dot + 1);
            if (auto it = structs_by_name_.find(tail); it != structs_by_name_.end()) return it->second;
        }
        return nullptr;
    }

    auto find_struct_meta(std::string_view name) const -> const ir::MirStructMeta* {
        if (const auto* sm = find_struct_meta_direct(name)) return sm;
        std::string resolved = ir::resolve_alias_target_name(mir_.cf_types, name);
        if (resolved != name) return find_struct_meta_direct(resolved);
        return nullptr;
    }

    auto find_enum_meta_direct(std::string_view name) const -> const ir::MirEnumMeta* {
        if (auto it = enums_by_name_.find(std::string(name)); it != enums_by_name_.end()) return it->second;
        std::string stripped = frontend::CheckedFile::strip_pkg_mangle(name);
        if (auto it = enums_by_name_.find(stripped); it != enums_by_name_.end()) return it->second;
        if (auto br = stripped.find('['); br != std::string::npos) {
            std::string base = stripped.substr(0, br);
            if (auto it = enums_by_name_.find(base); it != enums_by_name_.end()) return it->second;
        }
        if (auto dot = stripped.rfind('.'); dot != std::string::npos) {
            std::string tail = stripped.substr(dot + 1);
            if (auto it = enums_by_name_.find(tail); it != enums_by_name_.end()) return it->second;
        }
        return nullptr;
    }

    auto find_enum_meta(std::string_view name) const -> const ir::MirEnumMeta* {
        if (const auto* em = find_enum_meta_direct(name)) return em;
        std::string resolved = ir::resolve_alias_target_name(mir_.cf_types, name);
        if (resolved != name) return find_enum_meta_direct(resolved);
        return nullptr;
    }

    auto find_enum_meta(frontend::TypeId t) const -> const ir::MirEnumMeta* {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return nullptr;
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::NominalEnum || td.kind == frontend::TypeKind::NominalStruct) {
            return find_enum_meta(td.name);
        }
        if (td.kind == frontend::TypeKind::GenericInst) {
            if (auto* em = find_enum_meta(td.base_name)) return em;
            return find_enum_meta(td.name);
        }
        return nullptr;
    }

    auto find_struct_meta(frontend::TypeId t) const -> const ir::MirStructMeta* {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return nullptr;
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::NominalStruct) return find_struct_meta(td.name);
        if (td.kind == frontend::TypeKind::GenericInst) {
            if (auto* sm = find_struct_meta(td.base_name)) return sm;
            return find_struct_meta(td.name);
        }
        return nullptr;
    }

    auto unwrap_borrows(frontend::TypeId t) const -> frontend::TypeId {
        for (int i = 0; i < 8 && t.is_valid(); ++i) {
            const auto& td = tt_.get(t);
            if (td.kind == frontend::TypeKind::Borrow || td.kind == frontend::TypeKind::MutBorrow) {
                t = td.elem_type;
            } else {
                break;
            }
        }
        return t;
    }

    auto build_type_param_map(
        const std::vector<std::string>& tparams,
        const std::vector<frontend::TypeId>& targs
    ) const -> std::unordered_map<std::string, frontend::TypeId> {
        std::unordered_map<std::string, frontend::TypeId> m;
        for (std::size_t i = 0; i < tparams.size() && i < targs.size(); ++i) {
            m[tparams[i]] = resolve_type(targs[i]);
        }
        return m;
    }

    auto substitute_type(frontend::TypeId t, const std::unordered_map<std::string, frontend::TypeId>& tmap) const -> frontend::TypeId {
        if (!t.is_valid() || tmap.empty()) return t;
        auto saved = cur_tparams_;
        // Temporarily apply tmap
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::TypeParam) {
            if (auto it = tmap.find(td.name); it != tmap.end()) return it->second;
            return t;
        }
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView ||
            td.kind == frontend::TypeKind::Array || td.kind == frontend::TypeKind::Optional ||
            td.kind == frontend::TypeKind::Fallible || td.kind == frontend::TypeKind::Own ||
            td.kind == frontend::TypeKind::Shared || td.kind == frontend::TypeKind::Borrow ||
            td.kind == frontend::TypeKind::MutBorrow) {
            auto ne = substitute_type(td.elem_type, tmap);
            if (ne != td.elem_type) {
                frontend::TypeDesc nd = td;
                nd.elem_type = ne;
                nd.name.clear();
                return tt_.intern(std::move(nd));
            }
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            std::vector<frontend::TypeId> sub;
            bool changed = false;
            for (auto p : td.param_types) {
                auto np = substitute_type(p, tmap);
                if (np != p) changed = true;
                sub.push_back(np);
            }
            if (changed) {
                frontend::TypeDesc nd = td;
                nd.param_types = std::move(sub);
                nd.name.clear();
                return tt_.intern(std::move(nd));
            }
        }
        if (td.kind == frontend::TypeKind::GenericInst) {
            std::vector<frontend::TypeId> sub;
            bool changed = false;
            for (auto a : td.type_args) {
                auto na = substitute_type(a, tmap);
                if (na != a) changed = true;
                sub.push_back(na);
            }
            if (changed) {
                frontend::TypeDesc nd = td;
                nd.type_args = std::move(sub);
                nd.name.clear();
                return tt_.intern(std::move(nd));
            }
        }
        (void)saved;
        return t;
    }

    auto concrete_struct_fields(frontend::TypeId t) -> const std::vector<std::pair<std::string, frontend::TypeId>>& {
        t = unwrap_borrows(resolve_type(t));
        if (auto it = struct_fields_cache_.find(t.index); it != struct_fields_cache_.end()) return it->second;
        std::vector<std::pair<std::string, frontend::TypeId>> fields;
        if (const auto* sm = find_struct_meta(t)) {
            const auto& td = tt_.get(t);
            std::unordered_map<std::string, frontend::TypeId> tmap;
            if (!sm->type_params.empty() && !td.type_args.empty()) {
                for (std::size_t i = 0; i < sm->type_params.size() && i < td.type_args.size(); ++i) {
                    tmap[sm->type_params[i]] = resolve_type(td.type_args[i]);
                }
            }
            for (const auto& f : sm->fields) {
                frontend::TypeId ft = substitute_type(f.type, tmap);
                fields.emplace_back(f.name, ft);
            }
        }
        auto [ins, _] = struct_fields_cache_.emplace(t.index, std::move(fields));
        return ins->second;
    }

    auto concrete_variant_payloads(const ir::MirEnumMeta& em, frontend::TypeId enum_ty, std::uint32_t vidx)
        -> std::vector<frontend::TypeId> {
        std::vector<frontend::TypeId> out;
        if (vidx >= em.variants.size()) return out;
        enum_ty = unwrap_borrows(resolve_type(enum_ty));
        const auto& td = tt_.get(enum_ty);
        std::unordered_map<std::string, frontend::TypeId> tmap;
        if (!em.type_params.empty() && !td.type_args.empty()) {
            for (std::size_t i = 0; i < em.type_params.size() && i < td.type_args.size(); ++i) {
                tmap[em.type_params[i]] = resolve_type(td.type_args[i]);
            }
        }
        for (auto pt : em.variants[vidx].payload_types) {
            out.push_back(substitute_type(pt, tmap));
        }
        return out;
    }

    auto is_tagged_enum_type(frontend::TypeId t) const -> bool {
        if (const auto* em = find_enum_meta(t)) return em->is_tagged_union;
        return false;
    }

    auto is_plain_enum_type(frontend::TypeId t) const -> bool {
        if (const auto* em = find_enum_meta(t)) return !em->is_tagged_union;
        return false;
    }

    auto is_error_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        const auto& td = tt_.get(t);
        return td.kind == frontend::TypeKind::Error || td.name == "Error";
    }

    auto is_async_scope_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        const auto& td = tt_.get(t);
        std::string_view head = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
        return is_async_scope_type_name(head) || is_async_scope_type_name(td.name);
    }

    auto is_async_task_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        const auto& td = tt_.get(t);
        std::string_view head = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
        return is_async_task_type_name(head) || is_async_task_type_name(td.name);
    }

    auto is_sync_channel_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_sync_channel_type_name(h) || is_sync_channel_type_name(tt_.get(t).name);
    }
    auto is_sync_mutex_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_sync_mutex_type_name(h) || is_sync_mutex_type_name(tt_.get(t).name);
    }
    auto is_sync_mutex_guard_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_sync_mutex_guard_type_name(h) || is_sync_mutex_guard_type_name(tt_.get(t).name);
    }
    auto is_sync_atomic_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_sync_atomic_type_name(h) || is_sync_atomic_type_name(tt_.get(t).name);
    }
    auto is_sync_context_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_sync_context_type_name(h) || is_sync_context_type_name(tt_.get(t).name);
    }
    auto is_opaque_sync_context_type(frontend::TypeId t) const -> bool {
        return is_sync_context_type(t) && find_struct_meta(t) == nullptr;
    }
    auto is_sync_handle_type(frontend::TypeId t) const -> bool {
        return is_sync_channel_type(t) || is_sync_mutex_type(t) ||
               is_sync_mutex_guard_type(t) || is_sync_atomic_type(t) ||
               is_opaque_sync_context_type(t);
    }
    auto is_col_set_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_col_set_type_name(h) || is_col_set_type_name(tt_.get(t).name);
    }
    auto is_col_map_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        if (tt_.get(t).kind == frontend::TypeKind::Map) return true;
        std::string_view h = sync_type_head(tt_, t);
        return is_col_map_type_name(h) || is_col_map_type_name(tt_.get(t).name);
    }
    auto is_col_sorted_set_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_col_sorted_set_type_name(h) || is_col_sorted_set_type_name(tt_.get(t).name);
    }
    auto is_col_sorted_map_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_col_sorted_map_type_name(h) || is_col_sorted_map_type_name(tt_.get(t).name);
    }
    auto is_col_pq_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_col_pq_type_name(h) || is_col_pq_type_name(tt_.get(t).name);
    }
    auto is_col_minq_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_col_minq_type_name(h) || is_col_minq_type_name(tt_.get(t).name);
    }
    auto is_col_deque_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_col_deque_type_name(h) || is_col_deque_type_name(tt_.get(t).name);
    }
    auto is_col_container_type(frontend::TypeId t) const -> bool {
        return is_col_set_type(t) || is_col_map_type(t) ||
               is_col_sorted_set_type(t) || is_col_sorted_map_type(t) ||
               is_col_pq_type(t) || is_col_minq_type(t) || is_col_deque_type(t);
    }
    auto is_map_entry_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_map_entry_type_name(h) || is_map_entry_type_name(tt_.get(t).name);
    }
    auto is_json_value_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_json_value_type_name(h) || is_json_value_type_name(tt_.get(t).name);
    }
    auto is_sqlite_conn_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        std::string_view h = sync_type_head(tt_, t);
        return is_sqlite_conn_type_name(h) || is_sqlite_conn_type_name(tt_.get(t).name);
    }
    auto col_arg0(frontend::TypeId t) const -> frontend::TypeId {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return frontend::TypeId::Unknown();
        const auto& td = tt_.get(t);
        if (!td.type_args.empty()) return resolve_type(td.type_args[0]);
        if (td.key_type.is_valid() && !td.key_type.is_unknown()) return resolve_type(td.key_type);
        if (td.elem_type.is_valid() && !td.elem_type.is_unknown()) return resolve_type(td.elem_type);
        return frontend::TypeId::Unknown();
    }
    auto col_arg1(frontend::TypeId t) const -> frontend::TypeId {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return frontend::TypeId::Unknown();
        const auto& td = tt_.get(t);
        if (td.type_args.size() >= 2) return resolve_type(td.type_args[1]);
        if (td.elem_type.is_valid() && !td.elem_type.is_unknown()) return resolve_type(td.elem_type);
        return frontend::TypeId::Unknown();
    }
    auto is_handle_with_clone_ret(frontend::TypeId t) const -> bool {
        return is_col_container_type(t) || is_json_value_type(t);
    }
    auto is_move_only_or_own_type(frontend::TypeId t) const -> bool {
        t = resolve_type(t);
        if (!t.is_valid()) return false;
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Own || is_sync_mutex_guard_type(t) || is_sqlite_conn_type(t)) return true;
        if (const auto* sm = find_struct_meta(t); sm && (sm->has_drop || sm->is_move_only)) return true;
        return false;
    }
    auto sync_generic_arg(frontend::TypeId t) const -> frontend::TypeId {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return frontend::TypeId::Void();
        const auto& td = tt_.get(t);
        if (!td.type_args.empty()) return resolve_type(td.type_args[0]);
        if (td.elem_type.is_valid() && !td.elem_type.is_unknown()) return resolve_type(td.elem_type);
        return frontend::TypeId::Void();
    }
    auto shared_box_ll_type(frontend::TypeId el_t) -> std::string {
        std::string ell = llvm_type(resolve_type(el_t));
        if (ell == "void") ell = "i8";
        return std::format("{{ i64, {} }}", ell);
    }
    auto shared_box_size_align(frontend::TypeId el_t) -> std::pair<std::size_t, std::size_t> {
        auto [es, ea] = type_size_align(resolve_type(el_t));
        std::size_t ma = std::max<std::size_t>(8, ea);
        std::size_t off = align_up(8, ea);
        return {align_up(off + es, ma), ma};
    }
    auto atomic_val_to_u64(const std::string& v, frontend::TypeId el_t) -> std::string {
        el_t = unwrap_borrows(resolve_type(el_t));
        auto k = tt_.get(el_t).kind;
        if (k == frontend::TypeKind::Bool) {
            std::string r = fresh_reg("azu");
            fn_body_ << std::format("  {} = zext i1 {} to i64\n", r, v);
            return r;
        }
        if (k == frontend::TypeKind::Float32) {
            std::string b = fresh_reg("afb"), r = fresh_reg("azu");
            fn_body_ << std::format("  {} = bitcast float {} to i32\n  {} = zext i32 {} to i64\n", b, v, r, b);
            return r;
        }
        if (k == frontend::TypeKind::Float64) {
            std::string b = fresh_reg("afb");
            fn_body_ << std::format("  {} = bitcast double {} to i64\n", b, v);
            return b;
        }
        auto [sz, _] = type_size_align(el_t);
        if (sz < 8) {
            std::string ll = llvm_type(el_t);
            std::string r = fresh_reg("azu");
            fn_body_ << std::format("  {} = {} {} {} to i64\n", r, is_signed_int_kind(k) ? "sext" : "zext", ll, v);
            return r;
        }
        return v;
    }
    auto atomic_u64_to_val(const std::string& u, frontend::TypeId el_t) -> std::string {
        el_t = unwrap_borrows(resolve_type(el_t));
        auto k = tt_.get(el_t).kind;
        if (k == frontend::TypeKind::Bool) {
            std::string r = fresh_reg("aub");
            fn_body_ << std::format("  {} = icmp ne i64 {}, 0\n", r, u);
            return r;
        }
        if (k == frontend::TypeKind::Float32) {
            std::string t32 = fresh_reg("at32"), r = fresh_reg("auf");
            fn_body_ << std::format("  {} = trunc i64 {} to i32\n  {} = bitcast i32 {} to float\n", t32, u, r, t32);
            return r;
        }
        if (k == frontend::TypeKind::Float64) {
            std::string r = fresh_reg("auf");
            fn_body_ << std::format("  {} = bitcast i64 {} to double\n", r, u);
            return r;
        }
        auto [sz, _] = type_size_align(el_t);
        if (sz < 8) {
            std::string ll = llvm_type(el_t);
            std::string r = fresh_reg("aut");
            fn_body_ << std::format("  {} = trunc i64 {} to {}\n", r, u, ll);
            return r;
        }
        return u;
    }
    auto emit_col_or_json_clone_val(const std::string& v, frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        std::string fn;
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_retain", "declare ptr @cfire_ll_json_retain(ptr)");
            fn = "@cfire_ll_json_retain";
        } else if (is_col_set_type(t)) {
            extern_c_decls_.try_emplace("cfire_col_set_clone", "declare ptr @cfire_col_set_clone(ptr)");
            fn = "@cfire_col_set_clone";
        } else if (is_col_map_type(t)) {
            extern_c_decls_.try_emplace("cfire_col_map_clone", "declare ptr @cfire_col_map_clone(ptr)");
            fn = "@cfire_col_map_clone";
        } else if (is_col_sorted_set_type(t)) {
            extern_c_decls_.try_emplace("cfire_col_sorted_set_clone", "declare ptr @cfire_col_sorted_set_clone(ptr)");
            fn = "@cfire_col_sorted_set_clone";
        } else if (is_col_sorted_map_type(t)) {
            extern_c_decls_.try_emplace("cfire_col_sorted_map_clone", "declare ptr @cfire_col_sorted_map_clone(ptr)");
            fn = "@cfire_col_sorted_map_clone";
        } else if (is_col_pq_type(t) || is_col_minq_type(t)) {
            extern_c_decls_.try_emplace("cfire_col_pq_clone", "declare ptr @cfire_col_pq_clone(ptr)");
            fn = "@cfire_col_pq_clone";
        } else if (is_col_deque_type(t)) {
            extern_c_decls_.try_emplace("cfire_col_deque_clone", "declare ptr @cfire_col_deque_clone(ptr)");
            fn = "@cfire_col_deque_clone";
        } else {
            return v;
        }
        std::string r = fresh_reg("cjcl");
        fn_body_ << std::format("  {} = call ptr {}(ptr {})\n", r, fn, v);
        return r;
    }
    void emit_retain_handle_val(const std::string& v, frontend::TypeId t) {
        t = resolve_type(t);
        std::string nn = fresh_reg("hnn"), l_r = fresh_lbl("hret.r"), l_d = fresh_lbl("hret.d");
        std::string fn;
        if (tt_.get(t).kind == frontend::TypeKind::Shared) {
            fn = "@cfire_ll_arc_retain";
        } else if (is_sync_channel_type(t)) {
            extern_c_decls_.try_emplace("cfire_chan_retain", "declare void @cfire_chan_retain(ptr)");
            fn = "@cfire_chan_retain";
        } else if (is_sync_mutex_type(t)) {
            if (sync_generic_arg(t).is_void()) {
                extern_c_decls_.try_emplace("cfire_mutex_retain", "declare void @cfire_mutex_retain(ptr)");
                fn = "@cfire_mutex_retain";
            } else {
                extern_c_decls_.try_emplace("cfire_mutex_box_retain", "declare void @cfire_mutex_box_retain(ptr)");
                fn = "@cfire_mutex_box_retain";
            }
        } else if (is_sync_atomic_type(t)) {
            extern_c_decls_.try_emplace("cfire_atomic_retain", "declare void @cfire_atomic_retain(ptr)");
            fn = "@cfire_atomic_retain";
        } else if (is_opaque_sync_context_type(t)) {
            extern_c_decls_.try_emplace("cfire_ctx_retain", "declare void @cfire_ctx_retain(ptr)");
            fn = "@cfire_ctx_retain";
        } else {
            return;
        }
        fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void {}(ptr {})\n  br label %{}\n{}:\n",
                                nn, v, nn, l_r, l_d, l_r, fn, v, l_d, l_d);
    }

    auto is_str_owned_type(frontend::TypeId t) const -> bool {
        t = resolve_type(t);
        return t.is_valid() && tt_.get(t).kind == frontend::TypeKind::Str;
    }

    auto is_str_view_type(frontend::TypeId t) const -> bool {
        t = resolve_type(t);
        if (!t.is_valid()) return false;
        const auto& td = tt_.get(t);
        return td.kind == frontend::TypeKind::Borrow &&
               td.elem_type.is_valid() &&
               tt_.get(td.elem_type).kind == frontend::TypeKind::Str;
    }

    auto is_any_str_type(frontend::TypeId t) const -> bool {
        return is_str_owned_type(t) || is_str_view_type(t);
    }

    auto is_slice_like_type(frontend::TypeId t) const -> bool {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return false;
        const auto k = tt_.get(t).kind;
        return k == frontend::TypeKind::Slice || k == frontend::TypeKind::SeqView;
    }

    auto elem_type_of_seq(frontend::TypeId t) const -> frontend::TypeId {
        t = unwrap_borrows(resolve_type(t));
        if (!t.is_valid()) return frontend::TypeId::Unknown();
        return tt_.get(t).elem_type;
    }

    auto align_up(std::size_t v, std::size_t a) const -> std::size_t {
        if (a <= 1) return v;
        return ((v + a - 1) / a) * a;
    }

    // Approximate target ABI size/align matching LLVM's standard data layout for our IR types.
    auto type_size_align(frontend::TypeId t) -> std::pair<std::size_t, std::size_t> {
        t = resolve_type(t);
        if (!t.is_valid()) return {1, 1};
        const std::size_t ps = ptr_bits_ / 8u;
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Borrow) {
            if (td.elem_type.is_valid() && tt_.get(td.elem_type).kind == frontend::TypeKind::Str) {
                return {2 * ps, ps};
            }
            return type_size_align(td.elem_type);
        }
        if (td.kind == frontend::TypeKind::MutBorrow) return {ps, ps};
        switch (td.kind) {
            case frontend::TypeKind::Void:
            case frontend::TypeKind::Never: return {1, 1};
            case frontend::TypeKind::Bool:
            case frontend::TypeKind::Int8:
            case frontend::TypeKind::Uint8:
            case frontend::TypeKind::Byte: return {1, 1};
            case frontend::TypeKind::Int16:
            case frontend::TypeKind::Uint16: return {2, 2};
            case frontend::TypeKind::Int32:
            case frontend::TypeKind::Uint32:
            case frontend::TypeKind::Char:
            case frontend::TypeKind::Float32: return {4, 4};
            case frontend::TypeKind::Int64:
            case frontend::TypeKind::Uint64:
            case frontend::TypeKind::Float64: return {8, 8};
            case frontend::TypeKind::Isize:
            case frontend::TypeKind::Usize:
            case frontend::TypeKind::Own:
            case frontend::TypeKind::Shared:
            case frontend::TypeKind::RawPtr:
            case frontend::TypeKind::MutPtr: return {ps, ps};
            case frontend::TypeKind::Str:
            case frontend::TypeKind::Slice:
            case frontend::TypeKind::SeqView:
            case frontend::TypeKind::Function: return {3 * ps, ps};
            case frontend::TypeKind::Error: {
                // { i32, i32, %cfire.str, ptr }
                return {8 + 3 * ps + ps, ps};
            }
            case frontend::TypeKind::Array: {
                auto [es, ea] = type_size_align(td.elem_type);
                return {es * std::max<std::size_t>(1, td.array_len), ea};
            }
            case frontend::TypeKind::Tuple: {
                std::size_t off = 0, ma = 1;
                for (auto pt : td.param_types) {
                    auto [s, a] = type_size_align(pt);
                    off = align_up(off, a);
                    off += s;
                    ma = std::max(ma, a);
                }
                if (off == 0) return {1, 1};
                return {align_up(off, ma), ma};
            }
            case frontend::TypeKind::Optional: {
                auto [es, ea] = type_size_align(td.elem_type);
                std::size_t off = align_up(1, ea);
                return {align_up(off + es, ea), ea};
            }
            case frontend::TypeKind::Fallible: {
                auto [err_s, err_a] = type_size_align(frontend::TypeId::Error());
                if (!td.elem_type.is_valid() || tt_.get(td.elem_type).kind == frontend::TypeKind::Void) {
                    std::size_t off = align_up(1, err_a);
                    return {align_up(off + err_s, err_a), err_a};
                }
                auto [es, ea] = type_size_align(td.elem_type);
                std::size_t ma = std::max(ea, err_a);
                std::size_t off = align_up(1, ea);
                off += es;
                off = align_up(off, err_a);
                off += err_s;
                return {align_up(off, ma), ma};
            }
            case frontend::TypeKind::NominalEnum:
            case frontend::TypeKind::GenericInst: {
                if (is_async_scope_type(t) || is_async_task_type(t) || is_sync_handle_type(t) ||
                    is_col_container_type(t) || is_json_value_type(t) || is_sqlite_conn_type(t)) return {ps, ps};
                if (is_map_entry_type(t)) {
                    auto [ks, ka] = type_size_align(col_arg0(t));
                    auto [vs, va] = type_size_align(col_arg1(t));
                    std::size_t ma = std::max(ka, va);
                    return {align_up(align_up(ks, va) + vs, ma), ma};
                }
                if (const auto* em = find_enum_meta(t)) {
                    if (!em->is_tagged_union) return {4, 4};
                    std::size_t pay_s = 0, pay_a = 1;
                    for (std::uint32_t vi = 0; vi < em->variants.size(); ++vi) {
                        auto pts = concrete_variant_payloads(*em, t, vi);
                        std::size_t voff = 0, va = 1;
                        for (auto pt : pts) {
                            auto [ps2, pa2] = type_size_align(pt);
                            voff = align_up(voff, pa2) + ps2;
                            va = std::max(va, pa2);
                        }
                        voff = align_up(voff, va);
                        pay_s = std::max(pay_s, voff);
                        pay_a = std::max(pay_a, va);
                    }
                    std::size_t ma = std::max<std::size_t>(4, pay_a);
                    std::size_t pay_off = align_up(4, pay_a);
                    return {align_up(pay_off + pay_s, ma), ma};
                }
                // Struct
                const auto& fs = concrete_struct_fields(t);
                if (fs.empty()) return {1, 1};
                std::size_t off = 0, ma = 1;
                for (const auto& [_, ft] : fs) {
                    auto [fsz, fal] = type_size_align(ft);
                    off = align_up(off, fal) + fsz;
                    ma = std::max(ma, fal);
                }
                return {align_up(off, ma), ma};
            }
            case frontend::TypeKind::NominalStruct: {
                if (is_async_scope_type(t) || is_async_task_type(t) || is_sync_handle_type(t) ||
                    is_col_container_type(t) || is_json_value_type(t) || is_sqlite_conn_type(t)) return {ps, ps};
                if (is_map_entry_type(t)) {
                    auto [ks, ka] = type_size_align(col_arg0(t));
                    auto [vs, va] = type_size_align(col_arg1(t));
                    std::size_t ma = std::max(ka, va);
                    return {align_up(align_up(ks, va) + vs, ma), ma};
                }
                if (is_abi_named_type(td.name)) {
                    std::string_view sn = abi_named_short(td.name);
                    if (sn == "StrView" || sn == "BytesView" || sn == "Slice") return {2 * ps, ps};
                    if (sn == "OwnedStr" || sn == "OwnedBytes" || sn == "OwnedVec" || sn == "StrViews") return {3 * ps, ps};
                    if (sn == "Error") return {8 + 3 * ps + ps, ps};
                    if (sn == "Status" || sn == "StatusT") return {4, 4};
                    if (sn == "KvView") return {4 * ps, ps};
                    if (sn == "KvOwned") return {6 * ps, ps};
                    if (sn == "FmtSpec") return {16, 4};
                    return {ps, ps};
                }
                if (!find_struct_meta(t)) {
                    if (const auto* em = find_enum_meta(t)) {
                        if (!em->is_tagged_union) return {4, 4};
                        std::size_t pay_s = 0, pay_a = 1;
                        for (std::uint32_t vi = 0; vi < em->variants.size(); ++vi) {
                            auto pts = concrete_variant_payloads(*em, t, vi);
                            std::size_t voff = 0, va = 1;
                            for (auto pt : pts) {
                                auto [ps2, pa2] = type_size_align(pt);
                                voff = align_up(voff, pa2) + ps2;
                                va = std::max(va, pa2);
                            }
                            pay_s = std::max(pay_s, voff);
                            pay_a = std::max(pay_a, va);
                        }
                        std::size_t ma = std::max<std::size_t>(4, pay_a);
                        std::size_t pay_off = align_up(4, pay_a);
                        return {align_up(pay_off + pay_s, ma), ma};
                    }
                }
                const auto& fs = concrete_struct_fields(t);
                if (fs.empty()) return {1, 1};
                std::size_t off = 0, ma = 1;
                for (const auto& [_, ft] : fs) {
                    auto [fsz, fal] = type_size_align(ft);
                    off = align_up(off, fal) + fsz;
                    ma = std::max(ma, fal);
                }
                return {align_up(off, ma), ma};
            }
            default:
                return {ps, ps};
        }
    }

    auto tagged_enum_payload_spec(const ir::MirEnumMeta& em, frontend::TypeId enum_ty) -> std::pair<std::size_t, std::string> {
        std::size_t max_bytes = 0;
        std::size_t max_align = 1;
        for (std::uint32_t vi = 0; vi < em.variants.size(); ++vi) {
            auto pts = concrete_variant_payloads(em, enum_ty, vi);
            std::size_t off = 0, va = 1;
            for (auto pt : pts) {
                auto [ps, pa] = type_size_align(pt);
                off = align_up(off, pa) + ps;
                va = std::max(va, pa);
            }
            off = align_up(off, va);
            max_bytes = std::max(max_bytes, off);
            max_align = std::max(max_align, va);
        }
        if (max_bytes == 0) return {1, "i8"};
        std::string elem_ty = "i8";
        std::size_t elem_sz = 1;
        if (max_align >= 8) { elem_ty = "i64"; elem_sz = 8; }
        else if (max_align >= 4) { elem_ty = "i32"; elem_sz = 4; }
        else if (max_align >= 2) { elem_ty = "i16"; elem_sz = 2; }
        std::size_t count = (max_bytes + elem_sz - 1) / elem_sz;
        return {std::max<std::size_t>(1, count), elem_ty};
    }

    auto variant_payload_ll_type(const ir::MirEnumMeta& em, frontend::TypeId enum_ty, std::uint32_t vidx) -> std::string {
        auto pts = concrete_variant_payloads(em, enum_ty, vidx);
        if (pts.empty()) return "{}";
        std::string s = "{ ";
        for (std::size_t i = 0; i < pts.size(); ++i) {
            if (i > 0) s += ", ";
            s += llvm_type(pts[i]);
        }
        s += " }";
        return s;
    }

    auto llvm_type(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!t.is_valid()) return "i64";
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Borrow) {
            if (td.elem_type.is_valid() && tt_.get(td.elem_type).kind == frontend::TypeKind::Str) {
                return "%cfire.str_view";
            }
            return llvm_type(td.elem_type);
        }
        if (td.kind == frontend::TypeKind::MutBorrow) return "ptr";
        switch (td.kind) {
            case frontend::TypeKind::Void:
            case frontend::TypeKind::Never: return "void";
            case frontend::TypeKind::Bool: return "i1";
            case frontend::TypeKind::Int8:
            case frontend::TypeKind::Uint8:
            case frontend::TypeKind::Byte: return "i8";
            case frontend::TypeKind::Int16:
            case frontend::TypeKind::Uint16: return "i16";
            case frontend::TypeKind::Int32:
            case frontend::TypeKind::Uint32:
            case frontend::TypeKind::Char: return "i32";
            case frontend::TypeKind::Int64:
            case frontend::TypeKind::Uint64: return "i64";
            case frontend::TypeKind::Isize:
            case frontend::TypeKind::Usize: return size_ty_;
            case frontend::TypeKind::Float32: return "float";
            case frontend::TypeKind::Float64: return "double";
            case frontend::TypeKind::Str: return "%cfire.str";
            case frontend::TypeKind::Slice:
            case frontend::TypeKind::SeqView: return "%cfire.vec";
            case frontend::TypeKind::Error: return "%cfire.error";
            case frontend::TypeKind::Function: return "%cfire.closure";
            case frontend::TypeKind::Own:
            case frontend::TypeKind::Shared:
            case frontend::TypeKind::RawPtr:
            case frontend::TypeKind::MutPtr: return "ptr";
            case frontend::TypeKind::Array: {
                std::string et = llvm_type(td.elem_type);
                if (et == "void") et = "i8";
                return std::format("[{} x {}]", std::max<std::size_t>(1, td.array_len), et);
            }
            case frontend::TypeKind::Tuple: {
                if (td.param_types.empty()) return "{}";
                std::string s = "{ ";
                for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                    if (i > 0) s += ", ";
                    std::string et = llvm_type(td.param_types[i]);
                    s += (et == "void") ? "i8" : et;
                }
                s += " }";
                return s;
            }
            case frontend::TypeKind::Optional: {
                std::string et = llvm_type(td.elem_type);
                if (et == "void") et = "i8";
                return std::format("{{ i8, {} }}", et);
            }
            case frontend::TypeKind::Fallible: {
                if (!td.elem_type.is_valid() || tt_.get(td.elem_type).kind == frontend::TypeKind::Void) {
                    return "{ i8, %cfire.error }";
                }
                std::string et = llvm_type(td.elem_type);
                if (et == "void") et = "i8";
                return std::format("{{ i8, {}, %cfire.error }}", et);
            }
            case frontend::TypeKind::NominalEnum:
            case frontend::TypeKind::GenericInst: {
                if (is_async_scope_type(t) || is_async_task_type(t) || is_sync_handle_type(t) ||
                    is_col_container_type(t) || is_json_value_type(t) || is_sqlite_conn_type(t)) return "ptr";
                if (is_map_entry_type(t)) {
                    std::string kl = llvm_type(col_arg0(t)), vl = llvm_type(col_arg1(t));
                    if (kl == "void") kl = "i8";
                    if (vl == "void") vl = "i8";
                    return std::format("{{ {}, {} }}", kl, vl);
                }
                if (const auto* em = find_enum_meta(t)) {
                    if (!em->is_tagged_union) return "i32";
                    std::string key = em->type_params.empty()
                        ? std::format("enum_sym_{}", em->enum_sym)
                        : std::format("enum_{}", t.index);
                    if (auto it = named_type_cache_.find(key); it != named_type_cache_.end()) return it->second;
                    std::string ir_nm = em->type_params.empty()
                        ? std::format("%enum.{}.s{}", sanitize_sym(em->name), em->enum_sym)
                        : std::format("%enum.{}.{}", sanitize_sym(em->name), t.index);
                    named_type_cache_[key] = ir_nm;
                    auto [cnt, ety] = tagged_enum_payload_spec(*em, t);
                    type_defs_.push_back(std::format("{} = type {{ i32, [{} x {}] }}", ir_nm, cnt, ety));
                    return ir_nm;
                }
                if (const auto* sm = find_struct_meta(t)) {
                    if (is_fmt_buf_type_name(sm->name)) return "%cfire.fmt_buf";
                    std::string key = sm->type_params.empty()
                        ? std::format("struct_sym_{}", sm->struct_sym)
                        : std::format("struct_{}", t.index);
                    if (auto it = named_type_cache_.find(key); it != named_type_cache_.end()) return it->second;
                    std::string ir_nm = sm->type_params.empty()
                        ? std::format("%struct.{}.s{}", sanitize_sym(sm->name), sm->struct_sym)
                        : std::format("%struct.{}.{}", sanitize_sym(sm->name), t.index);
                    named_type_cache_[key] = ir_nm;
                    const auto& fields = concrete_struct_fields(t);
                    std::string def = ir_nm + " = type { ";
                    if (fields.empty()) {
                        def += "i8";
                    } else {
                        for (std::size_t i = 0; i < fields.size(); ++i) {
                            if (i > 0) def += ", ";
                            std::string ft = llvm_type(fields[i].second);
                            def += (ft == "void") ? "i8" : ft;
                        }
                    }
                    def += " }";
                    type_defs_.push_back(std::move(def));
                    return ir_nm;
                }
                return "i64";
            }
            case frontend::TypeKind::NominalStruct: {
                if (td.name == "Error") return "%cfire.error";
                if (is_async_scope_type(t) || is_async_task_type(t) || is_sync_handle_type(t) ||
                    is_col_container_type(t) || is_json_value_type(t) || is_sqlite_conn_type(t)) return "ptr";
                if (is_map_entry_type(t)) {
                    std::string kl = llvm_type(col_arg0(t)), vl = llvm_type(col_arg1(t));
                    if (kl == "void") kl = "i8";
                    if (vl == "void") vl = "i8";
                    return std::format("{{ {}, {} }}", kl, vl);
                }
                if (is_abi_named_type(td.name)) {
                    std::string_view sn = abi_named_short(td.name);
                    if (sn == "StrView" || sn == "BytesView" || sn == "Slice") return "%cfire.str_view";
                    if (sn == "OwnedStr") return "%cfire.str";
                    if (sn == "OwnedBytes" || sn == "OwnedVec" || sn == "StrViews") return "%cfire.vec";
                    if (sn == "Error") return "%cfire.error";
                    if (sn == "Status" || sn == "StatusT") return "i32";
                    if (sn == "KvView") return "%cfire.kv_view";
                    if (sn == "KvOwned") return "%cfire.kv_owned";
                    if (sn == "FmtSpec") return "{ i8, i8, i8, i8, i8, i8, i16, i32, i32 }";
                    return "ptr";
                }
                if (is_fmt_buf_type_name(td.name)) return "%cfire.fmt_buf";
                if (const auto* sm = find_struct_meta(t)) {
                    std::string key = sm->type_params.empty()
                        ? std::format("struct_sym_{}", sm->struct_sym)
                        : std::format("struct_{}", t.index);
                    if (auto it = named_type_cache_.find(key); it != named_type_cache_.end()) return it->second;
                    std::string ir_nm = sm->type_params.empty()
                        ? std::format("%struct.{}.s{}", sanitize_sym(sm->name), sm->struct_sym)
                        : std::format("%struct.{}.{}", sanitize_sym(sm->name), t.index);
                    named_type_cache_[key] = ir_nm;
                    const auto& fields = concrete_struct_fields(t);
                    std::string def = ir_nm + " = type { ";
                    if (fields.empty()) {
                        def += "i8";
                    } else {
                        for (std::size_t i = 0; i < fields.size(); ++i) {
                            if (i > 0) def += ", ";
                            std::string ft = llvm_type(fields[i].second);
                            def += (ft == "void") ? "i8" : ft;
                        }
                    }
                    def += " }";
                    type_defs_.push_back(std::move(def));
                    return ir_nm;
                }
                if (const auto* em = find_enum_meta(t)) {
                    if (!em->is_tagged_union) return "i32";
                    std::string key = em->type_params.empty()
                        ? std::format("enum_sym_{}", em->enum_sym)
                        : std::format("enum_{}", t.index);
                    if (auto it = named_type_cache_.find(key); it != named_type_cache_.end()) return it->second;
                    std::string ir_nm = em->type_params.empty()
                        ? std::format("%enum.{}.s{}", sanitize_sym(em->name), em->enum_sym)
                        : std::format("%enum.{}.{}", sanitize_sym(em->name), t.index);
                    named_type_cache_[key] = ir_nm;
                    auto [cnt, ety] = tagged_enum_payload_spec(*em, t);
                    type_defs_.push_back(std::format("{} = type {{ i32, [{} x {}] }}", ir_nm, cnt, ety));
                    return ir_nm;
                }
                return "i64";
            }
            default:
                return "i64";
        }
    }

    auto type_needs_drop(frontend::TypeId t) const -> bool {
        t = resolve_type(t);
        if (!t.is_valid()) return false;
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Borrow || td.kind == frontend::TypeKind::MutBorrow) return false;
        if (is_async_scope_type(t)) return false;
        if (is_async_task_type(t) || is_sync_handle_type(t) ||
            is_col_container_type(t) || is_json_value_type(t) || is_sqlite_conn_type(t)) return true;
        if (is_map_entry_type(t)) {
            return type_needs_drop(col_arg0(t)) || type_needs_drop(col_arg1(t));
        }
        if (is_abi_named_type(td.name)) {
            return td.name == "abi.StrViews" || td.name == "abi::StrViews";
        }
        if (td.kind == frontend::TypeKind::Str || td.kind == frontend::TypeKind::Slice ||
            td.kind == frontend::TypeKind::SeqView || td.kind == frontend::TypeKind::Error ||
            td.name == "Error" || td.kind == frontend::TypeKind::Own ||
            td.kind == frontend::TypeKind::Shared ||
            td.kind == frontend::TypeKind::Function) return true;
        if (td.kind == frontend::TypeKind::Optional || td.kind == frontend::TypeKind::Fallible) return true;
        if (td.kind == frontend::TypeKind::Array) return type_needs_drop(td.elem_type);
        if (td.kind == frontend::TypeKind::Tuple) {
            for (auto p : td.param_types) if (type_needs_drop(p)) return true;
            return false;
        }
        if (const auto* sm = find_struct_meta(t)) {
            if (sm->has_drop) return true;
            for (const auto& f : sm->fields) if (type_needs_drop(f.type)) return true;
            return false;
        }
        if (const auto* em = find_enum_meta(t)) {
            if (!em->is_tagged_union) return false;
            for (const auto& v : em->variants) {
                for (auto pt : v.payload_types) if (type_needs_drop(pt)) return true;
            }
            return false;
        }
        return false;
    }

    // -----------------------------------------------------------------------
    // Indexing & DWARF
    // -----------------------------------------------------------------------

    void index_metadata() {
        for (const auto& sm : mir_.structs) {
            structs_by_sym_[sm.struct_sym] = &sm;
            std::string sym_nm(mir_.sym_name(sm.struct_sym));
            if (!sym_nm.empty()) structs_by_name_[sym_nm] = &sm;
            structs_by_name_[sm.name] = &sm;
            if (!sm.package_name.empty()) {
                structs_by_name_[sm.package_name + "." + sm.name] = &sm;
                structs_by_name_[sm.package_name + "." + frontend::CheckedFile::strip_pkg_mangle(sm.name)] = &sm;
            }
            structs_by_name_.try_emplace(frontend::CheckedFile::strip_pkg_mangle(sm.name), &sm);
        }
        for (const auto& em : mir_.enums) {
            enums_by_sym_[em.enum_sym] = &em;
            std::string sym_nm(mir_.sym_name(em.enum_sym));
            if (!sym_nm.empty()) enums_by_name_[sym_nm] = &em;
            enums_by_name_[em.name] = &em;
            if (!em.package_name.empty()) {
                enums_by_name_[em.package_name + "." + em.name] = &em;
                enums_by_name_[em.package_name + "." + frontend::CheckedFile::strip_pkg_mangle(em.name)] = &em;
            }
            enums_by_name_.try_emplace(frontend::CheckedFile::strip_pkg_mangle(em.name), &em);
        }
        for (const auto& fn : mir_.functions) {
            fns_by_sym_[fn.sym] = &fn;
        }
    }

    void collect_debug_files() {
        std::string entry = plan_.entry_file.empty() ? "module.cf" : plan_.entry_file;
        (void)get_or_add_di_file(entry);
        cu_id_ = next_di_id_++;
    }

    auto get_or_add_di_file(std::string_view raw_path) -> unsigned {
        std::string p = raw_path.empty() ? (plan_.entry_file.empty() ? "module.cf" : plan_.entry_file) : std::string(raw_path);
        if (auto it = di_file_ids_.find(p); it != di_file_ids_.end()) return it->second;
        std::filesystem::path fp(p);
        std::string dir = fp.has_parent_path() ? fp.parent_path().string() : ".";
        std::string fname = fp.filename().string();
        if (fname.empty()) fname = "module.cf";
        unsigned id = (di_files_.empty()) ? 1u : next_di_id_++;
        di_file_ids_[p] = id;
        di_files_.emplace_back(fname, dir);
        return id;
    }

    auto make_di_subprogram(std::string_view name, const ir::IrSpan& span) -> unsigned {
        unsigned fid = get_or_add_di_file(span.source_path);
        unsigned line = span.line > 0 ? static_cast<unsigned>(span.line) : 1u;
        unsigned ty_id = next_di_id_++;
        unsigned types_id = next_di_id_++;
        unsigned empty_id = next_di_id_++;
        unsigned sp_id = next_di_id_++;
        di_nodes_.push_back(std::format("!{} = !{{null}}", types_id));
        di_nodes_.push_back(std::format("!{} = !{{}}", empty_id));
        di_nodes_.push_back(std::format("!{} = !DISubroutineType(types: !{})", ty_id, types_id));
        di_nodes_.push_back(std::format(
            "!{} = distinct !DISubprogram(name: \"{}\", scope: !{}, file: !{}, line: {}, type: !{}, scopeLine: {}, spFlags: DISPFlagDefinition, unit: !{}, retainedNodes: !{})",
            sp_id, escape_di_str(name), fid, fid, line, ty_id, line, cu_id_, empty_id));
        return sp_id;
    }

    auto dbg_suffix(const ir::IrSpan& span) -> std::string {
        if (current_sp_id_ == 0 || span.line <= 0) return "";
        unsigned col = span.col > 0 ? static_cast<unsigned>(span.col) : 1u;
        std::string key = std::format("{}:{}:{}", current_sp_id_, span.line, col);
        unsigned id = 0;
        if (auto it = di_loc_cache_.find(key); it != di_loc_cache_.end()) {
            id = it->second;
        } else {
            id = next_di_id_++;
            di_loc_cache_[key] = id;
            di_nodes_.push_back(std::format("!{} = !DILocation(line: {}, column: {}, scope: !{})",
                                            id, span.line, col, current_sp_id_));
        }
        return std::format(", !dbg !{}", id);
    }

    void emit_dwarf_metadata(std::ostringstream& out) {
        if (di_files_.empty()) return;
        unsigned flags_dwarf = next_di_id_++;
        unsigned flags_diver = next_di_id_++;
        out << "\n!llvm.dbg.cu = !{!" << cu_id_ << "}\n";
        out << std::format("!llvm.module.flags = !{{!{}, !{}}}\n\n", flags_dwarf, flags_diver);
        out << std::format("!{} = distinct !DICompileUnit(language: DW_LANG_C99, file: !1, producer: \"cfire\", isOptimized: false, runtimeVersion: 0, emissionKind: LineTablesOnly)\n", cu_id_);
        for (const auto& [path, id] : di_file_ids_) {
            std::filesystem::path fp(path);
            std::string dir = fp.has_parent_path() ? fp.parent_path().string() : ".";
            std::string fname = fp.filename().string();
            if (fname.empty()) fname = "module.cf";
            out << std::format("!{} = !DIFile(filename: \"{}\", directory: \"{}\")\n",
                               id, escape_di_str(fname), escape_di_str(dir));
        }
        out << std::format("!{} = !{{i32 7, !\"Dwarf Version\", i32 4}}\n", flags_dwarf);
        out << std::format("!{} = !{{i32 2, !\"Debug Info Version\", i32 3}}\n", flags_diver);
        for (const auto& nd : di_nodes_) {
            out << nd << "\n";
        }
    }

    // -----------------------------------------------------------------------
    // Runtime C-ABI Declarations (pointer & scalar ONLY)
    // -----------------------------------------------------------------------

    void emit_runtime_declarations(std::ostringstream& out) {
        const std::string& st = size_ty_;
        out << "declare void @cfire_ll_init_args(i32, ptr)\n";
        out << "declare void @cfire_ll_panic_at(ptr, ptr, i32) noreturn\n";
        out << "declare void @cfire_ll_panic_str(ptr, ptr, i32) noreturn\n";
        out << "declare void @cfire_ll_assert_at(i8, ptr, ptr, i32)\n";
        out << "declare void @cfire_ll_assert_str_at(i8, ptr, ptr, i32)\n";
        out << "declare void @cfire_ll_report_error(ptr)\n";
        out << "declare void @cfire_ll_error_make(ptr, ptr)\n";
        out << std::format("declare void @cfire_ll_error_from_cstr(ptr, {}, ptr)\n", st);
        out << "declare void @cfire_ll_error_clone(ptr, ptr)\n";
        out << "declare void @cfire_ll_error_free(ptr)\n";
        out << "declare void @cfire_ll_error_push_frame(ptr, ptr, i32, ptr)\n";
        out << "declare void @cfire_ll_error_message(ptr, ptr)\n";
        out << "declare void @cfire_ll_print_str(ptr)\n";
        out << "declare void @cfire_ll_println_str(ptr)\n";
        out << "declare void @cfire_ll_eprint_str(ptr)\n";
        out << "declare void @cfire_ll_eprintln_str(ptr)\n";
        out << "declare void @cfire_ll_print_view(ptr)\n";
        out << "declare void @cfire_ll_println_view(ptr)\n";
        out << "declare void @cfire_ll_eprint_view(ptr)\n";
        out << "declare void @cfire_ll_eprintln_view(ptr)\n";
        out << "declare void @cfire_ll_fmt_buf_init(ptr)\n";
        out << std::format("declare void @cfire_ll_fmt_buf_append_bytes(ptr, ptr, {})\n", st);
        out << std::format("declare void @cfire_ll_fmt_buf_append_quoted_str(ptr, ptr, {})\n", st);
        out << "declare void @cfire_ll_fmt_buf_append_str(ptr, ptr, i8, i8, i8, i8, i8, i8, i32, i32)\n";
        out << "declare void @cfire_ll_fmt_buf_append_view(ptr, ptr, i8, i8, i8, i8, i8, i8, i32, i32)\n";
        out << "declare void @cfire_ll_fmt_buf_append_i64(ptr, i64, i8, i8, i8, i8, i8, i8, i32, i32)\n";
        out << "declare void @cfire_ll_fmt_buf_append_u64(ptr, i64, i8, i8, i8, i8, i8, i8, i32, i32)\n";
        out << "declare void @cfire_ll_fmt_buf_append_f64(ptr, double, i8, i8, i8, i8, i8, i8, i32, i32)\n";
        out << "declare void @cfire_ll_fmt_buf_append_bool(ptr, i8, i8, i8, i8, i8, i8, i8, i32, i32)\n";
        out << "declare void @cfire_ll_fmt_buf_append_char(ptr, i32, i8, i8, i8, i8, i8, i8, i32, i32)\n";
        out << "declare void @cfire_ll_fmt_buf_append_ptr(ptr, ptr)\n";
        out << "declare void @cfire_ll_fmt_buf_finish(ptr, ptr)\n";
        out << std::format("declare void @cfire_ll_str_from_lit(ptr, {}, ptr)\n", st);
        out << "declare void @cfire_ll_str_from_view(ptr, ptr)\n";
        out << "declare void @cfire_ll_str_clone(ptr, ptr)\n";
        out << "declare void @cfire_ll_str_free(ptr)\n";
        out << std::format("declare void @cfire_ll_str_concat(ptr, {}, ptr, {}, ptr)\n", st, st);
        out << std::format("declare i8 @cfire_ll_str_eq(ptr, {}, ptr, {})\n", st, st);
        out << std::format("declare i32 @cfire_ll_str_cmp(ptr, {}, ptr, {})\n", st, st);
        out << std::format("declare void @cfire_ll_str_slice(ptr, {}, i64, i64, i8, i8, ptr, i32, ptr)\n", st);
        out << std::format("declare i8 @cfire_ll_str_contains(ptr, {}, ptr, {})\n", st, st);
        out << std::format("declare i8 @cfire_ll_str_starts_with(ptr, {}, ptr, {})\n", st, st);
        out << std::format("declare i8 @cfire_ll_str_ends_with(ptr, {}, ptr, {})\n", st, st);
        out << std::format("declare void @cfire_ll_str_trim(ptr, {}, ptr)\n", st);
        out << std::format("declare void @cfire_ll_str_to_upper(ptr, {}, ptr)\n", st);
        out << std::format("declare void @cfire_ll_str_to_lower(ptr, {}, ptr)\n", st);
        out << std::format("declare i32 @cfire_ll_str_utf8_next(ptr, {}, ptr)\n", st);
        out << std::format("declare i64 @cfire_ll_str_char_len(ptr, {})\n", st);
        out << std::format("declare i32 @cfire_ll_str_char_at(ptr, {}, i64, ptr, i32)\n", st);
        out << std::format("declare void @cfire_ll_vec_init_cap(ptr, {}, {}, {}, {})\n", st, st, st, st);
        out << std::format("declare void @cfire_ll_vec_reserve(ptr, {}, {}, {})\n", st, st, st);
        out << std::format("declare ptr @cfire_ll_vec_push_slot(ptr, {}, {})\n", st, st);
        out << std::format("declare void @cfire_ll_vec_pop_into(ptr, {}, ptr, ptr, i32)\n", st);
        out << std::format("declare i8 @cfire_ll_vec_try_pop_into(ptr, {}, ptr)\n", st);
        out << std::format("declare ptr @cfire_ll_vec_elem_ptr(ptr, {}, i64, ptr, i32)\n", st);
        out << std::format("declare void @cfire_ll_vec_clone_raw(ptr, {}, {}, ptr)\n", st, st);
        out << std::format("declare void @cfire_ll_vec_slice_copy(ptr, {}, {}, i64, i64, i8, i8, ptr, i32, ptr)\n", st, st);
        out << std::format("declare void @cfire_ll_vec_slice_view(ptr, {}, i64, i64, i8, i8, ptr, i32, ptr)\n", st);
        out << "declare void @cfire_ll_vec_clear(ptr)\n";
        out << std::format("declare void @cfire_ll_vec_free(ptr, {}, {})\n", st, st);
        out << std::format("declare ptr @cfire_ll_alloc({}, {})\n", st, st);
        out << std::format("declare void @cfire_ll_free(ptr, {}, {})\n", st, st);
        out << "declare i64 @cfire_ll_sdiv_i64(i64, i64, ptr, i32)\n";
        out << "declare i64 @cfire_ll_srem_i64(i64, i64, ptr, i32)\n";
        out << "declare i64 @cfire_ll_udiv_u64(i64, i64, ptr, i32)\n";
        out << "declare i64 @cfire_ll_urem_u64(i64, i64, ptr, i32)\n";
        out << std::format("declare i64 @cfire_ll_parse_i64(ptr, {}, ptr)\n", st);
        out << std::format("declare double @cfire_ll_parse_f64(ptr, {}, ptr)\n", st);
        out << "declare void @cfire_ll_str_from_cstr(ptr, ptr)\n";
        out << "declare void @cfire_ll_arc_retain(ptr)\n";
        out << "declare i8 @cfire_ll_arc_release(ptr)\n";
        out << std::format("declare void @cfire_ll_str_slice_from_ptr(ptr, {}, ptr)\n", st);
        out << std::format("declare void @cfire_ll_bytes_slice_from_ptr(ptr, {}, ptr)\n", st);
        out << "declare void @cfire_ll_str_views_from_vec(ptr, ptr)\n";
        out << "declare void @cfire_ll_take_f32_from_bytes(ptr, ptr)\n";
        out << "declare void @cfire_ll_unpack_str_list(ptr, ptr)\n";
        out << std::format("declare void @cfire_ll_take_owned_str_array(ptr, {}, ptr)\n", st);
        out << "declare void @cfire_ll_str_from_utf8_lossy(ptr, ptr)\n";
        out << "declare i8 @cfire_ll_str_from_utf8(ptr, ptr, ptr)\n";
        out << "declare void @cfire_ll_os_exit(i32) noreturn\n";
        out << "declare void @cfire_ll_write_f32_rgba(ptr, float, float, float, float)\n";
        out << std::format("declare void @cfire_ll_error_make_code(i32, ptr, {}, ptr)\n", st);
        out << std::format("declare void @cfire_ll_str_split(ptr, {}, ptr, {}, ptr)\n", st, st);
        out << std::format("declare void @cfire_ll_str_lines(ptr, {}, ptr)\n", st);
        out << std::format("declare void @cfire_ll_str_replace(ptr, {}, ptr, {}, ptr, {}, ptr)\n", st, st, st);
        out << std::format("declare void @cfire_ll_str_replace_all(ptr, {}, ptr, {}, ptr, {}, ptr)\n", st, st, st);
        out << std::format("declare void @cfire_ll_str_bytes(ptr, {}, ptr)\n", st);
        out << "declare ptr @cfire_ll_closure_heap_alloc(ptr)\n";
        out << "declare void @cfire_ll_closure_heap_drop(ptr)\n";
        out << "declare void @cfire_ll_sig_trampoline(i32, ptr)\n";
        out << std::format("declare i8 @cfire_ll_str_index_of(ptr, {}, ptr, {}, ptr)\n", st, st);
        out << std::format("declare i8 @cfire_ll_str_last_index_of(ptr, {}, ptr, {}, ptr)\n", st, st);
        out << std::format("declare i32 @cfire_ll_run_tests(i32, ptr, ptr, {})\n", st);
        out << std::format("declare i8 @cfire_ll_parse_signed_range(ptr, {}, i64, i64, ptr, ptr, ptr)\n", st);
        out << std::format("declare i8 @cfire_ll_parse_u64_range(ptr, {}, i64, ptr, ptr, ptr)\n", st);
        out << std::format("declare i8 @cfire_ll_parse_f64_checked(ptr, {}, i8, ptr, ptr, ptr)\n", st);
        out << std::format("declare i8 @cfire_ll_parse_bool_checked(ptr, {}, ptr, ptr)\n", st);
        out << "declare void @cfire_ll_error_file(ptr, ptr)\n";
        out << "declare i32 @cfire_ll_error_line(ptr)\n";
        out << "declare void @cfire_ll_error_trace(ptr, ptr)\n";
        out << std::format("declare void @cfire_ll_vec_sort_by(ptr, {}, ptr, ptr, ptr)\n", st);
        out << "declare i64 @cfire_ll_f64_to_i64_sat(double, i64, i64)\n";
        out << "declare i64 @cfire_ll_f64_to_u64_sat(double, i64)\n";
        out << "declare i8 @cfire_ll_f64_to_i64_try(double, i64, i64, ptr)\n";
        out << "declare i8 @cfire_ll_f64_to_u64_try(double, i64, ptr)\n";
        for (const auto& intr : used_intrinsics_) {
            out << intr << "\n";
        }
        for (const auto& [_, decl] : extern_c_decls_) {
            out << decl << "\n";
        }
        out << "\n";
    }

    auto require_overflow_intrinsic(std::string_view op, unsigned bits) -> std::string {
        std::string nm = std::format("@llvm.{}.with.overflow.i{}", op, bits);
        used_intrinsics_.insert(std::format("declare {{ i{}, i1 }} {}(i{}, i{})", bits, nm, bits, bits));
        return nm;
    }

    auto require_memset_intrinsic() -> std::string {
        std::string nm = std::format("@llvm.memset.p0.{}", size_ty_);
        used_intrinsics_.insert(std::format("declare void {}(ptr nocapture writeonly, i8, {}, i1 immarg)", nm, size_ty_));
        return nm;
    }

    void emit_closure_env_defs_and_drops() {
        for (const auto& ce : mir_.closure_envs) {
            if (ce.fields.empty()) continue;
            std::string ec = std::format("%cenv.{}", ce.id);
            std::string def = ec + " = type { i64";
            std::size_t off = 8; // uint64_t _rc
            std::size_t max_align = 8;
            const std::size_t ps = ptr_bits_ / 8u;
            for (const auto& f : ce.fields) {
                def += ", ";
                if (f.is_mut_ref) {
                    def += "ptr";
                    off = align_up(off, ps) + ps;
                    max_align = std::max(max_align, ps);
                } else {
                    std::string fll = llvm_type(f.type);
                    if (fll == "void") fll = "i8";
                    def += fll;
                    auto [fsz, fal] = type_size_align(f.type);
                    off = align_up(off, fal) + fsz;
                    max_align = std::max(max_align, fal);
                }
            }
            def += " }";
            type_defs_.push_back(std::move(def));
            std::size_t env_sz = align_up(off, max_align);
            closure_env_layouts_[ce.id] = {env_sz, max_align};

            // Emit refcounted drop helper `@__cf_cenv_drop_<id>(ptr %_ctx)`
            auto saved_body = fn_body_.str();
            auto saved_reg = next_reg_;
            auto saved_lbl = next_lbl_;
            auto saved_sp = current_sp_id_;
            fn_body_.str(""); fn_body_.clear();
            next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

            fn_body_ << "  %nn = icmp ne ptr %_ctx, null\n  br i1 %nn, label %d.chk, label %d.ret\nd.chk:\n";
            fn_body_ << "  %rel = call i8 @cfire_ll_arc_release(ptr %_ctx)\n";
            fn_body_ << "  %dead = icmp ne i8 %rel, 0\n  br i1 %dead, label %d.drop, label %d.ret\nd.drop:\n";
            for (std::size_t i = 0; i < ce.fields.size(); ++i) {
                const auto& f = ce.fields[i];
                if (!f.is_mut_ref && type_needs_drop(f.type)) {
                    std::string fp = fresh_reg("cfp");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %_ctx, i32 0, i32 {}\n", fp, ec, i + 1);
                    emit_drop_ptr(fp, f.type, {});
                }
            }
            fn_body_ << std::format("  call void @cfire_ll_free(ptr %_ctx, {} {}, {} {})\n  br label %d.ret\nd.ret:\n  ret void\n",
                                    size_ty_, env_sz, size_ty_, max_align);
            body_ss_ << std::format("define internal void @__cf_cenv_drop_{}(ptr %_ctx) {{\nentry:\n", ce.id);
            body_ss_ << fn_body_.str();
            body_ss_ << "}\n\n";

            fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
            next_reg_ = saved_reg;
            next_lbl_ = saved_lbl;
            current_sp_id_ = saved_sp;
        }
    }

    // -----------------------------------------------------------------------
    // Function Emission
    // -----------------------------------------------------------------------

    void emit_function(
        const ir::MirFn& fn,
        const std::unordered_map<std::string, frontend::TypeId>& tparam_map,
        const std::string& ir_name
    ) {
        cur_fn_ = &fn;
        cur_tparams_ = tparam_map;
        cur_locals_.clear();
        cur_closure_locals_.clear();
        next_reg_ = 0;
        next_lbl_ = 0;
        fn_allocas_.str("");
        fn_allocas_.clear();
        fn_body_.str("");
        fn_body_.clear();

        current_sp_id_ = make_di_subprogram(fn.debug_name, fn.span);

        // Prepare locals table
        for (const auto& l : fn.locals) {
            LocalInfo info;
            info.type = resolve_type(l.type);
            if (is_cursor_type_name(tt_.get(info.type).name)) {
                info.is_cursor = true;
                info.ll_type = "%cfire.cursor.range";
            } else {
                info.ll_type = llvm_type(info.type);
                if (info.ll_type == "void") info.ll_type = "i8";
            }
            info.alloca_name = std::format("%l.{}", l.id);
            cur_locals_[l.id] = std::move(info);
        }

        // Pre-scan blocks (fixed-point) to resolve cursor/step/fmt_buf/temp local types.
        std::unordered_map<ir::LocalId, ir::LocalId> step_to_payload;
        for (const auto& bb : fn.blocks) {
            for (const auto& st : bb.stmts) {
                if (const auto* ao = std::get_if<ir::MirStmtAsyncScopeOp>(&st)) {
                    if (ao->scope_local != ir::kInvalidId && cur_locals_.contains(ao->scope_local)) {
                        cur_locals_[ao->scope_local].ll_type = "ptr";
                    }
                } else if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                    if (const auto* mcl = std::get_if<ir::MirRvMakeClosure>(&asg->rvalue)) {
                        if (asg->place.global_sym == ir::kInvalidId && asg->place.projections.empty()) {
                            cur_closure_locals_[asg->place.base] = mcl->closure_id;
                            if (cur_locals_[asg->place.base].type.is_unknown()) {
                                cur_locals_[asg->place.base].ll_type = "%cfire.closure";
                            }
                        }
                    } else if (const auto* us = std::get_if<ir::MirRvUnwrapSome>(&asg->rvalue)) {
                        if (asg->place.global_sym == ir::kInvalidId && asg->place.projections.empty()) {
                            if (const auto* cp = std::get_if<ir::MirOpCopy>(&us->opt)) step_to_payload[cp->local] = asg->place.base;
                            else if (const auto* mv = std::get_if<ir::MirOpMove>(&us->opt)) step_to_payload[mv->local] = asg->place.base;
                        }
                    }
                }
            }
        }
        auto is_indexed_payload = [&](ir::LocalId payload_lid) -> bool {
            for (const auto& bb : fn.blocks) {
                for (const auto& st : bb.stmts) {
                    if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                        auto check_op = [&](const ir::MirOperand& op) {
                            if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) {
                                if (pr->place.base == payload_lid && !pr->place.projections.empty() &&
                                    std::holds_alternative<ir::MirProjTupleElem>(pr->place.projections[0])) {
                                    return true;
                                }
                            }
                            return false;
                        };
                        if (const auto* u = std::get_if<ir::MirRvUse>(&asg->rvalue)) {
                            if (check_op(u->operand)) return true;
                        }
                    }
                }
            }
            return false;
        };
        auto cursor_step_val_type = [&](ir::IrForKind kind, frontend::TypeId iter_t, bool is_idx) -> frontend::TypeId {
            frontend::TypeId el = frontend::TypeId::Int64();
            if (kind == ir::IrForKind::Range) el = frontend::TypeId::Int64();
            else if (kind == ir::IrForKind::StrRunes) el = frontend::TypeId::Char();
            else if (kind == ir::IrForKind::Channel) el = sync_generic_arg(iter_t);
            else if (kind == ir::IrForKind::MapKV) {
                return tt_.make_tuple({col_arg0(iter_t), col_arg1(iter_t)});
            } else if (kind == ir::IrForKind::Set || kind == ir::IrForKind::Deque) {
                el = col_arg0(iter_t);
            } else {
                frontend::TypeId ut = unwrap_borrows(resolve_type(iter_t));
                if (ut.is_valid() && tt_.get(ut).elem_type.is_valid() && !tt_.get(ut).elem_type.is_unknown()) {
                    el = resolve_type(tt_.get(ut).elem_type);
                }
            }
            if (is_idx) return tt_.make_tuple({frontend::TypeId::Isize(), el});
            return el;
        };
        for (int pass = 0; pass < 4; ++pass) {
            bool changed = false;
            auto upgrade_local = [&](ir::LocalId lid, frontend::TypeId nt) {
                if (!nt.is_valid() || nt.is_unknown()) return;
                auto& li = cur_locals_[lid];
                if (li.is_cursor) return;
                if (li.type != nt) {
                    li.type = resolve_type(nt);
                    std::string ll = llvm_type(li.type);
                    li.ll_type = (ll == "void") ? "i8" : ll;
                    changed = true;
                }
            };
            for (const auto& bb : fn.blocks) {
                for (const auto& st : bb.stmts) {
                    const auto* asg = std::get_if<ir::MirStmtAssign>(&st);
                    if (!asg || asg->place.global_sym != ir::kInvalidId || !asg->place.projections.empty()) continue;
                    auto& li = cur_locals_[asg->place.base];
                    if (const auto* ci = std::get_if<ir::MirRvCursorInit>(&asg->rvalue)) {
                        std::string want_ll = (ci->kind == ir::IrForKind::Range) ? "%cfire.cursor.range"
                            : (ci->kind == ir::IrForKind::StrRunes ? "%cfire.cursor.str"
                            : ((ci->kind == ir::IrForKind::Channel || ci->kind == ir::IrForKind::MapKV || ci->kind == ir::IrForKind::Set) ? "ptr"
                            : (ci->kind == ir::IrForKind::Deque ? "%cfire.cursor.deque" : "%cfire.cursor.slice")));
                        frontend::TypeId it_t = operand_type(ci->iterable);
                        if (!li.is_cursor || li.ll_type != want_ll || li.cursor_iter_type != it_t) {
                            li.is_cursor = true;
                            li.cursor_kind = ci->kind;
                            li.cursor_iter_type = it_t;
                            li.ll_type = want_ll;
                            changed = true;
                        }
                    } else if (const auto* cn = std::get_if<ir::MirRvCursorNext>(&asg->rvalue)) {
                        const auto& cur_li = cur_locals_[cn->cursor];
                        bool is_idx = false;
                        if (auto pit = step_to_payload.find(asg->place.base); pit != step_to_payload.end()) {
                            is_idx = is_indexed_payload(pit->second);
                        }
                        li.cursor_is_indexed = is_idx;
                        li.cursor_kind = cn->kind;
                        li.cursor_iter_type = cur_li.cursor_iter_type;
                        frontend::TypeId vt = cursor_step_val_type(cn->kind, cur_li.cursor_iter_type, is_idx);
                        upgrade_local(asg->place.base, tt_.make_optional(vt));
                    } else if (std::holds_alternative<ir::MirRvFmtBufInit>(asg->rvalue)) {
                        if (li.ll_type != "%cfire.fmt_buf") { li.ll_type = "%cfire.fmt_buf"; changed = true; }
                    } else if (std::holds_alternative<ir::MirRvFmtBufFinish>(asg->rvalue)) {
                        if (li.type.is_unknown()) upgrade_local(asg->place.base, frontend::TypeId::Str());
                    } else if (const auto* us = std::get_if<ir::MirRvUnwrapSome>(&asg->rvalue)) {
                        if (li.type.is_unknown()) {
                            frontend::TypeId ot = operand_type(us->opt);
                            if (ot.is_valid() && tt_.get(ot).kind == frontend::TypeKind::Optional) upgrade_local(asg->place.base, tt_.unwrap_optional(ot));
                        }
                    } else if (const auto* uo = std::get_if<ir::MirRvUnwrapOk>(&asg->rvalue)) {
                        if (li.type.is_unknown()) {
                            frontend::TypeId rt = operand_type(uo->res);
                            if (rt.is_valid() && tt_.get(rt).kind == frontend::TypeKind::Fallible) upgrade_local(asg->place.base, tt_.unwrap_fallible(rt));
                        }
                    } else if (std::holds_alternative<ir::MirRvUnwrapErr>(asg->rvalue)) {
                        if (li.type.is_unknown()) upgrade_local(asg->place.base, frontend::TypeId::Error());
                    } else if (const auto* mo = std::get_if<ir::MirRvMaterializeOwned>(&asg->rvalue)) {
                        if (mo->is_text && is_str_view_type(li.type)) upgrade_local(asg->place.base, frontend::TypeId::Str());
                    } else if (const auto* ma = std::get_if<ir::MirRvMakeArray>(&asg->rvalue)) {
                        if (li.type.is_unknown()) {
                            frontend::TypeId el = (ma->elem_type.is_valid() && !ma->elem_type.is_unknown())
                                ? ma->elem_type : (!ma->elems.empty() ? operand_type(ma->elems[0]) : frontend::TypeId::Unknown());
                            upgrade_local(asg->place.base, tt_.make_slice((el.is_valid() && !el.is_unknown()) ? el : frontend::TypeId::Byte()));
                        }
                    } else if (const auto* mc = std::get_if<ir::MirRvMakeContainer>(&asg->rvalue)) {
                        if (li.type.is_unknown()) {
                            if (mc->target_type.is_valid() && !mc->target_type.is_unknown()) {
                                upgrade_local(asg->place.base, resolve_type(mc->target_type));
                            } else if (mc->kind == ir::IrMakeKind::Slice) {
                                upgrade_local(asg->place.base, tt_.make_slice(frontend::TypeId::Byte()));
                            }
                        }
                    } else if (const auto* mt = std::get_if<ir::MirRvMakeTuple>(&asg->rvalue)) {
                        if (li.type.is_unknown()) {
                            std::vector<frontend::TypeId> ets;
                            for (const auto& el : mt->elems) ets.push_back(operand_type(el));
                            upgrade_local(asg->place.base, tt_.make_tuple(std::move(ets)));
                        }
                    } else if (const auto* u = std::get_if<ir::MirRvUse>(&asg->rvalue)) {
                        if (li.type.is_unknown()) {
                            frontend::TypeId ot = operand_type(u->operand);
                            if (ot.is_valid() && !ot.is_unknown()) upgrade_local(asg->place.base, ot);
                        }
                    }
                }
            }
            if (!changed) break;
        }
        // Also infer `Error()` for `MakeError` dest locals whose MIR type was left Unknown.
        for (const auto& bb : fn.blocks) {
            if (const auto* mc = std::get_if<ir::MirTermCall>(&bb.terminator)) {
                if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc->callee); cb && cb->op == ir::IrBuiltinOp::MakeError) {
                    if (mc->dest && mc->dest->global_sym == ir::kInvalidId && mc->dest->projections.empty()) {
                        auto& li = cur_locals_[mc->dest->base];
                        if (li.type.is_unknown()) {
                            li.type = frontend::TypeId::Error();
                            li.ll_type = "%cfire.error";
                        }
                    }
                }
            }
        }

        // Build parameter signature
        std::vector<std::string> param_sig;
        std::uint32_t lifted_ce_id = ir::kInvalidId;
        if (fn.is_lifted_closure) {
            param_sig.push_back("ptr %_ctx");
            for (const auto& ce : mir_.closure_envs) {
                if (ce.fn_sym == fn.sym) {
                    lifted_ce_id = ce.id;
                    break;
                }
            }
        }
        auto mark_param = [&](ir::LocalId lid) {
            const auto& pl = fn.locals[lid];
            auto& li = cur_locals_[lid];
            if (fn.is_lifted_closure && pl.debug_name == "_env") {
                li.is_param_ptr = true;
                li.is_closure_env = true;
                li.closure_env_id = lifted_ce_id;
                li.alloca_name = "%_ctx";
                return;
            }
            if (pl.is_mut) {
                li.is_param_ptr = true;
                li.alloca_name = std::format("%arg.{}", lid);
                param_sig.push_back(std::format("ptr %arg.{}", lid));
            } else {
                param_sig.push_back(std::format("{} %arg.{}", li.ll_type, lid));
            }
        };
        if (fn.receiver_local) mark_param(*fn.receiver_local);
        for (ir::LocalId lid : fn.param_locals) mark_param(lid);

        std::string ret_ty = llvm_type(fn.return_type);
        if (fn.is_main && ret_ty == "void") ret_ty = "void";

        // Emit allocas in entry.allocas
        for (const auto& l : fn.locals) {
            const auto& li = cur_locals_[l.id];
            if (li.is_param_ptr || li.is_closure_env) continue;
            fn_allocas_ << std::format("  {} = alloca {}\n", li.alloca_name, li.ll_type);
            if (l.is_param || (fn.receiver_local && l.id == *fn.receiver_local)) {
                fn_allocas_ << std::format("  store {} %arg.{}, ptr {}\n", li.ll_type, l.id, li.alloca_name);
            } else {
                fn_allocas_ << std::format("  store {} zeroinitializer, ptr {}\n", li.ll_type, li.alloca_name);
            }
        }

        // Emit blocks (defer trailing drops until after return value is materialized)
        for (const auto& bb : fn.blocks) {
            fn_body_ << std::format("bb.{}:\n", bb.id);
            cur_block_terminated_ = false;
            const auto* ret_tm = std::get_if<ir::MirTermReturn>(&bb.terminator);
            frontend::TypeId ret_ty_id = resolve_type(fn.return_type);
            const bool defer_trailing_drops =
                ret_tm && ret_tm->value && tt_.get(ret_ty_id).kind != frontend::TypeKind::Void;
            std::size_t trail_drop_start = bb.stmts.size();
            if (defer_trailing_drops) {
                while (trail_drop_start > 0 &&
                       std::holds_alternative<ir::MirStmtDrop>(bb.stmts[trail_drop_start - 1])) {
                    --trail_drop_start;
                }
            }
            for (std::size_t si = 0; si < trail_drop_start; ++si) {
                if (cur_block_terminated_) break;
                emit_stmt(bb.stmts[si]);
            }
            if (!cur_block_terminated_) {
                if (defer_trailing_drops && trail_drop_start < bb.stmts.size()) {
                    std::string rv = emit_operand(*ret_tm->value, ret_ty_id, ret_tm->span);
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&*ret_tm->value)) {
                        if (type_needs_drop(ret_ty_id)) {
                            const auto& mli = cur_locals_.at(mv->local);
                            if (mli.ll_type == llvm_type(ret_ty_id)) {
                                fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", mli.ll_type, mli.alloca_name);
                            }
                        }
                    } else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*ret_tm->value)) {
                        if (pr->is_move && type_needs_drop(ret_ty_id)) {
                            // emit_operand already zeroed the moved place
                        }
                    }
                    for (std::size_t si = trail_drop_start; si < bb.stmts.size(); ++si) {
                        emit_stmt(bb.stmts[si]);
                    }
                    fn_body_ << std::format("  ret {} {}{}\n", llvm_type(ret_ty_id), rv, dbg_suffix(ret_tm->span));
                    cur_block_terminated_ = true;
                } else {
                    emit_terminator(bb.terminator, fn);
                }
            }
        }

        // Assemble function definition
        body_ss_ << std::format("define {} {}(", ret_ty, ir_name);
        for (std::size_t i = 0; i < param_sig.size(); ++i) {
            if (i > 0) body_ss_ << ", ";
            body_ss_ << param_sig[i];
        }
        body_ss_ << std::format(") !dbg !{} {{\n", current_sp_id_);
        body_ss_ << "entry.allocas:\n";
        body_ss_ << fn_allocas_.str();
        if (!fn.blocks.empty()) {
            body_ss_ << std::format("  br label %bb.{}\n", fn.blocks.front().id);
        } else {
            body_ss_ << (ret_ty == "void" ? "  ret void\n" : std::format("  ret {} zeroinitializer\n", ret_ty));
        }
        body_ss_ << fn_body_.str();
        body_ss_ << "}\n\n";

        cur_fn_ = nullptr;
        cur_tparams_.clear();
        current_sp_id_ = 0;
    }

    void emit_global_init_and_main() {
        bool has_global_inits = false;
        for (const auto& g : mir_.globals) {
            if (g.init) { has_global_inits = true; break; }
        }
        if (has_global_inits) {
            auto saved_allocas = fn_allocas_.str();
            auto saved_body = fn_body_.str();
            auto saved_locals = cur_locals_;
            auto saved_reg = next_reg_;
            auto saved_lbl = next_lbl_;
            auto saved_sp = current_sp_id_;
            fn_allocas_.str(""); fn_allocas_.clear();
            fn_body_.str(""); fn_body_.clear();
            cur_locals_.clear();
            next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
            for (const auto& g : mir_.globals) {
                if (!g.init) continue;
                std::string gptr = global_ir_name(g.sym);
                frontend::TypeId gt = resolve_type(g.type);
                std::string gll = llvm_type(gt);
                if (gll == "void") continue;
                std::string val = emit_rvalue(*g.init, gt, {});
                fn_body_ << std::format("  store {} {}, ptr {}\n", gll, val, gptr);
            }
            body_ss_ << "define internal void @__cf_init_globals() {\nentry:\n";
            body_ss_ << fn_allocas_.str();
            body_ss_ << fn_body_.str();
            body_ss_ << "  ret void\n}\n\n";
            fn_allocas_.str(saved_allocas); fn_allocas_.clear(); fn_allocas_.seekp(0, std::ios::end);
            fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
            cur_locals_ = std::move(saved_locals);
            next_reg_ = saved_reg;
            next_lbl_ = saved_lbl;
            current_sp_id_ = saved_sp;
        }

        // Emit @main wrapper for test_mode or user main
        const ir::MirFn* mir_init_globals_fn = nullptr;
        for (const auto& fn : mir_.functions) {
            if (fn.debug_name == "__cfire_init_globals") { mir_init_globals_fn = &fn; break; }
        }
        auto emit_call_init_globals = [&]() {
            if (has_global_inits) body_ss_ << "  call void @__cf_init_globals()\n";
            if (mir_init_globals_fn) body_ss_ << std::format("  call void {}()\n", fn_ir_name(mir_init_globals_fn->sym));
        };
        if (mir_.test_mode) {
            std::vector<std::string> entry_elems;
            entry_elems.reserve(mir_.tests.size());
            std::size_t tidx = 0;
            for (const auto& td : mir_.tests) {
                auto it = fns_by_sym_.find(td.fn_sym);
                if (it == fns_by_sym_.end()) continue;
                const ir::MirFn* tfn = it->second;
                std::string thunk = std::format("@__cf_test_thunk_{}", tidx++);
                std::string fn_ir = fn_ir_name(tfn->sym);
                body_ss_ << std::format("define internal i8 {}(ptr %out_err) {{\nentry:\n", thunk);
                if (tfn->is_fallible) {
                    frontend::TypeId rty = resolve_type(tfn->return_type);
                    std::string rll = llvm_type(rty);
                    bool has_val = tt_.get(rty).elem_type.is_valid() && tt_.get(tt_.get(rty).elem_type).kind != frontend::TypeKind::Void;
                    body_ss_ << std::format("  %r = call {} {}()\n", rll, fn_ir);
                    body_ss_ << std::format("  %ok = extractvalue {} %r, 0\n  %is_ok = icmp ne i8 %ok, 0\n  br i1 %is_ok, label %t.ok, label %t.err\nt.ok:\n  ret i8 1\nt.err:\n", rll);
                    body_ss_ << std::format("  %ev = extractvalue {} %r, {}\n  store %cfire.error %ev, ptr %out_err\n  ret i8 0\n", rll, has_val ? 2 : 1);
                } else {
                    body_ss_ << std::format("  call void {}()\n  ret i8 1\n", fn_ir);
                }
                body_ss_ << "}\n\n";

                std::string nm_g = intern_str(td.test_name);
                std::string fl_g = intern_str(tfn->span.source_path);
                entry_elems.push_back(std::format(
                    "%cfire.test_entry {{ ptr {}, ptr {}, i32 {}, i8 {}, ptr {} }}",
                    nm_g, fl_g, tfn->span.line, tfn->is_fallible ? 1 : 0, thunk));
            }

            std::string arr_arg = "null";
            if (!entry_elems.empty()) {
                std::ostringstream arr;
                arr << std::format("@__cf_test_entries = internal constant [{} x %cfire.test_entry] [\n", entry_elems.size());
                for (std::size_t i = 0; i < entry_elems.size(); ++i) {
                    if (i > 0) arr << ",\n";
                    arr << "  " << entry_elems[i];
                }
                arr << "\n]";
                extra_globals_.push_back(arr.str());
                arr_arg = "@__cf_test_entries";
            }

            body_ss_ << "define i32 @main(i32 %argc, ptr %argv) {\nentry:\n";
            body_ss_ << "  call void @cfire_ll_init_args(i32 %argc, ptr %argv)\n";
            emit_call_init_globals();
            body_ss_ << std::format("  %rc = call i32 @cfire_ll_run_tests(i32 %argc, ptr %argv, ptr {}, {} {})\n",
                                    arr_arg, size_ty_, entry_elems.size());
            body_ss_ << "  ret i32 %rc\n}\n\n";
            return;
        }

        const ir::MirFn* user_main = nullptr;
        for (const auto& fn : mir_.functions) {
            if (fn.is_main) { user_main = &fn; break; }
        }
        if (!user_main) return;

        body_ss_ << "define i32 @main(i32 %argc, ptr %argv) {\nentry:\n";
        body_ss_ << "  call void @cfire_ll_init_args(i32 %argc, ptr %argv)\n";
        emit_call_init_globals();
        frontend::TypeId mret = resolve_type(user_main->return_type);
        std::string mnm = fn_ir_name(user_main->sym);
        if (tt_.get(mret).kind == frontend::TypeKind::Void) {
            body_ss_ << std::format("  call void {}()\n  ret i32 0\n", mnm);
        } else if (tt_.get(mret).kind == frontend::TypeKind::Fallible) {
            std::string mt = llvm_type(mret);
            body_ss_ << std::format("  %res = call {} {}()\n", mt, mnm);
            body_ss_ << std::format("  %ok = extractvalue {} %res, 0\n", mt);
            body_ss_ << "  %is_ok = icmp ne i8 %ok, 0\n";
            body_ss_ << "  br i1 %is_ok, label %main.ok, label %main.err\n";
            body_ss_ << "main.ok:\n  ret i32 0\n";
            body_ss_ << "main.err:\n";
            unsigned err_idx = (tt_.get(mret).elem_type.is_valid() && tt_.get(tt_.get(mret).elem_type).kind != frontend::TypeKind::Void) ? 2u : 1u;
            body_ss_ << std::format("  %errv = extractvalue {} %res, {}\n", mt, err_idx);
            body_ss_ << "  %errp = alloca %cfire.error\n";
            body_ss_ << "  store %cfire.error %errv, ptr %errp\n";
            body_ss_ << "  call void @cfire_ll_report_error(ptr %errp)\n";
            body_ss_ << "  ret i32 1\n";
        } else if (tt_.get(mret).kind == frontend::TypeKind::Int32) {
            body_ss_ << std::format("  %rc = call i32 {}()\n  ret i32 %rc\n", mnm);
        } else {
            std::string mt = llvm_type(mret);
            body_ss_ << std::format("  %rc = call {} {}()\n  %rc32 = trunc {} %rc to i32\n  ret i32 %rc32\n", mt, mnm, mt);
        }
        body_ss_ << "}\n\n";
    }

    // -----------------------------------------------------------------------
    // Operand & Place Helpers
    // -----------------------------------------------------------------------

    auto operand_type(const ir::MirOperand& op) const -> frontend::TypeId {
        return std::visit([&](const auto& o) -> frontend::TypeId {
            using T = std::decay_t<decltype(o)>;
            if constexpr (std::is_same_v<T, ir::MirConstInt>) return frontend::TypeId::Int64();
            else if constexpr (std::is_same_v<T, ir::MirConstFloat>) return frontend::TypeId::Float64();
            else if constexpr (std::is_same_v<T, ir::MirConstBool>) return frontend::TypeId::Bool();
            else if constexpr (std::is_same_v<T, ir::MirConstChar>) return frontend::TypeId::Char();
            else if constexpr (std::is_same_v<T, ir::MirConstByte>) return frontend::TypeId::Uint8();
            else if constexpr (std::is_same_v<T, ir::MirConstStr>) return frontend::TypeId::Str();
            else if constexpr (std::is_same_v<T, ir::MirConstNone>) return frontend::TypeId::Unknown();
            else if constexpr (std::is_same_v<T, ir::MirOpCopy> || std::is_same_v<T, ir::MirOpMove> ||
                               std::is_same_v<T, ir::MirOpBorrow> || std::is_same_v<T, ir::MirOpMutBorrow>) {
                if (auto it = cur_locals_.find(o.local); it != cur_locals_.end()) return it->second.type;
                return frontend::TypeId::Unknown();
            } else if constexpr (std::is_same_v<T, ir::MirOpPlaceRead>) {
                return place_type(o.place);
            } else if constexpr (std::is_same_v<T, ir::MirOpGlobalSym>) {
                for (const auto& g : mir_.globals) {
                    if (g.sym == o.sym) return resolve_type(g.type);
                }
                return frontend::TypeId::Unknown();
            } else if constexpr (std::is_same_v<T, ir::MirOpEnumTag>) {
                if (auto it = enums_by_sym_.find(o.enum_sym); it != enums_by_sym_.end()) {
                    return tt_.from_name(it->second->name);
                }
                return frontend::TypeId::Int32();
            } else {
                return frontend::TypeId::Unknown();
            }
        }, op);
    }

    auto place_type(const ir::MirPlace& pl) -> frontend::TypeId {
        return const_cast<const LlvmEmitter*>(this)->place_type(pl);
    }

    auto place_type(const ir::MirPlace& pl) const -> frontend::TypeId {
        frontend::TypeId cur = frontend::TypeId::Unknown();
        bool in_cenv = false;
        std::uint32_t cenv_id = ir::kInvalidId;
        if (pl.global_sym != ir::kInvalidId) {
            for (const auto& g : mir_.globals) {
                if (g.sym == pl.global_sym) { cur = resolve_type(g.type); break; }
            }
        } else if (auto it = cur_locals_.find(pl.base); it != cur_locals_.end()) {
            cur = it->second.type;
            if (it->second.is_closure_env) {
                in_cenv = true;
                cenv_id = it->second.closure_env_id;
            }
        }
        std::uint32_t last_downcast_vidx = 0;
        bool in_downcast = false;
        const ir::MirEnumMeta* downcast_em = nullptr;
        frontend::TypeId downcast_enum_ty{};
        for (const auto& pr : pl.projections) {
            if (std::holds_alternative<ir::MirProjDeref>(pr)) {
                if (in_cenv) continue;
                cur = unwrap_borrows(cur);
                auto k = tt_.get(cur).kind;
                if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                    k == frontend::TypeKind::RawPtr || k == frontend::TypeKind::MutPtr) {
                    cur = resolve_type(tt_.get(cur).elem_type);
                }
            } else if (const auto* dc = std::get_if<ir::MirProjDowncast>(&pr)) {
                downcast_em = find_enum_meta(cur);
                downcast_enum_ty = cur;
                last_downcast_vidx = dc->variant_idx;
                in_downcast = (downcast_em != nullptr);
            } else if (const auto* fl = std::get_if<ir::MirProjField>(&pr)) {
                if (in_cenv && cenv_id < mir_.closure_envs.size()) {
                    const auto& ce = mir_.closure_envs[cenv_id];
                    std::size_t fidx = fl->idx;
                    if (fidx >= ce.fields.size() || (!fl->name.empty() && ce.fields[fidx].name != fl->name)) {
                        for (std::size_t i = 0; i < ce.fields.size(); ++i) {
                            if (ce.fields[i].name == fl->name) { fidx = i; break; }
                        }
                    }
                    if (fidx < ce.fields.size()) cur = resolve_type(ce.fields[fidx].type);
                    in_cenv = false;
                } else if (in_downcast && downcast_em) {
                    auto pts = const_cast<LlvmEmitter*>(this)->concrete_variant_payloads(*downcast_em, downcast_enum_ty, last_downcast_vidx);
                    if (fl->idx < pts.size()) cur = pts[fl->idx];
                    in_downcast = false;
                } else {
                    cur = unwrap_borrows(cur);
                    while (tt_.get(cur).kind == frontend::TypeKind::Own || tt_.get(cur).kind == frontend::TypeKind::Shared) {
                        cur = resolve_type(tt_.get(cur).elem_type);
                    }
                    if (is_sync_mutex_guard_type(cur) && fl->name == "value") {
                        cur = sync_generic_arg(cur);
                        continue;
                    }
                    if (is_map_entry_type(cur)) {
                        if (fl->name == "key" || (fl->name.empty() && fl->idx == 0)) cur = col_arg0(cur);
                        else cur = col_arg1(cur);
                        continue;
                    }
                    const auto& fs = const_cast<LlvmEmitter*>(this)->concrete_struct_fields(cur);
                    std::uint32_t fidx = fl->idx;
                    if (fidx >= fs.size() || (!fl->name.empty() && fs[fidx].first != fl->name)) {
                        for (std::size_t i = 0; i < fs.size(); ++i) {
                            if (fs[i].first == fl->name) { fidx = static_cast<std::uint32_t>(i); break; }
                        }
                    }
                    if (fidx < fs.size()) cur = fs[fidx].second;
                }
            } else if (const auto* te = std::get_if<ir::MirProjTupleElem>(&pr)) {
                if (in_downcast && downcast_em) {
                    auto pts = const_cast<LlvmEmitter*>(this)->concrete_variant_payloads(*downcast_em, downcast_enum_ty, last_downcast_vidx);
                    if (te->idx < pts.size()) cur = pts[te->idx];
                    in_downcast = false;
                } else {
                    cur = unwrap_borrows(cur);
                    const auto& td = tt_.get(cur);
                    if (td.kind == frontend::TypeKind::Tuple && te->idx < td.param_types.size()) {
                        cur = resolve_type(td.param_types[te->idx]);
                    }
                }
            } else if (std::holds_alternative<ir::MirProjIndex>(pr)) {
                cur = unwrap_borrows(cur);
                const auto& td = tt_.get(cur);
                if (is_json_value_type(cur)) {
                    // stays json.Value
                } else if (is_col_map_type(cur) || is_col_sorted_map_type(cur)) {
                    cur = col_arg1(cur);
                } else if (is_col_deque_type(cur)) {
                    cur = col_arg0(cur);
                } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView ||
                           td.kind == frontend::TypeKind::Array) {
                    cur = resolve_type(td.elem_type);
                }
            }
        }
        return resolve_type(cur);
    }

    auto emit_place_ptr(const ir::MirPlace& pl, const ir::IrSpan& span, bool is_lvalue = false) -> std::string {
        std::string cur_ptr;
        frontend::TypeId cur_ty = frontend::TypeId::Unknown();
        bool in_cenv = false;
        std::uint32_t cenv_id = ir::kInvalidId;
        if (pl.global_sym != ir::kInvalidId) {
            cur_ptr = global_ir_name(pl.global_sym);
            for (const auto& g : mir_.globals) {
                if (g.sym == pl.global_sym) { cur_ty = resolve_type(g.type); break; }
            }
        } else {
            const auto& li = cur_locals_.at(pl.base);
            cur_ptr = li.alloca_name;
            cur_ty = li.type;
            if (li.is_closure_env) {
                in_cenv = true;
                cenv_id = li.closure_env_id;
            }
        }
        std::string dbg = dbg_suffix(span);
        bool in_downcast = false;
        std::uint32_t dc_vidx = 0;
        const ir::MirEnumMeta* dc_em = nullptr;
        frontend::TypeId dc_enum_ty{};
        for (const auto& pr : pl.projections) {
            if (std::holds_alternative<ir::MirProjDeref>(pr)) {
                if (in_cenv) continue;
                cur_ty = unwrap_borrows(cur_ty);
                auto k = tt_.get(cur_ty).kind;
                if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                    k == frontend::TypeKind::RawPtr || k == frontend::TypeKind::MutPtr) {
                    std::string r = fresh_reg("deref");
                    fn_body_ << std::format("  {} = load ptr, ptr {}{}\n", r, cur_ptr, dbg);
                    if (k == frontend::TypeKind::Shared) {
                        frontend::TypeId el_t = resolve_type(tt_.get(cur_ty).elem_type);
                        std::string vp = fresh_reg("shval");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1{}\n",
                                                vp, shared_box_ll_type(el_t), r, dbg);
                        cur_ptr = vp;
                        cur_ty = el_t;
                    } else {
                        cur_ptr = r;
                        cur_ty = resolve_type(tt_.get(cur_ty).elem_type);
                    }
                }
            } else if (const auto* dc = std::get_if<ir::MirProjDowncast>(&pr)) {
                dc_em = find_enum_meta(cur_ty);
                dc_enum_ty = cur_ty;
                dc_vidx = dc->variant_idx;
                in_downcast = (dc_em != nullptr);
            } else if (const auto* fl = std::get_if<ir::MirProjField>(&pr)) {
                if (in_cenv && cenv_id < mir_.closure_envs.size()) {
                    const auto& ce = mir_.closure_envs[cenv_id];
                    std::size_t fidx = fl->idx;
                    if (fidx >= ce.fields.size() || (!fl->name.empty() && ce.fields[fidx].name != fl->name)) {
                        for (std::size_t i = 0; i < ce.fields.size(); ++i) {
                            if (ce.fields[i].name == fl->name) { fidx = i; break; }
                        }
                    }
                    std::string ec = std::format("%cenv.{}", ce.id);
                    std::string fp = fresh_reg("cfld");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}{}\n",
                                            fp, ec, cur_ptr, fidx + 1, dbg);
                    if (fidx < ce.fields.size()) {
                        cur_ty = resolve_type(ce.fields[fidx].type);
                        if (ce.fields[fidx].is_mut_ref) {
                            std::string rp = fresh_reg("cref");
                            fn_body_ << std::format("  {} = load ptr, ptr {}{}\n", rp, fp, dbg);
                            cur_ptr = rp;
                        } else {
                            cur_ptr = fp;
                        }
                    } else {
                        cur_ptr = fp;
                    }
                    in_cenv = false;
                } else if (in_downcast && dc_em) {
                    std::string enum_ll = llvm_type(dc_enum_ty);
                    std::string pay_ptr = fresh_reg("epay");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1{}\n",
                                            pay_ptr, enum_ll, cur_ptr, dbg);
                    std::string pay_ll = variant_payload_ll_type(*dc_em, dc_enum_ty, dc_vidx);
                    std::string fp = fresh_reg("epf");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}{}\n",
                                            fp, pay_ll, pay_ptr, fl->idx, dbg);
                    auto pts = concrete_variant_payloads(*dc_em, dc_enum_ty, dc_vidx);
                    cur_ty = (fl->idx < pts.size()) ? pts[fl->idx] : frontend::TypeId::Unknown();
                    cur_ptr = fp;
                    in_downcast = false;
                } else {
                    cur_ty = unwrap_borrows(cur_ty);
                    while (tt_.get(cur_ty).kind == frontend::TypeKind::Own || tt_.get(cur_ty).kind == frontend::TypeKind::Shared) {
                        bool is_sh = (tt_.get(cur_ty).kind == frontend::TypeKind::Shared);
                        frontend::TypeId el_t = resolve_type(tt_.get(cur_ty).elem_type);
                        std::string r = fresh_reg(is_sh ? "shderef" : "oderef");
                        fn_body_ << std::format("  {} = load ptr, ptr {}{}\n", r, cur_ptr, dbg);
                        if (is_sh) {
                            std::string vp = fresh_reg("shval");
                            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1{}\n",
                                                    vp, shared_box_ll_type(el_t), r, dbg);
                            cur_ptr = vp;
                        } else {
                            cur_ptr = r;
                        }
                        cur_ty = el_t;
                    }
                    if (is_sync_mutex_guard_type(cur_ty) && fl->name == "value") {
                        extern_c_decls_.try_emplace("cfire_mutex_box_data", "declare ptr @cfire_mutex_box_data(ptr)");
                        std::string bp = fresh_reg("mgbox");
                        std::string dp = fresh_reg("mgdat");
                        fn_body_ << std::format("  {} = load ptr, ptr {}{}\n  {} = call ptr @cfire_mutex_box_data(ptr {}){}\n",
                                                bp, cur_ptr, dbg, dp, bp, dbg);
                        cur_ptr = dp;
                        cur_ty = sync_generic_arg(cur_ty);
                        continue;
                    }
                    if (is_map_entry_type(cur_ty)) {
                        std::uint32_t fi = (fl->name == "key" || (fl->name.empty() && fl->idx == 0)) ? 0u : 1u;
                        std::string ell = llvm_type(cur_ty);
                        std::string fp = fresh_reg("mef");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}{}\n", fp, ell, cur_ptr, fi, dbg);
                        cur_ptr = fp;
                        cur_ty = (fi == 0u) ? col_arg0(cur_ty) : col_arg1(cur_ty);
                        continue;
                    }
                    const auto& fs = concrete_struct_fields(cur_ty);
                    std::uint32_t fidx = fl->idx;
                    if (fidx >= fs.size() || (!fl->name.empty() && fs[fidx].first != fl->name)) {
                        for (std::size_t i = 0; i < fs.size(); ++i) {
                            if (fs[i].first == fl->name) { fidx = static_cast<std::uint32_t>(i); break; }
                        }
                    }
                    std::string st_ll = llvm_type(cur_ty);
                    std::string fp = fresh_reg("fld");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}{}\n",
                                            fp, st_ll, cur_ptr, fidx, dbg);
                    cur_ptr = fp;
                    cur_ty = (fidx < fs.size()) ? fs[fidx].second : frontend::TypeId::Unknown();
                }
            } else if (const auto* te = std::get_if<ir::MirProjTupleElem>(&pr)) {
                if (in_downcast && dc_em) {
                    std::string enum_ll = llvm_type(dc_enum_ty);
                    std::string pay_ptr = fresh_reg("epay");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1{}\n",
                                            pay_ptr, enum_ll, cur_ptr, dbg);
                    std::string pay_ll = variant_payload_ll_type(*dc_em, dc_enum_ty, dc_vidx);
                    std::string fp = fresh_reg("ept");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}{}\n",
                                            fp, pay_ll, pay_ptr, te->idx, dbg);
                    auto pts = concrete_variant_payloads(*dc_em, dc_enum_ty, dc_vidx);
                    cur_ty = (te->idx < pts.size()) ? pts[te->idx] : frontend::TypeId::Unknown();
                    cur_ptr = fp;
                    in_downcast = false;
                } else {
                    cur_ty = unwrap_borrows(cur_ty);
                    std::string tt_ll = llvm_type(cur_ty);
                    std::string fp = fresh_reg("tup");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}{}\n",
                                            fp, tt_ll, cur_ptr, te->idx, dbg);
                    cur_ptr = fp;
                    const auto& td = tt_.get(cur_ty);
                    if (te->idx < td.param_types.size()) cur_ty = resolve_type(td.param_types[te->idx]);
                }
            } else if (const auto* ix = std::get_if<ir::MirProjIndex>(&pr)) {
                cur_ty = unwrap_borrows(cur_ty);
                const auto& td = tt_.get(cur_ty);
                if (is_json_value_type(cur_ty)) {
                    std::string jv = fresh_reg("jvix");
                    fn_body_ << std::format("  {} = load ptr, ptr {}{}\n", jv, cur_ptr, dbg);
                    const auto& ili = cur_locals_.at(ix->index_local);
                    std::string res_p;
                    if (is_any_str_type(ili.type)) {
                        auto [kp, kl] = str_data_and_len(ir::MirOpCopy{ix->index_local}, span);
                        extern_c_decls_.try_emplace("cfire_ll_json_index_key_borrowed",
                            std::format("declare ptr @cfire_ll_json_index_key_borrowed(ptr, ptr, {})", size_ty_));
                        res_p = fresh_reg("jxk");
                        fn_body_ << std::format("  {} = call ptr @cfire_ll_json_index_key_borrowed(ptr {}, ptr {}, {} {}){}\n",
                                                res_p, jv, kp, size_ty_, kl, dbg);
                    } else {
                        std::string idx64 = load_local_as_i64(ix->index_local, span);
                        std::string idxs = idx64;
                        if (ptr_bits_ == 32) {
                            idxs = fresh_reg("ji32");
                            fn_body_ << std::format("  {} = trunc i64 {} to i32\n", idxs, idx64);
                        }
                        extern_c_decls_.try_emplace("cfire_ll_json_index_at_borrowed",
                            std::format("declare ptr @cfire_ll_json_index_at_borrowed(ptr, {})", size_ty_));
                        res_p = fresh_reg("jxa");
                        fn_body_ << std::format("  {} = call ptr @cfire_ll_json_index_at_borrowed(ptr {}, {} {}){}\n",
                                                res_p, jv, size_ty_, idxs, dbg);
                    }
                    std::string slot = fresh_reg("jxsl");
                    fn_body_ << std::format("  {} = alloca ptr\n  store ptr {}, ptr {}\n", slot, res_p, slot);
                    cur_ptr = slot;
                    continue;
                }
                if (is_col_map_type(cur_ty) || is_col_sorted_map_type(cur_ty)) {
                    const bool is_sorted = is_col_sorted_map_type(cur_ty);
                    frontend::TypeId kt = col_arg0(cur_ty);
                    frontend::TypeId vt = col_arg1(cur_ty);
                    std::string kll = llvm_type(kt);
                    std::string mv = fresh_reg("mvix");
                    fn_body_ << std::format("  {} = load ptr, ptr {}{}\n", mv, cur_ptr, dbg);
                    std::string kv = emit_operand(ir::MirOpCopy{ix->index_local}, kt, span);
                    std::string kp = fresh_reg("mkp");
                    fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", kp, kll, kll, kv, kp);
                    if (is_lvalue || ix->is_mut_access) {
                        std::string fn_nm = is_sorted ? "cfire_col_sorted_map_get_or_insert_mut" : "cfire_col_map_get_or_insert_mut";
                        extern_c_decls_.try_emplace(fn_nm, std::format("declare ptr @{}(ptr, ptr)", fn_nm));
                        std::string vp = fresh_reg("mvpm");
                        fn_body_ << std::format("  {} = call ptr @{}(ptr {}, ptr {}){}\n", vp, fn_nm, mv, kp, dbg);
                        cur_ptr = vp;
                    } else {
                        std::string fn_nm = is_sorted ? "cfire_col_sorted_map_get_ptr" : "cfire_col_map_get_ptr";
                        extern_c_decls_.try_emplace(fn_nm, std::format("declare ptr @{}(ptr, ptr)", fn_nm));
                        std::string vp = fresh_reg("mvp");
                        std::string ok = fresh_reg("mvok");
                        std::string l_ok = fresh_lbl("mok"), l_tr = fresh_lbl("mtrap");
                        fn_body_ << std::format("  {} = call ptr @{}(ptr {}, ptr {}){}\n", vp, fn_nm, mv, kp, dbg);
                        fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n", ok, vp, ok, l_ok, l_tr, l_tr);
                        fn_body_ << std::format("  call void @cfire_ll_panic_at(ptr {}, ptr {}, i32 {}){}\n  unreachable\n{}:\n",
                                                intern_str("map key not found"), intern_str(span.source_path), span.line, dbg, l_ok);
                        cur_ptr = vp;
                    }
                    cur_ty = vt;
                    continue;
                }
                if (is_col_deque_type(cur_ty)) {
                    frontend::TypeId el_t = col_arg0(cur_ty);
                    std::string idx64 = load_local_as_i64(ix->index_local, span);
                    std::string dq = fresh_reg("dqix");
                    extern_c_decls_.try_emplace("cfire_col_deque_length", "declare i64 @cfire_col_deque_length(ptr)");
                    extern_c_decls_.try_emplace("cfire_col_deque_at_ptr", std::format("declare ptr @cfire_col_deque_at_ptr(ptr, {})", size_ty_));
                    std::string len64 = fresh_reg("dql");
                    std::string neg = fresh_reg("dqn"), hi = fresh_reg("dqh"), oob = fresh_reg("dqo");
                    std::string l_ok = fresh_lbl("dqok"), l_tr = fresh_lbl("dqtrap");
                    fn_body_ << std::format("  {} = load ptr, ptr {}{}\n  {} = call i64 @cfire_col_deque_length(ptr {})\n", dq, cur_ptr, dbg, len64, dq);
                    fn_body_ << std::format("  {} = icmp slt i64 {}, 0\n  {} = icmp sge i64 {}, {}\n  {} = or i1 {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                            neg, idx64, hi, idx64, len64, oob, neg, hi, oob, l_tr, l_ok, l_tr);
                    fn_body_ << std::format("  call void @cfire_ll_panic_at(ptr {}, ptr {}, i32 {}){}\n  unreachable\n{}:\n",
                                            intern_str("index out of bounds"), intern_str(span.source_path), span.line, dbg, l_ok);
                    std::string idxs = idx64;
                    if (ptr_bits_ == 32) {
                        idxs = fresh_reg("dqi32");
                        fn_body_ << std::format("  {} = trunc i64 {} to i32\n", idxs, idx64);
                    }
                    std::string ep = fresh_reg("dqep");
                    fn_body_ << std::format("  {} = call ptr @cfire_col_deque_at_ptr(ptr {}, {} {}){}\n", ep, dq, size_ty_, idxs, dbg);
                    cur_ptr = ep;
                    cur_ty = el_t;
                    continue;
                }
                std::string idx_val = load_local_as_i64(ix->index_local, span);
                if (td.kind == frontend::TypeKind::Array) {
                    std::string arr_ll = llvm_type(cur_ty);
                    // Bounds check array index
                    std::string oob_neg = fresh_reg("aneg");
                    std::string oob_hi = fresh_reg("ahi");
                    std::string oob = fresh_reg("aoob");
                    std::string l_ok = fresh_lbl("aok");
                    std::string l_trap = fresh_lbl("atrap");
                    fn_body_ << std::format("  {} = icmp slt i64 {}, 0\n", oob_neg, idx_val);
                    fn_body_ << std::format("  {} = icmp sge i64 {}, {}\n", oob_hi, idx_val, std::max<std::size_t>(1, td.array_len));
                    fn_body_ << std::format("  {} = or i1 {}, {}\n", oob, oob_neg, oob_hi);
                    fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n", oob, l_trap, l_ok);
                    fn_body_ << std::format("{}:\n", l_trap);
                    fn_body_ << std::format("  call void @cfire_ll_panic_at(ptr {}, ptr {}, i32 {}){}\n  unreachable\n",
                                            intern_str("index out of bounds"), intern_str(span.source_path), span.line, dbg);
                    fn_body_ << std::format("{}:\n", l_ok);
                    std::string ep = fresh_reg("aelem");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i64 {}{}\n",
                                            ep, arr_ll, cur_ptr, idx_val, dbg);
                    cur_ptr = ep;
                    cur_ty = resolve_type(td.elem_type);
                } else {
                    frontend::TypeId el_t = resolve_type(td.elem_type);
                    auto [esz, _ea] = type_size_align(el_t);
                    std::string ep = fresh_reg("velem");
                    fn_body_ << std::format("  {} = call ptr @cfire_ll_vec_elem_ptr(ptr {}, {} {}, i64 {}, ptr {}, i32 {}){}\n",
                                            ep, cur_ptr, size_ty_, esz, idx_val, intern_str(span.source_path), span.line, dbg);
                    cur_ptr = ep;
                    cur_ty = el_t;
                }
            }
        }
        return cur_ptr;
    }

    auto load_local_as_i64(ir::LocalId lid, const ir::IrSpan& span) -> std::string {
        const auto& li = cur_locals_.at(lid);
        std::string val = fresh_reg("li");
        fn_body_ << std::format("  {} = load {}, ptr {}{}\n", val, li.ll_type, li.alloca_name, dbg_suffix(span));
        return coerce_to_i64(val, li.type);
    }

    auto coerce_to_i64(const std::string& val, frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        const auto k = tt_.get(t).kind;
        if (k == frontend::TypeKind::Int64 || k == frontend::TypeKind::Uint64) return val;
        if ((k == frontend::TypeKind::Isize || k == frontend::TypeKind::Usize) && ptr_bits_ == 64) return val;
        std::string ll = llvm_type(t);
        if (ll == "i64") return val;
        std::string r = fresh_reg("ext");
        if (is_signed_int_kind(k)) {
            fn_body_ << std::format("  {} = sext {} {} to i64\n", r, ll, val);
        } else {
            fn_body_ << std::format("  {} = zext {} {} to i64\n", r, ll, val);
        }
        return r;
    }

    auto coerce_val(const std::string& val, frontend::TypeId from_t, frontend::TypeId to_t, const ir::IrSpan& span) -> std::string {
        from_t = resolve_type(from_t);
        to_t = resolve_type(to_t);
        std::string fll = llvm_type(from_t);
        std::string tll = llvm_type(to_t);
        if (fll == tll) return val;
        if (tll == "void") return val;

        // str <-> Borrow(Str)
        if (fll == "%cfire.str" && tll == "%cfire.str_view") {
            std::string p = fresh_reg("sp");
            std::string l = fresh_reg("sl");
            std::string v0 = fresh_reg("sv");
            std::string v1 = fresh_reg("sv");
            fn_body_ << std::format("  {} = extractvalue %cfire.str {}, 0\n", p, val);
            fn_body_ << std::format("  {} = extractvalue %cfire.str {}, 1\n", l, val);
            fn_body_ << std::format("  {} = insertvalue %cfire.str_view zeroinitializer, ptr {}, 0\n", v0, p);
            fn_body_ << std::format("  {} = insertvalue %cfire.str_view {}, {} {}, 1\n", v1, v0, size_ty_, l);
            return v1;
        }
        if (fll == "%cfire.str_view" && tll == "%cfire.str") {
            std::string vp = fresh_reg("svp");
            std::string out = fresh_reg("sto");
            fn_body_ << std::format("  {} = alloca %cfire.str_view\n", vp);
            fn_body_ << std::format("  store %cfire.str_view {}, ptr {}\n", val, vp);
            fn_body_ << std::format("  {} = alloca %cfire.str\n", out);
            fn_body_ << std::format("  call void @cfire_ll_str_from_view(ptr {}, ptr {}){}\n", vp, out, dbg_suffix(span));
            std::string res = fresh_reg("st");
            fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", res, out);
            return res;
        }
        // str / str_view -> []byte (`%cfire.vec`)
        if ((fll == "%cfire.str" || fll == "%cfire.str_view") && tll == "%cfire.vec") {
            std::string p = fresh_reg("sbp");
            std::string l = fresh_reg("sbl");
            std::string v0 = fresh_reg("sbv");
            std::string v1 = fresh_reg("sbv");
            fn_body_ << std::format("  {} = extractvalue {} {}, 0\n", p, fll, val);
            fn_body_ << std::format("  {} = extractvalue {} {}, 1\n", l, fll, val);
            fn_body_ << std::format("  {} = insertvalue %cfire.vec zeroinitializer, ptr {}, 0\n", v0, p);
            fn_body_ << std::format("  {} = insertvalue %cfire.vec {}, {} {}, 1\n", v1, v0, size_ty_, l);
            return v1;
        }

        const auto fk = tt_.get(from_t).kind;
        const auto tk = tt_.get(to_t).kind;
        // Int -> Int
        if ((is_int_kind(fk) || fk == frontend::TypeKind::Bool) && (is_int_kind(tk) || tk == frontend::TypeKind::Bool)) {
            if (fll == tll) return val;
            if (tk == frontend::TypeKind::Bool) {
                std::string r = fresh_reg("tb");
                fn_body_ << std::format("  {} = icmp ne {} {}, 0\n", r, fll, val);
                return r;
            }
            unsigned fb = int_bits(fk, ptr_bits_);
            unsigned tb = int_bits(tk, ptr_bits_);
            std::string r = fresh_reg("ic");
            if (tb > fb) {
                fn_body_ << std::format("  {} = {} {} {} to {}\n", r, is_signed_int_kind(fk) ? "sext" : "zext", fll, val, tll);
            } else if (tb < fb) {
                fn_body_ << std::format("  {} = trunc {} {} to {}\n", r, fll, val, tll);
            } else {
                return val;
            }
            return r;
        }
        // Int -> Float
        if (is_int_kind(fk) && is_float_kind(tk)) {
            std::string r = fresh_reg("if");
            fn_body_ << std::format("  {} = {} {} {} to {}\n", r, is_signed_int_kind(fk) ? "sitofp" : "uitofp", fll, val, tll);
            return r;
        }
        // Float -> Int
        if (is_float_kind(fk) && is_int_kind(tk)) {
            std::string r = fresh_reg("fi");
            fn_body_ << std::format("  {} = {} {} {} to {}\n", r, is_signed_int_kind(tk) ? "fptosi" : "fptoui", fll, val, tll);
            return r;
        }
        // Float -> Float
        if (is_float_kind(fk) && is_float_kind(tk)) {
            std::string r = fresh_reg("ff");
            fn_body_ << std::format("  {} = {} {} {} to {}\n", r, (tk == frontend::TypeKind::Float64) ? "fpext" : "fptrunc", fll, val, tll);
            return r;
        }
        // Plain enum <-> int
        if (is_plain_enum_type(from_t) && is_int_kind(tk)) {
            return coerce_val(val, frontend::TypeId::Int32(), to_t, span);
        }
        if (is_int_kind(fk) && is_plain_enum_type(to_t)) {
            return coerce_val(val, from_t, frontend::TypeId::Int32(), span);
        }
        // Fallback for `none` -> Optional
        if (tk == frontend::TypeKind::Optional) {
            if (fll == "i64" && val == "zeroinitializer") return "zeroinitializer";
            if (val == "zeroinitializer") return "zeroinitializer";
            frontend::TypeId el_t = resolve_type(tt_.get(to_t).elem_type);
            std::string ell = llvm_type(el_t);
            std::string cv = (fll == ell) ? val : coerce_val(val, from_t, el_t, span);
            std::string o0 = fresh_reg("some");
            std::string o1 = fresh_reg("some");
            fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i8 1, 0\n", o0, tll);
            fn_body_ << std::format("  {} = insertvalue {} {}, {} {}, 1\n", o1, tll, o0, ell, cv);
            return o1;
        }
        // Wrap Error -> Fallible (`Err(e)`) or value -> Fallible (`Ok(v)`)
        if (tk == frontend::TypeKind::Fallible) {
            bool has_val = tt_.get(to_t).elem_type.is_valid() && tt_.get(tt_.get(to_t).elem_type).kind != frontend::TypeKind::Void;
            if (is_error_type(from_t)) {
                unsigned eidx = has_val ? 2u : 1u;
                std::string er = fresh_reg("errw");
                fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, %cfire.error {}, {}\n", er, tll, val, eidx);
                return er;
            }
            if (has_val) {
                frontend::TypeId el_t = resolve_type(tt_.get(to_t).elem_type);
                std::string ell = llvm_type(el_t);
                std::string cv = (fll == ell) ? val : coerce_val(val, from_t, el_t, span);
                std::string o0 = fresh_reg("okw");
                std::string o1 = fresh_reg("okw");
                fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i8 1, 0\n", o0, tll);
                fn_body_ << std::format("  {} = insertvalue {} {}, {} {}, 1\n", o1, tll, o0, ell, cv);
                return o1;
            }
        }
        // Tuple element-by-element coercion (e.g. `(bool, i64)` literal -> `(bool, i32)` return)
        if (fk == frontend::TypeKind::Tuple && tk == frontend::TypeKind::Tuple) {
            const auto& ftd = tt_.get(from_t);
            const auto& ttd = tt_.get(to_t);
            if (ftd.param_types.size() == ttd.param_types.size()) {
                std::string acc = "zeroinitializer";
                for (std::size_t i = 0; i < ftd.param_types.size(); ++i) {
                    std::string fe = fresh_reg("te");
                    std::string fell = llvm_type(ftd.param_types[i]);
                    fn_body_ << std::format("  {} = extractvalue {} {}, {}\n", fe, fll, val, i);
                    std::string ce = coerce_val(fe, ftd.param_types[i], ttd.param_types[i], span);
                    std::string tell = llvm_type(ttd.param_types[i]);
                    std::string nxt = fresh_reg("ti");
                    fn_body_ << std::format("  {} = insertvalue {} {}, {} {}, {}\n", nxt, tll, acc, tell, ce, i);
                    acc = nxt;
                }
                return acc;
            }
        }
        // Untyped `i64` default slot -> plain enum / narrower int (`i32`/`i16`/`i8`)
        if (fll == "i64" && (tll == "i32" || tll == "i16" || tll == "i8")) {
            std::string r = fresh_reg("etr");
            fn_body_ << std::format("  {} = trunc i64 {} to {}\n", r, val, tll);
            return r;
        }
        // Plain enum / integer -> untyped `i64` default slot
        if (tll == "i64" && (fll == "i32" || fll == "i16" || fll == "i8" || fll == "i1")) {
            std::string r = fresh_reg("ext");
            bool zext = (fll == "i1") || (!is_plain_enum_type(from_t) && is_int_kind(fk) && !is_signed_int_kind(fk));
            fn_body_ << std::format("  {} = {} {} {} to i64\n", r, zext ? "zext" : "sext", fll, val);
            return r;
        }
        return val;
    }

    // Emit an operand producing a value of `expected_ty` (if valid).
    auto emit_operand(const ir::MirOperand& op, frontend::TypeId expected_ty, const ir::IrSpan& span) -> std::string {
        std::string dbg = dbg_suffix(span);
        return std::visit([&](const auto& o) -> std::string {
            using T = std::decay_t<decltype(o)>;
            if constexpr (std::is_same_v<T, ir::MirConstInt>) {
                std::string tll = expected_ty.is_valid() ? llvm_type(expected_ty) : "i64";
                std::int64_t v = parse_int_literal(o.value);
                if (tll == "{ i8, %cfire.error }") {
                    std::string r = fresh_reg("okv");
                    fn_body_ << std::format("  {} = insertvalue {{ i8, %cfire.error }} zeroinitializer, i8 1, 0\n", r);
                    return r;
                }
                if (expected_ty.is_valid() && tt_.get(resolve_type(expected_ty)).kind == frontend::TypeKind::Optional) {
                    frontend::TypeId inner = tt_.unwrap_optional(resolve_type(expected_ty));
                    std::string ill = llvm_type(inner);
                    std::string iv = (ill == "float" || ill == "double") ? format_llvm_float(o.value, ill == "float")
                        : (ill == "i1") ? (v != 0 ? "true" : "false") : std::to_string(v);
                    std::string o0 = fresh_reg("op0");
                    std::string o1 = fresh_reg("op1");
                    fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i8 1, 0\n  {} = insertvalue {} {}, {} {}, 1\n",
                                            o0, tll, o1, tll, o0, ill, iv);
                    return o1;
                }
                if (tll == "float" || tll == "double") {
                    return format_llvm_float(o.value, tll == "float");
                }
                if (tll == "i1") return v != 0 ? "true" : "false";
                return std::to_string(v);
            } else if constexpr (std::is_same_v<T, ir::MirConstFloat>) {
                std::string tll = expected_ty.is_valid() ? llvm_type(expected_ty) : "double";
                return format_llvm_float(o.value, tll == "float");
            } else if constexpr (std::is_same_v<T, ir::MirConstBool>) {
                return o.value ? "true" : "false";
            } else if constexpr (std::is_same_v<T, ir::MirConstChar>) {
                return std::to_string(parse_char_literal_cp(o.value));
            } else if constexpr (std::is_same_v<T, ir::MirConstByte>) {
                return std::to_string(parse_char_literal_cp(o.value) & 0xFFu);
            } else if constexpr (std::is_same_v<T, ir::MirConstStr>) {
                std::string dec = decode_cfire_str_ll(o.value, o.is_raw);
                std::string g = intern_str(dec);
                if (expected_ty.is_valid() && is_str_view_type(expected_ty)) {
                    std::string v0 = fresh_reg("sv");
                    std::string v1 = fresh_reg("sv");
                    fn_body_ << std::format("  {} = insertvalue %cfire.str_view zeroinitializer, ptr {}, 0\n", v0, g);
                    fn_body_ << std::format("  {} = insertvalue %cfire.str_view {}, {} {}, 1\n", v1, v0, size_ty_, dec.size());
                    return v1;
                }
                if (expected_ty.is_valid() && is_slice_like_type(expected_ty)) {
                    std::string v0 = fresh_reg("bv");
                    std::string v1 = fresh_reg("bv");
                    fn_body_ << std::format("  {} = insertvalue %cfire.vec zeroinitializer, ptr {}, 0\n", v0, g);
                    fn_body_ << std::format("  {} = insertvalue %cfire.vec {}, {} {}, 1\n", v1, v0, size_ty_, dec.size());
                    return v1;
                }
                std::string tmp = fresh_reg("slit");
                fn_body_ << std::format("  {} = alloca %cfire.str\n", tmp);
                fn_body_ << std::format("  call void @cfire_ll_str_from_lit(ptr {}, {} {}, ptr {}){}\n",
                                        g, size_ty_, dec.size(), tmp, dbg);
                std::string res = fresh_reg("sval");
                fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", res, tmp);
                if (expected_ty.is_valid() && tt_.get(resolve_type(expected_ty)).kind == frontend::TypeKind::Optional) {
                    std::string oll = llvm_type(expected_ty);
                    std::string o0 = fresh_reg("op0");
                    std::string o1 = fresh_reg("op1");
                    fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i8 1, 0\n  {} = insertvalue {} {}, %cfire.str {}, 1\n",
                                            o0, oll, o1, oll, o0, res);
                    return o1;
                }
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirConstNone>) {
                return "zeroinitializer";
            } else if constexpr (std::is_same_v<T, ir::MirOpCopy> || std::is_same_v<T, ir::MirOpMove> ||
                               std::is_same_v<T, ir::MirOpBorrow>) {
                const auto& li = cur_locals_.at(o.local);
                std::string r = fresh_reg("ld");
                fn_body_ << std::format("  {} = load {}, ptr {}{}\n", r, li.ll_type, li.alloca_name, dbg);
                if constexpr (std::is_same_v<T, ir::MirOpCopy>) {
                    if (li.ll_type == "%cfire.str") {
                        std::string srcp = fresh_reg("scp");
                        std::string dstp = fresh_reg("dcp");
                        fn_body_ << std::format("  {} = alloca %cfire.str\n", srcp);
                        fn_body_ << std::format("  store %cfire.str {}, ptr {}\n", r, srcp);
                        fn_body_ << std::format("  {} = alloca %cfire.str\n", dstp);
                        fn_body_ << std::format("  call void @cfire_ll_str_clone(ptr {}, ptr {}){}\n", srcp, dstp, dbg);
                        r = fresh_reg("sck");
                        fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", r, dstp);
                    } else if (li.ll_type == "%cfire.error") {
                        std::string srcp = fresh_reg("ecp");
                        std::string dstp = fresh_reg("edp");
                        fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n", srcp, r, srcp);
                        fn_body_ << std::format("  {} = alloca %cfire.error\n  call void @cfire_ll_error_clone(ptr {}, ptr {}){}\n", dstp, srcp, dstp, dbg);
                        r = fresh_reg("eck");
                        fn_body_ << std::format("  {} = load %cfire.error, ptr {}\n", r, dstp);
                    } else if (li.ll_type == "%cfire.vec" && is_slice_like_type(li.type) && !type_needs_drop(elem_type_of_seq(li.type))) {
                        frontend::TypeId el_t = elem_type_of_seq(li.type);
                        auto [esz, ea] = type_size_align(el_t);
                        std::string srcp = fresh_reg("vcp");
                        std::string dstp = fresh_reg("vdp");
                        fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n", srcp, r, srcp);
                        fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void @cfire_ll_vec_clone_raw(ptr {}, {} {}, {} {}, ptr {}){}\n",
                                                dstp, srcp, size_ty_, esz, size_ty_, ea, dstp, dbg);
                        r = fresh_reg("vck");
                        fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n", r, dstp);
                    } else if (li.ll_type == "%cfire.closure") {
                        std::string ctx = fresh_reg("cctx");
                        std::string drp = fresh_reg("cdrp");
                        std::string has_d = fresh_reg("chd");
                        std::string l_ret = fresh_lbl("cl.ret");
                        std::string l_done = fresh_lbl("cl.dn");
                        fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n", ctx, r);
                        fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 2\n", drp, r);
                        fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_arc_retain(ptr {})\n  br label %{}\n{}:\n",
                                                has_d, drp, has_d, l_ret, l_done, l_ret, ctx, l_done, l_done);
                    } else if (is_async_task_type(li.type)) {
                        std::string nn = fresh_reg("tnn");
                        std::string l_ret = fresh_lbl("tk.ret");
                        std::string l_done = fresh_lbl("tk.dn");
                        extern_c_decls_.try_emplace("cfire_async_task_retain", "declare void @cfire_async_task_retain(ptr)");
                        fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_async_task_retain(ptr {})\n  br label %{}\n{}:\n",
                                                nn, r, nn, l_ret, l_done, l_ret, r, l_done, l_done);
                    } else if (is_handle_with_clone_ret(li.type)) {
                        r = emit_col_or_json_clone_val(r, li.type);
                    } else if (tt_.get(resolve_type(li.type)).kind == frontend::TypeKind::Shared || is_sync_handle_type(li.type)) {
                        if (is_sync_mutex_guard_type(li.type)) r = "null";
                        else emit_retain_handle_val(r, li.type);
                    } else if (is_move_only_or_own_type(li.type)) {
                        if (cur_fn_ && o.local < cur_fn_->locals.size() && !cur_fn_->locals[o.local].is_param) {
                            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", li.ll_type, li.alloca_name);
                        }
                    } else if (type_needs_drop(li.type) && tt_.get(resolve_type(li.type)).kind != frontend::TypeKind::Own) {
                        std::string ch = ensure_clone_helper(li.type);
                        std::string srcp = fresh_reg("ccp"), dstp = fresh_reg("cdp");
                        fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n  call void {}(ptr {}, ptr {})\n",
                                                srcp, li.ll_type, li.ll_type, r, srcp, dstp, li.ll_type, li.ll_type, dstp, ch, srcp, dstp);
                        r = fresh_reg("cck");
                        fn_body_ << std::format("  {} = load {}, ptr {}\n", r, li.ll_type, dstp);
                    }
                }
                if (expected_ty.is_valid()) {
                    r = coerce_val(r, li.type, expected_ty, span);
                }
                return r;
            } else if constexpr (std::is_same_v<T, ir::MirOpMutBorrow>) {
                const auto& li = cur_locals_.at(o.local);
                return li.alloca_name;
            } else if constexpr (std::is_same_v<T, ir::MirOpPlaceRead>) {
                frontend::TypeId pt = place_type(o.place);
                std::string ll = llvm_type(pt);
                if (ll == "void") ll = "i8";
                std::string ptr = emit_place_ptr(o.place, span);
                std::string r = fresh_reg("pr");
                fn_body_ << std::format("  {} = load {}, ptr {}{}\n", r, ll, ptr, dbg);
                if (!o.is_move && ll == "%cfire.str") {
                    std::string srcp = fresh_reg("scp");
                    std::string dstp = fresh_reg("dcp");
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str {}, ptr {}\n", srcp, r, srcp);
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_clone(ptr {}, ptr {}){}\n", dstp, srcp, dstp, dbg);
                    r = fresh_reg("sck");
                    fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", r, dstp);
                } else if (!o.is_move && ll == "%cfire.vec" && is_slice_like_type(pt) && !type_needs_drop(elem_type_of_seq(pt))) {
                    frontend::TypeId el_t = elem_type_of_seq(pt);
                    auto [esz, ea] = type_size_align(el_t);
                    std::string srcp = fresh_reg("vcp");
                    std::string dstp = fresh_reg("vdp");
                    fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n", srcp, r, srcp);
                    fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void @cfire_ll_vec_clone_raw(ptr {}, {} {}, {} {}, ptr {}){}\n",
                                            dstp, srcp, size_ty_, esz, size_ty_, ea, dstp, dbg);
                    r = fresh_reg("vck");
                    fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n", r, dstp);
                } else if (!o.is_move && ll == "%cfire.closure") {
                    std::string ctx = fresh_reg("cctx");
                    std::string drp = fresh_reg("cdrp");
                    std::string has_d = fresh_reg("chd");
                    std::string l_ret = fresh_lbl("cl.ret");
                    std::string l_done = fresh_lbl("cl.dn");
                    fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n", ctx, r);
                    fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 2\n", drp, r);
                    fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_arc_retain(ptr {})\n  br label %{}\n{}:\n",
                                            has_d, drp, has_d, l_ret, l_done, l_ret, ctx, l_done, l_done);
                } else if (!o.is_move && is_async_task_type(pt)) {
                    std::string nn = fresh_reg("tnn");
                    std::string l_ret = fresh_lbl("tk.ret");
                    std::string l_done = fresh_lbl("tk.dn");
                    extern_c_decls_.try_emplace("cfire_async_task_retain", "declare void @cfire_async_task_retain(ptr)");
                    fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_async_task_retain(ptr {})\n  br label %{}\n{}:\n",
                                            nn, r, nn, l_ret, l_done, l_ret, r, l_done, l_done);
                } else if (!o.is_move && is_handle_with_clone_ret(pt)) {
                    r = emit_col_or_json_clone_val(r, pt);
                } else if (!o.is_move && (tt_.get(resolve_type(pt)).kind == frontend::TypeKind::Shared || is_sync_handle_type(pt))) {
                    if (is_sync_mutex_guard_type(pt)) r = "null";
                    else emit_retain_handle_val(r, pt);
                } else if (!o.is_move && is_move_only_or_own_type(pt)) {
                    // Shallow read without cloning move-only / custom-drop value.
                } else if (!o.is_move && type_needs_drop(pt) && tt_.get(resolve_type(pt)).kind != frontend::TypeKind::Own) {
                    std::string ch = ensure_clone_helper(pt);
                    std::string srcp = fresh_reg("ccp"), dstp = fresh_reg("cdp");
                    fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n  call void {}(ptr {}, ptr {})\n",
                                            srcp, ll, ll, r, srcp, dstp, ll, ll, dstp, ch, srcp, dstp);
                    r = fresh_reg("cck");
                    fn_body_ << std::format("  {} = load {}, ptr {}\n", r, ll, dstp);
                } else if (o.is_move && type_needs_drop(pt)) {
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ll, ptr);
                }
                if (expected_ty.is_valid()) {
                    r = coerce_val(r, pt, expected_ty, span);
                }
                return r;
            } else if constexpr (std::is_same_v<T, ir::MirOpGlobalSym>) {
                frontend::TypeId gt = operand_type(op);
                std::string ll = llvm_type(gt);
                if (ll == "void") ll = "i8";
                std::string r = fresh_reg("gl");
                fn_body_ << std::format("  {} = load {}, ptr {}{}\n", r, ll, global_ir_name(o.sym), dbg);
                if (expected_ty.is_valid()) {
                    r = coerce_val(r, gt, expected_ty, span);
                }
                return r;
            } else if constexpr (std::is_same_v<T, ir::MirOpEnumTag>) {
                if (expected_ty.is_valid() && is_tagged_enum_type(expected_ty)) {
                    std::string ell = llvm_type(expected_ty);
                    std::string res = fresh_reg("etag");
                    fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i32 {}, 0\n", res, ell, o.variant_idx);
                    return res;
                }
                return std::to_string(o.variant_idx);
            } else {
                return "zeroinitializer";
            }
        }, op);
    }

    auto store_operand_to_str_ptr(const ir::MirOperand& op, const ir::IrSpan& span) -> std::string {
        frontend::TypeId ot = operand_type(op);
        if (is_str_view_type(ot)) {
            std::string sv = emit_operand(op, ot, span);
            std::string vp = fresh_reg("svp");
            std::string op_ = fresh_reg("stp");
            fn_body_ << std::format("  {} = alloca %cfire.str_view\n  store %cfire.str_view {}, ptr {}\n", vp, sv, vp);
            fn_body_ << std::format("  {} = alloca %cfire.str\n", op_);
            fn_body_ << std::format("  call void @cfire_ll_str_from_view(ptr {}, ptr {}){}\n", vp, op_, dbg_suffix(span));
            return op_;
        }
        std::string s = emit_operand(op, frontend::TypeId::Str(), span);
        std::string sp = fresh_reg("sp");
        fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str {}, ptr {}\n", sp, s, sp);
        return sp;
    }

    auto str_data_and_len(const ir::MirOperand& op, const ir::IrSpan& span) -> std::pair<std::string, std::string> {
        frontend::TypeId ot = operand_type(op);
        if (is_str_view_type(ot)) {
            std::string sv = emit_operand(op, ot, span);
            std::string p = fresh_reg("sp");
            std::string l = fresh_reg("sl");
            fn_body_ << std::format("  {} = extractvalue %cfire.str_view {}, 0\n", p, sv);
            fn_body_ << std::format("  {} = extractvalue %cfire.str_view {}, 1\n", l, sv);
            return {p, l};
        }
        std::string s = emit_operand(op, frontend::TypeId::Str(), span);
        std::string p = fresh_reg("sp");
        std::string l = fresh_reg("sl");
        fn_body_ << std::format("  {} = extractvalue %cfire.str {}, 0\n", p, s);
        fn_body_ << std::format("  {} = extractvalue %cfire.str {}, 1\n", l, s);
        return {p, l};
    }

    // -----------------------------------------------------------------------
    // Statements
    // -----------------------------------------------------------------------

    auto local_is_read_in_cur_fn(ir::LocalId target) const -> bool {
        if (!cur_fn_) return false;
        auto op_reads = [&](const ir::MirOperand& op) -> bool {
            if (const auto* c = std::get_if<ir::MirOpCopy>(&op)) return c->local == target;
            if (const auto* m = std::get_if<ir::MirOpMove>(&op)) return m->local == target;
            if (const auto* b = std::get_if<ir::MirOpBorrow>(&op)) return b->local == target;
            if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&op)) return mb->local == target;
            if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) return pr->place.global_sym == ir::kInvalidId && pr->place.base == target;
            return false;
        };
        auto rv_reads = [&](const ir::MirRValue& rv) -> bool {
            return std::visit([&](const auto& r) -> bool {
                using T = std::decay_t<decltype(r)>;
                if constexpr (std::is_same_v<T, ir::MirRvUse>) return op_reads(r.operand);
                else if constexpr (std::is_same_v<T, ir::MirRvMaterializeOwned>) return op_reads(r.operand);
                else if constexpr (std::is_same_v<T, ir::MirRvUnary>) return op_reads(r.operand);
                else if constexpr (std::is_same_v<T, ir::MirRvBinary>) return op_reads(r.left) || op_reads(r.right);
                else if constexpr (std::is_same_v<T, ir::MirRvCast>) return op_reads(r.operand);
                else if constexpr (std::is_same_v<T, ir::MirRvMakeStruct>) {
                    for (const auto& [_, o] : r.fields) if (op_reads(o)) return true;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeTuple>) {
                    for (const auto& o : r.elems) if (op_reads(o)) return true;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeArray>) {
                    for (const auto& o : r.elems) if (op_reads(o)) return true;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeEnum>) {
                    for (const auto& o : r.payload) if (op_reads(o)) return true;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeClosure>) {
                    for (const auto& o : r.captures) if (op_reads(o)) return true;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeContainer>) {
                    for (const auto& o : r.args) if (op_reads(o)) return true;
                } else if constexpr (std::is_same_v<T, ir::MirRvSliceRange>) {
                    if (op_reads(r.object)) return true;
                    if (r.start && op_reads(*r.start)) return true;
                    if (r.end && op_reads(*r.end)) return true;
                } else if constexpr (std::is_same_v<T, ir::MirRvLen>) return op_reads(r.object);
                else if constexpr (std::is_same_v<T, ir::MirRvIsSome>) return op_reads(r.opt);
                else if constexpr (std::is_same_v<T, ir::MirRvUnwrapSome>) return op_reads(r.opt);
                else if constexpr (std::is_same_v<T, ir::MirRvIsOk>) return op_reads(r.res);
                else if constexpr (std::is_same_v<T, ir::MirRvUnwrapOk>) return op_reads(r.res);
                else if constexpr (std::is_same_v<T, ir::MirRvUnwrapErr>) return op_reads(r.res);
                else if constexpr (std::is_same_v<T, ir::MirRvEnumDiscriminant>) return op_reads(r.enum_val);
                else if constexpr (std::is_same_v<T, ir::MirRvErrorPushFrame>) return op_reads(r.err);
                return false;
            }, rv);
        };
        for (const auto& bb : cur_fn_->blocks) {
            for (const auto& st : bb.stmts) {
                if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                    if (rv_reads(asg->rvalue)) return true;
                } else if (const auto* fav = std::get_if<ir::MirStmtFmtAppendVal>(&st)) {
                    if (op_reads(fav->value)) return true;
                } else if (const auto* ao = std::get_if<ir::MirStmtAsyncScopeOp>(&st)) {
                    if (ao->arg && op_reads(*ao->arg)) return true;
                }
            }
            if (const auto* br = std::get_if<ir::MirTermBranch>(&bb.terminator)) {
                if (op_reads(br->cond)) return true;
            } else if (const auto* sw = std::get_if<ir::MirTermSwitchInt>(&bb.terminator)) {
                if (op_reads(sw->discr)) return true;
            } else if (const auto* ret = std::get_if<ir::MirTermReturn>(&bb.terminator)) {
                if (ret->value && op_reads(*ret->value)) return true;
            } else if (const auto* pn = std::get_if<ir::MirTermPanic>(&bb.terminator)) {
                if (op_reads(pn->msg)) return true;
            } else if (const auto* mc = std::get_if<ir::MirTermCall>(&bb.terminator)) {
                for (const auto& a : mc->args) if (op_reads(a)) return true;
                if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc->callee)) {
                    if (cm->receiver && op_reads(*cm->receiver)) return true;
                } else if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc->callee)) {
                    if (cb->receiver && op_reads(*cb->receiver)) return true;
                } else if (const auto* cc = std::get_if<ir::MirCallClosure>(&mc->callee)) {
                    if (cc->callee_place && cc->callee_place->global_sym == ir::kInvalidId && cc->callee_place->base == target) return true;
                    if (!cc->callee_place && cc->callee_local == target) return true;
                }
            }
        }
        return false;
    }

    auto ensure_async_task_trampoline(ir::ClosureId cid, frontend::TypeId val_t) -> std::string {
        val_t = resolve_type(val_t);
        const std::uint32_t vt_idx = (val_t.is_valid() && !val_t.is_unknown()) ? val_t.index : 0u;
        const std::uint64_t key = (static_cast<std::uint64_t>(cid) << 32) | static_cast<std::uint64_t>(vt_idx);
        std::string tname = std::format("@__cf_task_tramp_c{}_t{}", cid, vt_idx);
        if (!emitted_task_tramps_.insert(key).second) return tname;

        const auto& env = mir_.closure_envs[cid];
        std::string fn_ir = fn_ir_name(env.fn_sym);
        auto fit = fns_by_sym_.find(env.fn_sym);
        frontend::TypeId actual_ret = (fit != fns_by_sym_.end()) ? resolve_type(fit->second->return_type) : frontend::TypeId::Void();
        std::string actual_ll = llvm_type(actual_ret);

        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_;
        auto saved_lbl = next_lbl_;
        auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        bool is_void_out = !val_t.is_valid() || val_t.is_unknown() || tt_.get(val_t).kind == frontend::TypeKind::Void;
        if (is_void_out) {
            if (actual_ll != "void") {
                std::string r = fresh_reg("tr");
                fn_body_ << std::format("  {} = call {} {}(ptr %_ctx)\n", r, actual_ll, fn_ir);
                if (type_needs_drop(actual_ret)) {
                    std::string tmp = fresh_reg("trp");
                    fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, actual_ll, actual_ll, r, tmp);
                    emit_drop_ptr(tmp, actual_ret, {});
                }
            } else {
                fn_body_ << std::format("  call void {}(ptr %_ctx)\n", fn_ir);
            }
        } else {
            std::string val_ll = llvm_type(val_t);
            std::string r = fresh_reg("tr");
            fn_body_ << std::format("  {} = call {} {}(ptr %_ctx)\n", r, actual_ll, fn_ir);
            std::string cv = coerce_val(r, actual_ret, val_t, {});
            fn_body_ << std::format("  store {} {}, ptr %_out\n", val_ll, cv);
        }
        fn_body_ << "  ret void\n";

        body_ss_ << std::format("define internal void {}(ptr %_ctx, ptr %_out) {{\nentry:\n", tname);
        body_ss_ << fn_body_.str();
        body_ss_ << "}\n\n";

        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg;
        next_lbl_ = saved_lbl;
        current_sp_id_ = saved_sp;
        return tname;
    }

    void emit_async_scope_stmt(const ir::MirStmtAsyncScopeOp& ao) {
        std::string dbg = dbg_suffix(ao.span);
        std::string sp = cur_locals_.at(ao.scope_local).alloca_name;
        auto load_and_consume_closure = [&](const ir::MirOperand& cl_op) -> std::string {
            std::string clv = emit_operand(cl_op, operand_type(cl_op), ao.span);
            if (auto lid = take_local_id_of(cl_op)) {
                if (cur_locals_.at(*lid).ll_type == "%cfire.closure") {
                    fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", cur_locals_.at(*lid).alloca_name);
                }
            }
            return clv;
        };

        switch (ao.kind) {
            case ir::MirStmtAsyncScopeOp::Kind::Create: {
                std::string ws = ao.arg
                    ? coerce_val(emit_operand(*ao.arg, frontend::TypeId::Usize(), ao.span), operand_type(*ao.arg), frontend::TypeId::Usize(), ao.span)
                    : "0";
                extern_c_decls_.try_emplace("cfire_async_scope_create", std::format("declare ptr @cfire_async_scope_create({})", size_ty_));
                std::string s = fresh_reg("asc");
                fn_body_ << std::format("  {} = call ptr @cfire_async_scope_create({} {}){}\n  store ptr {}, ptr {}\n",
                                        s, size_ty_, ws, dbg, s, sp);
                break;
            }
            case ir::MirStmtAsyncScopeOp::Kind::Post: {
                if (!ao.arg) break;
                std::string sv = fresh_reg("asv");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sp);
                std::string clv = load_and_consume_closure(*ao.arg);
                const bool track_result = ao.result_elem_type.is_valid() && !ao.result_elem_type.is_void() && !ao.result_elem_type.is_unknown();
                const bool dest_used = ao.dest.has_value() && ao.dest->global_sym == ir::kInvalidId && local_is_read_in_cur_fn(ao.dest->base);
                std::optional<ir::ClosureId> cid;
                if (auto lid = take_local_id_of(*ao.arg)) {
                    if (auto it = cur_closure_locals_.find(*lid); it != cur_closure_locals_.end()) cid = it->second;
                }
                if ((!track_result && !dest_used) || !cid) {
                    (void)emit_cabi_call(
                        "cfire_async_scope_post", frontend::TypeId::Void(), "void",
                        {
                            {sv, frontend::TypeId::Unknown(), "ptr"},
                            {clv, frontend::TypeId::Unknown(), "%cfire.closure"},
                        },
                        ao.span);
                    break;
                }
                frontend::TypeId val_t = track_result ? resolve_type(ao.result_elem_type) : frontend::TypeId::Void();
                if (!track_result && dest_used && ao.dest) {
                    frontend::TypeId dt = unwrap_borrows(place_type(*ao.dest));
                    if (is_async_task_type(dt) && !tt_.get(dt).type_args.empty()) {
                        frontend::TypeId ta = resolve_type(tt_.get(dt).type_args[0]);
                        if (ta.is_valid() && !ta.is_void() && !ta.is_unknown()) val_t = ta;
                    }
                }
                std::string tramp = ensure_async_task_trampoline(*cid, val_t);
                std::string ctx = fresh_reg("tctx");
                std::string drp = fresh_reg("tdrp");
                fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n  {} = extractvalue %cfire.closure {}, 2\n",
                                        ctx, clv, drp, clv);
                std::size_t vsz = 0, val = 1;
                std::string vdrop = "null";
                if (val_t.is_valid() && !val_t.is_void() && !val_t.is_unknown()) {
                    std::tie(vsz, val) = type_size_align(val_t);
                    if (type_needs_drop(val_t)) vdrop = ensure_drop_helper(val_t);
                }
                extern_c_decls_.try_emplace(
                    "cfire_async_scope_spawn_task",
                    std::format("declare ptr @cfire_async_scope_spawn_task(ptr, ptr, ptr, ptr, {}, {}, ptr)", size_ty_, size_ty_));
                std::string tv = fresh_reg("tsk");
                fn_body_ << std::format("  {} = call ptr @cfire_async_scope_spawn_task(ptr {}, ptr {}, ptr {}, ptr {}, {} {}, {} {}, ptr {}){}\n",
                                        tv, sv, tramp, ctx, drp, size_ty_, vsz, size_ty_, val, vdrop, dbg);
                if (track_result) {
                    extern_c_decls_.try_emplace("cfire_async_scope_track_result", "declare void @cfire_async_scope_track_result(ptr, ptr)");
                    fn_body_ << std::format("  call void @cfire_async_scope_track_result(ptr {}, ptr {})\n", sv, tv);
                }
                if (dest_used && ao.dest) {
                    fn_body_ << std::format("  store ptr {}, ptr {}\n", tv, emit_place_ptr(*ao.dest, ao.span));
                } else {
                    extern_c_decls_.try_emplace("cfire_async_task_release", "declare void @cfire_async_task_release(ptr)");
                    fn_body_ << std::format("  call void @cfire_async_task_release(ptr {})\n", tv);
                }
                break;
            }
            case ir::MirStmtAsyncScopeOp::Kind::Defer: {
                if (!ao.arg) break;
                std::string sv = fresh_reg("asv");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sp);
                std::string clv = load_and_consume_closure(*ao.arg);
                (void)emit_cabi_call(
                    "cfire_async_scope_defer", frontend::TypeId::Void(), "void",
                    {
                        {sv, frontend::TypeId::Unknown(), "ptr"},
                        {clv, frontend::TypeId::Unknown(), "%cfire.closure"},
                    },
                    ao.span);
                break;
            }
            case ir::MirStmtAsyncScopeOp::Kind::Finish: {
                std::string sv = fresh_reg("asv");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sp);
                extern_c_decls_.try_emplace("cfire_async_scope_finish", "declare void @cfire_async_scope_finish(ptr, ptr, ptr)");
                fn_body_ << std::format("  call void @cfire_async_scope_finish(ptr {}, ptr null, ptr null){}\n", sv, dbg);
                if (ao.dest && ao.result_elem_type.is_valid() && !ao.result_elem_type.is_void() && !ao.result_elem_type.is_unknown()) {
                    auto [esz, ea] = type_size_align(ao.result_elem_type);
                    std::string vec = emit_cabi_call(
                        "cfire_async_scope_collect_results", frontend::TypeId::Unknown(), "%cfire.vec",
                        {
                            {sv, frontend::TypeId::Unknown(), "ptr"},
                            {std::to_string(esz), frontend::TypeId::Usize(), size_ty_},
                            {std::to_string(ea), frontend::TypeId::Usize(), size_ty_},
                        },
                        ao.span);
                    fn_body_ << std::format("  store %cfire.vec {}, ptr {}\n", vec, emit_place_ptr(*ao.dest, ao.span));
                }
                break;
            }
            case ir::MirStmtAsyncScopeOp::Kind::Release: {
                std::string sv = fresh_reg("asv");
                std::string nn = fresh_reg("asnn");
                std::string l_r = fresh_lbl("asr.r");
                std::string l_d = fresh_lbl("asr.d");
                extern_c_decls_.try_emplace("cfire_async_scope_release", "declare void @cfire_async_scope_release(ptr)");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_async_scope_release(ptr {}){}\n  br label %{}\n{}:\n",
                                        sv, sp, sp, nn, sv, nn, l_r, l_d, l_r, sv, dbg, l_d, l_d);
                break;
            }
        }
    }

    void emit_stmt(const ir::MirStmt& st) {
        std::visit([&](const auto& s) {
            using T = std::decay_t<decltype(s)>;
            if constexpr (std::is_same_v<T, ir::MirStmtAssign>) {
                emit_assign(s);
            } else if constexpr (std::is_same_v<T, ir::MirStmtFmtAppendLit>) {
                std::string dec = decode_cfire_str_ll(s.text, false);
                std::string g = intern_str(dec);
                fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {}){}\n",
                                        cur_locals_.at(s.buf).alloca_name, g, size_ty_, dec.size(), dbg_suffix(s.span));
            } else if constexpr (std::is_same_v<T, ir::MirStmtFmtAppendVal>) {
                emit_fmt_append_val(s.buf, s.value, s.spec, s.span);
            } else if constexpr (std::is_same_v<T, ir::MirStmtDrop>) {
                std::string ptr = emit_place_ptr(s.place, s.span);
                emit_drop_ptr(ptr, resolve_type(s.type), s.span);
            } else if constexpr (std::is_same_v<T, ir::MirStmtAsyncScopeOp>) {
                emit_async_scope_stmt(s);
            } else if constexpr (std::is_same_v<T, ir::MirStmtStorageLive> ||
                                 std::is_same_v<T, ir::MirStmtStorageDead> ||
                                 std::is_same_v<T, ir::MirStmtDeferPush>) {
                // Handled structurally via entry.allocas and Stage 3B CFG cleanup edges.
            } else {
                record_error("unsupported MIR statement in --backend=llvm");
            }
        }, st);
    }

    void emit_assign(const ir::MirStmtAssign& asg) {
        frontend::TypeId dst_t = place_type(asg.place);
        std::string dst_ll = llvm_type(dst_t);
        if (const auto* li = cur_locals_.find(asg.place.base) != cur_locals_.end() && asg.place.projections.empty() && asg.place.global_sym == ir::kInvalidId
                                ? &cur_locals_.at(asg.place.base)
                                : nullptr; li && li->is_cursor) {
            dst_ll = li->ll_type;
        }
        std::string dbg = dbg_suffix(asg.span);

        if (const auto* ci = std::get_if<ir::MirRvCursorInit>(&asg.rvalue)) {
            std::string cur_p = emit_place_ptr(asg.place, asg.span);
            if (ci->kind == ir::IrForKind::Range) {
                std::string start_v = emit_operand(ci->iterable, frontend::TypeId::Int64(), asg.span);
                std::string end_v = ci->range_end
                    ? emit_operand(*ci->range_end, frontend::TypeId::Int64(), asg.span)
                    : "0";
                std::string f0 = fresh_reg("rc");
                std::string f1 = fresh_reg("rc");
                std::string f2 = fresh_reg("rc");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.range, ptr {}, i32 0, i32 0\n  store i64 {}, ptr {}\n", f0, cur_p, start_v, f0);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.range, ptr {}, i32 0, i32 1\n  store i64 {}, ptr {}\n", f1, cur_p, end_v, f1);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.range, ptr {}, i32 0, i32 2\n  store i8 {}, ptr {}\n", f2, cur_p, ci->inclusive ? 1 : 0, f2);
                std::string f3 = fresh_reg("rc");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.range, ptr {}, i32 0, i32 3\n  store i8 0, ptr {}\n", f3, cur_p, f3);
            } else if (ci->kind == ir::IrForKind::Channel) {
                std::string chv = emit_operand(ci->iterable, operand_type(ci->iterable), asg.span);
                fn_body_ << std::format("  store ptr {}, ptr {}{}\n", chv, cur_p, dbg);
            } else if (ci->kind == ir::IrForKind::MapKV || ci->kind == ir::IrForKind::Set) {
                extern_c_decls_.try_emplace("cfire_col_iter_free", "declare void @cfire_col_iter_free(ptr)");
                std::string old = fresh_reg("cito");
                std::string nn = fresh_reg("citnn");
                std::string l_f = fresh_lbl("cif.f"), l_c = fresh_lbl("cif.c");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_col_iter_free(ptr {})\n  br label %{}\n{}:\n",
                                        old, cur_p, nn, old, nn, l_f, l_c, l_f, old, l_c, l_c);
                frontend::TypeId it_t = unwrap_borrows(operand_type(ci->iterable));
                std::string mv = load_handle_no_clone(ci->iterable, it_t, asg.span);
                std::string fn_nm;
                if (ci->kind == ir::IrForKind::MapKV) {
                    fn_nm = is_col_sorted_map_type(it_t) ? "cfire_col_sorted_map_iter_new" : "cfire_col_map_iter_new";
                } else {
                    fn_nm = is_col_sorted_set_type(it_t) ? "cfire_col_sorted_set_iter_new" : "cfire_col_set_iter_new";
                }
                extern_c_decls_.try_emplace(fn_nm, std::format("declare ptr @{}(ptr)", fn_nm));
                std::string nit = fresh_reg("citn");
                fn_body_ << std::format("  {} = call ptr @{}(ptr {}){}\n  store ptr {}, ptr {}\n", nit, fn_nm, mv, dbg, nit, cur_p);
            } else if (ci->kind == ir::IrForKind::Deque) {
                extern_c_decls_.try_emplace("cfire_col_deque_length", "declare i64 @cfire_col_deque_length(ptr)");
                std::string dq = load_handle_no_clone(ci->iterable, operand_type(ci->iterable), asg.span);
                std::string l64 = fresh_reg("dql");
                std::string lsz = l64;
                if (ptr_bits_ == 32) {
                    lsz = fresh_reg("dql32");
                    fn_body_ << std::format("  {} = trunc i64 {} to i32\n", lsz, l64);
                }
                std::string f0 = fresh_reg("dc0"), f1 = fresh_reg("dc1"), f2 = fresh_reg("dc2");
                fn_body_ << std::format("  {} = call i64 @cfire_col_deque_length(ptr {})\n", l64, dq);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.deque, ptr {}, i32 0, i32 0\n  store ptr {}, ptr {}\n", f0, cur_p, dq, f0);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.deque, ptr {}, i32 0, i32 1\n  store {} 0, ptr {}\n", f1, cur_p, size_ty_, f1);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.deque, ptr {}, i32 0, i32 2\n  store {} {}, ptr {}\n", f2, cur_p, size_ty_, lsz, f2);
            } else if (ci->kind == ir::IrForKind::StrRunes) {
                auto [sp, sl] = str_data_and_len(ci->iterable, asg.span);
                std::string f0 = fresh_reg("sc");
                std::string f1 = fresh_reg("sc");
                std::string f2 = fresh_reg("sc");
                std::string f3 = fresh_reg("sc");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.str, ptr {}, i32 0, i32 0\n  store ptr {}, ptr {}\n", f0, cur_p, sp, f0);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.str, ptr {}, i32 0, i32 1\n  store {} 0, ptr {}\n", f1, cur_p, size_ty_, f1);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.str, ptr {}, i32 0, i32 2\n  store {} {}, ptr {}\n", f2, cur_p, size_ty_, sl, f2);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.str, ptr {}, i32 0, i32 3\n  store {} 0, ptr {}\n", f3, cur_p, size_ty_, f3);
            } else {
                // Slice or fixed Array
                frontend::TypeId it_t = unwrap_borrows(operand_type(ci->iterable));
                std::string data_ptr;
                std::string len_val;
                if (tt_.get(it_t).kind == frontend::TypeKind::Array) {
                    std::string av = emit_operand(ci->iterable, it_t, asg.span);
                    std::string ap = fresh_reg("ap");
                    fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", ap, llvm_type(it_t), llvm_type(it_t), av, ap);
                    data_ptr = ap;
                    len_val = std::to_string(std::max<std::size_t>(1, tt_.get(it_t).array_len));
                } else {
                    std::string vv = emit_operand(ci->iterable, it_t, asg.span);
                    data_ptr = fresh_reg("vp");
                    len_val = fresh_reg("vl");
                    fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n", data_ptr, vv);
                    fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 1\n", len_val, vv);
                }
                std::string f0 = fresh_reg("vc");
                std::string f1 = fresh_reg("vc");
                std::string f2 = fresh_reg("vc");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.slice, ptr {}, i32 0, i32 0\n  store ptr {}, ptr {}\n", f0, cur_p, data_ptr, f0);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.slice, ptr {}, i32 0, i32 1\n  store {} 0, ptr {}\n", f1, cur_p, size_ty_, f1);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.slice, ptr {}, i32 0, i32 2\n  store {} {}, ptr {}\n", f2, cur_p, size_ty_, len_val, f2);
            }
            return;
        }

        if (const auto* cn = std::get_if<ir::MirRvCursorNext>(&asg.rvalue)) {
            std::string dst_p = emit_place_ptr(asg.place, asg.span);
            const auto& cur_info = cur_locals_.at(cn->cursor);
            std::string cur_p = cur_info.alloca_name;
            const auto& step_info = cur_locals_.at(asg.place.base);
            std::string opt_ll = llvm_type(dst_t);
            std::string l_some = fresh_lbl("cnext.some");
            std::string l_none = fresh_lbl("cnext.none");
            std::string l_done = fresh_lbl("cnext.done");

            if (cn->kind == ir::IrForKind::Range) {
                std::string f0 = fresh_reg("rp");
                std::string f1 = fresh_reg("rp");
                std::string f2 = fresh_reg("rp");
                std::string f3 = fresh_reg("rp");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.range, ptr {}, i32 0, i32 0\n", f0, cur_p);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.range, ptr {}, i32 0, i32 1\n", f1, cur_p);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.range, ptr {}, i32 0, i32 2\n", f2, cur_p);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.range, ptr {}, i32 0, i32 3\n", f3, cur_p);
                std::string cur_v = fresh_reg("cv");
                std::string end_v = fresh_reg("ev");
                std::string inc_v = fresh_reg("iv");
                std::string don_v = fresh_reg("dv");
                fn_body_ << std::format("  {} = load i64, ptr {}\n  {} = load i64, ptr {}\n  {} = load i8, ptr {}\n  {} = load i8, ptr {}\n",
                                        cur_v, f0, end_v, f1, inc_v, f2, don_v, f3);
                std::string not_done = fresh_reg("nd");
                std::string is_inc = fresh_reg("ii");
                std::string c_lt = fresh_reg("clt");
                std::string c_le = fresh_reg("cle");
                std::string c_rng = fresh_reg("cr");
                std::string has = fresh_reg("ch");
                fn_body_ << std::format("  {} = icmp eq i8 {}, 0\n", not_done, don_v);
                fn_body_ << std::format("  {} = icmp ne i8 {}, 0\n", is_inc, inc_v);
                fn_body_ << std::format("  {} = icmp slt i64 {}, {}\n", c_lt, cur_v, end_v);
                fn_body_ << std::format("  {} = icmp sle i64 {}, {}\n", c_le, cur_v, end_v);
                fn_body_ << std::format("  {} = select i1 {}, i1 {}, i1 {}\n", c_rng, is_inc, c_le, c_lt);
                fn_body_ << std::format("  {} = and i1 {}, {}\n", has, not_done, c_rng);
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n", has, l_some, l_none);
                fn_body_ << std::format("{}:\n", l_some);
                std::string s0 = fresh_reg("os");
                std::string s1 = fresh_reg("ov");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n", s0, opt_ll, dst_p, s0);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store i64 {}, ptr {}\n", s1, opt_ll, dst_p, cur_v, s1);
                std::string at_max = fresh_reg("mx");
                std::string l_max = fresh_lbl("cmax");
                std::string l_adv = fresh_lbl("cadv");
                fn_body_ << std::format("  {} = icmp eq i64 {}, 9223372036854775807\n", at_max, cur_v);
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n", at_max, l_max, l_adv);
                fn_body_ << std::format("{}:\n  store i8 1, ptr {}\n  br label %{}\n", l_max, f3, l_done);
                std::string nxt = fresh_reg("nxt");
                fn_body_ << std::format("{}:\n  {} = add i64 {}, 1\n  store i64 {}, ptr {}\n  br label %{}\n", l_adv, nxt, cur_v, nxt, f0, l_done);
                fn_body_ << std::format("{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n", l_none, opt_ll, dst_p, l_done);
                fn_body_ << std::format("{}:\n", l_done);
            } else if (cn->kind == ir::IrForKind::Channel) {
                extern_c_decls_.try_emplace("cfire_chan_recv", "declare zeroext i1 @cfire_chan_recv(ptr, ptr)");
                std::string chv = fresh_reg("chcv");
                std::string ok = fresh_reg("chok");
                std::string ok8 = fresh_reg("cho8");
                std::string s0 = fresh_reg("chs0");
                std::string s1 = fresh_reg("chs1");
                fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", opt_ll, dst_p);
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", chv, cur_p, s1, opt_ll, dst_p);
                fn_body_ << std::format("  {} = call zeroext i1 @cfire_chan_recv(ptr {}, ptr {}){}\n", ok, chv, s1, dbg);
                fn_body_ << std::format("  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                        ok8, ok, s0, opt_ll, dst_p, ok8, s0);
            } else if (cn->kind == ir::IrForKind::MapKV) {
                extern_c_decls_.try_emplace("cfire_col_iter_next_kv", "declare zeroext i1 @cfire_col_iter_next_kv(ptr, ptr, ptr)");
                extern_c_decls_.try_emplace("cfire_col_iter_free", "declare void @cfire_col_iter_free(ptr)");
                frontend::TypeId pair_t = tt_.unwrap_optional(dst_t);
                frontend::TypeId kt = tt_.get(pair_t).param_types[0];
                frontend::TypeId vt = tt_.get(pair_t).param_types[1];
                std::string pair_ll = llvm_type(pair_t);
                std::string itv = fresh_reg("mkiv");
                std::string kpa = fresh_reg("mkpa"), vpa = fresh_reg("mvpa");
                std::string ok = fresh_reg("mkok");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = alloca ptr\n  {} = alloca ptr\n", itv, cur_p, kpa, vpa);
                fn_body_ << std::format("  {} = call zeroext i1 @cfire_col_iter_next_kv(ptr {}, ptr {}, ptr {}){}\n", ok, itv, kpa, vpa, dbg);
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", ok, l_some, l_none, l_some);
                std::string kp = fresh_reg("mkp"), vp = fresh_reg("mvp");
                std::string s0 = fresh_reg("mos"), s1 = fresh_reg("mov"), t0 = fresh_reg("mt0"), t1 = fresh_reg("mt1");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load ptr, ptr {}\n", kp, kpa, vp, vpa);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n", s0, opt_ll, dst_p, s0);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", s1, opt_ll, dst_p);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", t0, pair_ll, s1, t1, pair_ll, s1);
                emit_clone_ptr(kp, t0, kt);
                emit_clone_ptr(vp, t1, vt);
                fn_body_ << std::format("  br label %{}\n{}:\n  call void @cfire_col_iter_free(ptr {})\n  store ptr null, ptr {}\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n",
                                        l_done, l_none, itv, cur_p, opt_ll, dst_p, l_done, l_done);
            } else if (cn->kind == ir::IrForKind::Set) {
                extern_c_decls_.try_emplace("cfire_col_iter_next_elem", "declare zeroext i1 @cfire_col_iter_next_elem(ptr, ptr)");
                extern_c_decls_.try_emplace("cfire_col_iter_free", "declare void @cfire_col_iter_free(ptr)");
                frontend::TypeId el_t = tt_.unwrap_optional(dst_t);
                std::string itv = fresh_reg("stiv"), epa = fresh_reg("stepa"), ok = fresh_reg("stok");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = alloca ptr\n", itv, cur_p, epa);
                fn_body_ << std::format("  {} = call zeroext i1 @cfire_col_iter_next_elem(ptr {}, ptr {}){}\n", ok, itv, epa, dbg);
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", ok, l_some, l_none, l_some);
                std::string ep = fresh_reg("step"), s0 = fresh_reg("sos"), s1 = fresh_reg("sov");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n",
                                        ep, epa, s0, opt_ll, dst_p, s0, s1, opt_ll, dst_p);
                emit_clone_ptr(ep, s1, el_t);
                fn_body_ << std::format("  br label %{}\n{}:\n  call void @cfire_col_iter_free(ptr {})\n  store ptr null, ptr {}\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n",
                                        l_done, l_none, itv, cur_p, opt_ll, dst_p, l_done, l_done);
            } else if (cn->kind == ir::IrForKind::Deque) {
                extern_c_decls_.try_emplace("cfire_col_deque_at_ptr", std::format("declare ptr @cfire_col_deque_at_ptr(ptr, {})", size_ty_));
                std::string f0 = fresh_reg("df0"), f1 = fresh_reg("df1"), f2 = fresh_reg("df2");
                std::string dq = fresh_reg("ddq"), idx = fresh_reg("didx"), len = fresh_reg("dlen"), has = fresh_reg("dhas");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.deque, ptr {}, i32 0, i32 0\n  {} = getelementptr inbounds %cfire.cursor.deque, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds %cfire.cursor.deque, ptr {}, i32 0, i32 2\n",
                                        f0, cur_p, f1, cur_p, f2, cur_p);
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                        dq, f0, idx, size_ty_, f1, len, size_ty_, f2, has, size_ty_, idx, len, has, l_some, l_none, l_some);
                std::string ep = fresh_reg("dep"), nx = fresh_reg("dnx"), s0 = fresh_reg("dos"), s1 = fresh_reg("dov");
                fn_body_ << std::format("  {} = call ptr @cfire_col_deque_at_ptr(ptr {}, {} {})\n  {} = add {} {}, 1\n  store {} {}, ptr {}\n",
                                        ep, dq, size_ty_, idx, nx, size_ty_, idx, size_ty_, nx, f1);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n",
                                        s0, opt_ll, dst_p, s0, s1, opt_ll, dst_p);
                if (step_info.cursor_is_indexed) {
                    frontend::TypeId pair_t = tt_.unwrap_optional(dst_t);
                    frontend::TypeId el_t = tt_.get(pair_t).param_types[1];
                    std::string pair_ll = llvm_type(pair_t);
                    std::string t0 = fresh_reg("dt0"), t1 = fresh_reg("dt1");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store {} {}, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n",
                                            t0, pair_ll, s1, size_ty_, idx, t0, t1, pair_ll, s1);
                    emit_clone_ptr(ep, t1, el_t);
                } else {
                    emit_clone_ptr(ep, s1, tt_.unwrap_optional(dst_t));
                }
                fn_body_ << std::format("  br label %{}\n{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n",
                                        l_done, l_none, opt_ll, dst_p, l_done, l_done);
            } else if (cn->kind == ir::IrForKind::StrRunes) {
                std::string f0 = fresh_reg("sp");
                std::string f1 = fresh_reg("sp");
                std::string f2 = fresh_reg("sp");
                std::string f3 = fresh_reg("sp");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.str, ptr {}, i32 0, i32 0\n", f0, cur_p);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.str, ptr {}, i32 0, i32 1\n", f1, cur_p);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.str, ptr {}, i32 0, i32 2\n", f2, cur_p);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.str, ptr {}, i32 0, i32 3\n", f3, cur_p);
                std::string ptr_v = fresh_reg("ptr");
                std::string pos_v = fresh_reg("pos");
                std::string len_v = fresh_reg("len");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n",
                                        ptr_v, f0, pos_v, size_ty_, f1, len_v, size_ty_, f2);
                std::string has = fresh_reg("sh");
                fn_body_ << std::format("  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n",
                                        has, size_ty_, pos_v, len_v, has, l_some, l_none);
                fn_body_ << std::format("{}:\n", l_some);
                std::string cp = fresh_reg("cp");
                fn_body_ << std::format("  {} = call i32 @cfire_ll_str_utf8_next(ptr {}, {} {}, ptr {}){}\n",
                                        cp, ptr_v, size_ty_, len_v, f1, dbg);
                std::string s0 = fresh_reg("os");
                std::string s1 = fresh_reg("ov");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n", s0, opt_ll, dst_p, s0);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", s1, opt_ll, dst_p);
                if (step_info.cursor_is_indexed) {
                    std::string cpi = fresh_reg("cpi");
                    std::string cpi_n = fresh_reg("cpin");
                    fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = add {} {}, 1\n  store {} {}, ptr {}\n",
                                            cpi, size_ty_, f3, cpi_n, size_ty_, cpi, size_ty_, cpi_n, f3);
                    std::string inner_ll = llvm_type(tt_.unwrap_optional(dst_t));
                    std::string t0 = fresh_reg("tp");
                    std::string t1 = fresh_reg("tp");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store {} {}, ptr {}\n", t0, inner_ll, s1, size_ty_, cpi, t0);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store i32 {}, ptr {}\n", t1, inner_ll, s1, cp, t1);
                } else {
                    fn_body_ << std::format("  store i32 {}, ptr {}\n", cp, s1);
                }
                fn_body_ << std::format("  br label %{}\n", l_done);
                fn_body_ << std::format("{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n", l_none, opt_ll, dst_p, l_done);
                fn_body_ << std::format("{}:\n", l_done);
            } else {
                frontend::TypeId el_t = elem_type_of_seq(cur_info.cursor_iter_type);
                std::string el_ll = llvm_type(el_t);
                std::string f0 = fresh_reg("vp");
                std::string f1 = fresh_reg("vp");
                std::string f2 = fresh_reg("vp");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.slice, ptr {}, i32 0, i32 0\n", f0, cur_p);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.slice, ptr {}, i32 0, i32 1\n", f1, cur_p);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.cursor.slice, ptr {}, i32 0, i32 2\n", f2, cur_p);
                std::string base_p = fresh_reg("bp");
                std::string idx_v = fresh_reg("iv");
                std::string len_v = fresh_reg("lv");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n",
                                        base_p, f0, idx_v, size_ty_, f1, len_v, size_ty_, f2);
                std::string has = fresh_reg("vh");
                fn_body_ << std::format("  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n",
                                        has, size_ty_, idx_v, len_v, has, l_some, l_none);
                fn_body_ << std::format("{}:\n", l_some);
                std::string ep = fresh_reg("ep");
                std::string ev = fresh_reg("ev");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n", ep, el_ll, base_p, size_ty_, idx_v);
                fn_body_ << std::format("  {} = load {}, ptr {}\n", ev, el_ll, ep);
                std::string s0 = fresh_reg("os");
                std::string s1 = fresh_reg("ov");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n", s0, opt_ll, dst_p, s0);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", s1, opt_ll, dst_p);
                if (step_info.cursor_is_indexed) {
                    std::string inner_ll = llvm_type(tt_.unwrap_optional(dst_t));
                    std::string t0 = fresh_reg("tp");
                    std::string t1 = fresh_reg("tp");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store {} {}, ptr {}\n", t0, inner_ll, s1, size_ty_, idx_v, t0);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n", t1, inner_ll, s1, el_ll, ev, t1);
                } else {
                    fn_body_ << std::format("  store {} {}, ptr {}\n", el_ll, ev, s1);
                }
                std::string nx = fresh_reg("nx");
                fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %{}\n",
                                        nx, size_ty_, idx_v, size_ty_, nx, f1, l_done);
                fn_body_ << std::format("{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n", l_none, opt_ll, dst_p, l_done);
                fn_body_ << std::format("{}:\n", l_done);
            }
            return;
        }

        if (std::holds_alternative<ir::MirRvFmtBufInit>(asg.rvalue)) {
            std::string dst_p = emit_place_ptr(asg.place, asg.span);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_init(ptr {}){}\n", dst_p, dbg);
            return;
        }

        if (const auto* ff = std::get_if<ir::MirRvFmtBufFinish>(&asg.rvalue)) {
            std::string dst_p = emit_place_ptr(asg.place, asg.span);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_finish(ptr {}, ptr {}){}\n",
                                    cur_locals_.at(ff->buf).alloca_name, dst_p, dbg);
            return;
        }

        // General rvalue -> store into dst_p
        std::string val = emit_rvalue(asg.rvalue, dst_t, asg.span);
        if (std::holds_alternative<ir::MirRvMakeClosure>(asg.rvalue) && dst_ll != "%cfire.closure") {
            dst_ll = "%cfire.closure";
        }
        if (dst_ll != "void") {
            frontend::TypeId r_ty = frontend::TypeId::Unknown();
            if (const auto* u = std::get_if<ir::MirRvUse>(&asg.rvalue)) {
                r_ty = operand_type(u->operand);
                if (const auto* mv = std::get_if<ir::MirOpMove>(&u->operand)) {
                    const auto& mli = cur_locals_.at(mv->local);
                    if (type_needs_drop(mli.type) &&
                        tt_.get(resolve_type(mli.type)).kind != frontend::TypeKind::Optional &&
                        tt_.get(resolve_type(mli.type)).kind != frontend::TypeKind::Fallible) {
                        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", mli.ll_type, mli.alloca_name);
                    }
                }
            } else if (const auto* uw = std::get_if<ir::MirRvUnwrapOk>(&asg.rvalue)) {
                frontend::TypeId ot = resolve_type(operand_type(uw->res));
                if (tt_.get(ot).kind == frontend::TypeKind::Fallible) r_ty = resolve_type(tt_.get(ot).elem_type);
            } else if (const auto* us = std::get_if<ir::MirRvUnwrapSome>(&asg.rvalue)) {
                frontend::TypeId ot = resolve_type(operand_type(us->opt));
                if (tt_.get(ot).kind == frontend::TypeKind::Optional) r_ty = resolve_type(tt_.get(ot).elem_type);
            }
            if (r_ty.is_valid() && !r_ty.is_unknown() &&
                !is_error_type(r_ty) &&
                tt_.get(dst_t).kind == frontend::TypeKind::Fallible &&
                llvm_type(r_ty) != dst_ll) {
                frontend::TypeId ok_t = resolve_type(tt_.get(dst_t).elem_type);
                if (tt_.get(ok_t).kind != frontend::TypeKind::Void) {
                    std::string cv = coerce_val(val, r_ty, ok_t, asg.span);
                    std::string f0 = fresh_reg("wf0"), f1 = fresh_reg("wf1");
                    fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i8 1, 0\n  {} = insertvalue {} {}, {} {}, 1\n",
                                            f0, dst_ll, f1, dst_ll, f0, llvm_type(ok_t), cv);
                    val = f1;
                }
            }
            std::string dst_p = emit_place_ptr(asg.place, asg.span, true);
            fn_body_ << std::format("  store {} {}, ptr {}{}\n", dst_ll, val, dst_p, dbg);
        }
    }

    auto emit_rvalue(const ir::MirRValue& rv, frontend::TypeId dst_t, const ir::IrSpan& span) -> std::string {
        std::string dbg = dbg_suffix(span);
        dst_t = resolve_type(dst_t);
        std::string dst_ll = llvm_type(dst_t);

        return std::visit([&](const auto& r) -> std::string {
            using T = std::decay_t<decltype(r)>;
            if constexpr (std::is_same_v<T, ir::MirRvUse>) {
                return emit_operand(r.operand, dst_t, span);
            } else if constexpr (std::is_same_v<T, ir::MirRvMaterializeOwned>) {
                if (r.is_text || is_str_owned_type(dst_t)) {
                    std::string sp = store_operand_to_str_ptr(r.operand, span);
                    std::string out = fresh_reg("mstr");
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_clone(ptr {}, ptr {}){}\n", out, sp, out, dbg);
                    std::string res = fresh_reg("msv");
                    fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", res, out);
                    return res;
                }
                if (is_slice_like_type(dst_t)) {
                    std::string vv = emit_operand(r.operand, dst_t, span);
                    frontend::TypeId el_t = elem_type_of_seq(dst_t);
                    auto [esz, ea] = type_size_align(el_t);
                    std::string srcp = fresh_reg("vsp");
                    std::string dstp = fresh_reg("vdp");
                    fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n", srcp, vv, srcp);
                    fn_body_ << std::format("  {} = alloca %cfire.vec\n", dstp);
                    fn_body_ << std::format("  call void @cfire_ll_vec_clone_raw(ptr {}, {} {}, {} {}, ptr {}){}\n",
                                            srcp, size_ty_, esz, size_ty_, ea, dstp, dbg);
                    std::string res = fresh_reg("mv");
                    fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n", res, dstp);
                    return res;
                }
                return emit_operand(r.operand, dst_t, span);
            } else if constexpr (std::is_same_v<T, ir::MirRvUnary>) {
                std::string ov = emit_operand(r.operand, dst_t, span);
                const auto k = tt_.get(dst_t).kind;
                if (r.op == "!" || r.op == "not") {
                    std::string res = fresh_reg("not");
                    fn_body_ << std::format("  {} = xor i1 {}, true{}\n", res, ov, dbg);
                    return res;
                }
                if (r.op == "-") {
                    std::string res = fresh_reg("neg");
                    if (is_float_kind(k)) fn_body_ << std::format("  {} = fneg {} {}{}\n", res, dst_ll, ov, dbg);
                    else fn_body_ << std::format("  {} = sub {} 0, {}{}\n", res, dst_ll, ov, dbg);
                    return res;
                }
                if (r.op == "~") {
                    std::string res = fresh_reg("bnot");
                    fn_body_ << std::format("  {} = xor {} {}, -1{}\n", res, dst_ll, ov, dbg);
                    return res;
                }
                if (r.op == "&mut" || r.op == "&") {
                    if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&r.operand)) return cur_locals_.at(mb->local).alloca_name;
                    if (const auto* br = std::get_if<ir::MirOpBorrow>(&r.operand)) return cur_locals_.at(br->local).alloca_name;
                    if (const auto* cp = std::get_if<ir::MirOpCopy>(&r.operand)) return cur_locals_.at(cp->local).alloca_name;
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&r.operand)) return cur_locals_.at(mv->local).alloca_name;
                    if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&r.operand)) return emit_place_ptr(pr->place, span);
                    std::string tmp = fresh_reg("addr");
                    frontend::TypeId ot = operand_type(r.operand);
                    std::string oll = llvm_type(ot);
                    fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, oll, oll, ov, tmp);
                    return tmp;
                }
                if (r.op == "*") {
                    std::string res = fresh_reg("drf");
                    fn_body_ << std::format("  {} = load {}, ptr {}{}\n", res, dst_ll, ov, dbg);
                    return res;
                }
                return ov;
            } else if constexpr (std::is_same_v<T, ir::MirRvBinary>) {
                return emit_binary(r, dst_t, span);
            } else if constexpr (std::is_same_v<T, ir::MirRvCast>) {
                frontend::TypeId from_t = resolve_type(operand_type(r.operand));
                std::string ov = emit_operand(r.operand, from_t, span);
                frontend::TypeId tgt = resolve_type(r.target_type.is_valid() ? r.target_type : dst_t);
                auto int_bounds = [&](frontend::TypeKind k) -> std::pair<std::int64_t, std::uint64_t> {
                    unsigned b = int_bits(k, ptr_bits_);
                    if (is_signed_int_kind(k)) {
                        if (b == 8) return {-128, 127ULL};
                        if (b == 16) return {-32768, 32767ULL};
                        if (b == 32) return {-2147483648LL, 2147483647ULL};
                        return {INT64_MIN, static_cast<std::uint64_t>(INT64_MAX)};
                    }
                    if (b == 8) return {0, 255ULL};
                    if (b == 16) return {0, 65535ULL};
                    if (b == 32) return {0, 4294967295ULL};
                    return {0, UINT64_MAX};
                };
                if (r.op == "wrapping_as") {
                    return coerce_val(ov, from_t, tgt, span);
                }
                if (r.op == "saturating_as") {
                    const auto fk = tt_.get(from_t).kind;
                    const auto tk = tt_.get(tgt).kind;
                    auto [lo, hi] = int_bounds(tk);
                    if (is_float_kind(fk) && is_int_kind(tk)) {
                        std::string dv = (fk == frontend::TypeKind::Float32)
                            ? [&]() { std::string t = fresh_reg("fext"); fn_body_ << std::format("  {} = fpext float {} to double\n", t, ov); return t; }()
                            : ov;
                        std::string sv = fresh_reg("sat");
                        if (is_signed_int_kind(tk)) {
                            fn_body_ << std::format("  {} = call i64 @cfire_ll_f64_to_i64_sat(double {}, i64 {}, i64 {})\n", sv, dv, lo, static_cast<std::int64_t>(hi));
                            return coerce_val(sv, frontend::TypeId::Int64(), tgt, span);
                        } else {
                            fn_body_ << std::format("  {} = call i64 @cfire_ll_f64_to_u64_sat(double {}, i64 {})\n", sv, dv, static_cast<std::int64_t>(hi));
                            return coerce_val(sv, frontend::TypeId::Uint64(), tgt, span);
                        }
                    }
                    if (is_int_kind(fk) && is_int_kind(tk)) {
                        std::string v64 = coerce_to_i64(ov, from_t);
                        bool fsgn = is_signed_int_kind(fk);
                        bool tsgn = is_signed_int_kind(tk);
                        std::string cur = v64;
                        if (fsgn && !tsgn) {
                            std::string neg = fresh_reg("sn"), cl = fresh_reg("scl");
                            fn_body_ << std::format("  {} = icmp slt i64 {}, 0\n  {} = select i1 {}, i64 0, i64 {}\n", neg, cur, cl, neg, cur);
                            cur = cl;
                            std::string gt = fresh_reg("sg"), ch = fresh_reg("sch");
                            fn_body_ << std::format("  {} = icmp ugt i64 {}, {}\n  {} = select i1 {}, i64 {}, i64 {}\n", gt, cur, hi, ch, gt, hi, cur);
                            cur = ch;
                        } else if (!fsgn && tsgn) {
                            std::string gt = fresh_reg("sg"), ch = fresh_reg("sch");
                            fn_body_ << std::format("  {} = icmp ugt i64 {}, {}\n  {} = select i1 {}, i64 {}, i64 {}\n", gt, cur, hi, ch, gt, hi, cur);
                            cur = ch;
                        } else if (fsgn && tsgn) {
                            std::string lt = fresh_reg("sl"), cl = fresh_reg("scl");
                            std::string gt = fresh_reg("sg"), ch = fresh_reg("sch");
                            fn_body_ << std::format("  {} = icmp slt i64 {}, {}\n  {} = select i1 {}, i64 {}, i64 {}\n", lt, cur, lo, cl, lt, lo, cur);
                            fn_body_ << std::format("  {} = icmp sgt i64 {}, {}\n  {} = select i1 {}, i64 {}, i64 {}\n", gt, cl, static_cast<std::int64_t>(hi), ch, gt, static_cast<std::int64_t>(hi), cl);
                            cur = ch;
                        } else {
                            std::string gt = fresh_reg("sg"), ch = fresh_reg("sch");
                            fn_body_ << std::format("  {} = icmp ugt i64 {}, {}\n  {} = select i1 {}, i64 {}, i64 {}\n", gt, cur, hi, ch, gt, hi, cur);
                            cur = ch;
                        }
                        return coerce_val(cur, tsgn ? frontend::TypeId::Int64() : frontend::TypeId::Uint64(), tgt, span);
                    }
                    return coerce_val(ov, from_t, tgt, span);
                }
                if (r.op == "try_as" && tt_.get(tgt).kind == frontend::TypeKind::Optional) {
                    frontend::TypeId inner = resolve_type(tt_.get(tgt).elem_type);
                    std::string oll = llvm_type(tgt);
                    std::string ill = llvm_type(inner);
                    const auto fk = tt_.get(from_t).kind;
                    const auto tk = tt_.get(inner).kind;
                    auto [lo, hi] = int_bounds(tk);
                    if (is_float_kind(fk) && is_int_kind(tk)) {
                        std::string dv = (fk == frontend::TypeKind::Float32)
                            ? [&]() { std::string t = fresh_reg("fext"); fn_body_ << std::format("  {} = fpext float {} to double\n", t, ov); return t; }()
                            : ov;
                        std::string outp = fresh_reg("tao");
                        std::string ok8 = fresh_reg("taok");
                        std::string ok1 = fresh_reg("taok1");
                        fn_body_ << std::format("  {} = alloca i64\n  store i64 0, ptr {}\n", outp, outp);
                        if (is_signed_int_kind(tk)) {
                            fn_body_ << std::format("  {} = call i8 @cfire_ll_f64_to_i64_try(double {}, i64 {}, i64 {}, ptr {})\n", ok8, dv, lo, static_cast<std::int64_t>(hi), outp);
                        } else {
                            fn_body_ << std::format("  {} = call i8 @cfire_ll_f64_to_u64_try(double {}, i64 {}, ptr {})\n", ok8, dv, static_cast<std::int64_t>(hi), outp);
                        }
                        std::string res_p = fresh_reg("tarp");
                        std::string l_ok = fresh_lbl("ta.ok"), l_no = fresh_lbl("ta.no"), l_dn = fresh_lbl("ta.dn");
                        fn_body_ << std::format("  {} = alloca {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                                res_p, oll, ok1, ok8, ok1, l_ok, l_no, l_ok);
                        std::string rawv = fresh_reg("tav");
                        fn_body_ << std::format("  {} = load i64, ptr {}\n", rawv, outp);
                        std::string cv = coerce_val(rawv, is_signed_int_kind(tk) ? frontend::TypeId::Int64() : frontend::TypeId::Uint64(), inner, span);
                        std::string p0 = fresh_reg("t0"), p1 = fresh_reg("t1");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n  br label %{}\n",
                                                p0, oll, res_p, p0, p1, oll, res_p, ill, cv, p1, l_dn);
                        fn_body_ << std::format("{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n", l_no, oll, res_p, l_dn, l_dn);
                        std::string res = fresh_reg("tar");
                        fn_body_ << std::format("  {} = load {}, ptr {}\n", res, oll, res_p);
                        return res;
                    }
                    if (is_int_kind(fk) && is_int_kind(tk)) {
                        std::string v64 = coerce_to_i64(ov, from_t);
                        bool fsgn = is_signed_int_kind(fk);
                        bool tsgn = is_signed_int_kind(tk);
                        std::string in_rng;
                        if (fsgn && !tsgn) {
                            std::string ge0 = fresh_reg("ge0"), le = fresh_reg("le"), both = fresh_reg("b");
                            fn_body_ << std::format("  {} = icmp sge i64 {}, 0\n  {} = icmp ule i64 {}, {}\n  {} = and i1 {}, {}\n", ge0, v64, le, v64, hi, both, ge0, le);
                            in_rng = both;
                        } else if (!fsgn && tsgn) {
                            std::string le = fresh_reg("le");
                            fn_body_ << std::format("  {} = icmp ule i64 {}, {}\n", le, v64, hi);
                            in_rng = le;
                        } else if (fsgn && tsgn) {
                            std::string ge = fresh_reg("ge"), le = fresh_reg("le"), both = fresh_reg("b");
                            fn_body_ << std::format("  {} = icmp sge i64 {}, {}\n  {} = icmp sle i64 {}, {}\n  {} = and i1 {}, {}\n", ge, v64, lo, le, v64, static_cast<std::int64_t>(hi), both, ge, le);
                            in_rng = both;
                        } else {
                            std::string le = fresh_reg("le");
                            fn_body_ << std::format("  {} = icmp ule i64 {}, {}\n", le, v64, hi);
                            in_rng = le;
                        }
                        std::string cv = coerce_val(v64, tsgn ? frontend::TypeId::Int64() : frontend::TypeId::Uint64(), inner, span);
                        std::string o0 = fresh_reg("to0"), o1 = fresh_reg("to1"), sel = fresh_reg("tos");
                        fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i8 1, 0\n  {} = insertvalue {} {}, {} {}, 1\n  {} = select i1 {}, {} {}, {} zeroinitializer\n",
                                                o0, oll, o1, oll, o0, ill, cv, sel, in_rng, oll, o1, oll);
                        return sel;
                    }
                }
                return coerce_val(ov, from_t, tgt, span);
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeStruct>) {
                std::string st_ll = dst_ll;
                std::string tmp = fresh_reg("ms");
                fn_body_ << std::format("  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n", tmp, st_ll, st_ll, tmp);
                const auto& fs = concrete_struct_fields(dst_t);
                for (const auto& [fname, fop] : r.fields) {
                    std::uint32_t fidx = 0;
                    frontend::TypeId fty = frontend::TypeId::Unknown();
                    bool found = false;
                    for (std::size_t i = 0; i < fs.size(); ++i) {
                        if (fs[i].first == fname) { fidx = static_cast<std::uint32_t>(i); fty = fs[i].second; found = true; break; }
                    }
                    if (!found) continue;
                    std::string fv = emit_operand(fop, fty, span);
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&fop); mv && type_needs_drop(fty)) {
                        const auto& mli = cur_locals_.at(mv->local);
                        if (tt_.get(resolve_type(fty)).kind != frontend::TypeKind::Optional &&
                            tt_.get(resolve_type(fty)).kind != frontend::TypeKind::Fallible) {
                            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", mli.ll_type, mli.alloca_name);
                        }
                    }
                    std::string fll = llvm_type(fty);
                    std::string fp = fresh_reg("msf");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  store {} {}, ptr {}{}\n",
                                            fp, st_ll, tmp, fidx, fll, fv, fp, dbg);
                }
                std::string res = fresh_reg("msv");
                fn_body_ << std::format("  {} = load {}, ptr {}\n", res, st_ll, tmp);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeTuple>) {
                std::string tmp = fresh_reg("mt");
                fn_body_ << std::format("  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n", tmp, dst_ll, dst_ll, tmp);
                const auto& ptypes = tt_.get(dst_t).param_types;
                for (std::size_t i = 0; i < r.elems.size() && i < ptypes.size(); ++i) {
                    frontend::TypeId et = resolve_type(ptypes[i]);
                    std::string ev = emit_operand(r.elems[i], et, span);
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&r.elems[i]); mv && type_needs_drop(et)) {
                        const auto& mli = cur_locals_.at(mv->local);
                        if (tt_.get(et).kind != frontend::TypeKind::Optional &&
                            tt_.get(et).kind != frontend::TypeKind::Fallible) {
                            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", mli.ll_type, mli.alloca_name);
                        }
                    }
                    std::string ell = llvm_type(et);
                    std::string ep = fresh_reg("mte");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  store {} {}, ptr {}{}\n",
                                            ep, dst_ll, tmp, i, ell, ev, ep, dbg);
                }
                std::string res = fresh_reg("mtv");
                fn_body_ << std::format("  {} = load {}, ptr {}\n", res, dst_ll, tmp);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeArray>) {
                if (tt_.get(dst_t).kind == frontend::TypeKind::Array) {
                    frontend::TypeId el_t = resolve_type(tt_.get(dst_t).elem_type);
                    std::string el_ll = llvm_type(el_t);
                    std::string tmp = fresh_reg("ma");
                    fn_body_ << std::format("  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n", tmp, dst_ll, dst_ll, tmp);
                    for (std::size_t i = 0; i < r.elems.size(); ++i) {
                        std::string ev = emit_operand(r.elems[i], el_t, span);
                        std::string ep = fresh_reg("mae");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i64 {}\n  store {} {}, ptr {}{}\n",
                                                ep, dst_ll, tmp, i, el_ll, ev, ep, dbg);
                    }
                    std::string res = fresh_reg("mav");
                    fn_body_ << std::format("  {} = load {}, ptr {}\n", res, dst_ll, tmp);
                    return res;
                }
                // Slice / Vec literal
                frontend::TypeId el_t = elem_type_of_seq(dst_t);
                if (!el_t.is_valid()) el_t = resolve_type(r.elem_type);
                std::string el_ll = llvm_type(el_t);
                auto [esz, ea] = type_size_align(el_t);
                std::string vp = fresh_reg("mv");
                fn_body_ << std::format("  {} = alloca %cfire.vec\n", vp);
                fn_body_ << std::format("  call void @cfire_ll_vec_init_cap(ptr {}, {} {}, {} {}, {} {}, {} {}){}\n",
                                        vp, size_ty_, esz, size_ty_, ea, size_ty_, r.elems.size(), size_ty_, r.elems.size(), dbg);
                for (std::size_t i = 0; i < r.elems.size(); ++i) {
                    std::string ev = emit_operand(r.elems[i], el_t, span);
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&r.elems[i]); mv && type_needs_drop(el_t)) {
                        const auto& mli = cur_locals_.at(mv->local);
                        if (tt_.get(el_t).kind != frontend::TypeKind::Optional &&
                            tt_.get(el_t).kind != frontend::TypeKind::Fallible) {
                            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", mli.ll_type, mli.alloca_name);
                        }
                    }
                    std::string ep = fresh_reg("mve");
                    fn_body_ << std::format("  {} = call ptr @cfire_ll_vec_elem_ptr(ptr {}, {} {}, i64 {}, ptr {}, i32 {})\n",
                                            ep, vp, size_ty_, esz, i, intern_str(span.source_path), span.line);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", el_ll, ev, ep);
                }
                std::string res = fresh_reg("mvv");
                fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n", res, vp);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeEnum>) {
                const auto* em = find_enum_meta(dst_t);
                if (!em) {
                    if (auto it = enums_by_sym_.find(r.enum_sym); it != enums_by_sym_.end()) em = it->second;
                }
                if (!em || !em->is_tagged_union) {
                    return std::to_string(r.variant_idx);
                }
                std::string enum_ll = llvm_type(dst_t);
                std::string tmp = fresh_reg("me");
                fn_body_ << std::format("  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n", tmp, enum_ll, enum_ll, tmp);
                std::string tp = fresh_reg("met");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i32 {}, ptr {}{}\n",
                                        tp, enum_ll, tmp, r.variant_idx, tp, dbg);
                if (!r.payload.empty()) {
                    auto pts = concrete_variant_payloads(*em, dst_t, r.variant_idx);
                    std::string pay_ptr = fresh_reg("mep");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", pay_ptr, enum_ll, tmp);
                    std::string pay_ll = variant_payload_ll_type(*em, dst_t, r.variant_idx);
                    for (std::size_t i = 0; i < r.payload.size() && i < pts.size(); ++i) {
                        std::string pv = emit_operand(r.payload[i], pts[i], span);
                        std::string pll = llvm_type(pts[i]);
                        std::string fp = fresh_reg("mepf");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  store {} {}, ptr {}{}\n",
                                                fp, pay_ll, pay_ptr, i, pll, pv, fp, dbg);
                    }
                }
                std::string res = fresh_reg("mev");
                fn_body_ << std::format("  {} = load {}, ptr {}\n", res, enum_ll, tmp);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvSliceRange>) {
                frontend::TypeId ot = operand_type(r.object);
                std::string st_v = r.start ? coerce_to_i64(emit_operand(*r.start, frontend::TypeId::Int64(), span), operand_type(*r.start)) : "0";
                std::string en_v = r.end ? coerce_to_i64(emit_operand(*r.end, frontend::TypeId::Int64(), span), operand_type(*r.end)) : "0";
                if (is_any_str_type(ot)) {
                    auto [sp, sl] = str_data_and_len(r.object, span);
                    std::string outp = fresh_reg("ss");
                    fn_body_ << std::format("  {} = alloca %cfire.str_view\n", outp);
                    fn_body_ << std::format("  call void @cfire_ll_str_slice(ptr {}, {} {}, i64 {}, i64 {}, i8 {}, i8 {}, ptr {}, i32 {}, ptr {}){}\n",
                                            sp, size_ty_, sl, st_v, en_v, r.start ? 1 : 0, r.end ? 1 : 0,
                                            intern_str(span.source_path), span.line, outp, dbg);
                    if (is_str_owned_type(dst_t)) {
                        std::string op_ = fresh_reg("sso");
                        fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_from_view(ptr {}, ptr {})\n", op_, outp, op_);
                        std::string res = fresh_reg("ssr");
                        fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", res, op_);
                        return res;
                    }
                    std::string res = fresh_reg("ssv");
                    fn_body_ << std::format("  {} = load %cfire.str_view, ptr {}\n", res, outp);
                    return res;
                }
                frontend::TypeId uot = unwrap_borrows(resolve_type(ot));
                frontend::TypeId el_t = elem_type_of_seq(ot);
                auto [esz, ea] = type_size_align(el_t);
                std::string vp;
                if (tt_.get(uot).kind == frontend::TypeKind::Array) {
                    std::string arr_p;
                    if (const auto* cp = std::get_if<ir::MirOpCopy>(&r.object)) arr_p = cur_locals_.at(cp->local).alloca_name;
                    else if (const auto* mv = std::get_if<ir::MirOpMove>(&r.object)) arr_p = cur_locals_.at(mv->local).alloca_name;
                    else if (const auto* br = std::get_if<ir::MirOpBorrow>(&r.object)) arr_p = cur_locals_.at(br->local).alloca_name;
                    else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&r.object)) arr_p = emit_place_ptr(pr->place, span);
                    else {
                        std::string av = emit_operand(r.object, ot, span);
                        std::string all = llvm_type(ot);
                        arr_p = fresh_reg("arp");
                        fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", arr_p, all, all, av, arr_p);
                    }
                    vp = fresh_reg("avsp");
                    std::string v0 = fresh_reg("av0"), v1 = fresh_reg("av1");
                    fn_body_ << std::format("  {} = insertvalue %cfire.vec zeroinitializer, ptr {}, 0\n", v0, arr_p);
                    fn_body_ << std::format("  {} = insertvalue %cfire.vec {}, {} {}, 1\n", v1, v0, size_ty_, tt_.get(uot).array_len);
                    fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n", vp, v1, vp);
                } else {
                    std::string vv = emit_operand(r.object, ot, span);
                    vp = fresh_reg("vsp");
                    fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n", vp, vv, vp);
                }
                std::string outp = fresh_reg("vs");
                fn_body_ << std::format("  {} = alloca %cfire.vec\n", outp);
                fn_body_ << std::format("  call void @cfire_ll_vec_slice_copy(ptr {}, {} {}, {} {}, i64 {}, i64 {}, i8 {}, i8 {}, ptr {}, i32 {}, ptr {}){}\n",
                                        vp, size_ty_, esz, size_ty_, ea, st_v, en_v, r.start ? 1 : 0, r.end ? 1 : 0,
                                        intern_str(span.source_path), span.line, outp, dbg);
                std::string res = fresh_reg("vsr");
                fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n", res, outp);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvLen>) {
                frontend::TypeId ot = operand_type(r.object);
                if (r.is_str || is_any_str_type(ot)) {
                    auto [_sp, sl] = str_data_and_len(r.object, span);
                    return coerce_to_i64(sl, frontend::TypeId::Usize());
                }
                if (tt_.get(unwrap_borrows(ot)).kind == frontend::TypeKind::Array) {
                    return std::to_string(tt_.get(unwrap_borrows(ot)).array_len);
                }
                std::string vv = emit_operand(r.object, ot, span);
                std::string l = fresh_reg("vl");
                fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 1\n", l, vv);
                return coerce_to_i64(l, frontend::TypeId::Usize());
            } else if constexpr (std::is_same_v<T, ir::MirRvIsSome>) {
                frontend::TypeId ot = operand_type(r.opt);
                std::string v = emit_operand(r.opt, ot, span);
                std::string oll = llvm_type(ot);
                std::string f0 = fresh_reg("tag");
                std::string res = fresh_reg("btag");
                fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = icmp ne i8 {}, 0\n", f0, oll, v, res, f0);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvIsOk>) {
                frontend::TypeId ot = operand_type(r.res);
                std::string v = emit_operand(r.res, ot, span);
                std::string oll = llvm_type(ot);
                std::string f0 = fresh_reg("tag");
                std::string res = fresh_reg("btag");
                fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = icmp ne i8 {}, 0\n", f0, oll, v, res, f0);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvUnwrapSome>) {
                frontend::TypeId ot = operand_type(r.opt);
                std::string v = emit_operand(r.opt, ot, span);
                std::string oll = llvm_type(ot);
                std::string res = fresh_reg("uw");
                fn_body_ << std::format("  {} = extractvalue {} {}, 1\n", res, oll, v);
                if (auto lid = take_local_id_of(r.opt)) {
                    frontend::TypeId inner = tt_.unwrap_optional(ot);
                    if (type_needs_drop(inner)) {
                        std::string a = cur_locals_.at(*lid).alloca_name;
                        std::string p0 = fresh_reg("uwo0");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 0, ptr {}\n",
                                                p0, oll, a, p0);
                    }
                }
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvUnwrapOk>) {
                frontend::TypeId ot = operand_type(r.res);
                std::string v = emit_operand(r.res, ot, span);
                std::string oll = llvm_type(ot);
                std::string res = fresh_reg("uw");
                fn_body_ << std::format("  {} = extractvalue {} {}, 1\n", res, oll, v);
                if (auto lid = take_local_id_of(r.res)) {
                    frontend::TypeId inner = tt_.unwrap_fallible(ot);
                    if (type_needs_drop(inner)) {
                        std::string a = cur_locals_.at(*lid).alloca_name;
                        std::string inner_ll = llvm_type(inner);
                        std::string p1 = fresh_reg("uwok1");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store {} zeroinitializer, ptr {}\n",
                                                p1, oll, a, inner_ll, p1);
                    }
                }
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvUnwrapErr>) {
                frontend::TypeId ot = operand_type(r.res);
                std::string v = emit_operand(r.res, ot, span);
                std::string oll = llvm_type(ot);
                unsigned err_idx = (tt_.get(ot).elem_type.is_valid() && tt_.get(tt_.get(ot).elem_type).kind != frontend::TypeKind::Void) ? 2u : 1u;
                std::string raw_e = fresh_reg("uwe");
                std::string sp_e = fresh_reg("uwep");
                std::string dp_e = fresh_reg("uwed");
                std::string res = fresh_reg("uwec");
                fn_body_ << std::format("  {} = extractvalue {} {}, {}\n", raw_e, oll, v, err_idx);
                fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n", sp_e, raw_e, sp_e);
                fn_body_ << std::format("  {} = alloca %cfire.error\n  call void @cfire_ll_error_clone(ptr {}, ptr {})\n", dp_e, sp_e, dp_e);
                fn_body_ << std::format("  {} = load %cfire.error, ptr {}\n", res, dp_e);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvEnumDiscriminant>) {
                frontend::TypeId ot = operand_type(r.enum_val);
                std::string v = emit_operand(r.enum_val, ot, span);
                if (!is_tagged_enum_type(ot)) return v;
                std::string ell = llvm_type(ot);
                std::string res = fresh_reg("disc");
                fn_body_ << std::format("  {} = extractvalue {} {}, 0\n", res, ell, v);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvErrorPushFrame>) {
                std::string ev = emit_operand(r.err, frontend::TypeId::Error(), span);
                std::string ep = fresh_reg("efp");
                fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n", ep, ev, ep);
                fn_body_ << std::format("  call void @cfire_ll_error_push_frame(ptr {}, ptr {}, i32 {}, ptr {}){}\n",
                                        ep, intern_str(r.file), r.line, intern_str(r.fn_name), dbg);
                std::string res = fresh_reg("efr");
                fn_body_ << std::format("  {} = load %cfire.error, ptr {}\n", res, ep);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeContainer>) {
                if (r.kind == ir::IrMakeKind::Own) {
                    frontend::TypeId inner = resolve_type(tt_.get(dst_t).elem_type);
                    auto [isz, ia] = type_size_align(inner);
                    std::string p = fresh_reg("own");
                    fn_body_ << std::format("  {} = call ptr @cfire_ll_alloc({} {}, {} {}){}\n",
                                            p, size_ty_, isz, size_ty_, ia, dbg);
                    if (!r.args.empty()) {
                        std::string v = emit_operand(r.args[0], inner, span);
                        fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(inner), v, p);
                    }
                    return p;
                }
                if (r.kind == ir::IrMakeKind::Shared) {
                    frontend::TypeId inner = resolve_type(tt_.get(dst_t).elem_type);
                    std::string box_ll = shared_box_ll_type(inner);
                    auto [bsz, ba] = shared_box_size_align(inner);
                    std::string p = fresh_reg("sh");
                    std::string rc_p = fresh_reg("shrc");
                    std::string val_p = fresh_reg("shvp");
                    fn_body_ << std::format("  {} = call ptr @cfire_ll_alloc({} {}, {} {}){}\n",
                                            p, size_ty_, bsz, size_ty_, ba, dbg);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i64 1, ptr {}\n",
                                            rc_p, box_ll, p, rc_p);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n",
                                            val_p, box_ll, p);
                    std::string ill = llvm_type(inner);
                    if (!r.args.empty()) {
                        std::string v = emit_operand(r.args[0], inner, span);
                        fn_body_ << std::format("  store {} {}, ptr {}\n", ill, v, val_p);
                        if (const auto* mv = std::get_if<ir::MirOpMove>(&r.args[0]); mv && type_needs_drop(inner)) {
                            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ill, cur_locals_.at(mv->local).alloca_name);
                        }
                    } else {
                        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ill, val_p);
                    }
                    return p;
                }
                if ((r.kind == ir::IrMakeKind::UserCtor || r.kind == ir::IrMakeKind::StdlibCtor) && is_sync_channel_type(r.target_type)) {
                    frontend::TypeId el_t = sync_generic_arg(r.target_type);
                    auto [esz, ea] = type_size_align(el_t);
                    std::string cap_v = r.args.empty() ? "0" : coerce_to_i64(emit_operand(r.args[0], frontend::TypeId::Int64(), span), operand_type(r.args[0]));
                    if (ptr_bits_ == 32 && !r.args.empty()) {
                        std::string c32 = fresh_reg("cc32");
                        fn_body_ << std::format("  {} = trunc i64 {} to i32\n", c32, cap_v);
                        cap_v = c32;
                    }
                    std::string dfn = type_needs_drop(el_t) ? ensure_drop_helper(el_t) : "null";
                    extern_c_decls_.try_emplace("cfire_chan_create", std::format("declare ptr @cfire_chan_create({}, {}, {}, ptr)", size_ty_, size_ty_, size_ty_));
                    std::string ch = fresh_reg("ch");
                    fn_body_ << std::format("  {} = call ptr @cfire_chan_create({} {}, {} {}, {} {}, ptr {}){}\n",
                                            ch, size_ty_, cap_v, size_ty_, esz, size_ty_, ea, dfn, dbg);
                    return ch;
                }
                if ((r.kind == ir::IrMakeKind::UserCtor || r.kind == ir::IrMakeKind::StdlibCtor) && is_sync_mutex_type(r.target_type)) {
                    frontend::TypeId el_t = sync_generic_arg(r.target_type);
                    if (el_t.is_void()) {
                        extern_c_decls_.try_emplace("cfire_mutex_create", "declare ptr @cfire_mutex_create()");
                        std::string mu = fresh_reg("mu");
                        fn_body_ << std::format("  {} = call ptr @cfire_mutex_create(){}\n", mu, dbg);
                        return mu;
                    }
                    auto [esz, ea] = type_size_align(el_t);
                    std::string ell = llvm_type(el_t);
                    std::string ip = fresh_reg("mip");
                    fn_body_ << std::format("  {} = alloca {}\n", ip, ell);
                    if (!r.args.empty()) {
                        std::string v = emit_operand(r.args[0], el_t, span);
                        fn_body_ << std::format("  store {} {}, ptr {}\n", ell, v, ip);
                        if (const auto* mv = std::get_if<ir::MirOpMove>(&r.args[0]); mv && type_needs_drop(el_t)) {
                            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ell, cur_locals_.at(mv->local).alloca_name);
                        }
                    } else {
                        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ell, ip);
                    }
                    std::string dfn = type_needs_drop(el_t) ? ensure_drop_helper(el_t) : "null";
                    extern_c_decls_.try_emplace("cfire_mutex_box_create", std::format("declare ptr @cfire_mutex_box_create(ptr, {}, {}, ptr)", size_ty_, size_ty_));
                    std::string mu = fresh_reg("mub");
                    fn_body_ << std::format("  {} = call ptr @cfire_mutex_box_create(ptr {}, {} {}, {} {}, ptr {}){}\n",
                                            mu, ip, size_ty_, esz, size_ty_, ea, dfn, dbg);
                    return mu;
                }
                if ((r.kind == ir::IrMakeKind::UserCtor || r.kind == ir::IrMakeKind::StdlibCtor) && is_sync_atomic_type(r.target_type)) {
                    frontend::TypeId el_t = sync_generic_arg(r.target_type);
                    auto [esz, _] = type_size_align(el_t);
                    std::string iv = r.args.empty() ? "0" : atomic_val_to_u64(emit_operand(r.args[0], el_t, span), el_t);
                    extern_c_decls_.try_emplace("cfire_atomic_create", "declare ptr @cfire_atomic_create(i64, i8)");
                    std::string at = fresh_reg("atm");
                    fn_body_ << std::format("  {} = call ptr @cfire_atomic_create(i64 {}, i8 {}){}\n", at, iv, esz, dbg);
                    return at;
                }
                if (r.kind == ir::IrMakeKind::Set || r.kind == ir::IrMakeKind::Map ||
                    r.kind == ir::IrMakeKind::SortedSet || r.kind == ir::IrMakeKind::SortedMap ||
                    r.kind == ir::IrMakeKind::PriorityQueue || r.kind == ir::IrMakeKind::MinQueue ||
                    r.kind == ir::IrMakeKind::Deque) {
                    return emit_col_make(r, dst_t, span);
                }
                if (r.kind == ir::IrMakeKind::StdlibCtor && r.args.empty()) {
                    return "zeroinitializer";
                }
                if (r.kind == ir::IrMakeKind::Array) {
                    return "zeroinitializer";
                }
                // Slice: make([]T, len[, cap])
                frontend::TypeId el_t = elem_type_of_seq(dst_t);
                auto [esz, ea] = type_size_align(el_t);
                std::string len_v = r.args.empty() ? "0" : coerce_to_i64(emit_operand(r.args[0], frontend::TypeId::Int64(), span), operand_type(r.args[0]));
                std::string cap_v = (r.args.size() >= 2) ? coerce_to_i64(emit_operand(r.args[1], frontend::TypeId::Int64(), span), operand_type(r.args[1])) : len_v;
                if (ptr_bits_ == 32) {
                    std::string l32 = fresh_reg("l32");
                    std::string c32 = fresh_reg("c32");
                    fn_body_ << std::format("  {} = trunc i64 {} to i32\n  {} = trunc i64 {} to i32\n", l32, len_v, c32, cap_v);
                    len_v = l32; cap_v = c32;
                }
                std::string vp = fresh_reg("mk");
                fn_body_ << std::format("  {} = alloca %cfire.vec\n", vp);
                fn_body_ << std::format("  call void @cfire_ll_vec_init_cap(ptr {}, {} {}, {} {}, {} {}, {} {}){}\n",
                                        vp, size_ty_, esz, size_ty_, ea, size_ty_, len_v, size_ty_, cap_v, dbg);
                std::string res = fresh_reg("mkv");
                fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n", res, vp);
                return res;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeClosure>) {
                const auto& env = mir_.closure_envs[r.closure_id];
                std::string fn_ir = fn_ir_name(r.fn_sym);
                if (env.fields.empty()) {
                    std::string c0 = fresh_reg("cl0");
                    fn_body_ << std::format("  {} = insertvalue %cfire.closure zeroinitializer, ptr {}, 0{}\n", c0, fn_ir, dbg);
                    return c0;
                }
                auto [env_sz, env_al] = closure_env_layouts_.at(env.id);
                std::string ec = std::format("%cenv.{}", env.id);
                std::string ev = fresh_reg("cenv");
                fn_body_ << std::format("  {} = call ptr @cfire_ll_alloc({} {}, {} {}){}\n",
                                        ev, size_ty_, env_sz, size_ty_, env_al, dbg);
                std::string memset_nm = require_memset_intrinsic();
                fn_body_ << std::format("  call void {}(ptr {}, i8 0, {} {}, i1 false)\n",
                                        memset_nm, ev, size_ty_, env_sz);
                fn_body_ << std::format("  store i64 1, ptr {}\n", ev);
                for (std::size_t ci = 0; ci < r.captures.size() && ci < env.fields.size(); ++ci) {
                    const auto& fld = env.fields[ci];
                    std::string fp = fresh_reg("cfld");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, ec, ev, ci + 1);
                    if (fld.is_mut_ref) {
                        std::string ptr_v;
                        if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&r.captures[ci])) {
                            ptr_v = cur_locals_.at(mb->local).alloca_name;
                        } else if (const auto* br = std::get_if<ir::MirOpBorrow>(&r.captures[ci])) {
                            ptr_v = cur_locals_.at(br->local).alloca_name;
                        } else if (const auto* cp = std::get_if<ir::MirOpCopy>(&r.captures[ci])) {
                            ptr_v = cur_locals_.at(cp->local).alloca_name;
                        } else if (const auto* mv = std::get_if<ir::MirOpMove>(&r.captures[ci])) {
                            ptr_v = cur_locals_.at(mv->local).alloca_name;
                        } else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&r.captures[ci])) {
                            ptr_v = emit_place_ptr(pr->place, span);
                        } else {
                            ptr_v = emit_operand(r.captures[ci], fld.type, span);
                        }
                        fn_body_ << std::format("  store ptr {}, ptr {}\n", ptr_v, fp);
                    } else {
                        std::string fll = llvm_type(fld.type);
                        if (fll == "void") fll = "i8";
                        std::string cap_v = emit_operand(r.captures[ci], fld.type, span);
                        fn_body_ << std::format("  store {} {}, ptr {}\n", fll, cap_v, fp);
                    }
                }
                std::string c0 = fresh_reg("cl0");
                std::string c1 = fresh_reg("cl1");
                std::string c2 = fresh_reg("cl2");
                std::string drp = std::format("@__cf_cenv_drop_{}", env.id);
                fn_body_ << std::format("  {} = insertvalue %cfire.closure zeroinitializer, ptr {}, 0\n", c0, fn_ir);
                fn_body_ << std::format("  {} = insertvalue %cfire.closure {}, ptr {}, 1\n", c1, c0, ev);
                fn_body_ << std::format("  {} = insertvalue %cfire.closure {}, ptr {}, 2{}\n", c2, c1, drp, dbg);
                return c2;
            } else {
                record_error("unsupported MIR rvalue in --backend=llvm");
                return "zeroinitializer";
            }
        }, rv);
    }

    auto emit_binary(const ir::MirRvBinary& b, frontend::TypeId dst_t, const ir::IrSpan& span) -> std::string {
        std::string dbg = dbg_suffix(span);
        frontend::TypeId lt = resolve_type(operand_type(b.left));
        frontend::TypeId rt = resolve_type(operand_type(b.right));

        // String concat / comparison
        if (b.str_concat || (b.op == "+" && (is_any_str_type(lt) || is_any_str_type(rt)))) {
            auto [ap, al] = str_data_and_len(b.left, span);
            auto [bp, bl] = str_data_and_len(b.right, span);
            std::string outp = fresh_reg("sc");
            fn_body_ << std::format("  {} = alloca %cfire.str\n", outp);
            fn_body_ << std::format("  call void @cfire_ll_str_concat(ptr {}, {} {}, ptr {}, {} {}, ptr {}){}\n",
                                    ap, size_ty_, al, bp, size_ty_, bl, outp, dbg);
            std::string res = fresh_reg("scr");
            fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", res, outp);
            return res;
        }
        if (is_json_value_type(lt) || is_json_value_type(rt)) {
            if (b.op == "==" || b.op == "!=") {
                extern_c_decls_.try_emplace("cfire_ll_json_eq", "declare i8 @cfire_ll_json_eq(ptr, ptr)");
                std::string lv = is_json_value_type(lt) ? emit_operand(b.left, lt, span) : "null";
                std::string rv = is_json_value_type(rt) ? emit_operand(b.right, rt, span) : "null";
                std::string eq = fresh_reg("jeq"), res = fresh_reg("jeqb");
                fn_body_ << std::format("  {} = call i8 @cfire_ll_json_eq(ptr {}, ptr {}){}\n  {} = icmp {} i8 {}, 0\n",
                                        eq, lv, rv, dbg, res, b.op == "==" ? "ne" : "eq", eq);
                return res;
            }
        }
        if ((is_any_str_type(lt) || is_any_str_type(rt)) &&
            (b.op == "==" || b.op == "!=" || b.op == "<" || b.op == "<=" || b.op == ">" || b.op == ">=")) {
            auto [ap, al] = str_data_and_len(b.left, span);
            auto [bp, bl] = str_data_and_len(b.right, span);
            if (b.op == "==" || b.op == "!=") {
                std::string eq = fresh_reg("seq");
                std::string res = fresh_reg("seqb");
                fn_body_ << std::format("  {} = call i8 @cfire_ll_str_eq(ptr {}, {} {}, ptr {}, {} {}){}\n",
                                        eq, ap, size_ty_, al, bp, size_ty_, bl, dbg);
                fn_body_ << std::format("  {} = icmp {} i8 {}, 0\n", res, b.op == "==" ? "ne" : "eq", eq);
                return res;
            }
            std::string cmp = fresh_reg("scmp");
            std::string res = fresh_reg("scmpb");
            fn_body_ << std::format("  {} = call i32 @cfire_ll_str_cmp(ptr {}, {} {}, ptr {}, {} {}){}\n",
                                    cmp, ap, size_ty_, al, bp, size_ty_, bl, dbg);
            std::string pred = (b.op == "<") ? "slt" : (b.op == "<=") ? "sle" : (b.op == ">") ? "sgt" : "sge";
            fn_body_ << std::format("  {} = icmp {} i32 {}, 0\n", res, pred, cmp);
            return res;
        }

        // Determine operand common type
        bool is_cmp = (b.op == "==" || b.op == "!=" || b.op == "<" || b.op == "<=" || b.op == ">" || b.op == ">=");
        frontend::TypeId op_t = is_cmp ? (lt.is_valid() ? lt : rt) : (dst_t.is_valid() ? dst_t : lt);
        std::string oll = llvm_type(op_t);
        std::string lv = emit_operand(b.left, op_t, span);
        std::string rv = emit_operand(b.right, op_t, span);
        const auto ok = tt_.get(op_t).kind;

        // Logical bool ops
        if (b.op == "&&" || b.op == "and") {
            std::string res = fresh_reg("and");
            fn_body_ << std::format("  {} = and i1 {}, {}{}\n", res, lv, rv, dbg);
            return res;
        }
        if (b.op == "||" || b.op == "or") {
            std::string res = fresh_reg("or");
            fn_body_ << std::format("  {} = or i1 {}, {}{}\n", res, lv, rv, dbg);
            return res;
        }

        // Comparisons
        if (is_cmp) {
            std::string res = fresh_reg("cmp");
            if (is_float_kind(ok)) {
                std::string p = (b.op == "==") ? "oeq" : (b.op == "!=") ? "une" : (b.op == "<") ? "olt" :
                                   (b.op == "<=") ? "ole" : (b.op == ">") ? "ogt" : "oge";
                fn_body_ << std::format("  {} = fcmp {} {} {}, {}{}\n", res, p, oll, lv, rv, dbg);
                return res;
            }
            if (b.op == "==" || b.op == "!=") {
                if (ok == frontend::TypeKind::Optional &&
                    (std::holds_alternative<ir::MirConstNone>(b.left) || std::holds_alternative<ir::MirConstNone>(b.right))) {
                    std::string ov = std::holds_alternative<ir::MirConstNone>(b.right) ? lv : rv;
                    std::string tg = fresh_reg("otg");
                    fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = icmp {} i8 {}, 0{}\n",
                                            tg, oll, ov, res, b.op == "==" ? "eq" : "ne", tg, dbg);
                    return res;
                }
                fn_body_ << std::format("  {} = icmp {} {} {}, {}{}\n", res, b.op == "==" ? "eq" : "ne", oll, lv, rv, dbg);
                return res;
            }
            bool sgn = is_signed_int_kind(ok) || is_plain_enum_type(op_t);
            std::string p = (b.op == "<") ? (sgn ? "slt" : "ult") :
                            (b.op == "<=") ? (sgn ? "sle" : "ule") :
                            (b.op == ">") ? (sgn ? "sgt" : "ugt") : (sgn ? "sge" : "uge");
            fn_body_ << std::format("  {} = icmp {} {} {}, {}{}\n", res, p, oll, lv, rv, dbg);
            return res;
        }

        // Float arithmetic
        if (is_float_kind(ok)) {
            std::string res = fresh_reg("fa");
            if (b.op == "+") fn_body_ << std::format("  {} = fadd {} {}, {}{}\n", res, oll, lv, rv, dbg);
            else if (b.op == "-") fn_body_ << std::format("  {} = fsub {} {}, {}{}\n", res, oll, lv, rv, dbg);
            else if (b.op == "*") fn_body_ << std::format("  {} = fmul {} {}, {}{}\n", res, oll, lv, rv, dbg);
            else if (b.op == "/") fn_body_ << std::format("  {} = fdiv {} {}, {}{}\n", res, oll, lv, rv, dbg);
            else if (b.op == "%") fn_body_ << std::format("  {} = frem {} {}, {}{}\n", res, oll, lv, rv, dbg);
            return res;
        }

        // Checked integer arithmetic (`+`, `-`, `*`) via LLVM overflow intrinsics
        if (trap_overflow_ && is_int_kind(ok) && (b.op == "+" || b.op == "-" || b.op == "*")) {
            unsigned bits = int_bits(ok, ptr_bits_);
            std::string sfx = (b.op == "+") ? "add" : (b.op == "-") ? "sub" : "mul";
            std::string op_nm = (is_signed_int_kind(ok) ? "s" : "u") + sfx;
            std::string intr = require_overflow_intrinsic(op_nm, bits);
            std::string pair = fresh_reg("ovf");
            std::string val = fresh_reg("ovv");
            std::string bit = fresh_reg("ovb");
            std::string l_trap = fresh_lbl("ovf.trap");
            std::string l_ok = fresh_lbl("ovf.ok");
            fn_body_ << std::format("  {} = call {{ {}, i1 }} {}({} {}, {} {}){}\n", pair, oll, intr, oll, lv, oll, rv, dbg);
            fn_body_ << std::format("  {} = extractvalue {{ {}, i1 }} {}, 0\n", val, oll, pair);
            fn_body_ << std::format("  {} = extractvalue {{ {}, i1 }} {}, 1\n", bit, oll, pair);
            fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n", bit, l_trap, l_ok);
            fn_body_ << std::format("{}:\n  call void @cfire_ll_panic_at(ptr {}, ptr {}, i32 {}){}\n  unreachable\n",
                                    l_trap, intern_str("integer overflow"), intern_str(span.source_path), span.line, dbg);
            fn_body_ << std::format("{}:\n", l_ok);
            return val;
        }

        // Integer division / remainder (always zero-checked!)
        if (b.op == "/" || b.op == "%") {
            std::string l64 = coerce_to_i64(lv, op_t);
            std::string r64 = coerce_to_i64(rv, op_t);
            std::string fn = is_signed_int_kind(ok)
                ? (b.op == "/" ? "@cfire_ll_sdiv_i64" : "@cfire_ll_srem_i64")
                : (b.op == "/" ? "@cfire_ll_udiv_u64" : "@cfire_ll_urem_u64");
            std::string q = fresh_reg("div");
            fn_body_ << std::format("  {} = call i64 {}(i64 {}, i64 {}, ptr {}, i32 {}){}\n",
                                    q, fn, l64, r64, intern_str(span.source_path), span.line, dbg);
            return coerce_val(q, is_signed_int_kind(ok) ? frontend::TypeId::Int64() : frontend::TypeId::Uint64(), op_t, span);
        }

        std::string res = fresh_reg("ia");
        if (b.op == "+") fn_body_ << std::format("  {} = add {} {}, {}{}\n", res, oll, lv, rv, dbg);
        else if (b.op == "-") fn_body_ << std::format("  {} = sub {} {}, {}{}\n", res, oll, lv, rv, dbg);
        else if (b.op == "*") fn_body_ << std::format("  {} = mul {} {}, {}{}\n", res, oll, lv, rv, dbg);
        else if (b.op == "&") fn_body_ << std::format("  {} = and {} {}, {}{}\n", res, oll, lv, rv, dbg);
        else if (b.op == "|") fn_body_ << std::format("  {} = or {} {}, {}{}\n", res, oll, lv, rv, dbg);
        else if (b.op == "^") fn_body_ << std::format("  {} = xor {} {}, {}{}\n", res, oll, lv, rv, dbg);
        else if (b.op == "<<") fn_body_ << std::format("  {} = shl {} {}, {}{}\n", res, oll, lv, rv, dbg);
        else if (b.op == ">>") fn_body_ << std::format("  {} = {} {} {}, {}{}\n", res, is_signed_int_kind(ok) ? "ashr" : "lshr", oll, lv, rv, dbg);
        return res;
    }

    // -----------------------------------------------------------------------
    // Terminators & Calls
    // -----------------------------------------------------------------------

    void emit_terminator(const ir::MirTerminator& term, const ir::MirFn& fn) {
        std::visit([&](const auto& t) {
            using T = std::decay_t<decltype(t)>;
            if constexpr (std::is_same_v<T, ir::MirTermGoto>) {
                fn_body_ << std::format("  br label %bb.{}\n", t.target);
            } else if constexpr (std::is_same_v<T, ir::MirTermBranch>) {
                std::string cv = emit_operand(t.cond, frontend::TypeId::Bool(), {});
                fn_body_ << std::format("  br i1 {}, label %bb.{}, label %bb.{}\n", cv, t.then_bb, t.else_bb);
            } else if constexpr (std::is_same_v<T, ir::MirTermSwitchInt>) {
                frontend::TypeId dt = operand_type(t.discr);
                std::string dv = emit_operand(t.discr, dt, {});
                std::string dll = llvm_type(dt);
                fn_body_ << std::format("  switch {} {}, label %bb.{} [\n", dll, dv, t.otherwise);
                for (const auto& [val, bb] : t.targets) {
                    fn_body_ << std::format("    {} {}, label %bb.{}\n", dll, val, bb);
                }
                fn_body_ << "  ]\n";
            } else if constexpr (std::is_same_v<T, ir::MirTermCall>) {
                emit_call_term(t);
            } else if constexpr (std::is_same_v<T, ir::MirTermReturn>) {
                frontend::TypeId rt = resolve_type(fn.return_type);
                std::string dbg = dbg_suffix(t.span);
                if (tt_.get(rt).kind == frontend::TypeKind::Void) {
                    fn_body_ << std::format("  ret void{}\n", dbg);
                } else if (!t.value) {
                    std::string rll = llvm_type(rt);
                    if (rll == "{ i8, %cfire.error }") {
                        std::string okv = fresh_reg("okv");
                        fn_body_ << std::format("  {} = insertvalue {{ i8, %cfire.error }} zeroinitializer, i8 1, 0{}\n", okv, dbg);
                        fn_body_ << std::format("  ret {{ i8, %cfire.error }} {}{}\n", okv, dbg);
                    } else {
                        fn_body_ << std::format("  ret {} zeroinitializer{}\n", rll, dbg);
                    }
                } else {
                    std::string rv = emit_operand(*t.value, rt, t.span);
                    fn_body_ << std::format("  ret {} {}{}\n", llvm_type(rt), rv, dbg);
                }
            } else if constexpr (std::is_same_v<T, ir::MirTermPanic>) {
                frontend::TypeId mt = operand_type(t.msg);
                if (is_error_type(mt)) {
                    std::string ev = emit_operand(t.msg, mt, t.span);
                    std::string ep = fresh_reg("pep");
                    std::string mp = fresh_reg("pmp");
                    fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n", ep, ev, ep);
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_error_message(ptr {}, ptr {})\n", mp, ep, mp);
                    fn_body_ << std::format("  call void @cfire_ll_panic_str(ptr {}, ptr {}, i32 {}){}\n  unreachable\n",
                                            mp, intern_str(t.span.source_path), t.span.line, dbg_suffix(t.span));
                } else {
                    std::string sp = store_operand_to_str_ptr(t.msg, t.span);
                    fn_body_ << std::format("  call void @cfire_ll_panic_str(ptr {}, ptr {}, i32 {}){}\n  unreachable\n",
                                            sp, intern_str(t.span.source_path), t.span.line, dbg_suffix(t.span));
                }
            } else if constexpr (std::is_same_v<T, ir::MirTermUnreachable>) {
                fn_body_ << "  unreachable\n";
            } else {
                frontend::TypeId rt = resolve_type(fn.return_type);
                if (tt_.get(rt).kind == frontend::TypeKind::Void) fn_body_ << "  ret void\n";
                else fn_body_ << std::format("  ret {} zeroinitializer\n", llvm_type(rt));
            }
        }, term);
        cur_block_terminated_ = true;
    }

    auto ensure_mono_fn(const ir::MirFn& tmpl, const std::vector<frontend::TypeId>& raw_targs) -> std::string {
        std::vector<frontend::TypeId> targs;
        std::string key = std::to_string(tmpl.sym);
        for (auto ta : raw_targs) {
            auto r = resolve_type(ta);
            targs.push_back(r);
            key += "_" + std::to_string(r.index);
        }
        std::string ir_nm = std::format("@__cf_mono_{}_{}", sanitize_sym(tmpl.debug_name), key);
        if (instantiated_mono_fns_.insert(ir_nm).second) {
            auto tmap = build_type_param_map(tmpl.type_params, targs);
            pending_mono_fns_.push_back(MonoFnReq{&tmpl, std::move(tmap), ir_nm});
        }
        return ir_nm;
    }

    auto resolve_method_fn(const ir::MirCallMethod& cm) -> const ir::MirFn* {
        frontend::TypeId owner = unwrap_borrows(resolve_type(cm.owner_type));
        std::string owner_name = tt_.get(owner).kind == frontend::TypeKind::GenericInst
            ? tt_.get(owner).base_name
            : tt_.get(owner).name;
        std::string owner_stripped = frontend::CheckedFile::strip_pkg_mangle(owner_name);
        for (const auto& fn : mir_.functions) {
            if (fn.debug_name != cm.name || !fn.receiver_local) continue;
            if (*fn.receiver_local >= fn.locals.size()) continue;
            const auto& rd = tt_.get(fn.locals[*fn.receiver_local].type);
            std::string rname = (rd.kind == frontend::TypeKind::GenericInst) ? rd.base_name : rd.name;
            if (rname == owner_name || frontend::CheckedFile::strip_pkg_mangle(rname) == owner_stripped) {
                return &fn;
            }
        }
        return nullptr;
    }

    void emit_call_args_and_invoke(
        const ir::MirFn& target,
        const std::unordered_map<std::string, frontend::TypeId>& tmap,
        const std::string& ir_nm,
        const std::optional<ir::MirOperand>& recv,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::vector<std::string> call_args;
        auto push_param = [&](ir::LocalId lid, const ir::MirOperand& aop) {
            const auto& pl = target.locals[lid];
            frontend::TypeId pty = substitute_type(pl.type, tmap);
            if (pl.is_mut) {
                if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&aop)) {
                    call_args.push_back(std::format("ptr {}", cur_locals_.at(mb->local).alloca_name));
                } else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&aop)) {
                    call_args.push_back(std::format("ptr {}", emit_place_ptr(pr->place, span)));
                } else if (const auto* cp = std::get_if<ir::MirOpCopy>(&aop)) {
                    call_args.push_back(std::format("ptr {}", cur_locals_.at(cp->local).alloca_name));
                } else if (const auto* mv = std::get_if<ir::MirOpMove>(&aop)) {
                    call_args.push_back(std::format("ptr {}", cur_locals_.at(mv->local).alloca_name));
                } else if (const auto* br = std::get_if<ir::MirOpBorrow>(&aop)) {
                    call_args.push_back(std::format("ptr {}", cur_locals_.at(br->local).alloca_name));
                } else {
                    std::string tmp = fresh_reg("mutarg");
                    std::string v = emit_operand(aop, pty, span);
                    fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, llvm_type(pty), llvm_type(pty), v, tmp);
                    call_args.push_back(std::format("ptr {}", tmp));
                }
            } else {
                std::string v = emit_operand(aop, pty, span);
                if (const auto* mv = std::get_if<ir::MirOpMove>(&aop); mv && type_needs_drop(pty)) {
                    const auto& mli = cur_locals_.at(mv->local);
                    if (tt_.get(resolve_type(pty)).kind != frontend::TypeKind::Optional &&
                        tt_.get(resolve_type(pty)).kind != frontend::TypeKind::Fallible) {
                        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", mli.ll_type, mli.alloca_name);
                    }
                }
                call_args.push_back(std::format("{} {}", llvm_type(pty), v));
            }
        };

        if (target.receiver_local && recv) push_param(*target.receiver_local, *recv);
        for (std::size_t i = 0; i < target.param_locals.size() && i < args.size(); ++i) {
            push_param(target.param_locals[i], args[i]);
        }

        frontend::TypeId rty = substitute_type(target.return_type, tmap);
        std::string rll = llvm_type(rty);
        std::string args_str;
        for (std::size_t i = 0; i < call_args.size(); ++i) {
            if (i > 0) args_str += ", ";
            args_str += call_args[i];
        }
        if (rll == "void") {
            fn_body_ << std::format("  call void {}({}){}\n", ir_nm, args_str, dbg);
        } else {
            std::string res = fresh_reg("call");
            fn_body_ << std::format("  {} = call {} {}({}){}\n", res, rll, ir_nm, args_str, dbg);
            if (dest) {
                std::string dp = emit_place_ptr(*dest, span);
                fn_body_ << std::format("  store {} {}, ptr {}{}\n", rll, res, dp, dbg);
            }
        }
    }

    // -----------------------------------------------------------------------
    // 4-ABI `extern "C"` & `import c` Lowering + `cfire::abi::*` Intrinsics
    // -----------------------------------------------------------------------

    auto c_type_str_to_llvm(std::string_view raw) const -> std::string {
        while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front()))) raw.remove_prefix(1);
        while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.remove_suffix(1);
        if (raw.empty() || raw == "void") return "void";
        if (raw.contains('*')) return "ptr";
        if (raw == "bool" || raw == "_Bool") return "i1";
        if (raw == "float") return "float";
        if (raw == "double") return "double";
        if (raw.contains("size_t") || raw.contains("ssize_t") || raw.contains("ptrdiff_t") || raw.contains("uintptr_t") || raw.contains("intptr_t")) {
            return size_ty_;
        }
        if (raw.contains("int64_t") || raw.contains("long long")) return "i64";
        if (raw.contains("int32_t")) return "i32";
        if (raw.contains("int16_t") || raw.contains("short")) return "i16";
        if (raw.contains("int8_t") || raw.contains("char")) return "i8";
        if (raw.contains("long")) {
            return (target_abi_ == LlvmTargetAbi::Win64 || target_abi_ == LlvmTargetAbi::Wasm32) ? "i32" : "i64";
        }
        if (raw.contains("int")) return "i32";
        return "i64";
    }

    enum class CabiAggKind { Scalar, Agg2Word, Agg3Plus };

    auto classify_cabi_type(frontend::TypeId t, std::string_view ll_ty) -> CabiAggKind {
        t = resolve_type(t);
        if (ll_ty == "%cfire.str_view") return CabiAggKind::Agg2Word;
        if (ll_ty == "%cfire.str" || ll_ty == "%cfire.vec" || ll_ty == "%cfire.error" ||
            ll_ty == "%cfire.closure" ||
            ll_ty == "%cfire.kv_view" || ll_ty == "%cfire.kv_owned" || ll_ty == "%cfire.time_calendar") {
            return CabiAggKind::Agg3Plus;
        }
        if (ll_ty.starts_with("%struct.") || ll_ty.starts_with('{')) {
            auto [sz, al] = type_size_align(t);
            const std::size_t ps = ptr_bits_ / 8u;
            if (sz <= 2 * ps) return CabiAggKind::Agg2Word;
            return CabiAggKind::Agg3Plus;
        }
        return CabiAggKind::Scalar;
    }

    // Lowers a value of `ll_ty` into C-ABI parameter strings (appending to `decl_params` & `call_args`).
    void lower_cabi_param(
        const std::string& val,
        frontend::TypeId ty,
        const std::string& ll_ty,
        std::vector<std::string>& decl_params,
        std::vector<std::string>& call_args
    ) {
        auto ak = classify_cabi_type(ty, ll_ty);
        if (ak == CabiAggKind::Scalar) {
            if (ll_ty == "i1") {
                decl_params.push_back("i1 zeroext");
                call_args.push_back(std::format("i1 zeroext {}", val));
            } else {
                decl_params.push_back(ll_ty);
                call_args.push_back(std::format("{} {}", ll_ty, val));
            }
            return;
        }
        std::string tmp = fresh_reg("cap");
        fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, ll_ty, ll_ty, val, tmp);
        if (ak == CabiAggKind::Agg2Word) {
            switch (target_abi_) {
                case LlvmTargetAbi::DarwinArm64: {
                    std::string p2 = fresh_reg("ca2");
                    fn_body_ << std::format("  {} = load [2 x i64], ptr {}\n", p2, tmp);
                    decl_params.push_back("[2 x i64]");
                    call_args.push_back(std::format("[2 x i64] {}", p2));
                    break;
                }
                case LlvmTargetAbi::SysV: {
                    std::string f0p = fresh_reg("c0p");
                    std::string f1p = fresh_reg("c1p");
                    std::string f0 = fresh_reg("c0");
                    std::string f1 = fresh_reg("c1");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  {} = load ptr, ptr {}\n", f0p, ll_ty, tmp, f0, f0p);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = load i64, ptr {}\n", f1p, ll_ty, tmp, f1, f1p);
                    decl_params.push_back("ptr");
                    decl_params.push_back("i64");
                    call_args.push_back(std::format("ptr {}", f0));
                    call_args.push_back(std::format("i64 {}", f1));
                    break;
                }
                case LlvmTargetAbi::Win64:
                    decl_params.push_back("ptr");
                    call_args.push_back(std::format("ptr {}", tmp));
                    break;
                case LlvmTargetAbi::Wasm32:
                    decl_params.push_back(std::format("ptr byval({}) align 4", ll_ty));
                    call_args.push_back(std::format("ptr byval({}) align 4 {}", ll_ty, tmp));
                    break;
            }
            return;
        }
        // Agg3Plus
        switch (target_abi_) {
            case LlvmTargetAbi::DarwinArm64:
            case LlvmTargetAbi::Win64:
                decl_params.push_back("ptr");
                call_args.push_back(std::format("ptr {}", tmp));
                break;
            case LlvmTargetAbi::SysV:
                decl_params.push_back(std::format("ptr byval({}) align 8", ll_ty));
                call_args.push_back(std::format("ptr byval({}) align 8 {}", ll_ty, tmp));
                break;
            case LlvmTargetAbi::Wasm32:
                decl_params.push_back(std::format("ptr byval({}) align 4", ll_ty));
                call_args.push_back(std::format("ptr byval({}) align 4 {}", ll_ty, tmp));
                break;
        }
    }

    auto emit_cabi_call(
        const std::string& c_sym,
        frontend::TypeId ret_ty,
        const std::string& ret_ll,
        const std::vector<std::tuple<std::string, frontend::TypeId, std::string>>& raw_args,
        const ir::IrSpan& span
    ) -> std::string {
        std::string dbg = dbg_suffix(span);
        std::vector<std::string> decl_params;
        std::vector<std::string> call_args;

        auto ret_kind = (ret_ll == "void") ? CabiAggKind::Scalar : classify_cabi_type(ret_ty, ret_ll);
        bool use_sret = false;
        std::string sret_ptr;
        std::string decl_ret = ret_ll;
        std::string call_ret = ret_ll;

        if (ret_ll == "i1") {
            decl_ret = "zeroext i1";
            call_ret = "zeroext i1";
        } else if (ret_kind == CabiAggKind::Agg2Word) {
            switch (target_abi_) {
                case LlvmTargetAbi::DarwinArm64:
                    decl_ret = "[2 x i64]";
                    call_ret = "[2 x i64]";
                    break;
                case LlvmTargetAbi::SysV:
                    decl_ret = "{ ptr, i64 }";
                    call_ret = "{ ptr, i64 }";
                    break;
                case LlvmTargetAbi::Win64:
                    use_sret = true;
                    decl_ret = "void";
                    call_ret = "void";
                    sret_ptr = fresh_reg("sret");
                    fn_body_ << std::format("  {} = alloca {}\n", sret_ptr, ret_ll);
                    decl_params.push_back(std::format("ptr sret({}) align 8", ret_ll));
                    call_args.push_back(std::format("ptr sret({}) align 8 {}", ret_ll, sret_ptr));
                    break;
                case LlvmTargetAbi::Wasm32:
                    use_sret = true;
                    decl_ret = "void";
                    call_ret = "void";
                    sret_ptr = fresh_reg("sret");
                    fn_body_ << std::format("  {} = alloca {}\n", sret_ptr, ret_ll);
                    decl_params.push_back(std::format("ptr sret({}) align 4", ret_ll));
                    call_args.push_back(std::format("ptr sret({}) align 4 {}", ret_ll, sret_ptr));
                    break;
            }
        } else if (ret_kind == CabiAggKind::Agg3Plus) {
            use_sret = true;
            decl_ret = "void";
            call_ret = "void";
            unsigned al = (target_abi_ == LlvmTargetAbi::Wasm32) ? 4u : 8u;
            sret_ptr = fresh_reg("sret");
            fn_body_ << std::format("  {} = alloca {}\n", sret_ptr, ret_ll);
            decl_params.push_back(std::format("ptr sret({}) align {}", ret_ll, al));
            call_args.push_back(std::format("ptr sret({}) align {} {}", ret_ll, al, sret_ptr));
        }

        for (const auto& [v, t, ll] : raw_args) {
            lower_cabi_param(v, t, ll, decl_params, call_args);
        }

        std::string decl_sig;
        for (std::size_t i = 0; i < decl_params.size(); ++i) {
            if (i > 0) decl_sig += ", ";
            decl_sig += decl_params[i];
        }
        std::string call_sig;
        for (std::size_t i = 0; i < call_args.size(); ++i) {
            if (i > 0) call_sig += ", ";
            call_sig += call_args[i];
        }
        extern_c_decls_.try_emplace(c_sym, std::format("declare {} @{}({})", decl_ret, c_sym, decl_sig));

        if (call_ret == "void") {
            fn_body_ << std::format("  call void @{}({}){}\n", c_sym, call_sig, dbg);
            if (use_sret) {
                std::string res = fresh_reg("cr");
                fn_body_ << std::format("  {} = load {}, ptr {}\n", res, ret_ll, sret_ptr);
                return res;
            }
            return {};
        }
        std::string raw_r = fresh_reg("cr");
        fn_body_ << std::format("  {} = call {} @{}({}){}\n", raw_r, call_ret, c_sym, call_sig, dbg);
        if (ret_kind == CabiAggKind::Agg2Word &&
            (target_abi_ == LlvmTargetAbi::DarwinArm64 || target_abi_ == LlvmTargetAbi::SysV)) {
            std::string tmp = fresh_reg("crt");
            std::string res = fresh_reg("crv");
            fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n  {} = load {}, ptr {}\n",
                                    tmp, ret_ll, decl_ret, raw_r, tmp, res, ret_ll, tmp);
            return res;
        }
        return raw_r;
    }

    void emit_extern_c_call(const ir::MirFn& tgt, const std::vector<ir::MirOperand>& args, const std::optional<ir::MirPlace>& dest, const ir::IrSpan& span) {
        std::string c_sym = tgt.debug_name;
        if (c_sym.empty()) c_sym = std::string(mir_.sym_name(tgt.sym));
        std::vector<std::tuple<std::string, frontend::TypeId, std::string>> raw_args;
        for (std::size_t i = 0; i < tgt.param_locals.size() && i < args.size(); ++i) {
            const auto& pl = tgt.locals[tgt.param_locals[i]];
            frontend::TypeId pty = resolve_type(pl.type);
            std::string pll = pl.is_mut ? "ptr" : llvm_type(pty);
            if (pl.is_mut) {
                std::string pv;
                if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&args[i])) pv = cur_locals_.at(mb->local).alloca_name;
                else if (const auto* br = std::get_if<ir::MirOpBorrow>(&args[i])) pv = cur_locals_.at(br->local).alloca_name;
                else if (const auto* cp = std::get_if<ir::MirOpCopy>(&args[i])) pv = cur_locals_.at(cp->local).alloca_name;
                else if (const auto* mv = std::get_if<ir::MirOpMove>(&args[i])) pv = cur_locals_.at(mv->local).alloca_name;
                else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&args[i])) pv = emit_place_ptr(pr->place, span);
                else {
                    pv = emit_operand(args[i], pty, span);
                }
                raw_args.emplace_back(std::move(pv), pty, "ptr");
            } else {
                raw_args.emplace_back(emit_operand(args[i], pty, span), pty, std::move(pll));
            }
        }
        frontend::TypeId rty = resolve_type(tgt.return_type);
        std::string rll = llvm_type(rty);
        std::string res = emit_cabi_call(c_sym, rty, rll, raw_args, span);
        if (dest && rll != "void") {
            fn_body_ << std::format("  store {} {}, ptr {}{}\n", rll, res, emit_place_ptr(*dest, span), dbg_suffix(span));
        }
    }

    auto take_local_id_of(const ir::MirOperand& op) const -> std::optional<ir::LocalId> {
        if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) return cp->local;
        if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) return mv->local;
        return std::nullopt;
    }

    void emit_abi_intrinsic_call(
        std::string_view sn,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        frontend::TypeId dst_t = dest ? place_type(*dest) : frontend::TypeId::Void();
        auto store_res = [&](const std::string& v, const std::string& ll) {
            if (dest) {
                fn_body_ << std::format("  store {} {}, ptr {}{}\n", ll, v, emit_place_ptr(*dest, span), dbg);
            }
        };
        auto to_str_view_val = [&](const ir::MirOperand& op) -> std::string {
            auto [p, l] = str_data_and_len(op, span);
            std::string v0 = fresh_reg("sv0");
            std::string v1 = fresh_reg("sv1");
            fn_body_ << std::format("  {} = insertvalue %cfire.str_view zeroinitializer, ptr {}, 0\n", v0, p);
            fn_body_ << std::format("  {} = insertvalue %cfire.str_view {}, {} {}, 1\n", v1, v0, size_ty_, l);
            return v1;
        };

        if (sn == "cfire::abi::empty_error" || sn == "cfire::abi::error") {
            if (args.empty()) {
                store_res("zeroinitializer", "%cfire.error");
            } else {
                auto [mp, ml] = str_data_and_len(args[0], span);
                std::string code = (args.size() > 1)
                    ? coerce_val(emit_operand(args[1], frontend::TypeId::Int32(), span), operand_type(args[1]), frontend::TypeId::Int32(), span)
                    : "0";
                std::string ep = fresh_reg("abe");
                std::string ev = fresh_reg("abev");
                fn_body_ << std::format("  {} = alloca %cfire.error\n  call void @cfire_ll_error_make_code(i32 {}, ptr {}, {} {}, ptr {}){}\n  {} = load %cfire.error, ptr {}\n",
                                        ep, code, mp, size_ty_, ml, ep, dbg, ev, ep);
                store_res(ev, "%cfire.error");
            }
            return;
        }
        if (sn == "cfire::abi::ok" && !args.empty()) {
            std::string st = coerce_val(emit_operand(args[0], frontend::TypeId::Int32(), span), operand_type(args[0]), frontend::TypeId::Int32(), span);
            std::string b = fresh_reg("aok");
            fn_body_ << std::format("  {} = icmp eq i32 {}, 0\n", b, st);
            store_res(b, "i1");
            return;
        }
        if ((sn == "cfire::abi::view" || sn == "cfire::abi::str_view" || sn == "cfire::abi::to_sv") && !args.empty()) {
            store_res(to_str_view_val(args[0]), "%cfire.str_view");
            return;
        }
        if (sn == "cfire::abi::bytes_view" && !args.empty()) {
            frontend::TypeId at = resolve_type(operand_type(args[0]));
            std::string ptr_v, len_v;
            if (is_any_str_type(at)) {
                std::tie(ptr_v, len_v) = str_data_and_len(args[0], span);
            } else {
                std::string vv = emit_operand(args[0], at, span);
                std::string vll = llvm_type(at);
                ptr_v = fresh_reg("bvp");
                len_v = fresh_reg("bvl");
                fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n", ptr_v, vll, vv, len_v, vll, vv);
            }
            std::string b0 = fresh_reg("bv0");
            std::string b1 = fresh_reg("bv1");
            fn_body_ << std::format("  {} = insertvalue %cfire.str_view zeroinitializer, ptr {}, 0\n", b0, ptr_v);
            fn_body_ << std::format("  {} = insertvalue %cfire.str_view {}, {} {}, 1\n", b1, b0, size_ty_, len_v);
            store_res(b1, "%cfire.str_view");
            return;
        }
        if ((sn == "cfire::abi::bytes_mut_ptr" || sn == "cfire::abi::slice_data" ||
             sn == "cfire::abi::str_views_ptr" || sn == "cfire::abi::f32_ptr" || sn == "cfire::abi::f32_mut_ptr") && !args.empty()) {
            frontend::TypeId at = resolve_type(operand_type(args[0]));
            std::string v = emit_operand(args[0], at, span);
            std::string vll = llvm_type(at);
            std::string p = fresh_reg("ap");
            fn_body_ << std::format("  {} = extractvalue {} {}, 0\n", p, vll, v);
            store_res(p, "ptr");
            return;
        }
        if (sn == "cfire::abi::slice_len" && !args.empty()) {
            frontend::TypeId at = resolve_type(operand_type(args[0]));
            std::string v = emit_operand(args[0], at, span);
            std::string vll = llvm_type(at);
            std::string l = fresh_reg("al");
            fn_body_ << std::format("  {} = extractvalue {} {}, 1\n", l, vll, v);
            store_res(l, size_ty_);
            return;
        }
        if (sn == "cfire::abi::owned_str_empty") {
            store_res("zeroinitializer", "%cfire.str");
            return;
        }
        if (sn == "cfire::abi::owned_bytes_empty") {
            store_res("zeroinitializer", "%cfire.vec");
            return;
        }
        if (sn == "cfire::abi::take_str" && !args.empty()) {
            std::string val;
            if (auto lid = take_local_id_of(args[0])) {
                std::string a = cur_locals_.at(*lid).alloca_name;
                val = fresh_reg("ts");
                fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str zeroinitializer, ptr {}\n", val, a, a);
            } else {
                val = emit_operand(args[0], frontend::TypeId::Str(), span);
            }
            store_res(val, "%cfire.str");
            return;
        }
        if (sn == "cfire::abi::take_bytes" && !args.empty()) {
            std::string val;
            if (auto lid = take_local_id_of(args[0])) {
                std::string a = cur_locals_.at(*lid).alloca_name;
                val = fresh_reg("tb");
                fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  store %cfire.vec zeroinitializer, ptr {}\n", val, a, a);
            } else {
                val = emit_operand(args[0], operand_type(args[0]), span);
            }
            store_res(val, "%cfire.vec");
            return;
        }
        if (sn == "cfire::abi::take_err" && !args.empty()) {
            std::string val;
            if (auto lid = take_local_id_of(args[0])) {
                std::string a = cur_locals_.at(*lid).alloca_name;
                val = fresh_reg("te");
                fn_body_ << std::format("  {} = load %cfire.error, ptr {}\n  store %cfire.error zeroinitializer, ptr {}\n", val, a, a);
            } else {
                val = emit_operand(args[0], frontend::TypeId::Error(), span);
            }
            store_res(val, "%cfire.error");
            return;
        }
        if (sn == "cfire::abi::null_handle" || sn == "cfire::abi::null_owned_str_ptr") {
            store_res("null", "ptr");
            return;
        }
        if (sn == "cfire::abi::is_null" && !args.empty()) {
            std::string p = emit_operand(args[0], operand_type(args[0]), span);
            std::string b = fresh_reg("isn");
            fn_body_ << std::format("  {} = icmp eq ptr {}, null\n", b, p);
            store_res(b, "i1");
            return;
        }
        if (sn == "cfire::abi::borrow_handle" && !args.empty()) {
            std::string p = emit_operand(args[0], operand_type(args[0]), span);
            store_res(p, "ptr");
            return;
        }
        if (sn == "cfire::abi::to_str" && !args.empty()) {
            std::string sv = to_str_view_val(args[0]);
            std::string sp = fresh_reg("tsv");
            std::string op = fresh_reg("tso");
            std::string ov = fresh_reg("tsov");
            fn_body_ << std::format("  {} = alloca %cfire.str_view\n  store %cfire.str_view {}, ptr {}\n", sp, sv, sp);
            fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_from_view(ptr {}, ptr {}){}\n  {} = load %cfire.str, ptr {}\n",
                                    op, sp, op, dbg, ov, op);
            store_res(ov, "%cfire.str");
            return;
        }
        if (sn == "cfire::abi::app_version" || sn == "cfire::abi::app_build") {
            std::string v = (sn == "cfire::abi::app_version")
                ? (plan_.version.empty() ? "0.0.0" : plan_.version)
                : (plan_.build_number.empty() ? "0" : plan_.build_number);
            std::string op = fresh_reg("avp");
            std::string ov = fresh_reg("av");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_from_lit(ptr {}, {} {}, ptr {})\n  {} = load %cfire.str, ptr {}\n",
                                    op, intern_str(v), size_ty_, v.size(), op, ov, op);
            store_res(ov, "%cfire.str");
            return;
        }
        if (sn == "cfire::abi::str_slice" && args.size() >= 2) {
            std::string p = emit_operand(args[0], operand_type(args[0]), span);
            std::string l = coerce_val(emit_operand(args[1], frontend::TypeId::Usize(), span), operand_type(args[1]), frontend::TypeId::Usize(), span);
            std::string op = fresh_reg("ssp");
            std::string ov = fresh_reg("ssv");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_slice_from_ptr(ptr {}, {} {}, ptr {})\n  {} = load %cfire.str, ptr {}\n",
                                    op, p, size_ty_, l, op, ov, op);
            store_res(ov, "%cfire.str");
            return;
        }
        if (sn == "cfire::abi::bytes_slice" && args.size() >= 2) {
            std::string p = emit_operand(args[0], operand_type(args[0]), span);
            std::string l = coerce_val(emit_operand(args[1], frontend::TypeId::Usize(), span), operand_type(args[1]), frontend::TypeId::Usize(), span);
            std::string op = fresh_reg("bsp");
            std::string ov = fresh_reg("bsv");
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void @cfire_ll_bytes_slice_from_ptr(ptr {}, {} {}, ptr {})\n  {} = load %cfire.vec, ptr {}\n",
                                    op, p, size_ty_, l, op, ov, op);
            store_res(ov, "%cfire.vec");
            return;
        }
        if (sn == "cfire::abi::str_views" && !args.empty()) {
            std::string vv = emit_operand(args[0], operand_type(args[0]), span);
            std::string vp = fresh_reg("svvp");
            std::string op = fresh_reg("svop");
            std::string ov = fresh_reg("svov");
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n  {} = alloca %cfire.vec\n  call void @cfire_ll_str_views_from_vec(ptr {}, ptr {})\n  {} = load %cfire.vec, ptr {}\n",
                                    vp, vv, vp, op, vp, op, ov, op);
            store_res(ov, "%cfire.vec");
            return;
        }
        if ((sn == "cfire::abi::take_f32_from_bytes" || sn == "cfire::abi::unpack_str_list") && !args.empty()) {
            std::string tp = fresh_reg("tob");
            if (auto lid = take_local_id_of(args[0])) {
                std::string a = cur_locals_.at(*lid).alloca_name;
                std::string tv = fresh_reg("tobv");
                fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  store %cfire.vec zeroinitializer, ptr {}\n  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n",
                                        tv, a, a, tp, tv, tp);
            } else {
                std::string vv = emit_operand(args[0], operand_type(args[0]), span);
                fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n", tp, vv, tp);
            }
            std::string op = fresh_reg("tfo");
            std::string ov = fresh_reg("tfov");
            const char* h = (sn == "cfire::abi::take_f32_from_bytes") ? "@cfire_ll_take_f32_from_bytes" : "@cfire_ll_unpack_str_list";
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void {}(ptr {}, ptr {})\n  {} = load %cfire.vec, ptr {}\n", op, h, tp, op, ov, op);
            store_res(ov, "%cfire.vec");
            return;
        }
        if (sn == "cfire::abi::take_owned_str_array" && args.size() >= 2) {
            std::string p = emit_operand(args[0], operand_type(args[0]), span);
            std::string n = coerce_val(emit_operand(args[1], frontend::TypeId::Usize(), span), operand_type(args[1]), frontend::TypeId::Usize(), span);
            std::string op = fresh_reg("tos");
            std::string ov = fresh_reg("tosv");
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void @cfire_ll_take_owned_str_array(ptr {}, {} {}, ptr {})\n  {} = load %cfire.vec, ptr {}\n",
                                    op, p, size_ty_, n, op, ov, op);
            store_res(ov, "%cfire.vec");
            return;
        }
        if (sn == "cfire::abi::os_exit") {
            std::string code = args.empty() ? "0" : coerce_val(emit_operand(args[0], frontend::TypeId::Int32(), span), operand_type(args[0]), frontend::TypeId::Int32(), span);
            fn_body_ << std::format("  call void @cfire_ll_os_exit(i32 {}){}\n  unreachable\n", code, dbg);
            cur_block_terminated_ = true;
            return;
        }
        if (sn == "cfire::abi::write_f32_rgba" && args.size() >= 5) {
            std::string p = emit_operand(args[0], operand_type(args[0]), span);
            std::string r = coerce_val(emit_operand(args[1], frontend::TypeId::Float32(), span), operand_type(args[1]), frontend::TypeId::Float32(), span);
            std::string g = coerce_val(emit_operand(args[2], frontend::TypeId::Float32(), span), operand_type(args[2]), frontend::TypeId::Float32(), span);
            std::string b = coerce_val(emit_operand(args[3], frontend::TypeId::Float32(), span), operand_type(args[3]), frontend::TypeId::Float32(), span);
            std::string a = coerce_val(emit_operand(args[4], frontend::TypeId::Float32(), span), operand_type(args[4]), frontend::TypeId::Float32(), span);
            fn_body_ << std::format("  call void @cfire_ll_write_f32_rgba(ptr {}, float {}, float {}, float {}, float {}){}\n", p, r, g, b, a, dbg);
            return;
        }
        if (sn == "cfire::abi::fs_stat_into" && args.size() >= 7) {
            std::string sv = to_str_view_val(args[0]);
            std::string osz = emit_operand(args[1], operand_type(args[1]), span);
            std::string omt = emit_operand(args[2], operand_type(args[2]), span);
            std::string omd = emit_operand(args[3], operand_type(args[3]), span);
            std::string odir = emit_operand(args[4], operand_type(args[4]), span);
            std::string osym = emit_operand(args[5], operand_type(args[5]), span);
            std::string oerr = emit_operand(args[6], operand_type(args[6]), span);
            std::string inf = fresh_reg("fsi");
            fn_body_ << std::format("  {} = alloca %cfire.fs_stat_info\n  store %cfire.fs_stat_info zeroinitializer, ptr {}\n", inf, inf);
            std::string st = emit_cabi_call(
                "cfire_fs_stat", frontend::TypeId::Int32(), "i32",
                {
                    {sv, frontend::TypeId::Unknown(), "%cfire.str_view"},
                    {inf, frontend::TypeId::Unknown(), "ptr"},
                    {oerr, frontend::TypeId::Unknown(), "ptr"},
                },
                span);
            std::string ok1 = fresh_reg("fsok");
            std::string l_ok = fresh_lbl("fstat.ok");
            std::string l_dn = fresh_lbl("fstat.dn");
            fn_body_ << std::format("  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n", ok1, st, ok1, l_ok, l_dn, l_ok);
            auto copy_field = [&](int idx, const char* fll, const std::string& dstp, bool as_bool) {
                std::string fp = fresh_reg("sfp");
                std::string fv = fresh_reg("sfv");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.fs_stat_info, ptr {}, i32 0, i32 {}\n  {} = load {}, ptr {}\n", fp, inf, idx, fv, fll, fp);
                if (as_bool) {
                    std::string b = fresh_reg("sb");
                    fn_body_ << std::format("  {} = icmp ne i8 {}, 0\n  store i1 {}, ptr {}\n", b, fv, b, dstp);
                } else {
                    fn_body_ << std::format("  store {} {}, ptr {}\n", fll, fv, dstp);
                }
            };
            copy_field(0, "i64", osz, false);
            copy_field(1, "i64", omt, false);
            copy_field(2, "i32", omd, false);
            copy_field(3, "i8", odir, true);
            copy_field(4, "i8", osym, true);
            fn_body_ << std::format("  br label %{}\n{}:\n", l_dn, l_dn);
            store_res(st, "i32");
            return;
        }
        if (sn == "cfire::abi::pipe_open" && args.size() >= 3) {
            std::string ord = emit_operand(args[0], operand_type(args[0]), span);
            std::string owr = emit_operand(args[1], operand_type(args[1]), span);
            std::string oerr = emit_operand(args[2], operand_type(args[2]), span);
            std::string fds = fresh_reg("pfd");
            fn_body_ << std::format("  {} = alloca [2 x i32]\n  store [2 x i32] [i32 -1, i32 -1], ptr {}\n", fds, fds);
            std::string st = emit_cabi_call(
                "cfire_os_pipe", frontend::TypeId::Int32(), "i32",
                {
                    {fds, frontend::TypeId::Unknown(), "ptr"},
                    {oerr, frontend::TypeId::Unknown(), "ptr"},
                },
                span);
            std::string ok1 = fresh_reg("pok");
            std::string l_ok = fresh_lbl("pipe.ok");
            std::string l_dn = fresh_lbl("pipe.dn");
            fn_body_ << std::format("  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n", ok1, st, ok1, l_ok, l_dn, l_ok);
            std::string p0 = fresh_reg("p0"), p1 = fresh_reg("p1"), v0 = fresh_reg("v0"), v1 = fresh_reg("v1");
            fn_body_ << std::format("  {} = getelementptr inbounds [2 x i32], ptr {}, i32 0, i32 0\n  {} = load i32, ptr {}\n  store i32 {}, ptr {}\n", p0, fds, v0, p0, v0, ord);
            fn_body_ << std::format("  {} = getelementptr inbounds [2 x i32], ptr {}, i32 0, i32 1\n  {} = load i32, ptr {}\n  store i32 {}, ptr {}\n", p1, fds, v1, p1, v1, owr);
            fn_body_ << std::format("  br label %{}\n{}:\n", l_dn, l_dn);
            store_res(st, "i32");
            return;
        }
        if (sn == "cfire::abi::time_cal_field" && args.size() >= 3) {
            std::string us = coerce_to_i64(emit_operand(args[0], frontend::TypeId::Int64(), span), operand_type(args[0]));
            std::string ofs = coerce_val(emit_operand(args[1], frontend::TypeId::Int32(), span), operand_type(args[1]), frontend::TypeId::Int32(), span);
            std::string wh = coerce_val(emit_operand(args[2], frontend::TypeId::Int32(), span), operand_type(args[2]), frontend::TypeId::Int32(), span);
            std::string cal = emit_cabi_call(
                "cfire_time_calendar_from_utc", frontend::TypeId::Unknown(), "%cfire.time_calendar",
                {
                    {us, frontend::TypeId::Int64(), "i64"},
                    {ofs, frontend::TypeId::Int32(), "i32"},
                },
                span);
            std::string cp = fresh_reg("calp");
            std::string rp = fresh_reg("calr");
            std::string rv = fresh_reg("calv");
            fn_body_ << std::format("  {} = alloca %cfire.time_calendar\n  store %cfire.time_calendar {}, ptr {}\n", cp, cal, cp);
            fn_body_ << std::format("  {} = getelementptr inbounds i32, ptr {}, i32 {}\n  {} = load i32, ptr {}\n", rp, cp, wh, rv, rp);
            store_res(rv, "i32");
            return;
        }
        if (sn == "cfire::abi::register_signal" && args.size() >= 2) {
            std::string sig = coerce_val(emit_operand(args[0], frontend::TypeId::Int32(), span), operand_type(args[0]), frontend::TypeId::Int32(), span);
            std::string clv = emit_operand(args[1], operand_type(args[1]), span);
            std::string clp = fresh_reg("sclp");
            std::string cbh = fresh_reg("scbh");
            std::string nn = fresh_reg("scnn");
            std::string fnp = fresh_reg("scfn");
            std::string drp = fresh_reg("scdr");
            fn_body_ << std::format("  {} = alloca %cfire.closure\n  store %cfire.closure {}, ptr {}\n", clp, clv, clp);
            fn_body_ << std::format("  {} = call ptr @cfire_ll_closure_heap_alloc(ptr {})\n", cbh, clp);
            fn_body_ << std::format("  {} = icmp ne ptr {}, null\n", nn, cbh);
            fn_body_ << std::format("  {} = select i1 {}, ptr @cfire_ll_sig_trampoline, ptr null\n", fnp, nn);
            fn_body_ << std::format("  {} = select i1 {}, ptr @cfire_ll_closure_heap_drop, ptr null\n", drp, nn);
            extern_c_decls_.try_emplace("cfire_os_on_signal", "declare void @cfire_os_on_signal(i32, ptr, ptr, ptr)");
            fn_body_ << std::format("  call void @cfire_os_on_signal(i32 {}, ptr {}, ptr {}, ptr {}){}\n", sig, fnp, cbh, drp, dbg);
            return;
        }
        if (sn == "cfire::abi::ctx_on_cancel" && args.size() >= 2) {
            std::string ctx_h = emit_operand(args[0], operand_type(args[0]), span);
            std::string clv = emit_operand(args[1], operand_type(args[1]), span);
            std::string clp = fresh_reg("cclp");
            std::string id = fresh_reg("cid");
            fn_body_ << std::format("  {} = alloca %cfire.closure\n  store %cfire.closure {}, ptr {}\n", clp, clv, clp);
            if (const auto* mv = std::get_if<ir::MirOpMove>(&args[1])) {
                fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", cur_locals_.at(mv->local).alloca_name);
            }
            extern_c_decls_.try_emplace("cfire_ll_ctx_on_cancel", "declare i64 @cfire_ll_ctx_on_cancel(ptr, ptr)");
            fn_body_ << std::format("  {} = call i64 @cfire_ll_ctx_on_cancel(ptr {}, ptr {}){}\n", id, ctx_h, clp, dbg);
            store_res(id, "i64");
            return;
        }
        if (sn == "cfire::abi::surface_set_custom_cpu_fallback" && args.size() >= 2) {
            std::string eid = coerce_val(emit_operand(args[0], frontend::TypeId::Int32(), span), operand_type(args[0]), frontend::TypeId::Int32(), span);
            std::string clv = emit_operand(args[1], operand_type(args[1]), span);
            std::string clp = fresh_reg("seclp");
            std::string eh = fresh_reg("seh");
            std::string nn = fresh_reg("senn");
            std::string fnp = fresh_reg("sefn");
            std::string drp = fresh_reg("sedr");
            fn_body_ << std::format("  {} = alloca %cfire.closure\n  store %cfire.closure {}, ptr {}\n", clp, clv, clp);
            fn_body_ << std::format("  {} = call ptr @cfire_ll_closure_heap_alloc(ptr {})\n", eh, clp);
            fn_body_ << std::format("  {} = icmp ne ptr {}, null\n", nn, eh);
            fn_body_ << std::format("  {} = select i1 {}, ptr @cfire_ll_surface_eval_trampoline, ptr null\n", fnp, nn);
            fn_body_ << std::format("  {} = select i1 {}, ptr @cfire_ll_closure_heap_drop, ptr null\n", drp, nn);
            extern_c_decls_.try_emplace("cfire_ll_surface_eval_trampoline",
                "declare void @cfire_ll_surface_eval_trampoline(ptr, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, ptr, ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_surface_set_custom_cpu_fallback_scalars",
                "declare void @cfire_surface_set_custom_cpu_fallback_scalars(i32, ptr, ptr, ptr)");
            fn_body_ << std::format("  call void @cfire_surface_set_custom_cpu_fallback_scalars(i32 {}, ptr {}, ptr {}, ptr {}){}\n", eid, fnp, eh, drp, dbg);
            return;
        }
        if (sn == "cfire::abi::surface_run" && args.size() >= 6) {
            std::string tsv = emit_operand(args[0], operand_type(args[0]), span);
            std::string tp = fresh_reg("srtp");
            std::string tl = fresh_reg("srtl");
            fn_body_ << std::format("  {} = extractvalue %cfire.str_view {}, 0\n  {} = extractvalue %cfire.str_view {}, 1\n", tp, tsv, tl, tsv);
            std::string w = coerce_val(emit_operand(args[1], frontend::TypeId::Int32(), span), operand_type(args[1]), frontend::TypeId::Int32(), span);
            std::string h = coerce_val(emit_operand(args[2], frontend::TypeId::Int32(), span), operand_type(args[2]), frontend::TypeId::Int32(), span);
            std::string fcb = emit_operand(args[3], operand_type(args[3]), span);
            std::string lcb = emit_operand(args[4], operand_type(args[4]), span);
            std::string oerr = emit_operand(args[5], operand_type(args[5]), span);
            std::string fp = fresh_reg("sfcp"), lp = fresh_reg("slcp");
            std::string fh = fresh_reg("sfh"), lh = fresh_reg("slh");
            std::string fn_nn = fresh_reg("sfnn"), ln_nn = fresh_reg("slnn");
            std::string ff = fresh_reg("sff"), fd = fresh_reg("sfd");
            std::string lf = fresh_reg("slf"), ld = fresh_reg("sld");
            std::string st = fresh_reg("srst");
            fn_body_ << std::format("  {} = alloca %cfire.closure\n  store %cfire.closure {}, ptr {}\n  {} = call ptr @cfire_ll_closure_heap_alloc(ptr {})\n", fp, fcb, fp, fh, fp);
            fn_body_ << std::format("  {} = alloca %cfire.closure\n  store %cfire.closure {}, ptr {}\n  {} = call ptr @cfire_ll_closure_heap_alloc(ptr {})\n", lp, lcb, lp, lh, lp);
            fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  {} = select i1 {}, ptr @cfire_ll_surface_frame_trampoline, ptr null\n  {} = select i1 {}, ptr @cfire_ll_closure_heap_drop, ptr null\n",
                                    fn_nn, fh, ff, fn_nn, fd, fn_nn);
            fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  {} = select i1 {}, ptr @cfire_ll_surface_life_trampoline, ptr null\n  {} = select i1 {}, ptr @cfire_ll_closure_heap_drop, ptr null\n",
                                    ln_nn, lh, lf, ln_nn, ld, ln_nn);
            extern_c_decls_.try_emplace("cfire_ll_surface_frame_trampoline", "declare void @cfire_ll_surface_frame_trampoline(ptr, float)");
            extern_c_decls_.try_emplace("cfire_ll_surface_life_trampoline", "declare void @cfire_ll_surface_life_trampoline(ptr, i1)");
            extern_c_decls_.try_emplace("cfire_ll_surface_run",
                std::format("declare i32 @cfire_ll_surface_run(ptr, {}, i32, i32, ptr, ptr, ptr, ptr, ptr, ptr, ptr)", size_ty_));
            fn_body_ << std::format("  {} = call i32 @cfire_ll_surface_run(ptr {}, {} {}, i32 {}, i32 {}, ptr {}, ptr {}, ptr {}, ptr {}, ptr {}, ptr {}, ptr {}){}\n",
                                    st, tp, size_ty_, tl, w, h, ff, fh, fd, lf, lh, ld, oerr, dbg);
            store_res(st, "i32");
            return;
        }
        if (sn == "cfire::str_from_utf8_lossy" && !args.empty()) {
            std::string vv = emit_operand(args[0], operand_type(args[0]), span);
            std::string vp = fresh_reg("u8v");
            std::string op = fresh_reg("u8o");
            std::string ov = fresh_reg("u8r");
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n  {} = alloca %cfire.str\n  call void @cfire_ll_str_from_utf8_lossy(ptr {}, ptr {})\n  {} = load %cfire.str, ptr {}\n",
                                    vp, vv, vp, op, vp, op, ov, op);
            store_res(ov, "%cfire.str");
            return;
        }
        if (sn == "cfire::str_from_utf8" && !args.empty()) {
            std::string vv = emit_operand(args[0], operand_type(args[0]), span);
            std::string vp = fresh_reg("u8v");
            std::string sp = fresh_reg("u8s");
            std::string ep = fresh_reg("u8e");
            std::string ok8 = fresh_reg("u8k");
            std::string ok1 = fresh_reg("u8b");
            std::string l_ok = fresh_lbl("u8.ok");
            std::string l_err = fresh_lbl("u8.err");
            std::string l_dn = fresh_lbl("u8.dn");
            std::string dp = emit_place_ptr(*dest, span);
            std::string dll = llvm_type(dst_t);
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n  {} = alloca %cfire.str\n  {} = alloca %cfire.error\n", vp, vv, vp, sp, ep);
            fn_body_ << std::format("  {} = call i8 @cfire_ll_str_from_utf8(ptr {}, ptr {}, ptr {})\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n",
                                    ok8, vp, sp, ep, ok1, ok8, ok1, l_ok, l_err);
            std::string p0 = fresh_reg("r0"), p1 = fresh_reg("r1"), sv = fresh_reg("sv");
            fn_body_ << std::format("{}:\n  {} = load %cfire.str, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store %cfire.str {}, ptr {}\n  br label %{}\n",
                                    l_ok, sv, sp, p0, dll, dp, p0, p1, dll, dp, sv, p1, l_dn);
            std::string e0 = fresh_reg("e0"), e2 = fresh_reg("e2"), ev = fresh_reg("ev");
            fn_body_ << std::format("{}:\n  {} = load %cfire.error, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 0, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 2\n  store %cfire.error {}, ptr {}\n  br label %{}\n{}:\n",
                                    l_err, ev, ep, e0, dll, dp, e0, e2, dll, dp, ev, e2, l_dn, l_dn);
            return;
        }
        record_error(std::format("unsupported abi intrinsic '{}' in --backend=llvm", sn));
    }

    void emit_c_import_call(
        const ir::MirCallForeign& cf,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::vector<std::string> decl_params;
        std::vector<std::string> call_args;
        std::vector<std::string> temp_str_ptrs;

        for (std::size_t i = 0; i < args.size(); ++i) {
            frontend::TypeId at = resolve_type(operand_type(args[i]));
            std::string pt = (i < cf.c_param_types.size()) ? cf.c_param_types[i] : std::string{};
            const auto ak = at.is_valid() && !at.is_unknown() ? tt_.get(at).kind : frontend::TypeKind::Unknown;

            if (is_str_owned_type(at) || is_str_view_type(at)) {
                std::string tp = fresh_reg("cstr");
                if (is_str_owned_type(at)) {
                    std::string sv = emit_operand(args[i], at, span);
                    std::string sp = fresh_reg("css");
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str {}, ptr {}\n  {} = alloca %cfire.str\n  call void @cfire_ll_str_clone(ptr {}, ptr {})\n",
                                            sp, sv, sp, tp, sp, tp);
                } else {
                    std::string sv = emit_operand(args[i], at, span);
                    std::string sp = fresh_reg("csv");
                    fn_body_ << std::format("  {} = alloca %cfire.str_view\n  store %cfire.str_view {}, ptr {}\n  {} = alloca %cfire.str\n  call void @cfire_ll_str_from_view(ptr {}, ptr {})\n",
                                            sp, sv, sp, tp, sp, tp);
                }
                std::string p0 = fresh_reg("cp0");
                std::string nn = fresh_reg("cnn");
                std::string cs = fresh_reg("csp");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = icmp ne ptr {}, null\n  {} = select i1 {}, ptr {}, ptr {}\n",
                                        p0, tp, nn, p0, cs, nn, p0, intern_str(""));
                temp_str_ptrs.push_back(tp);
                decl_params.push_back("ptr");
                call_args.push_back(std::format("ptr {}", cs));
            } else if (ak == frontend::TypeKind::Slice || ak == frontend::TypeKind::SeqView) {
                std::string vv = emit_operand(args[i], at, span);
                std::string bp = fresh_reg("cbp");
                fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n", bp, vv);
                decl_params.push_back("ptr");
                call_args.push_back(std::format("ptr {}", bp));
            } else if (ak == frontend::TypeKind::Array) {
                std::string ap;
                if (const auto* cp = std::get_if<ir::MirOpCopy>(&args[i])) ap = cur_locals_.at(cp->local).alloca_name;
                else if (const auto* mv = std::get_if<ir::MirOpMove>(&args[i])) ap = cur_locals_.at(mv->local).alloca_name;
                else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&args[i])) ap = emit_place_ptr(pr->place, span);
                else {
                    std::string av = emit_operand(args[i], at, span);
                    std::string all = llvm_type(at);
                    ap = fresh_reg("cap");
                    fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", ap, all, all, av, ap);
                }
                decl_params.push_back("ptr");
                call_args.push_back(std::format("ptr {}", ap));
            } else if (ak == frontend::TypeKind::MutBorrow || ak == frontend::TypeKind::Borrow ||
                       ak == frontend::TypeKind::RawPtr || ak == frontend::TypeKind::MutPtr) {
                std::string pv = emit_operand(args[i], at, span);
                decl_params.push_back("ptr");
                call_args.push_back(std::format("ptr {}", pv));
            } else if (pt.contains('*') && !pt.contains("(*") &&
                       (std::holds_alternative<ir::MirOpCopy>(args[i]) ||
                        std::holds_alternative<ir::MirOpMove>(args[i]) ||
                        std::holds_alternative<ir::MirOpPlaceRead>(args[i]))) {
                std::string ap;
                if (const auto* cp = std::get_if<ir::MirOpCopy>(&args[i])) ap = cur_locals_.at(cp->local).alloca_name;
                else if (const auto* mv = std::get_if<ir::MirOpMove>(&args[i])) ap = cur_locals_.at(mv->local).alloca_name;
                else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&args[i])) ap = emit_place_ptr(pr->place, span);
                decl_params.push_back("ptr");
                call_args.push_back(std::format("ptr {}", ap));
            } else {
                std::string pll = pt.empty() ? llvm_type(at) : c_type_str_to_llvm(pt);
                if (pll == "void") pll = "i64";
                std::string av = emit_operand(args[i], at, span);
                std::string from_ll = llvm_type(at);
                if (from_ll != pll) {
                    if (pll == "i32" && from_ll == "i64") {
                        std::string t = fresh_reg("ctr");
                        fn_body_ << std::format("  {} = trunc i64 {} to i32\n", t, av);
                        av = t;
                    } else if (pll == "i64" && from_ll == "i32") {
                        std::string t = fresh_reg("cext");
                        fn_body_ << std::format("  {} = {} i32 {} to i64\n", t, is_signed_int_kind(ak) ? "sext" : "zext", av);
                        av = t;
                    } else if (pll == "i32" && from_ll == "i1") {
                        std::string t = fresh_reg("cz");
                        fn_body_ << std::format("  {} = zext i1 {} to i32\n", t, av);
                        av = t;
                    } else if (pll == "i64" && from_ll == "i1") {
                        std::string t = fresh_reg("cz");
                        fn_body_ << std::format("  {} = zext i1 {} to i64\n", t, av);
                        av = t;
                    } else if (pll == "i8" && from_ll == "i64") {
                        std::string t = fresh_reg("ctr");
                        fn_body_ << std::format("  {} = trunc i64 {} to i8\n", t, av);
                        av = t;
                    } else if (pll == "i16" && from_ll == "i64") {
                        std::string t = fresh_reg("ctr");
                        fn_body_ << std::format("  {} = trunc i64 {} to i16\n", t, av);
                        av = t;
                    } else if (pll == "float" && from_ll == "double") {
                        std::string t = fresh_reg("cfp");
                        fn_body_ << std::format("  {} = fptrunc double {} to float\n", t, av);
                        av = t;
                    } else if (pll == "double" && from_ll == "float") {
                        std::string t = fresh_reg("cfp");
                        fn_body_ << std::format("  {} = fpext float {} to double\n", t, av);
                        av = t;
                    }
                }
                decl_params.push_back(pll);
                call_args.push_back(std::format("{} {}", pll, av));
            }
        }

        frontend::TypeId dst_t = dest ? place_type(*dest) : frontend::TypeId::Void();
        bool ret_void = !dest || !dst_t.is_valid() || tt_.get(dst_t).kind == frontend::TypeKind::Void ||
                        tt_.get(dst_t).kind == frontend::TypeKind::Never || cf.c_return_type == "void";
        std::string ret_ll = ret_void ? "void" : (cf.c_return_type.empty() ? llvm_type(dst_t) : c_type_str_to_llvm(cf.c_return_type));
        if (is_str_owned_type(dst_t)) ret_ll = "ptr";

        std::string decl_sig;
        for (std::size_t i = 0; i < decl_params.size(); ++i) {
            if (i > 0) decl_sig += ", ";
            decl_sig += decl_params[i];
        }
        std::string call_sig;
        for (std::size_t i = 0; i < call_args.size(); ++i) {
            if (i > 0) call_sig += ", ";
            call_sig += call_args[i];
        }
        extern_c_decls_.try_emplace(cf.raw, std::format("declare {} @{}({})", ret_ll, cf.raw, decl_sig));

        if (ret_ll == "void") {
            fn_body_ << std::format("  call void @{}({}){}\n", cf.raw, call_sig, dbg);
        } else {
            std::string rv = fresh_reg("cfr");
            fn_body_ << std::format("  {} = call {} @{}({}){}\n", rv, ret_ll, cf.raw, call_sig, dbg);
            if (dest) {
                if (is_str_owned_type(dst_t)) {
                    std::string outp = fresh_reg("cfo");
                    std::string ov = fresh_reg("cfov");
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_from_cstr(ptr {}, ptr {})\n  {} = load %cfire.str, ptr {}\n",
                                            outp, rv, outp, ov, outp);
                    fn_body_ << std::format("  store %cfire.str {}, ptr {}{}\n", ov, emit_place_ptr(*dest, span), dbg);
                } else {
                    std::string dst_ll = llvm_type(dst_t);
                    std::string cv = rv;
                    if (ret_ll != dst_ll) {
                        if (dst_ll == "i64" && ret_ll == "i32") {
                            std::string t = fresh_reg("crex");
                            fn_body_ << std::format("  {} = {} i32 {} to i64\n", t, is_signed_int_kind(tt_.get(dst_t).kind) ? "sext" : "zext", rv);
                            cv = t;
                        } else if (dst_ll == "i32" && ret_ll == "i64") {
                            std::string t = fresh_reg("crtr");
                            fn_body_ << std::format("  {} = trunc i64 {} to i32\n", t, rv);
                            cv = t;
                        } else if (dst_ll == "i1" && (ret_ll == "i32" || ret_ll == "i64" || ret_ll == "i8")) {
                            std::string t = fresh_reg("crb");
                            fn_body_ << std::format("  {} = icmp ne {} {}, 0\n", t, ret_ll, rv);
                            cv = t;
                        } else if (dst_ll == "double" && ret_ll == "float") {
                            std::string t = fresh_reg("crf");
                            fn_body_ << std::format("  {} = fpext float {} to double\n", t, rv);
                            cv = t;
                        } else if (dst_ll == "float" && ret_ll == "double") {
                            std::string t = fresh_reg("crf");
                            fn_body_ << std::format("  {} = fptrunc double {} to float\n", t, rv);
                            cv = t;
                        }
                    }
                    fn_body_ << std::format("  store {} {}, ptr {}{}\n", dst_ll, cv, emit_place_ptr(*dest, span), dbg);
                }
            }
        }
        for (const auto& tp : temp_str_ptrs) {
            fn_body_ << std::format("  call void @cfire_ll_str_free(ptr {})\n", tp);
        }
    }

    void emit_bm_join(
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        if (args.empty() || !dest) return;
        std::string dbg = dbg_suffix(span);
        frontend::TypeId st = resolve_type(operand_type(args[0]));
        frontend::TypeId el_t = elem_type_of_seq(st);
        std::string el_ll = llvm_type(el_t);
        std::string vv = emit_operand(args[0], st, span);
        std::string base = fresh_reg("jb"), len = fresh_reg("jl");
        fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n",
                                base, vv, len, vv);
        std::string sep_p, sep_l;
        if (args.size() >= 2) {
            std::tie(sep_p, sep_l) = str_data_and_len(args[1], span);
        } else {
            sep_p = intern_str("");
            sep_l = "0";
        }
        std::string buf = fresh_reg("jfb");
        std::string ia = fresh_reg("ji");
        std::string l_hdr = fresh_lbl("jn.h"), l_body = fresh_lbl("jn.b"), l_sep = fresh_lbl("jn.s"),
                    l_el = fresh_lbl("jn.e"), l_end = fresh_lbl("jn.d");
        fn_body_ << std::format("  {} = alloca %cfire.fmt_buf\n  call void @cfire_ll_fmt_buf_init(ptr {})\n", buf, buf);
        fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  br label %{}\n{}:\n",
                                ia, size_ty_, size_ty_, ia, l_hdr, l_hdr);
        std::string ci = fresh_reg("jci"), cond = fresh_reg("jc");
        fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                ci, size_ty_, ia, cond, size_ty_, ci, len, cond, l_body, l_end, l_body);
        std::string gt0 = fresh_reg("jgt");
        fn_body_ << std::format("  {} = icmp ugt {} {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                gt0, size_ty_, ci, gt0, l_sep, l_el, l_sep);
        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n  br label %{}\n{}:\n",
                                buf, sep_p, size_ty_, sep_l, l_el, l_el);
        std::string ep = fresh_reg("jep"), ev = fresh_reg("jev");
        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = load {}, ptr {}\n",
                                ep, el_ll, base, size_ty_, ci, ev, el_ll, ep);
        emit_fmt_append_typed_val(buf, ev, el_ll, el_t, {}, {});
        std::string nx = fresh_reg("jnx");
        fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %{}\n{}:\n",
                                nx, size_ty_, ci, size_ty_, nx, ia, l_hdr, l_end);
        std::string out = fresh_reg("jo"), res = fresh_reg("jor");
        fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_fmt_buf_finish(ptr {}, ptr {}){}\n  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n",
                                out, buf, out, dbg, res, out, res, emit_place_ptr(*dest, span));
    }

    auto ensure_less_trampoline(frontend::TypeId el_t, bool has_closure) -> std::string {
        el_t = resolve_type(el_t);
        std::string el_ll = llvm_type(el_t);
        std::string tname = std::format("@__cf_less_tramp_{}_{}", has_closure ? "cl" : "def", el_t.index);
        std::uint64_t key = (static_cast<std::uint64_t>(has_closure ? 2 : 1) << 40) | static_cast<std::uint64_t>(el_t.index);
        if (!emitted_task_tramps_.insert(key).second) return tname;

        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_;
        auto saved_lbl = next_lbl_;
        auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        fn_body_ << std::format("  %av = load {}, ptr %a\n  %bv = load {}, ptr %b\n", el_ll, el_ll);
        if (has_closure) {
            fn_body_ << std::format("  %lt = call i1 %fn_p(ptr %ctx, {} %av, {} %bv)\n", el_ll, el_ll);
        } else if (is_any_str_type(el_t)) {
            fn_body_ << "  %ap = extractvalue " << el_ll << " %av, 0\n  %al = extractvalue " << el_ll << " %av, 1\n";
            fn_body_ << "  %bp = extractvalue " << el_ll << " %bv, 0\n  %bl = extractvalue " << el_ll << " %bv, 1\n";
            fn_body_ << std::format("  %c = call i32 @cfire_ll_str_cmp(ptr %ap, {} %al, ptr %bp, {} %bl)\n  %lt = icmp slt i32 %c, 0\n", size_ty_, size_ty_);
        } else if (is_float_kind(tt_.get(el_t).kind)) {
            fn_body_ << std::format("  %lt = fcmp olt {} %av, %bv\n", el_ll);
        } else if (is_signed_int_kind(tt_.get(el_t).kind)) {
            fn_body_ << std::format("  %lt = icmp slt {} %av, %bv\n", el_ll);
        } else {
            fn_body_ << std::format("  %lt = icmp ult {} %av, %bv\n", el_ll);
        }
        fn_body_ << "  %r = zext i1 %lt to i8\n  ret i8 %r\n";

        body_ss_ << std::format("define internal i8 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", tname);
        body_ss_ << fn_body_.str();
        body_ss_ << "}\n\n";

        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg;
        next_lbl_ = saved_lbl;
        current_sp_id_ = saved_sp;
        return tname;
    }

    void emit_call_term(const ir::MirTermCall& mc) {
        std::string dbg = dbg_suffix(mc.span);
        if (const auto* cd = std::get_if<ir::MirCallDirect>(&mc.callee)) {
            std::string_view sname = mir_.sym_name(cd->sym);
            if (sname.starts_with("cfire::json::")) {
                emit_json_direct_call(sname, cd->type_args, mc.args, mc.dest, mc.span);
            } else if (sname.starts_with("cfire::sqlite::")) {
                emit_sqlite_direct_call(sname, mc.args, mc.dest, mc.span);
            } else if (sname == "cfire::bm::join") {
                emit_bm_join(mc.args, mc.dest, mc.span);
            } else if (is_abi_intrinsic_name(sname)) {
                emit_abi_intrinsic_call(sname, mc.args, mc.dest, mc.span);
            } else {
                auto it = fns_by_sym_.find(cd->sym);
                if (it == fns_by_sym_.end()) {
                    frontend::TypeId cast_ty = tt_.from_name(sname);
                    if (cast_ty.is_valid() && llvm_detail::is_builtin_scalar_supported_for_llvm(cast_ty, tt_) && !mc.args.empty()) {
                        frontend::TypeId from_t = operand_type(mc.args[0]);
                        std::string v = coerce_val(emit_operand(mc.args[0], from_t, mc.span), from_t, cast_ty, mc.span);
                        if (mc.dest) {
                            fn_body_ << std::format("  store {} {}, ptr {}{}\n", llvm_type(cast_ty), v, emit_place_ptr(*mc.dest, mc.span), dbg);
                        }
                    } else {
                        record_error(std::format("unknown direct call target '{}' in --backend=llvm", sname));
                    }
                } else {
                    const ir::MirFn& tgt = *it->second;
                    if (tgt.is_extern_c) {
                        emit_extern_c_call(tgt, mc.args, mc.dest, mc.span);
                    } else if (!cd->type_args.empty() || tgt.is_generic_template) {
                        std::string ir_nm = ensure_mono_fn(tgt, cd->type_args);
                        auto tmap = build_type_param_map(tgt.type_params, cd->type_args);
                        emit_call_args_and_invoke(tgt, tmap, ir_nm, std::nullopt, mc.args, mc.dest, mc.span);
                    } else {
                        emit_call_args_and_invoke(tgt, {}, fn_ir_name(tgt.sym), std::nullopt, mc.args, mc.dest, mc.span);
                    }
                }
            }
        } else if (const auto* cc = std::get_if<ir::MirCallClosure>(&mc.callee)) {
            frontend::TypeId ct = cc->callee_place
                ? place_type(*cc->callee_place)
                : cur_locals_.at(cc->callee_local).type;
            ct = unwrap_borrows(resolve_type(ct));
            const auto& ctd = tt_.get(ct);
            frontend::TypeId ret_t = (ctd.kind == frontend::TypeKind::Function && ctd.ret_type.is_valid())
                ? resolve_type(ctd.ret_type)
                : (mc.dest ? place_type(*mc.dest) : frontend::TypeId::Void());
            std::string ret_ll = llvm_type(ret_t);
            std::string cl_ptr = cc->callee_place
                ? emit_place_ptr(*cc->callee_place, mc.span)
                : cur_locals_.at(cc->callee_local).alloca_name;
            std::string cl_val = fresh_reg("clv");
            std::string fn_p = fresh_reg("clf");
            std::string ctx_p = fresh_reg("clc");
            fn_body_ << std::format("  {} = load %cfire.closure, ptr {}{}\n", cl_val, cl_ptr, dbg);
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 0\n", fn_p, cl_val);
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n", ctx_p, cl_val);
            std::string args_str = std::format("ptr {}", ctx_p);
            for (std::size_t i = 0; i < mc.args.size(); ++i) {
                frontend::TypeId pt = (ctd.kind == frontend::TypeKind::Function && i < ctd.param_types.size())
                    ? resolve_type(ctd.param_types[i])
                    : operand_type(mc.args[i]);
                std::string pll = llvm_type(pt);
                if (pll == "void") pll = "i8";
                std::string av = emit_operand(mc.args[i], pt, mc.span);
                args_str += std::format(", {} {}", pll, av);
            }
            if (ret_ll == "void") {
                fn_body_ << std::format("  call void {}({}){}\n", fn_p, args_str, dbg);
            } else {
                std::string res = fresh_reg("clcres");
                fn_body_ << std::format("  {} = call {} {}({}){}\n", res, ret_ll, fn_p, args_str, dbg);
                if (mc.dest) {
                    fn_body_ << std::format("  store {} {}, ptr {}{}\n", ret_ll, res, emit_place_ptr(*mc.dest, mc.span), dbg);
                }
            }
        } else if (const auto* cf = std::get_if<ir::MirCallForeign>(&mc.callee)) {
            if (cf->is_c_import) {
                emit_c_import_call(*cf, mc.args, mc.dest, mc.span);
            } else {
                record_error(std::format("unsupported non-C foreign call '{}' in --backend=llvm", cf->raw));
            }
        } else if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc.callee)) {
            const ir::MirFn* tgt = resolve_method_fn(*cm);
            if (!tgt) {
                ir::MirCallBuiltin synth{};
                synth.op = ir::IrBuiltinOp::BuiltinMethod;
                synth.name = cm->name;
                synth.receiver = cm->receiver;
                synth.type_args = cm->type_args;
                emit_builtin_method(synth, mc.args, mc.dest, mc.span);
            } else {
                std::vector<frontend::TypeId> targs = cm->type_args;
                if (targs.empty() && tgt->is_generic_template) {
                    frontend::TypeId ow = unwrap_borrows(resolve_type(cm->owner_type));
                    targs = tt_.get(ow).type_args;
                }
                if (!targs.empty() || tgt->is_generic_template) {
                    std::string ir_nm = ensure_mono_fn(*tgt, targs);
                    auto tmap = build_type_param_map(tgt->type_params, targs);
                    emit_call_args_and_invoke(*tgt, tmap, ir_nm, cm->receiver, mc.args, mc.dest, mc.span);
                } else {
                    emit_call_args_and_invoke(*tgt, {}, fn_ir_name(tgt->sym), cm->receiver, mc.args, mc.dest, mc.span);
                }
            }
        } else if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc.callee)) {
            emit_builtin_call(*cb, mc.args, mc.dest, mc.span);
        } else {
            record_error("unsupported call target in --backend=llvm");
        }
        if (mc.next_bb != ir::kInvalidId && !cur_block_terminated_) {
            fn_body_ << std::format("  br label %bb.{}\n", mc.next_bb);
        }
    }

    void emit_builtin_call(
        const ir::MirCallBuiltin& cb,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        auto emit_print_common = [&](const char* fn_str, const char* fn_view) {
            if (args.empty()) {
                std::string sp = fresh_reg("emp");
                fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n", sp, sp);
                fn_body_ << std::format("  call void {}(ptr {}){}\n", fn_str, sp, dbg);
                return;
            }
            if (args.size() == 1 && is_any_str_type(operand_type(args[0]))) {
                frontend::TypeId ot = operand_type(args[0]);
                if (is_str_view_type(ot)) {
                    std::string sv = emit_operand(args[0], ot, span);
                    std::string vp = fresh_reg("pvp");
                    fn_body_ << std::format("  {} = alloca %cfire.str_view\n  store %cfire.str_view {}, ptr {}\n", vp, sv, vp);
                    fn_body_ << std::format("  call void {}(ptr {}){}\n", fn_view, vp, dbg);
                } else {
                    std::string sp = store_operand_to_str_ptr(args[0], span);
                    fn_body_ << std::format("  call void {}(ptr {}){}\n", fn_str, sp, dbg);
                }
                return;
            }
            std::string sp = format_args_to_str_ptr(args, span);
            fn_body_ << std::format("  call void {}(ptr {}){}\n", fn_str, sp, dbg);
        };

        switch (cb.op) {
            case ir::IrBuiltinOp::Println: emit_print_common("@cfire_ll_println_str", "@cfire_ll_println_view"); return;
            case ir::IrBuiltinOp::Print: emit_print_common("@cfire_ll_print_str", "@cfire_ll_print_view"); return;
            case ir::IrBuiltinOp::Eprintln: emit_print_common("@cfire_ll_eprintln_str", "@cfire_ll_eprintln_view"); return;
            case ir::IrBuiltinOp::Eprint: emit_print_common("@cfire_ll_eprint_str", "@cfire_ll_eprint_view"); return;
            case ir::IrBuiltinOp::Format: {
                std::string sp = format_args_to_str_ptr(args, span);
                if (dest) {
                    std::string res = fresh_reg("fstr");
                    fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", res, sp);
                    fn_body_ << std::format("  store %cfire.str {}, ptr {}{}\n", res, emit_place_ptr(*dest, span), dbg);
                }
                return;
            }
            case ir::IrBuiltinOp::Panic: {
                std::string sp = args.empty() ? "" : store_operand_to_str_ptr(args[0], span);
                if (sp.empty()) {
                    fn_body_ << std::format("  call void @cfire_ll_panic_at(ptr {}, ptr {}, i32 {}){}\n  unreachable\n",
                                            intern_str("panic"), intern_str(span.source_path), span.line, dbg);
                } else {
                    fn_body_ << std::format("  call void @cfire_ll_panic_str(ptr {}, ptr {}, i32 {}){}\n  unreachable\n",
                                            sp, intern_str(span.source_path), span.line, dbg);
                }
                cur_block_terminated_ = true;
                return;
            }
            case ir::IrBuiltinOp::Assert: {
                std::string cond = emit_operand(args[0], frontend::TypeId::Bool(), span);
                std::string c8 = fresh_reg("ac");
                fn_body_ << std::format("  {} = zext i1 {} to i8\n", c8, cond);
                std::string msg = cb.assert_expr.empty() ? "assertion failed" : cb.assert_expr;
                if (args.size() >= 2) {
                    std::string sp = store_operand_to_str_ptr(args[1], span);
                    fn_body_ << std::format("  call void @cfire_ll_assert_str_at(i8 {}, ptr {}, ptr {}, i32 {}){}\n",
                                            c8, sp, intern_str(span.source_path), span.line, dbg);
                } else {
                    fn_body_ << std::format("  call void @cfire_ll_assert_at(i8 {}, ptr {}, ptr {}, i32 {}){}\n",
                                            c8, intern_str(msg), intern_str(span.source_path), span.line, dbg);
                }
                return;
            }
            case ir::IrBuiltinOp::AssertEq:
            case ir::IrBuiltinOp::AssertNe: {
                bool is_eq = (cb.op == ir::IrBuiltinOp::AssertEq);
                frontend::TypeId lt = operand_type(args[0]);
                std::string cond;
                if (is_any_str_type(lt)) {
                    auto [ap, al] = str_data_and_len(args[0], span);
                    auto [bp, bl] = str_data_and_len(args[1], span);
                    std::string eq = fresh_reg("aeq");
                    fn_body_ << std::format("  {} = call i8 @cfire_ll_str_eq(ptr {}, {} {}, ptr {}, {} {})\n",
                                            eq, ap, size_ty_, al, bp, size_ty_, bl);
                    cond = is_eq ? eq : [&]() { std::string n = fresh_reg("ane"); fn_body_ << std::format("  {} = xor i8 {}, 1\n", n, eq); return n; }();
                } else {
                    std::string lv = emit_operand(args[0], lt, span);
                    std::string rv = emit_operand(args[1], lt, span);
                    std::string ll = llvm_type(lt);
                    std::string c1 = fresh_reg("ac");
                    if (is_float_kind(tt_.get(lt).kind)) {
                        fn_body_ << std::format("  {} = fcmp {} {} {}, {}\n", c1, is_eq ? "oeq" : "une", ll, lv, rv);
                    } else {
                        fn_body_ << std::format("  {} = icmp {} {} {}, {}\n", c1, is_eq ? "eq" : "ne", ll, lv, rv);
                    }
                    cond = fresh_reg("ac8");
                    fn_body_ << std::format("  {} = zext i1 {} to i8\n", cond, c1);
                }
                fn_body_ << std::format("  call void @cfire_ll_assert_at(i8 {}, ptr {}, ptr {}, i32 {}){}\n",
                                        cond, intern_str(is_eq ? "assert_eq failed" : "assert_ne failed"),
                                        intern_str(span.source_path), span.line, dbg);
                return;
            }
            case ir::IrBuiltinOp::MakeError: {
                std::string ep = fresh_reg("mkerr");
                fn_body_ << std::format("  {} = alloca %cfire.error\n", ep);
                if (args.size() >= 2) {
                    auto [mp, ml] = str_data_and_len(args[0], span);
                    std::string code = coerce_val(emit_operand(args[1], frontend::TypeId::Int32(), span), operand_type(args[1]), frontend::TypeId::Int32(), span);
                    fn_body_ << std::format("  call void @cfire_ll_error_make_code(i32 {}, ptr {}, {} {}, ptr {}){}\n",
                                            code, mp, size_ty_, ml, ep, dbg);
                } else {
                    std::string sp = args.empty() ? store_operand_to_str_ptr(ir::MirConstStr{"error"}, span) : store_operand_to_str_ptr(args[0], span);
                    fn_body_ << std::format("  call void @cfire_ll_error_make(ptr {}, ptr {}){}\n", sp, ep, dbg);
                }
                if (cur_fn_ && !span.source_path.empty()) {
                    fn_body_ << std::format("  call void @cfire_ll_error_push_frame(ptr {}, ptr {}, i32 {}, ptr {}){}\n",
                                            ep, intern_str(span.source_path), span.line, intern_str(cur_fn_->debug_name), dbg);
                }
                if (dest) {
                    frontend::TypeId dt = place_type(*dest);
                    std::string dp = emit_place_ptr(*dest, span);
                    if (tt_.get(dt).kind == frontend::TypeKind::Fallible) {
                        std::string fll = llvm_type(dt);
                        unsigned eidx = (tt_.get(dt).elem_type.is_valid() && tt_.get(tt_.get(dt).elem_type).kind != frontend::TypeKind::Void) ? 2u : 1u;
                        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", fll, dp);
                        std::string ev = fresh_reg("ev");
                        std::string ep2 = fresh_reg("ep2");
                        fn_body_ << std::format("  {} = load %cfire.error, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  store %cfire.error {}, ptr {}\n",
                                                ev, ep, ep2, fll, dp, eidx, ev, ep2);
                    } else {
                        std::string ev = fresh_reg("ev");
                        fn_body_ << std::format("  {} = load %cfire.error, ptr {}\n  store %cfire.error {}, ptr {}\n", ev, ep, ev, dp);
                    }
                }
                return;
            }
            case ir::IrBuiltinOp::StrCast: {
                if (dest && !args.empty()) {
                    std::string buf = fresh_reg("fb");
                    std::string out = fresh_reg("so");
                    fn_body_ << std::format("  {} = alloca %cfire.fmt_buf\n  call void @cfire_ll_fmt_buf_init(ptr {})\n", buf, buf);
                    emit_fmt_append_val_to_ptr(buf, args[0], {}, span);
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_fmt_buf_finish(ptr {}, ptr {})\n", out, buf, out);
                    std::string v = fresh_reg("sv");
                    fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", v, out, v, emit_place_ptr(*dest, span));
                }
                return;
            }
            case ir::IrBuiltinOp::BoolCast:
            case ir::IrBuiltinOp::ByteCast:
            case ir::IrBuiltinOp::CharCast: {
                if (dest && !args.empty()) {
                    frontend::TypeId dt = place_type(*dest);
                    frontend::TypeId ft = operand_type(args[0]);
                    std::string v = coerce_val(emit_operand(args[0], ft, span), ft, dt, span);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), v, emit_place_ptr(*dest, span));
                }
                return;
            }
            case ir::IrBuiltinOp::PrimitiveParse: {
                if (dest && !args.empty()) {
                    auto [sp, sl] = str_data_and_len(args[0], span);
                    frontend::TypeId dt = place_type(*dest);
                    frontend::TypeId ok_t = resolve_type(tt_.get(dt).elem_type);
                    const auto ok_k = tt_.get(ok_t).kind;
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string dll = llvm_type(dt);
                    std::string ok8 = fresh_reg("pok");
                    std::string valp = fresh_reg("pvp");
                    std::string errp = fresh_reg("pep");
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", dll, dp);
                    fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error zeroinitializer, ptr {}\n", errp, errp);
                    std::string ok_ll = llvm_type(ok_t);
                    std::string tname = tt_.to_string(ok_t);
                    std::string ok_val_reg;
                    if (ok_k == frontend::TypeKind::Bool) {
                        fn_body_ << std::format("  {} = alloca i8\n  store i8 0, ptr {}\n", valp, valp);
                        fn_body_ << std::format("  {} = call i8 @cfire_ll_parse_bool_checked(ptr {}, {} {}, ptr {}, ptr {}){}\n",
                                                ok8, sp, size_ty_, sl, valp, errp, dbg);
                    } else if (is_float_kind(ok_k)) {
                        fn_body_ << std::format("  {} = alloca double\n  store double 0.0, ptr {}\n", valp, valp);
                        fn_body_ << std::format("  {} = call i8 @cfire_ll_parse_f64_checked(ptr {}, {} {}, i8 {}, ptr {}, ptr {}, ptr {}){}\n",
                                                ok8, sp, size_ty_, sl, ok_k == frontend::TypeKind::Float32 ? 1 : 0,
                                                intern_str(tname), valp, errp, dbg);
                    } else if (is_signed_int_kind(ok_k)) {
                        unsigned b = int_bits(ok_k, ptr_bits_);
                        std::int64_t lo = (b == 8) ? -128 : (b == 16) ? -32768 : (b == 32) ? -2147483648LL : INT64_MIN;
                        std::int64_t hi = (b == 8) ? 127 : (b == 16) ? 32767 : (b == 32) ? 2147483647LL : INT64_MAX;
                        fn_body_ << std::format("  {} = alloca i64\n  store i64 0, ptr {}\n", valp, valp);
                        fn_body_ << std::format("  {} = call i8 @cfire_ll_parse_signed_range(ptr {}, {} {}, i64 {}, i64 {}, ptr {}, ptr {}, ptr {}){}\n",
                                                ok8, sp, size_ty_, sl, lo, hi, intern_str(tname), valp, errp, dbg);
                    } else {
                        unsigned b = int_bits(ok_k, ptr_bits_);
                        std::uint64_t hi = (b == 8) ? 255ULL : (b == 16) ? 65535ULL : (b == 32) ? 4294967295ULL : UINT64_MAX;
                        fn_body_ << std::format("  {} = alloca i64\n  store i64 0, ptr {}\n", valp, valp);
                        fn_body_ << std::format("  {} = call i8 @cfire_ll_parse_u64_range(ptr {}, {} {}, i64 {}, ptr {}, ptr {}, ptr {}){}\n",
                                                ok8, sp, size_ty_, sl, static_cast<std::int64_t>(hi), intern_str(tname), valp, errp, dbg);
                    }
                    std::string is_ok = fresh_reg("iok");
                    std::string l_ok = fresh_lbl("p.ok"), l_err = fresh_lbl("p.err"), l_end = fresh_lbl("p.end");
                    fn_body_ << std::format("  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                            is_ok, ok8, is_ok, l_ok, l_err, l_ok);
                    std::string cv;
                    if (ok_k == frontend::TypeKind::Bool) {
                        std::string b8 = fresh_reg("pb8"), b1 = fresh_reg("pb1");
                        fn_body_ << std::format("  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n", b8, valp, b1, b8);
                        cv = b1;
                    } else if (is_float_kind(ok_k)) {
                        std::string dv = fresh_reg("pdv");
                        fn_body_ << std::format("  {} = load double, ptr {}\n", dv, valp);
                        cv = coerce_val(dv, frontend::TypeId::Float64(), ok_t, span);
                    } else {
                        std::string iv = fresh_reg("piv");
                        fn_body_ << std::format("  {} = load i64, ptr {}\n", iv, valp);
                        cv = coerce_val(iv, is_signed_int_kind(ok_k) ? frontend::TypeId::Int64() : frontend::TypeId::Uint64(), ok_t, span);
                    }
                    std::string p0 = fresh_reg("p0"), p1 = fresh_reg("p1");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n  br label %{}\n",
                                            p0, dll, dp, p0, p1, dll, dp, ok_ll, cv, p1, l_end);
                    fn_body_ << std::format("{}:\n", l_err);
                    std::string ev = fresh_reg("pev"), pe = fresh_reg("pe");
                    fn_body_ << std::format("  {} = load %cfire.error, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 2\n  store %cfire.error {}, ptr {}\n  br label %{}\n{}:\n",
                                            ev, errp, pe, dll, dp, ev, pe, l_end, l_end);
                }
                return;
            }
            case ir::IrBuiltinOp::OrError: {
                if (dest && cb.receiver) {
                    frontend::TypeId rt = operand_type(*cb.receiver);
                    std::string rv = emit_operand(*cb.receiver, rt, span);
                    std::string rll = llvm_type(rt);
                    frontend::TypeId dt = place_type(*dest);
                    std::string dll = llvm_type(dt);
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string has = fresh_reg("oh");
                    std::string is_s = fresh_reg("os");
                    std::string l_ok = fresh_lbl("oe.ok");
                    std::string l_err = fresh_lbl("oe.err");
                    std::string l_end = fresh_lbl("oe.end");
                    fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n",
                                            has, rll, rv, is_s, has, is_s, l_ok, l_err);
                    fn_body_ << std::format("{}:\n", l_ok);
                    std::string iv = fresh_reg("iv");
                    std::string p0 = fresh_reg("o0");
                    std::string p1 = fresh_reg("o1");
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", dll, dp);
                    fn_body_ << std::format("  {} = extractvalue {} {}, 1\n", iv, rll, rv);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n", p0, dll, dp, p0);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n  br label %{}\n",
                                            p1, dll, dp, llvm_type(tt_.get(dt).elem_type), iv, p1, l_end);
                    fn_body_ << std::format("{}:\n", l_err);
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", dll, dp);
                    std::string pe = fresh_reg("oe");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 2\n", pe, dll, dp);
                    if (args.size() >= 2) {
                        auto [mp, ml] = str_data_and_len(args[0], span);
                        std::string code = coerce_val(emit_operand(args[1], frontend::TypeId::Int32(), span), operand_type(args[1]), frontend::TypeId::Int32(), span);
                        fn_body_ << std::format("  call void @cfire_ll_error_make_code(i32 {}, ptr {}, {} {}, ptr {})\n  br label %{}\n",
                                                code, mp, size_ty_, ml, pe, l_end);
                    } else {
                        std::string sp = args.empty() ? store_operand_to_str_ptr(ir::MirConstStr{"none"}, span) : store_operand_to_str_ptr(args[0], span);
                        fn_body_ << std::format("  call void @cfire_ll_error_make(ptr {}, ptr {})\n  br label %{}\n", sp, pe, l_end);
                    }
                    fn_body_ << std::format("{}:\n", l_end);
                }
                return;
            }
            case ir::IrBuiltinOp::IgnoreError: {
                if (dest && cb.receiver) {
                    frontend::TypeId rt = operand_type(*cb.receiver);
                    std::string rv = emit_operand(*cb.receiver, rt, span);
                    std::string rll = llvm_type(rt);
                    frontend::TypeId dt = place_type(*dest);
                    std::string dll = llvm_type(dt);
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string has = fresh_reg("ih");
                    std::string is_o = fresh_reg("io");
                    std::string l_ok = fresh_lbl("ie.ok");
                    std::string l_no = fresh_lbl("ie.no");
                    std::string l_end = fresh_lbl("ie.end");
                    fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n",
                                            has, rll, rv, is_o, has, is_o, l_ok, l_no);
                    fn_body_ << std::format("{}:\n", l_ok);
                    std::string iv = fresh_reg("iv");
                    std::string p0 = fresh_reg("i0");
                    std::string p1 = fresh_reg("i1");
                    fn_body_ << std::format("  {} = extractvalue {} {}, 1\n", iv, rll, rv);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n", p0, dll, dp, p0);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n  br label %{}\n",
                                            p1, dll, dp, llvm_type(tt_.get(dt).elem_type), iv, p1, l_end);
                    fn_body_ << std::format("{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n", l_no, dll, dp, l_end);
                    fn_body_ << std::format("{}:\n", l_end);
                }
                return;
            }
            case ir::IrBuiltinOp::BlackBox: {
                if (dest && !args.empty()) {
                    frontend::TypeId dt = place_type(*dest);
                    std::string v = emit_operand(args[0], dt, span);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), v, emit_place_ptr(*dest, span));
                }
                return;
            }
            case ir::IrBuiltinOp::SqliteTx: {
                emit_sqlite_tx(cb, dest, span);
                return;
            }
            case ir::IrBuiltinOp::BuiltinMethod:
                emit_builtin_method(cb, args, dest, span);
                return;
            case ir::IrBuiltinOp::ScopeSpawn: {
                extern_c_decls_.try_emplace("cfire_async_scope_current", "declare ptr @cfire_async_scope_current()");
                std::string scv = fresh_reg("cursc");
                fn_body_ << std::format("  {} = call ptr @cfire_async_scope_current(){}\n", scv, dbg);
                std::optional<ir::MirOperand> cl_op;
                if (cb.closure_arg) cl_op = ir::MirOpMove{*cb.closure_arg};
                else if (!args.empty()) cl_op = args[0];
                if (cl_op) {
                    std::string clv = emit_operand(*cl_op, operand_type(*cl_op), span);
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&*cl_op)) {
                        fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", cur_locals_.at(mv->local).alloca_name);
                    }
                    bool dest_used = dest.has_value() && dest->global_sym == ir::kInvalidId && local_is_read_in_cur_fn(dest->base);
                    std::optional<ir::ClosureId> cid;
                    if (cb.closure_arg) {
                        if (auto it = cur_closure_locals_.find(*cb.closure_arg); it != cur_closure_locals_.end()) cid = it->second;
                    } else if (!args.empty()) {
                        if (auto lid = take_local_id_of(args[0])) {
                            if (auto it = cur_closure_locals_.find(*lid); it != cur_closure_locals_.end()) cid = it->second;
                        }
                    }
                    if (!dest_used || !cid) {
                        (void)emit_cabi_call(
                            "cfire_async_scope_post", frontend::TypeId::Void(), "void",
                            {
                                {scv, frontend::TypeId::Unknown(), "ptr"},
                                {clv, frontend::TypeId::Unknown(), "%cfire.closure"},
                            },
                            span);
                        if (dest) fn_body_ << std::format("  store ptr null, ptr {}\n", emit_place_ptr(*dest, span));
                    } else {
                        frontend::TypeId dt = place_type(*dest);
                        frontend::TypeId val_t = (!tt_.get(dt).type_args.empty()) ? resolve_type(tt_.get(dt).type_args[0]) : frontend::TypeId::Void();
                        std::string tramp = ensure_async_task_trampoline(*cid, val_t);
                        auto [vsz, valn] = (val_t.is_valid() && tt_.get(val_t).kind != frontend::TypeKind::Void)
                            ? type_size_align(val_t) : std::pair<std::size_t, std::size_t>{0, 1};
                        std::string vdrop = (val_t.is_valid() && tt_.get(val_t).kind != frontend::TypeKind::Void && type_needs_drop(val_t))
                            ? ensure_drop_helper(val_t) : "null";
                        std::string ctx = fresh_reg("spctx");
                        std::string drp = fresh_reg("spdrp");
                        fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n  {} = extractvalue %cfire.closure {}, 2\n", ctx, clv, drp, clv);
                        extern_c_decls_.try_emplace("cfire_async_scope_spawn_task",
                            std::format("declare ptr @cfire_async_scope_spawn_task(ptr, ptr, ptr, ptr, {}, {}, ptr)", size_ty_, size_ty_));
                        std::string tk = fresh_reg("sptk");
                        fn_body_ << std::format("  {} = call ptr @cfire_async_scope_spawn_task(ptr {}, ptr {}, ptr {}, ptr {}, {} {}, {} {}, ptr {}){}\n",
                                                tk, scv, tramp, ctx, drp, size_ty_, vsz, size_ty_, valn, vdrop, dbg);
                        fn_body_ << std::format("  store ptr {}, ptr {}\n", tk, emit_place_ptr(*dest, span));
                    }
                }
                return;
            }
            default: {
                if (cb.name == "from_raw" && !args.empty() && dest) {
                    std::string p = emit_operand(args[0], operand_type(args[0]), span);
                    fn_body_ << std::format("  store ptr {}, ptr {}{}\n", p, emit_place_ptr(*dest, span), dbg);
                    return;
                }
                if (cb.receiver && !args.empty() && dest &&
                    (cb.name == "wrapping_shl" || cb.name == "wrapping_shr" ||
                     cb.name == "checked_shl" || cb.name == "checked_shr" ||
                     cb.name == "wrapping_add" || cb.name == "wrapping_sub" || cb.name == "wrapping_mul")) {
                    frontend::TypeId rt = resolve_type(operand_type(*cb.receiver));
                    std::string rll = llvm_type(rt);
                    unsigned bits = int_bits(tt_.get(rt).kind, ptr_bits_);
                    bool sgn = is_signed_int_kind(tt_.get(rt).kind);
                    std::string lv = emit_operand(*cb.receiver, rt, span);
                    std::string rv = coerce_val(emit_operand(args[0], operand_type(args[0]), span), operand_type(args[0]), rt, span);
                    std::string dp = emit_place_ptr(*dest, span);
                    if (cb.name == "wrapping_add" || cb.name == "wrapping_sub" || cb.name == "wrapping_mul") {
                        const char* op = (cb.name == "wrapping_add") ? "add" : (cb.name == "wrapping_sub") ? "sub" : "mul";
                        std::string res = fresh_reg("wr");
                        fn_body_ << std::format("  {} = {} {} {}, {}{}\n  store {} {}, ptr {}\n", res, op, rll, lv, rv, dbg, rll, res, dp);
                        return;
                    }
                    if (cb.name == "wrapping_shl" || cb.name == "wrapping_shr") {
                        std::string msk = fresh_reg("sm"), res = fresh_reg("sr");
                        fn_body_ << std::format("  {} = and {} {}, {}\n", msk, rll, rv, bits - 1);
                        const char* op = (cb.name == "wrapping_shl") ? "shl" : (sgn ? "ashr" : "lshr");
                        fn_body_ << std::format("  {} = {} {} {}, {}{}\n  store {} {}, ptr {}\n", res, op, rll, lv, msk, dbg, rll, res, dp);
                        return;
                    }
                    // checked_shl / checked_shr -> Optional(rt)
                    std::string dll = llvm_type(place_type(*dest));
                    std::string cnt64 = coerce_to_i64(emit_operand(args[0], operand_type(args[0]), span), operand_type(args[0]));
                    std::string ok1 = fresh_reg("cshok"), ge0 = fresh_reg("cge"), ltb = fresh_reg("clt");
                    fn_body_ << std::format("  {} = icmp sge i64 {}, 0\n  {} = icmp slt i64 {}, {}\n  {} = and i1 {}, {}\n",
                                            ge0, cnt64, ltb, cnt64, bits, ok1, ge0, ltb);
                    std::string res = fresh_reg("csr");
                    const char* op = (cb.name == "checked_shl") ? "shl" : (sgn ? "ashr" : "lshr");
                    fn_body_ << std::format("  {} = {} {} {}, {}{}\n", res, op, rll, lv, rv, dbg);
                    std::string o0 = fresh_reg("co0"), o1 = fresh_reg("co1"), sel = fresh_reg("cos");
                    fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i8 1, 0\n  {} = insertvalue {} {}, {} {}, 1\n  {} = select i1 {}, {} {}, {} zeroinitializer\n  store {} {}, ptr {}\n",
                                            o0, dll, o1, dll, o0, rll, res, sel, ok1, dll, o1, dll, dll, sel, dp);
                    return;
                }
                record_error(std::format("unsupported builtin op '{}' in --backend=llvm", cb.name));
                return;
            }
        }
    }

    void emit_builtin_method(
        const ir::MirCallBuiltin& cb,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        if (!cb.receiver) {
            record_error(std::format("builtin method '{}' missing receiver in --backend=llvm", cb.name));
            return;
        }
        frontend::TypeId rt = operand_type(*cb.receiver);
        std::string m = cb.name;

        // async.Task[T].join()
        if (is_async_task_type(rt) && m == "join") {
            frontend::TypeId u_rt = unwrap_borrows(resolve_type(rt));
            frontend::TypeId el_t = (!tt_.get(u_rt).type_args.empty()) ? resolve_type(tt_.get(u_rt).type_args[0]) : frontend::TypeId::Void();
            std::string tv = emit_operand(*cb.receiver, rt, span);
            extern_c_decls_.try_emplace("cfire_async_task_join", "declare void @cfire_async_task_join(ptr, ptr)");
            if (!el_t.is_valid() || tt_.get(el_t).kind == frontend::TypeKind::Void) {
                fn_body_ << std::format("  call void @cfire_async_task_join(ptr {}, ptr null){}\n", tv, dbg);
            } else {
                std::string ell = llvm_type(el_t);
                std::string out = fresh_reg("tj");
                fn_body_ << std::format("  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n", out, ell, ell, out);
                fn_body_ << std::format("  call void @cfire_async_task_join(ptr {}, ptr {}){}\n", tv, out, dbg);
                if (dest) {
                    std::string v = fresh_reg("tjv");
                    fn_body_ << std::format("  {} = load {}, ptr {}\n  store {} {}, ptr {}\n", v, ell, out, ell, v, emit_place_ptr(*dest, span));
                }
            }
            return;
        }

        // core:collections containers & json.Value
        if (is_col_container_type(rt)) {
            emit_col_method_call(rt, m, *cb.receiver, args, dest, span);
            return;
        }
        if (is_json_value_type(rt)) {
            emit_json_value_method_call(rt, m, *cb.receiver, args, dest, span);
            return;
        }
        if (is_sqlite_conn_type(rt)) {
            emit_sqlite_method_call(rt, m, cb.type_args, *cb.receiver, args, dest, span);
            return;
        }

        // core:sync Channel[T]
        if (is_sync_channel_type(rt)) {
            frontend::TypeId el_t = sync_generic_arg(rt);
            std::string ell = llvm_type(el_t);
            std::string ch = emit_operand(*cb.receiver, rt, span);
            if (m == "send" && !args.empty()) {
                extern_c_decls_.try_emplace("cfire_chan_send", "declare zeroext i1 @cfire_chan_send(ptr, ptr)");
                std::string av = emit_operand(args[0], el_t, span);
                std::string tmp = fresh_reg("csv");
                fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, ell, ell, av, tmp);
                if (const auto* mv = std::get_if<ir::MirOpMove>(&args[0]); mv && type_needs_drop(el_t)) {
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ell, cur_locals_.at(mv->local).alloca_name);
                }
                std::string ign = fresh_reg("csi");
                fn_body_ << std::format("  {} = call zeroext i1 @cfire_chan_send(ptr {}, ptr {}){}\n", ign, ch, tmp, dbg);
                return;
            }
            if ((m == "recv" || m == "try_recv" || m == "recv_timeout") && dest) {
                std::string dp = emit_place_ptr(*dest, span);
                std::string oll = llvm_type(place_type(*dest));
                std::string vp = fresh_reg("crvp"), tp = fresh_reg("crtp"), ok = fresh_reg("crok"), ok8 = fresh_reg("cro8");
                fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", oll, dp, vp, oll, dp);
                if (m == "recv") {
                    extern_c_decls_.try_emplace("cfire_chan_recv", "declare zeroext i1 @cfire_chan_recv(ptr, ptr)");
                    fn_body_ << std::format("  {} = call zeroext i1 @cfire_chan_recv(ptr {}, ptr {}){}\n", ok, ch, vp, dbg);
                } else if (m == "try_recv") {
                    extern_c_decls_.try_emplace("cfire_chan_try_recv", "declare zeroext i1 @cfire_chan_try_recv(ptr, ptr)");
                    fn_body_ << std::format("  {} = call zeroext i1 @cfire_chan_try_recv(ptr {}, ptr {}){}\n", ok, ch, vp, dbg);
                } else {
                    std::string ms = args.empty() ? "0" : coerce_to_i64(emit_operand(args[0], frontend::TypeId::Int64(), span), operand_type(args[0]));
                    extern_c_decls_.try_emplace("cfire_chan_recv_timeout", "declare zeroext i1 @cfire_chan_recv_timeout(ptr, i64, ptr)");
                    fn_body_ << std::format("  {} = call zeroext i1 @cfire_chan_recv_timeout(ptr {}, i64 {}, ptr {}){}\n", ok, ch, ms, vp, dbg);
                }
                fn_body_ << std::format("  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                        ok8, ok, tp, oll, dp, ok8, tp);
                return;
            }
            if (m == "recv_ctx" && !args.empty() && dest) {
                frontend::TypeId ct = unwrap_borrows(operand_type(args[0]));
                std::string ctx_h;
                if (const auto* sm = find_struct_meta(ct)) {
                    std::uint32_t inner_idx = 0;
                    bool has_inner = false;
                    frontend::TypeId inner_ty{};
                    for (std::uint32_t i = 0; i < sm->fields.size(); ++i) {
                        if (sm->fields[i].name == "_inner") { inner_idx = i; inner_ty = resolve_type(sm->fields[i].type); has_inner = true; break; }
                    }
                    std::string cv = emit_operand(args[0], ct, span);
                    if (has_inner && tt_.get(inner_ty).kind == frontend::TypeKind::Shared) {
                        frontend::TypeId ci_t = resolve_type(tt_.get(inner_ty).elem_type);
                        std::string box = fresh_reg("cbox");
                        std::string cival_p = fresh_reg("civp");
                        std::string hp = fresh_reg("chp");
                        std::string hv = fresh_reg("chv");
                        fn_body_ << std::format("  {} = extractvalue {} {}, {}\n", box, llvm_type(ct), cv, inner_idx);
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", cival_p, shared_box_ll_type(ci_t), box);
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n", hp, llvm_type(ci_t), cival_p);
                        fn_body_ << std::format("  {} = load ptr, ptr {}\n", hv, hp);
                        ctx_h = hv;
                    } else {
                        ctx_h = cv;
                    }
                } else {
                    ctx_h = emit_operand(args[0], ct, span);
                }
                extern_c_decls_.try_emplace("cfire_chan_recv_ctx", "declare i32 @cfire_chan_recv_ctx(ptr, ptr, ptr, ptr)");
                std::string dp = emit_place_ptr(*dest, span);
                std::string rll = llvm_type(place_type(*dest));
                std::string okp = fresh_reg("rckp"), errp = fresh_reg("rcep"), st = fresh_reg("rcst"), ok = fresh_reg("rcok"), ok8 = fresh_reg("rco8"), tp = fresh_reg("rctp");
                fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 2\n",
                                        rll, dp, okp, rll, dp, errp, rll, dp);
                fn_body_ << std::format("  {} = call i32 @cfire_chan_recv_ctx(ptr {}, ptr {}, ptr {}, ptr {}){}\n", st, ch, ctx_h, okp, errp, dbg);
                fn_body_ << std::format("  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                        ok, st, ok8, ok, tp, rll, dp, ok8, tp);
                return;
            }
            if (m == "length" || m == "len" || m == "size") {
                extern_c_decls_.try_emplace("cfire_chan_length", "declare i64 @cfire_chan_length(ptr)");
                std::string lv = fresh_reg("chl");
                fn_body_ << std::format("  {} = call i64 @cfire_chan_length(ptr {}){}\n", lv, ch, dbg);
                if (dest) {
                    frontend::TypeId dt = place_type(*dest);
                    std::string cv = coerce_val(lv, frontend::TypeId::Int64(), dt, span);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), cv, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "close") {
                extern_c_decls_.try_emplace("cfire_chan_close", "declare void @cfire_chan_close(ptr)");
                fn_body_ << std::format("  call void @cfire_chan_close(ptr {}){}\n", ch, dbg);
                return;
            }
        }

        // core:sync Mutex[T] / Mutex[void]
        if (is_sync_mutex_type(rt)) {
            frontend::TypeId el_t = sync_generic_arg(rt);
            std::string mu = emit_operand(*cb.receiver, rt, span);
            if (el_t.is_void()) {
                if (m == "lock") {
                    extern_c_decls_.try_emplace("cfire_mutex_lock", "declare void @cfire_mutex_lock(ptr)");
                    fn_body_ << std::format("  call void @cfire_mutex_lock(ptr {}){}\n", mu, dbg);
                    return;
                }
                if (m == "unlock") {
                    extern_c_decls_.try_emplace("cfire_mutex_unlock", "declare void @cfire_mutex_unlock(ptr)");
                    fn_body_ << std::format("  call void @cfire_mutex_unlock(ptr {}){}\n", mu, dbg);
                    return;
                }
                if (m == "try_lock") {
                    extern_c_decls_.try_emplace("cfire_mutex_try_lock", "declare zeroext i1 @cfire_mutex_try_lock(ptr)");
                    std::string ok = fresh_reg("mtl");
                    fn_body_ << std::format("  {} = call zeroext i1 @cfire_mutex_try_lock(ptr {}){}\n", ok, mu, dbg);
                    if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span));
                    return;
                }
                if (m == "with_lock" && !args.empty()) {
                    extern_c_decls_.try_emplace("cfire_mutex_lock", "declare void @cfire_mutex_lock(ptr)");
                    extern_c_decls_.try_emplace("cfire_mutex_unlock", "declare void @cfire_mutex_unlock(ptr)");
                    frontend::TypeId ft = operand_type(args[0]);
                    frontend::TypeId ret_t = (tt_.get(ft).kind == frontend::TypeKind::Function && tt_.get(ft).ret_type.is_valid())
                        ? resolve_type(tt_.get(ft).ret_type)
                        : (dest ? place_type(*dest) : frontend::TypeId::Void());
                    std::string rll = llvm_type(ret_t);
                    std::string clv = emit_operand(args[0], ft, span);
                    std::string fnp = fresh_reg("wlf"), ctx = fresh_reg("wlc");
                    fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 0\n  {} = extractvalue %cfire.closure {}, 1\n", fnp, clv, ctx, clv);
                    fn_body_ << std::format("  call void @cfire_mutex_lock(ptr {}){}\n", mu, dbg);
                    if (rll == "void") {
                        fn_body_ << std::format("  call void {}(ptr {}){}\n  call void @cfire_mutex_unlock(ptr {})\n", fnp, ctx, dbg, mu);
                    } else {
                        std::string rv = fresh_reg("wlr");
                        fn_body_ << std::format("  {} = call {} {}(ptr {}){}\n  call void @cfire_mutex_unlock(ptr {})\n", rv, rll, fnp, ctx, dbg, mu);
                        if (dest) {
                            fn_body_ << std::format("  store {} {}, ptr {}\n", rll, rv, emit_place_ptr(*dest, span));
                        } else if (type_needs_drop(ret_t)) {
                            std::string tmp = fresh_reg("wld");
                            fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, rll, rll, rv, tmp);
                            emit_drop_ptr(tmp, ret_t, span);
                        }
                    }
                    return;
                }
            } else {
                std::string ell = llvm_type(el_t);
                if (m == "lock" && dest) {
                    extern_c_decls_.try_emplace("cfire_mutex_box_retain", "declare void @cfire_mutex_box_retain(ptr)");
                    extern_c_decls_.try_emplace("cfire_mutex_box_lock", "declare ptr @cfire_mutex_box_lock(ptr)");
                    std::string ign = fresh_reg("mlp");
                    fn_body_ << std::format("  call void @cfire_mutex_box_retain(ptr {})\n  {} = call ptr @cfire_mutex_box_lock(ptr {}){}\n  store ptr {}, ptr {}\n",
                                            mu, ign, mu, dbg, mu, emit_place_ptr(*dest, span));
                    return;
                }
                if (m == "try_lock" && dest) {
                    extern_c_decls_.try_emplace("cfire_mutex_box_try_lock", "declare ptr @cfire_mutex_box_try_lock(ptr)");
                    extern_c_decls_.try_emplace("cfire_mutex_box_retain", "declare void @cfire_mutex_box_retain(ptr)");
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string oll = llvm_type(place_type(*dest));
                    std::string p = fresh_reg("tlp"), ok = fresh_reg("tlok");
                    std::string l_s = fresh_lbl("mtl.s"), l_n = fresh_lbl("mtl.n"), l_d = fresh_lbl("mtl.d");
                    fn_body_ << std::format("  {} = call ptr @cfire_mutex_box_try_lock(ptr {}){}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                            p, mu, dbg, ok, p, ok, l_s, l_n, l_s);
                    std::string tp = fresh_reg("tltp"), vp = fresh_reg("tlvp");
                    fn_body_ << std::format("  call void @cfire_mutex_box_retain(ptr {})\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store ptr {}, ptr {}\n  br label %{}\n{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n",
                                            mu, tp, oll, dp, tp, vp, oll, dp, mu, vp, l_d, l_n, oll, dp, l_d, l_d);
                    return;
                }
                if (m == "get" && dest) {
                    extern_c_decls_.try_emplace("cfire_mutex_box_lock", "declare ptr @cfire_mutex_box_lock(ptr)");
                    extern_c_decls_.try_emplace("cfire_mutex_box_unlock", "declare void @cfire_mutex_box_unlock(ptr)");
                    std::string p = fresh_reg("mgp");
                    fn_body_ << std::format("  {} = call ptr @cfire_mutex_box_lock(ptr {}){}\n", p, mu, dbg);
                    emit_clone_ptr(p, emit_place_ptr(*dest, span), el_t);
                    fn_body_ << std::format("  call void @cfire_mutex_box_unlock(ptr {})\n", mu);
                    return;
                }
                if (m == "set" && !args.empty()) {
                    extern_c_decls_.try_emplace("cfire_mutex_box_lock", "declare ptr @cfire_mutex_box_lock(ptr)");
                    extern_c_decls_.try_emplace("cfire_mutex_box_unlock", "declare void @cfire_mutex_box_unlock(ptr)");
                    std::string av = emit_operand(args[0], el_t, span);
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&args[0]); mv && type_needs_drop(el_t)) {
                        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ell, cur_locals_.at(mv->local).alloca_name);
                    }
                    std::string p = fresh_reg("msp");
                    fn_body_ << std::format("  {} = call ptr @cfire_mutex_box_lock(ptr {}){}\n", p, mu, dbg);
                    emit_drop_ptr(p, el_t, span);
                    fn_body_ << std::format("  store {} {}, ptr {}\n  call void @cfire_mutex_box_unlock(ptr {})\n", ell, av, p, mu);
                    return;
                }
                if (m == "with_lock" && !args.empty()) {
                    extern_c_decls_.try_emplace("cfire_mutex_box_lock", "declare ptr @cfire_mutex_box_lock(ptr)");
                    extern_c_decls_.try_emplace("cfire_mutex_box_unlock", "declare void @cfire_mutex_box_unlock(ptr)");
                    frontend::TypeId ft = operand_type(args[0]);
                    frontend::TypeId ret_t = (tt_.get(ft).kind == frontend::TypeKind::Function && tt_.get(ft).ret_type.is_valid())
                        ? resolve_type(tt_.get(ft).ret_type)
                        : (dest ? place_type(*dest) : frontend::TypeId::Void());
                    std::string rll = llvm_type(ret_t);
                    std::string clv = emit_operand(args[0], ft, span);
                    std::string fnp = fresh_reg("wlf"), ctx = fresh_reg("wlc"), p = fresh_reg("wlp");
                    fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 0\n  {} = extractvalue %cfire.closure {}, 1\n", fnp, clv, ctx, clv);
                    fn_body_ << std::format("  {} = call ptr @cfire_mutex_box_lock(ptr {}){}\n", p, mu, dbg);
                    if (rll == "void") {
                        fn_body_ << std::format("  call void {}(ptr {}, ptr {}){}\n  call void @cfire_mutex_box_unlock(ptr {})\n", fnp, ctx, p, dbg, mu);
                    } else {
                        std::string rv = fresh_reg("wlr");
                        fn_body_ << std::format("  {} = call {} {}(ptr {}, ptr {}){}\n  call void @cfire_mutex_box_unlock(ptr {})\n", rv, rll, fnp, ctx, p, dbg, mu);
                        if (dest) {
                            fn_body_ << std::format("  store {} {}, ptr {}\n", rll, rv, emit_place_ptr(*dest, span));
                        } else if (type_needs_drop(ret_t)) {
                            std::string tmp = fresh_reg("wld");
                            fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, rll, rll, rv, tmp);
                            emit_drop_ptr(tmp, ret_t, span);
                        }
                    }
                    return;
                }
            }
        }

        // core:sync MutexGuard[T]
        if (is_sync_mutex_guard_type(rt)) {
            frontend::TypeId el_t = sync_generic_arg(rt);
            std::string ell = llvm_type(el_t);
            std::string box = emit_operand(*cb.receiver, rt, span);
            extern_c_decls_.try_emplace("cfire_mutex_box_data", "declare ptr @cfire_mutex_box_data(ptr)");
            if (m == "get" && dest) {
                std::string p = fresh_reg("gdp");
                fn_body_ << std::format("  {} = call ptr @cfire_mutex_box_data(ptr {}){}\n", p, box, dbg);
                emit_clone_ptr(p, emit_place_ptr(*dest, span), el_t);
                return;
            }
            if (m == "set" && !args.empty()) {
                std::string av = emit_operand(args[0], el_t, span);
                if (const auto* mv = std::get_if<ir::MirOpMove>(&args[0]); mv && type_needs_drop(el_t)) {
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ell, cur_locals_.at(mv->local).alloca_name);
                }
                std::string p = fresh_reg("gsp");
                fn_body_ << std::format("  {} = call ptr @cfire_mutex_box_data(ptr {}){}\n", p, box, dbg);
                emit_drop_ptr(p, el_t, span);
                fn_body_ << std::format("  store {} {}, ptr {}\n", ell, av, p);
                return;
            }
        }

        // core:sync Atomic[T]
        if (is_sync_atomic_type(rt)) {
            frontend::TypeId el_t = sync_generic_arg(rt);
            std::string at = emit_operand(*cb.receiver, rt, span);
            if (m == "load") {
                extern_c_decls_.try_emplace("cfire_atomic_load", "declare i64 @cfire_atomic_load(ptr)");
                std::string u = fresh_reg("al");
                fn_body_ << std::format("  {} = call i64 @cfire_atomic_load(ptr {}){}\n", u, at, dbg);
                if (dest) {
                    std::string v = atomic_u64_to_val(u, el_t);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(el_t), v, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "store" && !args.empty()) {
                extern_c_decls_.try_emplace("cfire_atomic_store", "declare void @cfire_atomic_store(ptr, i64)");
                std::string u = atomic_val_to_u64(emit_operand(args[0], el_t, span), el_t);
                fn_body_ << std::format("  call void @cfire_atomic_store(ptr {}, i64 {}){}\n", at, u, dbg);
                return;
            }
            if ((m == "add" || m == "sub" || m == "fetch_add" || m == "fetch_sub") && !args.empty()) {
                std::string fn_nm = "cfire_atomic_" + m;
                extern_c_decls_.try_emplace(fn_nm, std::format("declare i64 @{}(ptr, i64)", fn_nm));
                std::string du = atomic_val_to_u64(emit_operand(args[0], el_t, span), el_t);
                std::string u = fresh_reg("ar");
                fn_body_ << std::format("  {} = call i64 @{}(ptr {}, i64 {}){}\n", u, fn_nm, at, du, dbg);
                if (dest) {
                    std::string v = atomic_u64_to_val(u, el_t);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(el_t), v, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "cas" && args.size() >= 2) {
                extern_c_decls_.try_emplace("cfire_atomic_cas", "declare zeroext i1 @cfire_atomic_cas(ptr, i64, i64)");
                std::string eu = atomic_val_to_u64(emit_operand(args[0], el_t, span), el_t);
                std::string du = atomic_val_to_u64(emit_operand(args[1], el_t, span), el_t);
                std::string ok = fresh_reg("acas");
                fn_body_ << std::format("  {} = call zeroext i1 @cfire_atomic_cas(ptr {}, i64 {}, i64 {}){}\n", ok, at, eu, du, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span));
                return;
            }
        }

        // own[T].release()
        if (tt_.get(unwrap_borrows(rt)).kind == frontend::TypeKind::Own && m == "release") {
            std::string rp;
            if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&*cb.receiver)) rp = cur_locals_.at(mb->local).alloca_name;
            else if (const auto* cp = std::get_if<ir::MirOpCopy>(&*cb.receiver)) rp = cur_locals_.at(cp->local).alloca_name;
            else if (const auto* mv = std::get_if<ir::MirOpMove>(&*cb.receiver)) rp = cur_locals_.at(mv->local).alloca_name;
            else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*cb.receiver)) rp = emit_place_ptr(pr->place, span);
            std::string pv = fresh_reg("orel");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n", pv, rp, rp);
            if (dest) fn_body_ << std::format("  store ptr {}, ptr {}\n", pv, emit_place_ptr(*dest, span));
            return;
        }

        // Error.message() / Error.code() / Error.file() / Error.line() / Error.trace()
        if (is_error_type(rt) && m == "message") {
            std::string ev = emit_operand(*cb.receiver, rt, span);
            std::string ep = fresh_reg("ep");
            std::string out = fresh_reg("eo");
            fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n  {} = alloca %cfire.str\n", ep, ev, ep, out);
            fn_body_ << std::format("  call void @cfire_ll_error_message(ptr {}, ptr {}){}\n", ep, out, dbg);
            if (dest) {
                std::string s = fresh_reg("es");
                fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", s, out, s, emit_place_ptr(*dest, span));
            }
            return;
        }
        if (is_error_type(rt) && m == "code") {
            std::string ev = emit_operand(*cb.receiver, rt, span);
            std::string c = fresh_reg("ec");
            fn_body_ << std::format("  {} = extractvalue %cfire.error {}, 0\n", c, ev);
            if (dest) {
                frontend::TypeId dt = place_type(*dest);
                std::string cv = coerce_val(c, frontend::TypeId::Int32(), dt, span);
                fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), cv, emit_place_ptr(*dest, span));
            }
            return;
        }
        if (is_error_type(rt) && (m == "file" || m == "trace")) {
            std::string ev = emit_operand(*cb.receiver, rt, span);
            std::string ep = fresh_reg("ep"), out = fresh_reg("eo");
            const char* h = (m == "file") ? "@cfire_ll_error_file" : "@cfire_ll_error_trace";
            fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n  {} = alloca %cfire.str\n  call void {}(ptr {}, ptr {}){}\n",
                                    ep, ev, ep, out, h, ep, out, dbg);
            if (dest) {
                std::string s = fresh_reg("es");
                fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", s, out, s, emit_place_ptr(*dest, span));
            }
            return;
        }
        if (is_error_type(rt) && m == "line") {
            std::string ev = emit_operand(*cb.receiver, rt, span);
            std::string ep = fresh_reg("ep"), l32 = fresh_reg("el");
            fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n  {} = call i32 @cfire_ll_error_line(ptr {}){}\n",
                                    ep, ev, ep, l32, ep, dbg);
            if (dest) {
                frontend::TypeId dt = place_type(*dest);
                std::string cv = coerce_val(l32, frontend::TypeId::Uint32(), dt, span);
                fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), cv, emit_place_ptr(*dest, span));
            }
            return;
        }

        // String methods
        if (is_any_str_type(rt)) {
            auto [sp, sl] = str_data_and_len(*cb.receiver, span);
            if (m == "byte_len") {
                if (dest) fn_body_ << std::format("  store i64 {}, ptr {}\n", coerce_to_i64(sl, frontend::TypeId::Usize()), emit_place_ptr(*dest, span));
                return;
            }
            if (m == "length" || m == "len" || m == "char_len") {
                std::string r = fresh_reg("cl");
                fn_body_ << std::format("  {} = call i64 @cfire_ll_str_char_len(ptr {}, {} {}){}\n", r, sp, size_ty_, sl, dbg);
                if (dest) fn_body_ << std::format("  store i64 {}, ptr {}\n", r, emit_place_ptr(*dest, span));
                return;
            }
            if (m == "is_empty") {
                std::string ie = fresh_reg("sie");
                fn_body_ << std::format("  {} = icmp eq {} {}, 0\n", ie, size_ty_, sl);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ie, emit_place_ptr(*dest, span));
                return;
            }
            if (m == "contains" || m == "starts_with" || m == "ends_with") {
                auto [ap, al] = str_data_and_len(args[0], span);
                std::string fn = (m == "contains") ? "@cfire_ll_str_contains" : (m == "starts_with") ? "@cfire_ll_str_starts_with" : "@cfire_ll_str_ends_with";
                std::string r8 = fresh_reg("sb");
                std::string r1 = fresh_reg("sb1");
                fn_body_ << std::format("  {} = call i8 {}(ptr {}, {} {}, ptr {}, {} {}){}\n  {} = icmp ne i8 {}, 0\n",
                                        r8, fn, sp, size_ty_, sl, ap, size_ty_, al, dbg, r1, r8);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", r1, emit_place_ptr(*dest, span));
                return;
            }
            if (m == "trim" || m == "to_upper" || m == "to_lower") {
                std::string fn = (m == "trim") ? "@cfire_ll_str_trim" : (m == "to_upper") ? "@cfire_ll_str_to_upper" : "@cfire_ll_str_to_lower";
                std::string out = fresh_reg("so");
                fn_body_ << std::format("  {} = alloca %cfire.str\n  call void {}(ptr {}, {} {}, ptr {}){}\n", out, fn, sp, size_ty_, sl, out, dbg);
                if (dest) {
                    std::string sv = fresh_reg("sv");
                    fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", sv, out, sv, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "split" && !args.empty()) {
                auto [ap, al] = str_data_and_len(args[0], span);
                std::string out = fresh_reg("ssp");
                fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void @cfire_ll_str_split(ptr {}, {} {}, ptr {}, {} {}, ptr {}){}\n",
                                        out, sp, size_ty_, sl, ap, size_ty_, al, out, dbg);
                if (dest) {
                    std::string vv = fresh_reg("ssv");
                    fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  store %cfire.vec {}, ptr {}\n", vv, out, vv, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "lines") {
                std::string out = fresh_reg("slp");
                fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void @cfire_ll_str_lines(ptr {}, {} {}, ptr {}){}\n",
                                        out, sp, size_ty_, sl, out, dbg);
                if (dest) {
                    std::string vv = fresh_reg("slv");
                    fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  store %cfire.vec {}, ptr {}\n", vv, out, vv, emit_place_ptr(*dest, span));
                }
                return;
            }
            if ((m == "replace" || m == "replace_all") && args.size() >= 2) {
                auto [fp, fl] = str_data_and_len(args[0], span);
                auto [tp, tl] = str_data_and_len(args[1], span);
                std::string fn = (m == "replace") ? "@cfire_ll_str_replace" : "@cfire_ll_str_replace_all";
                std::string out = fresh_reg("srp");
                fn_body_ << std::format("  {} = alloca %cfire.str\n  call void {}(ptr {}, {} {}, ptr {}, {} {}, ptr {}, {} {}, ptr {}){}\n",
                                        out, fn, sp, size_ty_, sl, fp, size_ty_, fl, tp, size_ty_, tl, out, dbg);
                if (dest) {
                    std::string sv = fresh_reg("srv");
                    fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", sv, out, sv, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "bytes") {
                std::string out = fresh_reg("sbp");
                fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void @cfire_ll_str_bytes(ptr {}, {} {}, ptr {}){}\n",
                                        out, sp, size_ty_, sl, out, dbg);
                if (dest) {
                    std::string vv = fresh_reg("sbv");
                    fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  store %cfire.vec {}, ptr {}\n", vv, out, vv, emit_place_ptr(*dest, span));
                }
                return;
            }
            if ((m == "index_of" || m == "last_index_of") && !args.empty()) {
                auto [np, nl] = str_data_and_len(args[0], span);
                const char* h = (m == "index_of") ? "@cfire_ll_str_index_of" : "@cfire_ll_str_last_index_of";
                std::string out_i = fresh_reg("six");
                std::string ok8 = fresh_reg("sok");
                std::string ok1 = fresh_reg("sok1");
                fn_body_ << std::format("  {} = alloca i64\n  store i64 0, ptr {}\n", out_i, out_i);
                fn_body_ << std::format("  {} = call i8 {}(ptr {}, {} {}, ptr {}, {} {}, ptr {}){}\n  {} = icmp ne i8 {}, 0\n",
                                        ok8, h, sp, size_ty_, sl, np, size_ty_, nl, out_i, dbg, ok1, ok8);
                if (dest) {
                    frontend::TypeId dt = place_type(*dest);
                    std::string dll = llvm_type(dt);
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string l_ok = fresh_lbl("idx.ok");
                    std::string l_no = fresh_lbl("idx.no");
                    std::string l_dn = fresh_lbl("idx.dn");
                    fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", ok1, l_ok, l_no, l_ok);
                    std::string iv = fresh_reg("ixv");
                    std::string p0 = fresh_reg("ix0");
                    std::string p1 = fresh_reg("ix1");
                    fn_body_ << std::format("  {} = load i64, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store i64 {}, ptr {}\n  br label %{}\n",
                                            iv, out_i, p0, dll, dp, p0, p1, dll, dp, iv, p1, l_dn);
                    fn_body_ << std::format("{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n", l_no, dll, dp, l_dn, l_dn);
                }
                return;
            }
        }

        // Slice methods (`push`, `pop`, `length`, `is_empty`, `clear`, `reserve`)
        if (is_slice_like_type(rt)) {
            frontend::TypeId el_t = elem_type_of_seq(rt);
            std::string el_ll = llvm_type(el_t);
            auto [esz, ea] = type_size_align(el_t);
            auto get_vec_ptr = [&]() -> std::string {
                if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&*cb.receiver)) return cur_locals_.at(mb->local).alloca_name;
                if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*cb.receiver)) return emit_place_ptr(pr->place, span);
                if (const auto* cp = std::get_if<ir::MirOpCopy>(&*cb.receiver)) return cur_locals_.at(cp->local).alloca_name;
                if (const auto* mv = std::get_if<ir::MirOpMove>(&*cb.receiver)) return cur_locals_.at(mv->local).alloca_name;
                if (const auto* br = std::get_if<ir::MirOpBorrow>(&*cb.receiver)) return cur_locals_.at(br->local).alloca_name;
                std::string vv = emit_operand(*cb.receiver, rt, span);
                std::string tmp = fresh_reg("vp");
                fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec {}, ptr {}\n", tmp, vv, tmp);
                return tmp;
            };
            std::string vp = get_vec_ptr();
            if (m == "push") {
                std::string ev = emit_operand(args[0], el_t, span);
                if (const auto* mv = std::get_if<ir::MirOpMove>(&args[0]); mv && type_needs_drop(el_t)) {
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", el_ll, cur_locals_.at(mv->local).alloca_name);
                } else if (el_ll == "%cfire.str" && !std::holds_alternative<ir::MirConstStr>(args[0]) &&
                           !std::holds_alternative<ir::MirOpCopy>(args[0]) && !std::holds_alternative<ir::MirOpPlaceRead>(args[0])) {
                    std::string srcp = fresh_reg("psp");
                    std::string dstp = fresh_reg("pdp");
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str {}, ptr {}\n", srcp, ev, srcp);
                    fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_clone(ptr {}, ptr {})\n", dstp, srcp, dstp);
                    ev = fresh_reg("psv");
                    fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n", ev, dstp);
                }
                std::string slot = fresh_reg("ps");
                fn_body_ << std::format("  {} = call ptr @cfire_ll_vec_push_slot(ptr {}, {} {}, {} {}){}\n",
                                        slot, vp, size_ty_, esz, size_ty_, ea, dbg);
                fn_body_ << std::format("  store {} {}, ptr {}{}\n", el_ll, ev, slot, dbg);
                return;
            }
            if (m == "pop") {
                if (dest) {
                    frontend::TypeId dt = place_type(*dest);
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string dll = llvm_type(dt);
                    std::string out_el = fresh_reg("pel");
                    std::string ok8 = fresh_reg("pok");
                    std::string ok1 = fresh_reg("pok1");
                    std::string l_ok = fresh_lbl("pop.ok");
                    std::string l_no = fresh_lbl("pop.no");
                    std::string l_end = fresh_lbl("pop.end");
                    fn_body_ << std::format("  {} = alloca {}\n", out_el, el_ll);
                    fn_body_ << std::format("  {} = call i8 @cfire_ll_vec_try_pop_into(ptr {}, {} {}, ptr {}){}\n",
                                            ok8, vp, size_ty_, esz, out_el, dbg);
                    fn_body_ << std::format("  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n", ok1, ok8, ok1, l_ok, l_no);
                    fn_body_ << std::format("{}:\n", l_ok);
                    std::string v = fresh_reg("pv");
                    std::string p0 = fresh_reg("p0");
                    std::string p1 = fresh_reg("p1");
                    fn_body_ << std::format("  {} = load {}, ptr {}\n", v, el_ll, out_el);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n", p0, dll, dp, p0);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n  br label %{}\n",
                                            p1, dll, dp, el_ll, v, p1, l_end);
                    fn_body_ << std::format("{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n", l_no, dll, dp, l_end);
                    fn_body_ << std::format("{}:\n", l_end);
                }
                return;
            }
            if (m == "length" || m == "len") {
                std::string lp = fresh_reg("lp");
                std::string lv = fresh_reg("lv");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n", lp, vp, lv, size_ty_, lp);
                if (dest) fn_body_ << std::format("  store i64 {}, ptr {}\n", coerce_to_i64(lv, frontend::TypeId::Usize()), emit_place_ptr(*dest, span));
                return;
            }
            if (m == "is_empty") {
                std::string lp = fresh_reg("lp");
                std::string lv = fresh_reg("lv");
                std::string ie = fresh_reg("ie");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n  {} = icmp eq {} {}, 0\n",
                                        lp, vp, lv, size_ty_, lp, ie, size_ty_, lv);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ie, emit_place_ptr(*dest, span));
                return;
            }
            if (m == "contains" && !args.empty()) {
                std::string lp = fresh_reg("clp"), bp = fresh_reg("cbp"), len = fresh_reg("cln"), base = fresh_reg("cb");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 0\n  {} = load ptr, ptr {}\n", bp, vp, base, bp);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n", lp, vp, len, size_ty_, lp);
                std::string needle = emit_operand(args[0], el_t, span);
                std::string ia = fresh_reg("cia"), fa = fresh_reg("cfa");
                std::string l_h = fresh_lbl("ct.h"), l_b = fresh_lbl("ct.b"), l_m = fresh_lbl("ct.m"), l_n = fresh_lbl("ct.n"), l_d = fresh_lbl("ct.d");
                fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  {} = alloca i1\n  store i1 false, ptr {}\n  br label %{}\n{}:\n",
                                        ia, size_ty_, size_ty_, ia, fa, fa, l_h, l_h);
                std::string ci = fresh_reg("cci"), cond = fresh_reg("cc");
                fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                        ci, size_ty_, ia, cond, size_ty_, ci, len, cond, l_b, l_d, l_b);
                std::string ep = fresh_reg("cep"), ev = fresh_reg("cev"), eq = fresh_reg("ceq");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = load {}, ptr {}\n",
                                        ep, el_ll, base, size_ty_, ci, ev, el_ll, ep);
                if (is_any_str_type(el_t)) {
                    std::string ap = fresh_reg("ap"), al = fresh_reg("al"), np = fresh_reg("np"), nl = fresh_reg("nl"), e8 = fresh_reg("e8");
                    fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n",
                                            ap, el_ll, ev, al, el_ll, ev, np, el_ll, needle, nl, el_ll, needle);
                    fn_body_ << std::format("  {} = call i8 @cfire_ll_str_eq(ptr {}, {} {}, ptr {}, {} {})\n  {} = icmp ne i8 {}, 0\n",
                                            e8, ap, size_ty_, al, np, size_ty_, nl, eq, e8);
                } else if (is_float_kind(tt_.get(el_t).kind)) {
                    fn_body_ << std::format("  {} = fcmp oeq {} {}, {}\n", eq, el_ll, ev, needle);
                } else {
                    fn_body_ << std::format("  {} = icmp eq {} {}, {}\n", eq, el_ll, ev, needle);
                }
                std::string nx = fresh_reg("cnx");
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n  store i1 true, ptr {}\n  br label %{}\n{}:\n  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %{}\n{}:\n",
                                        eq, l_m, l_n, l_m, fa, l_d, l_n, nx, size_ty_, ci, size_ty_, nx, ia, l_h, l_d);
                if (dest) {
                    std::string res = fresh_reg("cres");
                    fn_body_ << std::format("  {} = load i1, ptr {}\n  store i1 {}, ptr {}\n", res, fa, res, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "index_of" && !args.empty()) {
                std::string lp = fresh_reg("ilp"), bp = fresh_reg("ibp"), len = fresh_reg("iln"), base = fresh_reg("ib");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 0\n  {} = load ptr, ptr {}\n", bp, vp, base, bp);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n", lp, vp, len, size_ty_, lp);
                std::string needle = emit_operand(args[0], el_t, span);
                std::string ia = fresh_reg("iia"), fa = fresh_reg("ifa"), ra = fresh_reg("ira");
                std::string l_h = fresh_lbl("io.h"), l_b = fresh_lbl("io.b"), l_m = fresh_lbl("io.m"), l_n = fresh_lbl("io.n"), l_d = fresh_lbl("io.d");
                fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  {} = alloca i1\n  store i1 false, ptr {}\n  {} = alloca i64\n  store i64 0, ptr {}\n  br label %{}\n{}:\n",
                                        ia, size_ty_, size_ty_, ia, fa, fa, ra, ra, l_h, l_h);
                std::string ci = fresh_reg("ici"), cond = fresh_reg("ic");
                fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                        ci, size_ty_, ia, cond, size_ty_, ci, len, cond, l_b, l_d, l_b);
                std::string ep = fresh_reg("iep"), ev = fresh_reg("iev"), eq = fresh_reg("ieq");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = load {}, ptr {}\n",
                                        ep, el_ll, base, size_ty_, ci, ev, el_ll, ep);
                if (is_any_str_type(el_t)) {
                    std::string ap = fresh_reg("ap"), al = fresh_reg("al"), np = fresh_reg("np"), nl = fresh_reg("nl"), e8 = fresh_reg("e8");
                    fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n",
                                            ap, el_ll, ev, al, el_ll, ev, np, el_ll, needle, nl, el_ll, needle);
                    fn_body_ << std::format("  {} = call i8 @cfire_ll_str_eq(ptr {}, {} {}, ptr {}, {} {})\n  {} = icmp ne i8 {}, 0\n",
                                            e8, ap, size_ty_, al, np, size_ty_, nl, eq, e8);
                } else if (is_float_kind(tt_.get(el_t).kind)) {
                    fn_body_ << std::format("  {} = fcmp oeq {} {}, {}\n", eq, el_ll, ev, needle);
                } else {
                    fn_body_ << std::format("  {} = icmp eq {} {}, {}\n", eq, el_ll, ev, needle);
                }
                std::string ci64 = coerce_to_i64(ci, frontend::TypeId::Usize());
                std::string nx = fresh_reg("inx");
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n  store i1 true, ptr {}\n  store i64 {}, ptr {}\n  br label %{}\n{}:\n  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %{}\n{}:\n",
                                        eq, l_m, l_n, l_m, fa, ci64, ra, l_d, l_n, nx, size_ty_, ci, size_ty_, nx, ia, l_h, l_d);
                if (dest) {
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string dll = llvm_type(place_type(*dest));
                    std::string fv = fresh_reg("ifv"), rv64 = fresh_reg("irv"), o0 = fresh_reg("io0"), o1 = fresh_reg("io1"), sel = fresh_reg("ios");
                    fn_body_ << std::format("  {} = load i1, ptr {}\n  {} = load i64, ptr {}\n  {} = insertvalue {} zeroinitializer, i8 1, 0\n  {} = insertvalue {} {}, i64 {}, 1\n  {} = select i1 {}, {} {}, {} zeroinitializer\n  store {} {}, ptr {}\n",
                                            fv, fa, rv64, ra, o0, dll, o1, dll, o0, rv64, sel, fv, dll, o1, dll, dll, sel, dp);
                }
                return;
            }
            if (m == "binary_search" && !args.empty()) {
                std::string tramp = ensure_less_trampoline(el_t, false);
                std::string lp = fresh_reg("blp"), bp = fresh_reg("bbp"), len = fresh_reg("bln"), base = fresh_reg("bb");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 0\n  {} = load ptr, ptr {}\n", bp, vp, base, bp);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n", lp, vp, len, size_ty_, lp);
                std::string needle = emit_operand(args[0], el_t, span);
                std::string np = fresh_reg("bnp"), loa = fresh_reg("bloa"), hia = fresh_reg("bhia"), fa = fresh_reg("bfa"), ra = fresh_reg("bra");
                std::string l_h = fresh_lbl("bs.h"), l_b = fresh_lbl("bs.b"), l_gt = fresh_lbl("bs.gt"), l_chk = fresh_lbl("bs.chk"), l_lt = fresh_lbl("bs.lt"), l_eq = fresh_lbl("bs.eq"), l_d = fresh_lbl("bs.d");
                fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", np, el_ll, el_ll, needle, np);
                fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  {} = alloca {}\n  store {} {}, ptr {}\n",
                                        loa, size_ty_, size_ty_, loa, hia, size_ty_, size_ty_, len, hia);
                fn_body_ << std::format("  {} = alloca i1\n  store i1 false, ptr {}\n  {} = alloca i64\n  store i64 0, ptr {}\n  br label %{}\n{}:\n",
                                        fa, fa, ra, ra, l_h, l_h);
                std::string lo = fresh_reg("blo"), hi = fresh_reg("bhi"), cond = fresh_reg("bc");
                fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                        lo, size_ty_, loa, hi, size_ty_, hia, cond, size_ty_, lo, hi, cond, l_b, l_d, l_b);
                std::string diff = fresh_reg("bdif"), half = fresh_reg("bhlf"), mid = fresh_reg("bmid"), ep = fresh_reg("bep");
                std::string lt1 = fresh_reg("bl1"), c1 = fresh_reg("bc1");
                fn_body_ << std::format("  {} = sub {} {}, {}\n  {} = lshr {} {}, 1\n  {} = add {} {}, {}\n  {} = getelementptr inbounds {}, ptr {}, {} {}\n",
                                        diff, size_ty_, hi, lo, half, size_ty_, diff, mid, size_ty_, lo, half, ep, el_ll, base, size_ty_, mid);
                fn_body_ << std::format("  {} = call i8 {}(ptr {}, ptr {}, ptr null, ptr null)\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n",
                                        lt1, tramp, ep, np, c1, lt1, c1, l_gt, l_chk);
                std::string mp1 = fresh_reg("bmp");
                fn_body_ << std::format("{}:\n  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %{}\n",
                                        l_gt, mp1, size_ty_, mid, size_ty_, mp1, loa, l_h);
                std::string lt2 = fresh_reg("bl2"), c2 = fresh_reg("bc2");
                fn_body_ << std::format("{}:\n  {} = call i8 {}(ptr {}, ptr {}, ptr null, ptr null)\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n",
                                        l_chk, lt2, tramp, np, ep, c2, lt2, c2, l_lt, l_eq);
                fn_body_ << std::format("{}:\n  store {} {}, ptr {}\n  br label %{}\n",
                                        l_lt, size_ty_, mid, hia, l_h);
                std::string mid64 = coerce_to_i64(mid, frontend::TypeId::Usize());
                fn_body_ << std::format("{}:\n  store i1 true, ptr {}\n  store i64 {}, ptr {}\n  br label %{}\n{}:\n",
                                        l_eq, fa, mid64, ra, l_d, l_d);
                if (dest) {
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string dll = llvm_type(place_type(*dest));
                    std::string fv = fresh_reg("bfv"), rv64 = fresh_reg("brv"), o0 = fresh_reg("bo0"), o1 = fresh_reg("bo1"), sel = fresh_reg("bos");
                    fn_body_ << std::format("  {} = load i1, ptr {}\n  {} = load i64, ptr {}\n  {} = insertvalue {} zeroinitializer, i8 1, 0\n  {} = insertvalue {} {}, i64 {}, 1\n  {} = select i1 {}, {} {}, {} zeroinitializer\n  store {} {}, ptr {}\n",
                                            fv, fa, rv64, ra, o0, dll, o1, dll, o0, rv64, sel, fv, dll, o1, dll, dll, sel, dp);
                }
                return;
            }
            if (m == "first" || m == "last") {
                std::string lp = fresh_reg("flp"), bp = fresh_reg("fbp"), len = fresh_reg("fln"), base = fresh_reg("fb");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 0\n  {} = load ptr, ptr {}\n", bp, vp, base, bp);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n", lp, vp, len, size_ty_, lp);
                if (dest) {
                    std::string dp = emit_place_ptr(*dest, span);
                    std::string dll = llvm_type(place_type(*dest));
                    std::string ne = fresh_reg("fne");
                    std::string l_ok = fresh_lbl("fl.ok"), l_empty = fresh_lbl("fl.em"), l_d = fresh_lbl("fl.d");
                    fn_body_ << std::format("  {} = icmp ne {} {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                            ne, size_ty_, len, ne, l_ok, l_empty, l_ok);
                    std::string idx_reg = "0";
                    if (m == "last") {
                        idx_reg = fresh_reg("fidx");
                        fn_body_ << std::format("  {} = sub {} {}, 1\n", idx_reg, size_ty_, len);
                    }
                    std::string ep = fresh_reg("fep"), tp = fresh_reg("ftp"), pl = fresh_reg("fpl");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n", ep, el_ll, base, size_ty_, idx_reg);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n", tp, dll, dp, tp);
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", pl, dll, dp);
                    emit_clone_ptr(ep, pl, el_t);
                    fn_body_ << std::format("  br label %{}\n{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n",
                                            l_d, l_empty, dll, dp, l_d, l_d);
                }
                return;
            }
            if (m == "is_sorted") {
                std::string tramp = ensure_less_trampoline(el_t, false);
                std::string lp = fresh_reg("slp"), bp = fresh_reg("sbp"), len = fresh_reg("sln"), base = fresh_reg("sb");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 0\n  {} = load ptr, ptr {}\n", bp, vp, base, bp);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n", lp, vp, len, size_ty_, lp);
                std::string ia = fresh_reg("sia"), ra = fresh_reg("sra");
                std::string l_h = fresh_lbl("is.h"), l_b = fresh_lbl("is.b"), l_bad = fresh_lbl("is.bad"), l_ok = fresh_lbl("is.ok"), l_d = fresh_lbl("is.d");
                fn_body_ << std::format("  {} = alloca {}\n  store {} 1, ptr {}\n  {} = alloca i1\n  store i1 true, ptr {}\n  br label %{}\n{}:\n",
                                        ia, size_ty_, size_ty_, ia, ra, ra, l_h, l_h);
                std::string ci = fresh_reg("sci"), cond = fresh_reg("sc");
                fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                        ci, size_ty_, ia, cond, size_ty_, ci, len, cond, l_b, l_d, l_b);
                std::string pm1 = fresh_reg("spm"), p0 = fresh_reg("sp0"), p1 = fresh_reg("sp1"), lt = fresh_reg("slt"), is_lt = fresh_reg("silt");
                fn_body_ << std::format("  {} = sub {} {}, 1\n  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = getelementptr inbounds {}, ptr {}, {} {}\n",
                                        pm1, size_ty_, ci, p0, el_ll, base, size_ty_, pm1, p1, el_ll, base, size_ty_, ci);
                fn_body_ << std::format("  {} = call i8 {}(ptr {}, ptr {}, ptr null, ptr null)\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n",
                                        lt, tramp, p1, p0, is_lt, lt, is_lt, l_bad, l_ok);
                std::string nx = fresh_reg("snx");
                fn_body_ << std::format("{}:\n  store i1 false, ptr {}\n  br label %{}\n{}:\n  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %{}\n{}:\n",
                                        l_bad, ra, l_d, l_ok, nx, size_ty_, ci, size_ty_, nx, ia, l_h, l_d);
                if (dest) {
                    std::string rv = fresh_reg("srv");
                    fn_body_ << std::format("  {} = load i1, ptr {}\n  store i1 {}, ptr {}\n", rv, ra, rv, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "clear") {
                fn_body_ << std::format("  call void @cfire_ll_vec_clear(ptr {}){}\n", vp, dbg);
                return;
            }
            if (m == "sort" || m == "sorted" || m == "sort_by" || m == "sorted_by") {
                bool is_by = (m == "sort_by" || m == "sorted_by");
                bool is_copy = (m == "sorted" || m == "sorted_by");
                std::string target_vp = vp;
                if (is_copy) {
                    target_vp = fresh_reg("svcp");
                    fn_body_ << std::format("  {} = alloca %cfire.vec\n  call void @cfire_ll_vec_clone_raw(ptr {}, {} {}, {} {}, ptr {})\n",
                                            target_vp, vp, size_ty_, esz, size_ty_, ea, target_vp);
                }
                std::string tramp = ensure_less_trampoline(el_t, is_by);
                std::string fn_p = "null", ctx_p = "null";
                if (is_by) {
                    std::optional<ir::MirOperand> cmp_op;
                    if (!args.empty()) cmp_op = args[0];
                    else if (cb.closure_arg) cmp_op = ir::MirOpCopy{*cb.closure_arg};
                    if (cmp_op) {
                        std::string clv = emit_operand(*cmp_op, operand_type(*cmp_op), span);
                        fn_p = fresh_reg("sbf");
                        ctx_p = fresh_reg("sbc");
                        fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 0\n  {} = extractvalue %cfire.closure {}, 1\n",
                                                fn_p, clv, ctx_p, clv);
                    }
                }
                fn_body_ << std::format("  call void @cfire_ll_vec_sort_by(ptr {}, {} {}, ptr {}, ptr {}, ptr {}){}\n",
                                        target_vp, size_ty_, esz, tramp, fn_p, ctx_p, dbg);
                if (is_copy && dest) {
                    std::string res = fresh_reg("svcr");
                    fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  store %cfire.vec {}, ptr {}\n", res, target_vp, res, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (m == "reserve" && !args.empty()) {
                std::string n = coerce_to_i64(emit_operand(args[0], frontend::TypeId::Int64(), span), operand_type(args[0]));
                if (ptr_bits_ == 32) {
                    std::string n32 = fresh_reg("n32");
                    fn_body_ << std::format("  {} = trunc i64 {} to i32\n", n32, n);
                    n = n32;
                }
                fn_body_ << std::format("  call void @cfire_ll_vec_reserve(ptr {}, {} {}, {} {}, {} {}){}\n",
                                        vp, size_ty_, esz, size_ty_, ea, size_ty_, n, dbg);
                return;
            }
        }

        // Fixed array `.length()` / `.is_empty()`
        if (tt_.get(unwrap_borrows(rt)).kind == frontend::TypeKind::Array) {
            if (m == "length" || m == "len") {
                if (dest) fn_body_ << std::format("  store i64 {}, ptr {}\n", tt_.get(unwrap_borrows(rt)).array_len, emit_place_ptr(*dest, span));
                return;
            }
            if (m == "is_empty") {
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", tt_.get(unwrap_borrows(rt)).array_len == 0 ? "true" : "false", emit_place_ptr(*dest, span));
                return;
            }
        }

        // Integer `abs` / `min` / `max` / `clamp`
        if (is_int_kind(tt_.get(rt).kind) || is_float_kind(tt_.get(rt).kind)) {
            std::string rv = emit_operand(*cb.receiver, rt, span);
            std::string rll = llvm_type(rt);
            if (m == "abs" && dest) {
                if (is_float_kind(tt_.get(rt).kind)) {
                    std::string neg = fresh_reg("fng");
                    std::string lt0 = fresh_reg("lt0");
                    std::string res = fresh_reg("abs");
                    fn_body_ << std::format("  {} = fcmp olt {} {}, 0.0\n  {} = fneg {} {}\n  {} = select i1 {}, {} {}, {} {}\n",
                                            lt0, rll, rv, neg, rll, rv, res, lt0, rll, neg, rll, rv);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", rll, res, emit_place_ptr(*dest, span));
                } else if (is_signed_int_kind(tt_.get(rt).kind)) {
                    std::string neg = fresh_reg("ing");
                    std::string lt0 = fresh_reg("lt0");
                    std::string res = fresh_reg("abs");
                    fn_body_ << std::format("  {} = icmp slt {} {}, 0\n  {} = sub {} 0, {}\n  {} = select i1 {}, {} {}, {} {}\n",
                                            lt0, rll, rv, neg, rll, rv, res, lt0, rll, neg, rll, rv);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", rll, res, emit_place_ptr(*dest, span));
                } else {
                    fn_body_ << std::format("  store {} {}, ptr {}\n", rll, rv, emit_place_ptr(*dest, span));
                }
                return;
            }
            if (is_int_kind(tt_.get(rt).kind) && !args.empty() && dest &&
                (m == "checked_add" || m == "checked_sub" || m == "checked_mul")) {
                std::string av = emit_operand(args[0], rt, span);
                unsigned bits = int_bits(tt_.get(rt).kind, ptr_bits_);
                std::string sfx = (m == "checked_add") ? "add" : (m == "checked_sub") ? "sub" : "mul";
                std::string op_nm = (is_signed_int_kind(tt_.get(rt).kind) ? "s" : "u") + sfx;
                std::string intr = require_overflow_intrinsic(op_nm, bits);
                std::string pair = fresh_reg("covf");
                std::string val = fresh_reg("covv");
                std::string ovb = fresh_reg("covb");
                std::string dp = emit_place_ptr(*dest, span);
                std::string dll = llvm_type(place_type(*dest));
                std::string l_no = fresh_lbl("cov.no");
                std::string l_ok = fresh_lbl("cov.ok");
                std::string l_dn = fresh_lbl("cov.dn");
                fn_body_ << std::format("  {} = call {{ {}, i1 }} {}({} {}, {} {}){}\n", pair, rll, intr, rll, rv, rll, av, dbg);
                fn_body_ << std::format("  {} = extractvalue {{ {}, i1 }} {}, 0\n  {} = extractvalue {{ {}, i1 }} {}, 1\n", val, rll, pair, ovb, rll, pair);
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n",
                                        ovb, l_no, l_ok, l_no, dll, dp, l_dn);
                std::string p0 = fresh_reg("c0"), p1 = fresh_reg("c1");
                fn_body_ << std::format("{}:\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n  br label %{}\n{}:\n",
                                        l_ok, p0, dll, dp, p0, p1, dll, dp, rll, val, p1, l_dn, l_dn);
                return;
            }
        }

        if (is_float_kind(tt_.get(unwrap_borrows(resolve_type(rt))).kind)) {
            frontend::TypeId frt = unwrap_borrows(resolve_type(rt));
            const bool is_f32 = (tt_.get(frt).kind == frontend::TypeKind::Float32);
            const char* fty = is_f32 ? "float" : "double";
            auto hex_f = [is_f32](double v) -> std::string {
                double dv = is_f32 ? static_cast<double>(static_cast<float>(v)) : v;
                return std::format("0x{:016X}", std::bit_cast<std::uint64_t>(dv));
            };
            auto intr1 = [&](std::string_view nm, const std::string& x) -> std::string {
                std::string full = std::format("@llvm.{}.{}", nm, fty);
                used_intrinsics_.insert(std::format("declare {} {}({})", fty, full, fty));
                std::string r = fresh_reg("fm");
                fn_body_ << std::format("  {} = call {} {}({} {}){}\n", r, fty, full, fty, x, dbg);
                return r;
            };
            auto intr2 = [&](std::string_view nm, const std::string& x, const std::string& y) -> std::string {
                std::string full = std::format("@llvm.{}.{}", nm, fty);
                used_intrinsics_.insert(std::format("declare {} {}({}, {})", fty, full, fty, fty));
                std::string r = fresh_reg("fm2");
                fn_body_ << std::format("  {} = call {} {}({} {}, {} {}){}\n", r, fty, full, fty, x, fty, y, dbg);
                return r;
            };
            auto libm1 = [&](std::string_view base, const std::string& x) -> std::string {
                std::string nm = is_f32 ? (std::string(base) + "f") : std::string(base);
                extern_c_decls_.try_emplace(nm, std::format("declare {} @{}({})", fty, nm, fty));
                std::string r = fresh_reg("lm");
                fn_body_ << std::format("  {} = call {} @{}({} {}){}\n", r, fty, nm, fty, x, dbg);
                return r;
            };
            auto store_f = [&](const std::string& v) {
                if (dest) fn_body_ << std::format("  store {} {}, ptr {}\n", fty, v, emit_place_ptr(*dest, span));
            };
            auto store_b = [&](const std::string& v) {
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", v, emit_place_ptr(*dest, span));
            };
            std::string xv = emit_operand(*cb.receiver, frt, span);
            if (m == "abs")   { store_f(intr1("fabs", xv)); return; }
            if (m == "floor") { store_f(intr1("floor", xv)); return; }
            if (m == "ceil")  { store_f(intr1("ceil", xv)); return; }
            if (m == "round") { store_f(intr1("round", xv)); return; }
            if (m == "trunc") { store_f(intr1("trunc", xv)); return; }
            if (m == "fract") {
                std::string tv = intr1("trunc", xv);
                std::string r = fresh_reg("fr");
                fn_body_ << std::format("  {} = fsub {} {}, {}{}\n", r, fty, xv, tv, dbg);
                store_f(r);
                return;
            }
            if (m == "sqrt")  { store_f(intr1("sqrt", xv)); return; }
            if (m == "cbrt")  { store_f(libm1("cbrt", xv)); return; }
            if (m == "exp")   { store_f(intr1("exp", xv)); return; }
            if (m == "ln")    { store_f(intr1("log", xv)); return; }
            if (m == "log2")  { store_f(intr1("log2", xv)); return; }
            if (m == "log10") { store_f(intr1("log10", xv)); return; }
            if (m == "sin")   { store_f(intr1("sin", xv)); return; }
            if (m == "cos")   { store_f(intr1("cos", xv)); return; }
            if (m == "tan")   { store_f(libm1("tan", xv)); return; }
            if (m == "asin")  { store_f(libm1("asin", xv)); return; }
            if (m == "acos")  { store_f(libm1("acos", xv)); return; }
            if (m == "atan")  { store_f(libm1("atan", xv)); return; }
            if (m == "sinh")  { store_f(libm1("sinh", xv)); return; }
            if (m == "cosh")  { store_f(libm1("cosh", xv)); return; }
            if (m == "tanh")  { store_f(libm1("tanh", xv)); return; }
            if (m == "to_degrees") {
                std::string r = fresh_reg("deg");
                fn_body_ << std::format("  {} = fmul {} {}, {}\n", r, fty, xv, hex_f(180.0 / 3.14159265358979323846));
                store_f(r);
                return;
            }
            if (m == "to_radians") {
                std::string r = fresh_reg("rad");
                fn_body_ << std::format("  {} = fmul {} {}, {}\n", r, fty, xv, hex_f(3.14159265358979323846 / 180.0));
                store_f(r);
                return;
            }
            if (m == "is_nan") {
                std::string r = fresh_reg("nan");
                fn_body_ << std::format("  {} = fcmp uno {} {}, {}\n", r, fty, xv, xv);
                store_b(r);
                return;
            }
            if (m == "is_inf") {
                std::string ax = intr1("fabs", xv);
                std::string r = fresh_reg("inf");
                fn_body_ << std::format("  {} = fcmp oeq {} {}, 0x7FF0000000000000\n", r, fty, ax);
                store_b(r);
                return;
            }
            if (m == "is_finite") {
                std::string ax = intr1("fabs", xv);
                std::string r = fresh_reg("fin");
                fn_body_ << std::format("  {} = fcmp olt {} {}, 0x7FF0000000000000\n", r, fty, ax);
                store_b(r);
                return;
            }
            if ((m == "pow" || m == "powi") && !args.empty()) {
                frontend::TypeId a0t = operand_type(args[0]);
                std::string a0 = coerce_val(emit_operand(args[0], a0t, span), a0t, frt, span);
                store_f(intr2("pow", xv, a0));
                return;
            }
            if (m == "rem_euclid" && !args.empty()) {
                std::string nm = is_f32 ? "cfire_ll_rem_euclid_f32" : "cfire_ll_rem_euclid_f64";
                extern_c_decls_.try_emplace(nm, std::format("declare {} @{}({}, {})", fty, nm, fty, fty));
                frontend::TypeId a0t = operand_type(args[0]);
                std::string a0 = coerce_val(emit_operand(args[0], a0t, span), a0t, frt, span);
                std::string r = fresh_reg("frem");
                fn_body_ << std::format("  {} = call {} @{}({} {}, {} {}){}\n", r, fty, nm, fty, xv, fty, a0, dbg);
                store_f(r);
                return;
            }
            if (m == "signum") {
                std::string is_n = fresh_reg("snn"), gt0 = fresh_reg("sgt"), lt0 = fresh_reg("slt");
                std::string s1 = fresh_reg("ss1"), s2 = fresh_reg("ss2"), s3 = fresh_reg("ss3");
                fn_body_ << std::format(
                    "  {} = fcmp uno {} {}, {}\n  {} = fcmp ogt {} {}, {}\n  {} = fcmp olt {} {}, {}\n  {} = select i1 {}, {} {}, {} {}\n  {} = select i1 {}, {} {}, {} {}\n  {} = select i1 {}, {} {}, {} {}\n",
                    is_n, fty, xv, xv, gt0, fty, xv, hex_f(0.0), lt0, fty, xv, hex_f(0.0),
                    s1, lt0, fty, hex_f(-1.0), fty, xv,
                    s2, gt0, fty, hex_f(1.0), fty, s1,
                    s3, is_n, fty, xv, fty, s2);
                store_f(s3);
                return;
            }
            if ((m == "min" || m == "max") && !args.empty()) {
                frontend::TypeId a0t = operand_type(args[0]);
                std::string yv = coerce_val(emit_operand(args[0], a0t, span), a0t, frt, span);
                std::string cmp = fresh_reg("fmm"), r = fresh_reg("fmr");
                const char* pred = (m == "min") ? "olt" : "ogt";
                fn_body_ << std::format("  {} = fcmp {} {} {}, {}\n  {} = select i1 {}, {} {}, {} {}\n",
                                        cmp, pred, fty, xv, yv, r, cmp, fty, xv, fty, yv);
                store_f(r);
                return;
            }
            if (m == "clamp" && args.size() >= 2) {
                frontend::TypeId lt = operand_type(args[0]), ht = operand_type(args[1]);
                std::string lv = coerce_val(emit_operand(args[0], lt, span), lt, frt, span);
                std::string hv = coerce_val(emit_operand(args[1], ht, span), ht, frt, span);
                std::string lnan = fresh_reg("cln"), hnan = fresh_reg("chn"), bnan = fresh_reg("cbn"), gt = fresh_reg("cgt");
                std::string l_pn = fresh_lbl("fcl.pn"), l_ok1 = fresh_lbl("fcl.o1"), l_pg = fresh_lbl("fcl.pg"), l_ok2 = fresh_lbl("fcl.o2");
                fn_body_ << std::format(
                    "  {} = fcmp uno {} {}, {}\n  {} = fcmp uno {} {}, {}\n  {} = or i1 {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_panic_at(ptr {}, ptr {}, i32 {}){}\n  unreachable\n{}:\n",
                    lnan, fty, lv, lv, hnan, fty, hv, hv, bnan, lnan, hnan, bnan, l_pn, l_ok1,
                    l_pn, intern_str("'clamp' bound is NaN"), intern_str(span.source_path), span.line, dbg, l_ok1);
                fn_body_ << std::format(
                    "  {} = fcmp ogt {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_panic_at(ptr {}, ptr {}, i32 {}){}\n  unreachable\n{}:\n",
                    gt, fty, lv, hv, gt, l_pg, l_ok2,
                    l_pg, intern_str("'clamp' called with lo > hi"), intern_str(span.source_path), span.line, dbg, l_ok2);
                std::string xnan = fresh_reg("cxn"), lt_l = fresh_reg("cll"), gt_h = fresh_reg("cgh");
                std::string s1 = fresh_reg("cs1"), s2 = fresh_reg("cs2"), s3 = fresh_reg("cs3");
                fn_body_ << std::format(
                    "  {} = fcmp uno {} {}, {}\n  {} = fcmp olt {} {}, {}\n  {} = fcmp ogt {} {}, {}\n  {} = select i1 {}, {} {}, {} {}\n  {} = select i1 {}, {} {}, {} {}\n  {} = select i1 {}, {} {}, {} {}\n",
                    xnan, fty, xv, xv, lt_l, fty, xv, lv, gt_h, fty, xv, hv,
                    s1, gt_h, fty, hv, fty, xv,
                    s2, lt_l, fty, lv, fty, s1,
                    s3, xnan, fty, xv, fty, s2);
                store_f(s3);
                return;
            }
        }

        if (is_int_kind(tt_.get(unwrap_borrows(resolve_type(rt))).kind) && dest) {
            frontend::TypeId irt = unwrap_borrows(resolve_type(rt));
            frontend::TypeKind ik = tt_.get(irt).kind;
            std::string rll = llvm_type(irt);
            unsigned bits = int_bits(ik, ptr_bits_);
            bool sgn = is_signed_int_kind(ik);
            std::int64_t lo_s = 0;
            std::uint64_t hi_u = UINT64_MAX;
            if (sgn) {
                if (bits >= 64) { lo_s = INT64_MIN; hi_u = static_cast<std::uint64_t>(INT64_MAX); }
                else { lo_s = -(std::int64_t{1} << (bits - 1)); hi_u = static_cast<std::uint64_t>((std::int64_t{1} << (bits - 1)) - 1); }
            } else {
                lo_s = 0;
                hi_u = (bits >= 64) ? UINT64_MAX : ((std::uint64_t{1} << bits) - 1);
            }
            std::string lv = emit_operand(*cb.receiver, irt, span);
            std::string dp = emit_place_ptr(*dest, span);
            frontend::TypeId dst_t = place_type(*dest);
            std::string dll = llvm_type(dst_t);
            auto store_i = [&](const std::string& v, frontend::TypeId vt) {
                std::string cv = coerce_val(v, vt, dst_t, span);
                fn_body_ << std::format("  store {} {}, ptr {}\n", dll, cv, dp);
            };
            auto coerce_to_u64 = [&](const std::string& v, frontend::TypeId vt) -> std::string {
                return coerce_val(v, vt, frontend::TypeId::Uint64(), span);
            };
            if (m == "abs") {
                if (!sgn) { store_i(lv, irt); return; }
                extern_c_decls_.try_emplace("cfire_ll_neg_i64", "declare i64 @cfire_ll_neg_i64(i64, ptr, i32)");
                std::string a64 = coerce_to_i64(lv, irt);
                std::string isneg = fresh_reg("abn"), l_n = fresh_lbl("ab.n"), l_p = fresh_lbl("ab.p"), l_d = fresh_lbl("ab.d");
                std::string nv = fresh_reg("abnv"), ph = fresh_reg("abph");
                fn_body_ << std::format(
                    "  {} = icmp slt i64 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n  {} = call i64 @cfire_ll_neg_i64(i64 {}, ptr {}, i32 {}){}\n  br label %{}\n{}:\n  br label %{}\n{}:\n  {} = phi i64 [ {}, %{} ], [ {}, %{} ]\n",
                    isneg, a64, isneg, l_n, l_p,
                    l_n, nv, a64, intern_str(span.source_path), span.line, dbg, l_d,
                    l_p, l_d,
                    l_d, ph, nv, l_n, a64, l_p);
                store_i(ph, frontend::TypeId::Int64());
                return;
            }
            if (m == "wrapping_neg") {
                std::string r = fresh_reg("wn");
                fn_body_ << std::format("  {} = sub {} 0, {}\n", r, rll, lv);
                store_i(r, irt);
                return;
            }
            if (m == "wrapping_abs") {
                if (!sgn) { store_i(lv, irt); return; }
                std::string isneg = fresh_reg("wan"), neg = fresh_reg("wang"), r = fresh_reg("war");
                fn_body_ << std::format("  {} = icmp slt {} {}, 0\n  {} = sub {} 0, {}\n  {} = select i1 {}, {} {}, {} {}\n",
                                        isneg, rll, lv, neg, rll, lv, r, isneg, rll, neg, rll, lv);
                store_i(r, irt);
                return;
            }
            if (m == "signum") {
                std::string gt = fresh_reg("sgt"), r;
                if (!sgn) {
                    r = fresh_reg("sgr");
                    fn_body_ << std::format("  {} = icmp ugt {} {}, 0\n  {} = zext i1 {} to {}\n", r + "b", rll, lv, r, r + "b", rll);
                    (void)gt;
                } else {
                    std::string lt = fresh_reg("slt"), s1 = fresh_reg("ss1");
                    r = fresh_reg("sgr");
                    fn_body_ << std::format("  {} = icmp sgt {} {}, 0\n  {} = icmp slt {} {}, 0\n  {} = select i1 {}, {} -1, {} 0\n  {} = select i1 {}, {} 1, {} {}\n",
                                            gt, rll, lv, lt, rll, lv, s1, lt, rll, rll, r, gt, rll, rll, s1);
                }
                store_i(r, irt);
                return;
            }
            if (m == "count_ones" || m == "leading_zeros" || m == "trailing_zeros") {
                std::string inm = (m == "count_ones") ? "ctpop" : (m == "leading_zeros") ? "ctlz" : "cttz";
                std::string full = std::format("@llvm.{}.{}", inm, rll);
                std::string r = fresh_reg("bt");
                if (m == "count_ones") {
                    used_intrinsics_.insert(std::format("declare {} {}({})", rll, full, rll));
                    fn_body_ << std::format("  {} = call {} {}({} {})\n", r, rll, full, rll, lv);
                } else {
                    used_intrinsics_.insert(std::format("declare {} {}({}, i1 immarg)", rll, full, rll));
                    fn_body_ << std::format("  {} = call {} {}({} {}, i1 false)\n", r, rll, full, rll, lv);
                }
                store_i(r, irt);
                return;
            }
            if (m == "is_power_of_two") {
                std::string m1 = fresh_reg("pbm"), ad = fresh_reg("pba"), eq0 = fresh_reg("pbe"), pos = fresh_reg("pbp"), ok = fresh_reg("pbo");
                fn_body_ << std::format("  {} = sub {} {}, 1\n  {} = and {} {}, {}\n  {} = icmp eq {} {}, 0\n",
                                        m1, rll, lv, ad, rll, lv, m1, eq0, rll, ad);
                if (sgn) {
                    fn_body_ << std::format("  {} = icmp sgt {} {}, 0\n  {} = and i1 {}, {}\n", pos, rll, lv, ok, pos, eq0);
                } else {
                    fn_body_ << std::format("  {} = icmp ne {} {}, 0\n  {} = and i1 {}, {}\n", pos, rll, lv, ok, pos, eq0);
                }
                fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, dp);
                return;
            }
            if (!args.empty()) {
                frontend::TypeId a0t = operand_type(args[0]);
                std::string rv = coerce_val(emit_operand(args[0], a0t, span), a0t, irt, span);
                if (m == "min" || m == "max") {
                    const char* pred = (m == "min") ? (sgn ? "slt" : "ult") : (sgn ? "sgt" : "ugt");
                    std::string cmp = fresh_reg("imm"), r = fresh_reg("imr");
                    fn_body_ << std::format("  {} = icmp {} {} {}, {}\n  {} = select i1 {}, {} {}, {} {}\n",
                                            cmp, pred, rll, lv, rv, r, cmp, rll, lv, rll, rv);
                    store_i(r, irt);
                    return;
                }
                if (m == "clamp" && args.size() >= 2) {
                    frontend::TypeId ht = operand_type(args[1]);
                    std::string hv = coerce_val(emit_operand(args[1], ht, span), ht, irt, span);
                    const char* gt_p = sgn ? "sgt" : "ugt";
                    const char* lt_p = sgn ? "slt" : "ult";
                    std::string bad = fresh_reg("icb"), l_pn = fresh_lbl("icl.pn"), l_ok = fresh_lbl("icl.ok");
                    fn_body_ << std::format(
                        "  {} = icmp {} {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_panic_at(ptr {}, ptr {}, i32 {}){}\n  unreachable\n{}:\n",
                        bad, gt_p, rll, rv, hv, bad, l_pn, l_ok,
                        l_pn, intern_str("'clamp' called with lo > hi"), intern_str(span.source_path), span.line, dbg, l_ok);
                    std::string ltl = fresh_reg("icll"), gth = fresh_reg("icgh"), s1 = fresh_reg("ics1"), s2 = fresh_reg("ics2");
                    fn_body_ << std::format(
                        "  {} = icmp {} {} {}, {}\n  {} = icmp {} {} {}, {}\n  {} = select i1 {}, {} {}, {} {}\n  {} = select i1 {}, {} {}, {} {}\n",
                        ltl, lt_p, rll, lv, rv, gth, gt_p, rll, lv, hv,
                        s1, gth, rll, hv, rll, lv, s2, ltl, rll, rv, rll, s1);
                    store_i(s2, irt);
                    return;
                }
                if (m == "pow") {
                    if (!sgn) {
                        extern_c_decls_.try_emplace("cfire_ll_pow_u64", "declare i64 @cfire_ll_pow_u64(i64, i64, i8, i64, ptr, i32)");
                        std::string b64 = coerce_to_u64(lv, irt);
                        std::string e64 = coerce_to_i64(emit_operand(args[0], a0t, span), a0t);
                        int esgn = is_signed_int_kind(tt_.get(unwrap_borrows(resolve_type(a0t))).kind) ? 1 : 0;
                        std::string r = fresh_reg("ipw");
                        fn_body_ << std::format("  {} = call i64 @cfire_ll_pow_u64(i64 {}, i64 {}, i8 {}, i64 {}, ptr {}, i32 {}){}\n",
                                                r, b64, e64, esgn, static_cast<std::int64_t>(hi_u), intern_str(span.source_path), span.line, dbg);
                        store_i(r, frontend::TypeId::Uint64());
                    } else {
                        extern_c_decls_.try_emplace("cfire_ll_pow_i64", "declare i64 @cfire_ll_pow_i64(i64, i64, i64, i64, ptr, i32)");
                        std::string b64 = coerce_to_i64(lv, irt);
                        std::string e64 = coerce_to_i64(emit_operand(args[0], a0t, span), a0t);
                        std::string r = fresh_reg("ipw");
                        fn_body_ << std::format("  {} = call i64 @cfire_ll_pow_i64(i64 {}, i64 {}, i64 {}, i64 {}, ptr {}, i32 {}){}\n",
                                                r, b64, e64, lo_s, static_cast<std::int64_t>(hi_u), intern_str(span.source_path), span.line, dbg);
                        store_i(r, frontend::TypeId::Int64());
                    }
                    return;
                }
                if (m == "div_euclid") {
                    if (!sgn) {
                        extern_c_decls_.try_emplace("cfire_ll_wrapping_div_u64", "declare i64 @cfire_ll_wrapping_div_u64(i64, i64, ptr, i32)");
                        std::string r = fresh_reg("ide");
                        fn_body_ << std::format("  {} = call i64 @cfire_ll_wrapping_div_u64(i64 {}, i64 {}, ptr {}, i32 {}){}\n",
                                                r, coerce_to_u64(lv, irt), coerce_to_u64(rv, irt), intern_str(span.source_path), span.line, dbg);
                        store_i(r, frontend::TypeId::Uint64());
                    } else {
                        extern_c_decls_.try_emplace("cfire_ll_div_euclid_i64", "declare i64 @cfire_ll_div_euclid_i64(i64, i64, i64, ptr, i32)");
                        std::string r = fresh_reg("ide");
                        fn_body_ << std::format("  {} = call i64 @cfire_ll_div_euclid_i64(i64 {}, i64 {}, i64 {}, ptr {}, i32 {}){}\n",
                                                r, coerce_to_i64(lv, irt), coerce_to_i64(rv, irt), lo_s, intern_str(span.source_path), span.line, dbg);
                        store_i(r, frontend::TypeId::Int64());
                    }
                    return;
                }
                if (m == "rem_euclid") {
                    if (!sgn) {
                        std::string r = fresh_reg("ire");
                        fn_body_ << std::format("  {} = call i64 @cfire_ll_urem_u64(i64 {}, i64 {}, ptr {}, i32 {}){}\n",
                                                r, coerce_to_u64(lv, irt), coerce_to_u64(rv, irt), intern_str(span.source_path), span.line, dbg);
                        store_i(r, frontend::TypeId::Uint64());
                    } else {
                        extern_c_decls_.try_emplace("cfire_ll_rem_euclid_i64", "declare i64 @cfire_ll_rem_euclid_i64(i64, i64, ptr, i32)");
                        std::string r = fresh_reg("ire");
                        fn_body_ << std::format("  {} = call i64 @cfire_ll_rem_euclid_i64(i64 {}, i64 {}, ptr {}, i32 {}){}\n",
                                                r, coerce_to_i64(lv, irt), coerce_to_i64(rv, irt), intern_str(span.source_path), span.line, dbg);
                        store_i(r, frontend::TypeId::Int64());
                    }
                    return;
                }
                if (m == "wrapping_div") {
                    if (!sgn) {
                        extern_c_decls_.try_emplace("cfire_ll_wrapping_div_u64", "declare i64 @cfire_ll_wrapping_div_u64(i64, i64, ptr, i32)");
                        std::string r = fresh_reg("iwd");
                        fn_body_ << std::format("  {} = call i64 @cfire_ll_wrapping_div_u64(i64 {}, i64 {}, ptr {}, i32 {}){}\n",
                                                r, coerce_to_u64(lv, irt), coerce_to_u64(rv, irt), intern_str(span.source_path), span.line, dbg);
                        store_i(r, frontend::TypeId::Uint64());
                    } else {
                        extern_c_decls_.try_emplace("cfire_ll_wrapping_div_i64", "declare i64 @cfire_ll_wrapping_div_i64(i64, i64, i64, ptr, i32)");
                        std::string r = fresh_reg("iwd");
                        fn_body_ << std::format("  {} = call i64 @cfire_ll_wrapping_div_i64(i64 {}, i64 {}, i64 {}, ptr {}, i32 {}){}\n",
                                                r, coerce_to_i64(lv, irt), coerce_to_i64(rv, irt), lo_s, intern_str(span.source_path), span.line, dbg);
                        store_i(r, frontend::TypeId::Int64());
                    }
                    return;
                }
                if (m == "saturating_add" || m == "saturating_sub" || m == "saturating_mul") {
                    std::string tag = (m == "saturating_add") ? "add" : (m == "saturating_sub") ? "sub" : "mul";
                    if (!sgn) {
                        if (tag == "sub") {
                            extern_c_decls_.try_emplace("cfire_ll_sat_sub_u64", "declare i64 @cfire_ll_sat_sub_u64(i64, i64)");
                            std::string r = fresh_reg("isa");
                            fn_body_ << std::format("  {} = call i64 @cfire_ll_sat_sub_u64(i64 {}, i64 {})\n",
                                                    r, coerce_to_u64(lv, irt), coerce_to_u64(rv, irt));
                            store_i(r, frontend::TypeId::Uint64());
                        } else {
                            std::string fn_nm = "cfire_ll_sat_" + tag + "_u64";
                            extern_c_decls_.try_emplace(fn_nm, std::format("declare i64 @{}(i64, i64, i64)", fn_nm));
                            std::string r = fresh_reg("isa");
                            fn_body_ << std::format("  {} = call i64 @{}(i64 {}, i64 {}, i64 {})\n",
                                                    r, fn_nm, coerce_to_u64(lv, irt), coerce_to_u64(rv, irt), static_cast<std::int64_t>(hi_u));
                            store_i(r, frontend::TypeId::Uint64());
                        }
                    } else {
                        std::string fn_nm = "cfire_ll_sat_" + tag + "_i64";
                        extern_c_decls_.try_emplace(fn_nm, std::format("declare i64 @{}(i64, i64, i64, i64)", fn_nm));
                        std::string r = fresh_reg("isa");
                        fn_body_ << std::format("  {} = call i64 @{}(i64 {}, i64 {}, i64 {}, i64 {})\n",
                                                r, fn_nm, coerce_to_i64(lv, irt), coerce_to_i64(rv, irt), lo_s, static_cast<std::int64_t>(hi_u));
                        store_i(r, frontend::TypeId::Int64());
                    }
                    return;
                }
                if (m == "wrapping_add" || m == "wrapping_sub" || m == "wrapping_mul") {
                    const char* op = (m == "wrapping_add") ? "add" : (m == "wrapping_sub") ? "sub" : "mul";
                    std::string res = fresh_reg("wr");
                    fn_body_ << std::format("  {} = {} {} {}, {}{}\n  store {} {}, ptr {}\n", res, op, rll, lv, rv, dbg, rll, res, dp);
                    return;
                }
                if (m == "wrapping_shl" || m == "wrapping_shr") {
                    std::string msk = fresh_reg("sm"), res = fresh_reg("sr");
                    fn_body_ << std::format("  {} = and {} {}, {}\n", msk, rll, rv, bits - 1);
                    const char* op = (m == "wrapping_shl") ? "shl" : (sgn ? "ashr" : "lshr");
                    fn_body_ << std::format("  {} = {} {} {}, {}{}\n  store {} {}, ptr {}\n", res, op, rll, lv, msk, dbg, rll, res, dp);
                    return;
                }
                if (m == "checked_shl" || m == "checked_shr") {
                    std::string cnt64 = coerce_to_i64(rv, irt);
                    std::string ge0 = fresh_reg("ge"), ltb = fresh_reg("lt"), ok1 = fresh_reg("ok");
                    fn_body_ << std::format("  {} = icmp sge i64 {}, 0\n  {} = icmp slt i64 {}, {}\n  {} = and i1 {}, {}\n",
                                            ge0, cnt64, ltb, cnt64, bits, ok1, ge0, ltb);
                    std::string res = fresh_reg("csr");
                    const char* op = (m == "checked_shl") ? "shl" : (sgn ? "ashr" : "lshr");
                    fn_body_ << std::format("  {} = {} {} {}, {}{}\n", res, op, rll, lv, rv, dbg);
                    std::string o0 = fresh_reg("co0"), o1 = fresh_reg("co1"), sel = fresh_reg("cos");
                    fn_body_ << std::format("  {} = insertvalue {} zeroinitializer, i8 1, 0\n  {} = insertvalue {} {}, {} {}, 1\n  {} = select i1 {}, {} {}, {} zeroinitializer\n  store {} {}, ptr {}\n",
                                            o0, dll, o1, dll, o0, rll, res, sel, ok1, dll, o1, dll, dll, sel, dp);
                    return;
                }
            }
        }

        record_error(std::format("unsupported builtin method '{}' on type '{}' in --backend=llvm", m, tt_.to_string(rt)));
    }

    // -----------------------------------------------------------------------
    // Formatting Helpers
    // -----------------------------------------------------------------------

    auto format_args_to_str_ptr(const std::vector<ir::MirOperand>& args, const ir::IrSpan& span) -> std::string {
        std::string buf = fresh_reg("pfb");
        fn_body_ << std::format("  {} = alloca %cfire.fmt_buf\n  call void @cfire_ll_fmt_buf_init(ptr {})\n", buf, buf);
        if (args.size() == 1) {
            emit_fmt_append_val_to_ptr(buf, args[0], {}, span);
        } else if (args.size() >= 2) {
            // If first arg is a literal format pattern containing `{...}`, substitute in order
            if (const auto* pat = std::get_if<ir::MirConstStr>(&args[0]); pat && pat->value.contains('{')) {
                auto parse_spec = [](std::string_view sp) -> ir::MirFmtSpec {
                    ir::MirFmtSpec s{};
                    std::size_t i = 0;
                    if (i + 1 < sp.size() && (sp[i + 1] == '<' || sp[i + 1] == '>' || sp[i + 1] == '^')) {
                        s.fill = sp[i];
                        s.align = sp[i + 1];
                        i += 2;
                    } else if (i < sp.size() && (sp[i] == '<' || sp[i] == '>' || sp[i] == '^')) {
                        s.align = sp[i++];
                    }
                    if (i < sp.size() && (sp[i] == '+' || sp[i] == '-' || sp[i] == ' ')) s.sign = sp[i++];
                    if (i < sp.size() && sp[i] == '#') { s.alt = true; ++i; }
                    if (i < sp.size() && sp[i] == '0') { s.zero = true; ++i; }
                    if (i < sp.size() && std::isdigit(static_cast<unsigned char>(sp[i]))) {
                        int w = 0;
                        while (i < sp.size() && std::isdigit(static_cast<unsigned char>(sp[i]))) w = w * 10 + (sp[i++] - '0');
                        s.width = w;
                    }
                    if (i < sp.size() && sp[i] == '.') {
                        ++i;
                        int p = 0;
                        while (i < sp.size() && std::isdigit(static_cast<unsigned char>(sp[i]))) p = p * 10 + (sp[i++] - '0');
                        s.prec = p;
                    }
                    if (i < sp.size()) s.type = sp[i];
                    return s;
                };
                std::string_view pv = pat->value;
                std::size_t pos = 0;
                std::size_t ai = 1;
                while (pos < pv.size()) {
                    auto lb = pv.find('{', pos);
                    if (lb == std::string_view::npos) {
                        std::string_view lit = pv.substr(pos);
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n",
                                                buf, intern_str(lit), size_ty_, lit.size());
                        break;
                    }
                    if (lb + 1 < pv.size() && pv[lb + 1] == '{') {
                        std::string_view lit = pv.substr(pos, lb - pos + 1);
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n",
                                                buf, intern_str(lit), size_ty_, lit.size());
                        pos = lb + 2;
                        continue;
                    }
                    auto rb = pv.find('}', lb + 1);
                    if (rb == std::string_view::npos) {
                        std::string_view lit = pv.substr(pos);
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n",
                                                buf, intern_str(lit), size_ty_, lit.size());
                        break;
                    }
                    if (lb > pos) {
                        std::string_view lit = pv.substr(pos, lb - pos);
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n",
                                                buf, intern_str(lit), size_ty_, lit.size());
                    }
                    ir::MirFmtSpec spec{};
                    std::string_view inner = pv.substr(lb + 1, rb - lb - 1);
                    if (auto colon = inner.find(':'); colon != std::string_view::npos) {
                        spec = parse_spec(inner.substr(colon + 1));
                    }
                    if (ai < args.size()) {
                        emit_fmt_append_val_to_ptr(buf, args[ai++], spec, span);
                    }
                    pos = rb + 1;
                }
            } else {
                for (std::size_t i = 0; i < args.size(); ++i) {
                    if (i > 0) {
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} 1)\n",
                                                buf, intern_str(" "), size_ty_);
                    }
                    emit_fmt_append_val_to_ptr(buf, args[i], {}, span);
                }
            }
        }
        std::string out = fresh_reg("pfs");
        fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_fmt_buf_finish(ptr {}, ptr {})\n", out, buf, out);
        return out;
    }

    void emit_fmt_append_val(ir::LocalId buf, const ir::MirOperand& op, const ir::MirFmtSpec& spec, const ir::IrSpan& span) {
        emit_fmt_append_val_to_ptr(cur_locals_.at(buf).alloca_name, op, spec, span);
    }

    void emit_fmt_append_val_to_ptr(const std::string& buf_ptr, const ir::MirOperand& op, const ir::MirFmtSpec& spec, const ir::IrSpan& span) {
        frontend::TypeId t = resolve_type(operand_type(op));
        std::string v = emit_operand(op, t, span);
        std::string ll = llvm_type(t);
        emit_fmt_append_typed_val(buf_ptr, v, ll, t, spec, span);
    }

    void emit_fmt_append_typed_val(
        const std::string& buf_ptr,
        const std::string& val,
        const std::string& ll,
        frontend::TypeId t,
        const ir::MirFmtSpec& spec,
        const ir::IrSpan& span
    ) {
        t = resolve_type(t);
        std::string dbg = dbg_suffix(span);
        std::string spec_args = std::format("i8 {}, i8 {}, i8 {}, i8 {}, i8 {}, i8 {}, i32 {}, i32 {}",
            static_cast<unsigned>(static_cast<unsigned char>(spec.fill)),
            static_cast<unsigned>(static_cast<unsigned char>(spec.align)),
            static_cast<unsigned>(static_cast<unsigned char>(spec.sign)),
            static_cast<unsigned>(static_cast<unsigned char>(spec.type)),
            spec.alt ? 1u : 0u,
            spec.zero ? 1u : 0u,
            spec.width,
            spec.prec);
        const auto k = tt_.get(t).kind;
        if (is_str_owned_type(t)) {
            std::string p = fresh_reg("fsp");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str {}, ptr {}\n", p, val, p);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_str(ptr {}, ptr {}, {}){}\n", buf_ptr, p, spec_args, dbg);
            return;
        }
        if (is_str_view_type(t)) {
            std::string p = fresh_reg("fvp");
            fn_body_ << std::format("  {} = alloca %cfire.str_view\n  store %cfire.str_view {}, ptr {}\n", p, val, p);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_view(ptr {}, ptr {}, {}){}\n", buf_ptr, p, spec_args, dbg);
            return;
        }
        if (k == frontend::TypeKind::Bool) {
            std::string b8 = fresh_reg("fb8");
            fn_body_ << std::format("  {} = zext i1 {} to i8\n", b8, val);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bool(ptr {}, i8 {}, {}){}\n", buf_ptr, b8, spec_args, dbg);
            return;
        }
        if (k == frontend::TypeKind::Char) {
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_char(ptr {}, i32 {}, {}){}\n", buf_ptr, val, spec_args, dbg);
            return;
        }
        if (is_signed_int_kind(k)) {
            std::string v64 = coerce_to_i64(val, t);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_i64(ptr {}, i64 {}, {}){}\n", buf_ptr, v64, spec_args, dbg);
            return;
        }
        if (is_unsigned_int_kind(k)) {
            std::string v64 = coerce_to_i64(val, t);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_u64(ptr {}, i64 {}, {}){}\n", buf_ptr, v64, spec_args, dbg);
            return;
        }
        if (is_float_kind(k)) {
            std::string vd = (k == frontend::TypeKind::Float32) ? [&]() { std::string r = fresh_reg("fd"); fn_body_ << std::format("  {} = fpext float {} to double\n", r, val); return r; }() : val;
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_f64(ptr {}, double {}, {}){}\n", buf_ptr, vd, spec_args, dbg);
            return;
        }
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_stringify_dynamic", "declare void @cfire_ll_json_stringify_dynamic(ptr, i32, ptr)");
            std::string js = fresh_reg("fjso");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n", js, js);
            fn_body_ << std::format("  call void @cfire_ll_json_stringify_dynamic(ptr {}, i32 0, ptr {}){}\n", val, js, dbg);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_str(ptr {}, ptr {}, {}){}\n", buf_ptr, js, spec_args, dbg);
            fn_body_ << std::format("  call void @cfire_ll_str_free(ptr {})\n", js);
            return;
        }
        if (is_error_type(t)) {
            std::string ep = fresh_reg("fep");
            std::string mp = fresh_reg("fmp");
            fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n  {} = alloca %cfire.str\n", ep, val, ep, mp);
            fn_body_ << std::format("  call void @cfire_ll_error_message(ptr {}, ptr {})\n", ep, mp);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_str(ptr {}, ptr {}, {}){}\n", buf_ptr, mp, spec_args, dbg);
            return;
        }
        // Composite helper (structs, enums, tuples, slices, optionals, fallibles)
        std::string hname = ensure_fmt_helper(t);
        std::string tmp = fresh_reg("fcp");
        fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, ll, ll, val, tmp);
        fn_body_ << std::format("  call void {}(ptr {}, ptr {}){}\n", hname, buf_ptr, tmp, dbg);
    }

    auto ensure_fmt_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (auto it = fmt_helper_cache_.find(t.index); it != fmt_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_fmt_t{}", t.index);
        fmt_helper_cache_[t.index] = h;
        pending_fmt_types_.emplace_back(t, h);
        return h;
    }

    void emit_composite_fmt_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_fn = cur_fn_;
        auto saved_body = fn_body_.str();
        auto saved_allocas = fn_allocas_.str();
        auto saved_reg = next_reg_;
        auto saved_lbl = next_lbl_;
        auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        fn_allocas_.str(""); fn_allocas_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        auto append_lit = [&](std::string_view lit) {
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr %buf, ptr {}, {} {})\n",
                                    intern_str(lit), size_ty_, lit.size());
        };
        const auto& td = tt_.get(t);
        if (is_col_deque_type(t)) {
            frontend::TypeId el_t = col_arg0(t);
            std::string el_ll = llvm_type(el_t);
            extern_c_decls_.try_emplace("cfire_col_deque_length", "declare i64 @cfire_col_deque_length(ptr)");
            extern_c_decls_.try_emplace("cfire_col_deque_at_ptr", std::format("declare ptr @cfire_col_deque_at_ptr(ptr, {})", size_ty_));
            append_lit("[");
            std::string dq = fresh_reg("fdq"), l64 = fresh_reg("fdql"), ia = fresh_reg("fdqi");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  {} = call i64 @cfire_col_deque_length(ptr {})\n  {} = alloca i64\n  store i64 0, ptr {}\n  br label %dq.h\ndq.h:\n",
                                    dq, l64, dq, ia, ia);
            std::string ci = fresh_reg("di"), cond = fresh_reg("dc"), gt0 = fresh_reg("dg");
            fn_body_ << std::format("  {} = load i64, ptr {}\n  {} = icmp slt i64 {}, {}\n  br i1 {}, label %dq.b, label %dq.d\ndq.b:\n  {} = icmp sgt i64 {}, 0\n  br i1 {}, label %dq.sep, label %dq.el\ndq.sep:\n",
                                    ci, ia, cond, ci, l64, cond, gt0, ci, gt0);
            append_lit(", ");
            fn_body_ << "  br label %dq.el\ndq.el:\n";
            std::string cis = (ptr_bits_ == 32) ? fresh_reg("di32") : ci;
            if (ptr_bits_ == 32) fn_body_ << std::format("  {} = trunc i64 {} to i32\n", cis, ci);
            std::string ep = fresh_reg("dep"), ev = fresh_reg("dev"), nx = fresh_reg("dnx");
            fn_body_ << std::format("  {} = call ptr @cfire_col_deque_at_ptr(ptr {}, {} {})\n  {} = load {}, ptr {}\n", ep, dq, size_ty_, cis, ev, el_ll, ep);
            emit_fmt_append_typed_val("%buf", ev, el_ll, el_t, {}, {});
            fn_body_ << std::format("  {} = add i64 {}, 1\n  store i64 {}, ptr {}\n  br label %dq.h\ndq.d:\n", nx, ci, nx, ia);
            append_lit("]");
        } else if (is_col_set_type(t) || is_col_sorted_set_type(t)) {
            const bool is_s = is_col_sorted_set_type(t);
            frontend::TypeId el_t = col_arg0(t);
            std::string el_ll = llvm_type(el_t);
            std::string it_fn = is_s ? "cfire_col_sorted_set_iter_new" : "cfire_col_set_iter_new";
            extern_c_decls_.try_emplace(it_fn, std::format("declare ptr @{}(ptr)", it_fn));
            extern_c_decls_.try_emplace("cfire_col_iter_next_elem", "declare zeroext i1 @cfire_col_iter_next_elem(ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_col_iter_free", "declare void @cfire_col_iter_free(ptr)");
            append_lit("{");
            std::string sv = fresh_reg("fsv"), it = fresh_reg("fit"), epa = fresh_reg("fep"), fa = fresh_reg("ffst");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  {} = call ptr @{}(ptr {})\n  {} = alloca ptr\n  {} = alloca i1\n  store i1 true, ptr {}\n  br label %st.h\nst.h:\n",
                                    sv, it, it_fn, sv, epa, fa, fa);
            std::string ok = fresh_reg("sok"), fst = fresh_reg("fst");
            fn_body_ << std::format("  {} = call zeroext i1 @cfire_col_iter_next_elem(ptr {}, ptr {})\n  br i1 {}, label %st.b, label %st.d\nst.b:\n  {} = load i1, ptr {}\n  br i1 {}, label %st.el, label %st.sep\nst.sep:\n",
                                    ok, it, epa, ok, fst, fa, fst);
            append_lit(", ");
            fn_body_ << "  br label %st.el\nst.el:\n  store i1 false, ptr " << fa << "\n";
            std::string ep = fresh_reg("ep"), ev = fresh_reg("ev");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n", ep, epa, ev, el_ll, ep);
            emit_fmt_append_typed_val("%buf", ev, el_ll, el_t, {}, {});
            fn_body_ << std::format("  br label %st.h\nst.d:\n  call void @cfire_col_iter_free(ptr {})\n", it);
            append_lit("}");
        } else if (is_col_map_type(t) || is_col_sorted_map_type(t)) {
            const bool is_s = is_col_sorted_map_type(t);
            frontend::TypeId kt = col_arg0(t), vt = col_arg1(t);
            std::string k_ll = llvm_type(kt), v_ll = llvm_type(vt);
            std::string it_fn = is_s ? "cfire_col_sorted_map_iter_new" : "cfire_col_map_iter_new";
            extern_c_decls_.try_emplace(it_fn, std::format("declare ptr @{}(ptr)", it_fn));
            extern_c_decls_.try_emplace("cfire_col_iter_next_kv", "declare zeroext i1 @cfire_col_iter_next_kv(ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_col_iter_free", "declare void @cfire_col_iter_free(ptr)");
            append_lit("{");
            std::string mv = fresh_reg("fmv"), it = fresh_reg("fit"), kpa = fresh_reg("fkp"), vpa = fresh_reg("fvp"), fa = fresh_reg("ffst");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  {} = call ptr @{}(ptr {})\n  {} = alloca ptr\n  {} = alloca ptr\n  {} = alloca i1\n  store i1 true, ptr {}\n  br label %mp.h\nmp.h:\n",
                                    mv, it, it_fn, mv, kpa, vpa, fa, fa);
            std::string ok = fresh_reg("mok"), fst = fresh_reg("fst");
            fn_body_ << std::format("  {} = call zeroext i1 @cfire_col_iter_next_kv(ptr {}, ptr {}, ptr {})\n  br i1 {}, label %mp.b, label %mp.d\nmp.b:\n  {} = load i1, ptr {}\n  br i1 {}, label %mp.el, label %mp.sep\nmp.sep:\n",
                                    ok, it, kpa, vpa, ok, fst, fa, fst);
            append_lit(", ");
            fn_body_ << "  br label %mp.el\nmp.el:\n  store i1 false, ptr " << fa << "\n";
            std::string kp = fresh_reg("kp"), vp = fresh_reg("vp"), kv = fresh_reg("kv"), vv = fresh_reg("vv");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n",
                                    kp, kpa, vp, vpa, kv, k_ll, kp, vv, v_ll, vp);
            emit_fmt_append_typed_val("%buf", kv, k_ll, kt, {}, {});
            append_lit(": ");
            emit_fmt_append_typed_val("%buf", vv, v_ll, vt, {}, {});
            fn_body_ << std::format("  br label %mp.h\nmp.d:\n  call void @cfire_col_iter_free(ptr {})\n", it);
            append_lit("}");
        } else if (is_json_value_type(t)) {
            std::string jv = fresh_reg("fjv");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n", jv);
            emit_fmt_append_typed_val("%buf", jv, "ptr", t, {}, {});
        } else if (const auto* em = find_enum_meta(t)) {
            if (!em->is_tagged_union) {
                std::string dv = fresh_reg("ed");
                fn_body_ << std::format("  {} = load i32, ptr %val\n  switch i32 {}, label %e.def [\n", dv, dv);
                for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                    fn_body_ << std::format("    i32 {}, label %e.v{}\n", em->variants[i].discriminant, i);
                }
                fn_body_ << "  ]\n";
                for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                    fn_body_ << std::format("e.v{}:\n", i);
                    append_lit(em->variants[i].name);
                    fn_body_ << "  br label %e.end\n";
                }
                fn_body_ << "e.def:\n";
                append_lit("?");
                fn_body_ << "  br label %e.end\ne.end:\n";
            } else {
                std::string tp = fresh_reg("etp");
                std::string dv = fresh_reg("ed");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i32, ptr {}\n", tp, ll, dv, tp);
                fn_body_ << std::format("  switch i32 {}, label %e.def [\n", dv);
                for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                    fn_body_ << std::format("    i32 {}, label %e.v{}\n", em->variants[i].discriminant, i);
                }
                fn_body_ << "  ]\n";
                for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                    fn_body_ << std::format("e.v{}:\n", i);
                    append_lit(em->variants[i].name);
                    auto pts = concrete_variant_payloads(*em, t, i);
                    if (!pts.empty()) {
                        append_lit("(");
                        std::string pay_ptr = fresh_reg("epay");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n", pay_ptr, ll);
                        std::string pay_ll = variant_payload_ll_type(*em, t, i);
                        for (std::size_t pi = 0; pi < pts.size(); ++pi) {
                            if (pi > 0) append_lit(", ");
                            std::string fll = llvm_type(pts[pi]);
                            std::string fp = fresh_reg("epf");
                            std::string fv = fresh_reg("efv");
                            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = load {}, ptr {}\n",
                                                    fp, pay_ll, pay_ptr, pi, fv, fll, fp);
                            emit_fmt_append_typed_val("%buf", fv, fll, pts[pi], {}, {});
                        }
                        append_lit(")");
                    }
                    fn_body_ << "  br label %e.end\n";
                }
                fn_body_ << "e.def:\n";
                append_lit("?");
                fn_body_ << "  br label %e.end\ne.end:\n";
            }
        } else if (td.kind == frontend::TypeKind::Tuple) {
            append_lit("(");
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (i > 0) append_lit(", ");
                frontend::TypeId pt = resolve_type(td.param_types[i]);
                std::string pll = llvm_type(pt);
                std::string fp = fresh_reg("tp");
                std::string fv = fresh_reg("tv");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n  {} = load {}, ptr {}\n",
                                        fp, ll, i, fv, pll, fp);
                emit_fmt_append_typed_val("%buf", fv, pll, pt, {}, {});
            }
            append_lit(")");
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = elem_type_of_seq(t);
            std::string el_ll = llvm_type(el_t);
            append_lit("[");
            std::string p0 = fresh_reg("vp");
            std::string p1 = fresh_reg("vl");
            std::string base = fresh_reg("vb");
            std::string len = fresh_reg("vln");
            std::string idx_a = fresh_reg("vi");
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 0\n  {} = load ptr, ptr {}\n", p0, base, p0);
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 1\n  {} = load {}, ptr {}\n", p1, len, size_ty_, p1);
            fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  br label %sl.hdr\n", idx_a, size_ty_, size_ty_, idx_a);
            fn_body_ << "sl.hdr:\n";
            std::string ci = fresh_reg("ci");
            std::string cond = fresh_reg("cc");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %sl.body, label %sl.end\n",
                                    ci, size_ty_, idx_a, cond, size_ty_, ci, len, cond);
            fn_body_ << "sl.body:\n";
            std::string gt0 = fresh_reg("gt0");
            fn_body_ << std::format("  {} = icmp ugt {} {}, 0\n  br i1 {}, label %sl.sep, label %sl.el\nsl.sep:\n", gt0, size_ty_, ci, gt0);
            append_lit(", ");
            fn_body_ << "  br label %sl.el\nsl.el:\n";
            std::string ep = fresh_reg("ep");
            std::string ev = fresh_reg("ev");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = load {}, ptr {}\n",
                                    ep, el_ll, base, size_ty_, ci, ev, el_ll, ep);
            emit_fmt_append_typed_val("%buf", ev, el_ll, el_t, {}, {});
            std::string nx = fresh_reg("nx");
            fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %sl.hdr\nsl.end:\n",
                                    nx, size_ty_, ci, size_ty_, nx, idx_a);
            append_lit("]");
        } else if (td.kind == frontend::TypeKind::Optional) {
            std::string p0 = fresh_reg("o0");
            std::string has = fresh_reg("oh");
            std::string c = fresh_reg("oc");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %o.some, label %o.none\no.some:\n",
                                    p0, ll, has, p0, c, has, c);
            std::string p1 = fresh_reg("o1");
            std::string iv = fresh_reg("ov");
            frontend::TypeId et = resolve_type(td.elem_type);
            std::string ell = llvm_type(et);
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n  {} = load {}, ptr {}\n", p1, ll, iv, ell, p1);
            emit_fmt_append_typed_val("%buf", iv, ell, et, {}, {});
            fn_body_ << "  br label %o.end\no.none:\n";
            append_lit("none");
            fn_body_ << "  br label %o.end\no.end:\n";
        } else if (const auto* sm = find_struct_meta(t)) {
            append_lit(frontend::CheckedFile::strip_pkg_mangle(sm->name));
            append_lit("{");
            const auto& fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                if (i > 0) append_lit(", ");
                append_lit(fs[i].first);
                append_lit(": ");
                std::string fll = llvm_type(fs[i].second);
                std::string fp = fresh_reg("sfp");
                std::string fv = fresh_reg("sfv");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n  {} = load {}, ptr {}\n",
                                        fp, ll, i, fv, fll, fp);
                emit_fmt_append_typed_val("%buf", fv, fll, fs[i].second, {}, {});
            }
            append_lit("}");
        } else {
            append_lit("<value>");
        }

        body_ss_ << std::format("define internal void {}(ptr %buf, ptr %val) {{\nentry:\n", hname);
        body_ss_ << fn_body_.str();
        body_ss_ << "  ret void\n}\n\n";

        cur_fn_ = saved_fn;
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        fn_allocas_.str(saved_allocas); fn_allocas_.clear(); fn_allocas_.seekp(0, std::ios::end);
        next_reg_ = saved_reg;
        next_lbl_ = saved_lbl;
        current_sp_id_ = saved_sp;
    }

    // -----------------------------------------------------------------------
    // Wave 8B-2d: `core:collections` & `core:json` Lowering Helpers
    // -----------------------------------------------------------------------

    void emit_hash_val_into(const std::string& hp, const std::string& ptr, frontend::TypeId t) {
        t = resolve_type(t);
        if (!t.is_valid()) return;
        const auto& td = tt_.get(t);
        auto combine_h = [&](const std::string& k) {
            extern_c_decls_.try_emplace("cfire_ll_hash_combine", "declare i64 @cfire_ll_hash_combine(i64, i64)");
            std::string old_h = fresh_reg("ho"), nh = fresh_reg("hn");
            fn_body_ << std::format("  {} = load i64, ptr {}\n  {} = call i64 @cfire_ll_hash_combine(i64 {}, i64 {})\n  store i64 {}, ptr {}\n",
                                    old_h, hp, nh, old_h, k, nh, hp);
        };
        if (is_any_str_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_hash_bytes", std::format("declare i64 @cfire_ll_hash_bytes(ptr, {})", size_ty_));
            std::string ll = llvm_type(t);
            std::string sv = fresh_reg("hsv"), sp = fresh_reg("hsp"), sl = fresh_reg("hsl"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n  {} = call i64 @cfire_ll_hash_bytes(ptr {}, {} {})\n",
                                    sv, ll, ptr, sp, ll, sv, sl, ll, sv, k, sp, size_ty_, sl);
            combine_h(k);
            return;
        }
        if (td.kind == frontend::TypeKind::Float64) {
            extern_c_decls_.try_emplace("cfire_ll_hash_f64", "declare i64 @cfire_ll_hash_f64(double)");
            std::string v = fresh_reg("hf"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load double, ptr {}\n  {} = call i64 @cfire_ll_hash_f64(double {})\n", v, ptr, k, v);
            combine_h(k);
            return;
        }
        if (td.kind == frontend::TypeKind::Float32) {
            extern_c_decls_.try_emplace("cfire_ll_hash_f32", "declare i64 @cfire_ll_hash_f32(float)");
            std::string v = fresh_reg("hf"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load float, ptr {}\n  {} = call i64 @cfire_ll_hash_f32(float {})\n", v, ptr, k, v);
            combine_h(k);
            return;
        }
        if (td.kind == frontend::TypeKind::Bool) {
            extern_c_decls_.try_emplace("cfire_ll_hash_u64", "declare i64 @cfire_ll_hash_u64(i64)");
            std::string v = fresh_reg("hb"), u = fresh_reg("hbu"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load i1, ptr {}\n  {} = zext i1 {} to i64\n  {} = call i64 @cfire_ll_hash_u64(i64 {})\n", v, ptr, u, v, k, u);
            combine_h(k);
            return;
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            std::string ll = llvm_type(t);
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string fp = fresh_reg("hfp");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, ll, ptr, i);
                emit_hash_val_into(hp, fp, td.param_types[i]);
            }
            return;
        }
        if (find_struct_meta(t)) {
            std::string ll = llvm_type(t);
            auto fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                std::string fp = fresh_reg("hfp");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, ll, ptr, i);
                emit_hash_val_into(hp, fp, fs[i].second);
            }
            return;
        }
        if (const auto* em = find_enum_meta(t); em && !em->is_tagged_union) {
            extern_c_decls_.try_emplace("cfire_ll_hash_u64", "declare i64 @cfire_ll_hash_u64(i64)");
            std::string dv = fresh_reg("hdv"), u = fresh_reg("hdu"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load i32, ptr {}\n  {} = sext i32 {} to i64\n  {} = call i64 @cfire_ll_hash_u64(i64 {})\n", dv, ptr, u, dv, k, u);
            combine_h(k);
            return;
        }
        extern_c_decls_.try_emplace("cfire_ll_hash_u64", "declare i64 @cfire_ll_hash_u64(i64)");
        std::string ll = llvm_type(t);
        std::string v = fresh_reg("hi"), u = v;
        if (ll == "ptr") {
            u = fresh_reg("hpu");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = ptrtoint ptr {} to i64\n", v, ptr, u, v);
        } else {
            fn_body_ << std::format("  {} = load {}, ptr {}\n", v, ll, ptr);
            u = coerce_to_i64(v, t);
        }
        std::string k = fresh_reg("hk");
        fn_body_ << std::format("  {} = call i64 @cfire_ll_hash_u64(i64 {})\n", k, u);
        combine_h(k);
    }

    auto emit_eq_val_expr(const std::string& ap, const std::string& bp, frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        const auto& td = tt_.get(t);
        if (is_any_str_type(t)) {
            std::string ll = llvm_type(t);
            std::string av = fresh_reg("ea"), bv = fresh_reg("eb");
            std::string ap0 = fresh_reg("eap"), al0 = fresh_reg("eal"), bp0 = fresh_reg("ebp"), bl0 = fresh_reg("ebl");
            std::string e8 = fresh_reg("ee8"), eq = fresh_reg("eeq");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n", av, ll, ap, bv, ll, bp);
            fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n",
                                    ap0, ll, av, al0, ll, av, bp0, ll, bv, bl0, ll, bv);
            fn_body_ << std::format("  {} = call i8 @cfire_ll_str_eq(ptr {}, {} {}, ptr {}, {} {})\n  {} = icmp ne i8 {}, 0\n",
                                    e8, ap0, size_ty_, al0, bp0, size_ty_, bl0, eq, e8);
            return eq;
        }
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_eq", "declare i8 @cfire_ll_json_eq(ptr, ptr)");
            std::string av = fresh_reg("ea"), bv = fresh_reg("eb"), e8 = fresh_reg("ee8"), eq = fresh_reg("eeq");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load ptr, ptr {}\n  {} = call i8 @cfire_ll_json_eq(ptr {}, ptr {})\n  {} = icmp ne i8 {}, 0\n",
                                    av, ap, bv, bp, e8, av, bv, eq, e8);
            return eq;
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            std::string ll = llvm_type(t);
            std::string acc = "true";
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string af = fresh_reg("eaf"), bf = fresh_reg("ebf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
                                        af, ll, ap, i, bf, ll, bp, i);
                std::string fe = emit_eq_val_expr(af, bf, td.param_types[i]);
                std::string nx = fresh_reg("eand");
                fn_body_ << std::format("  {} = and i1 {}, {}\n", nx, acc, fe);
                acc = nx;
            }
            return acc;
        }
        if (find_struct_meta(t)) {
            std::string ll = llvm_type(t);
            auto fs = concrete_struct_fields(t);
            std::string acc = "true";
            for (std::size_t i = 0; i < fs.size(); ++i) {
                std::string af = fresh_reg("eaf"), bf = fresh_reg("ebf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
                                        af, ll, ap, i, bf, ll, bp, i);
                std::string fe = emit_eq_val_expr(af, bf, fs[i].second);
                std::string nx = fresh_reg("eand");
                fn_body_ << std::format("  {} = and i1 {}, {}\n", nx, acc, fe);
                acc = nx;
            }
            return acc;
        }
        std::string ll = llvm_type(t);
        std::string av = fresh_reg("ea"), bv = fresh_reg("eb"), eq = fresh_reg("eeq");
        fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n", av, ll, ap, bv, ll, bp);
        if (is_float_kind(td.kind)) {
            fn_body_ << std::format("  {} = fcmp oeq {} {}, {}\n", eq, ll, av, bv);
        } else {
            fn_body_ << std::format("  {} = icmp eq {} {}, {}\n", eq, ll, av, bv);
        }
        return eq;
    }

    auto emit_less_val_expr(const std::string& ap, const std::string& bp, frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        const auto& td = tt_.get(t);
        if (is_any_str_type(t)) {
            std::string ll = llvm_type(t);
            std::string av = fresh_reg("la"), bv = fresh_reg("lb");
            std::string ap0 = fresh_reg("lap"), al0 = fresh_reg("lal"), bp0 = fresh_reg("lbp"), bl0 = fresh_reg("lbl");
            std::string c = fresh_reg("lc"), lt = fresh_reg("llt");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n", av, ll, ap, bv, ll, bp);
            fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n",
                                    ap0, ll, av, al0, ll, av, bp0, ll, bv, bl0, ll, bv);
            fn_body_ << std::format("  {} = call i32 @cfire_ll_str_cmp(ptr {}, {} {}, ptr {}, {} {})\n  {} = icmp slt i32 {}, 0\n",
                                    c, ap0, size_ty_, al0, bp0, size_ty_, bl0, lt, c);
            return lt;
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            std::string ll = llvm_type(t);
            std::string ra = fresh_reg("lra"), l_d = fresh_lbl("ltup.d");
            fn_body_ << std::format("  {} = alloca i1\n  store i1 false, ptr {}\n", ra, ra);
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string af = fresh_reg("laf"), bf = fresh_reg("lbf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
                                        af, ll, ap, i, bf, ll, bp, i);
                std::string lt1 = emit_less_val_expr(af, bf, td.param_types[i]);
                std::string l_yes = fresh_lbl("lt.y"), l_chk = fresh_lbl("lt.c"), l_no = fresh_lbl("lt.n");
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n  store i1 true, ptr {}\n  br label %{}\n{}:\n",
                                        lt1, l_yes, l_chk, l_yes, ra, l_d, l_chk);
                std::string lt2 = emit_less_val_expr(bf, af, td.param_types[i]);
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", lt2, l_d, l_no, l_no);
            }
            std::string rv = fresh_reg("lrv");
            fn_body_ << std::format("  br label %{}\n{}:\n  {} = load i1, ptr {}\n", l_d, l_d, rv, ra);
            return rv;
        }
        std::string ll = llvm_type(t);
        std::string av = fresh_reg("la"), bv = fresh_reg("lb"), lt = fresh_reg("llt");
        fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n", av, ll, ap, bv, ll, bp);
        if (is_float_kind(td.kind)) {
            fn_body_ << std::format("  {} = fcmp olt {} {}, {}\n", lt, ll, av, bv);
        } else if (is_signed_int_kind(td.kind) || (find_enum_meta(t) && !find_enum_meta(t)->is_tagged_union)) {
            fn_body_ << std::format("  {} = icmp slt {} {}, {}\n", lt, ll, av, bv);
        } else {
            fn_body_ << std::format("  {} = icmp ult {} {}, {}\n", lt, ll, av, bv);
        }
        return lt;
    }

    auto ensure_col_clone_wrap(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!type_needs_drop(t)) return "null";
        std::string h = std::format("@__cf_col_clone_t{}", t.index);
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        // CRITICAL: cfire_col_clone_fn takes (ptr %dst, ptr %src) — reversed from @__cf_clone_tN!
        emit_clone_ptr("%src", "%dst", t);
        body_ss_ << std::format("define internal void {}(ptr %dst, ptr %src) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "  ret void\n}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_drop_wrap(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!type_needs_drop(t)) return "null";
        std::string h = std::format("@__cf_col_drop_t{}", t.index);
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        emit_drop_ptr("%elem", t, {});
        body_ss_ << std::format("define internal void {}(ptr %elem) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "  ret void\n}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_default_wrap(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!is_col_container_type(t)) return "null";
        std::string h = std::format("@__cf_col_def_t{}", t.index);
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        ir::MirRvMakeContainer synth{};
        if (is_col_set_type(t)) synth.kind = ir::IrMakeKind::Set;
        else if (is_col_map_type(t)) synth.kind = ir::IrMakeKind::Map;
        else if (is_col_sorted_set_type(t)) synth.kind = ir::IrMakeKind::SortedSet;
        else if (is_col_sorted_map_type(t)) synth.kind = ir::IrMakeKind::SortedMap;
        else if (is_col_pq_type(t)) synth.kind = ir::IrMakeKind::PriorityQueue;
        else if (is_col_minq_type(t)) synth.kind = ir::IrMakeKind::MinQueue;
        else synth.kind = ir::IrMakeKind::Deque;
        synth.target_type = t;
        std::string nv = emit_col_make(synth, t, {});
        fn_body_ << std::format("  store ptr {}, ptr %dst\n", nv);
        body_ss_ << std::format("define internal void {}(ptr %dst) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "  ret void\n}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto emit_col_ops_alloca(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        auto [sz, al] = type_size_align(t);
        std::string dfn = ensure_col_drop_wrap(t);
        std::string cfn = ensure_col_clone_wrap(t);
        std::string zfn = ensure_col_default_wrap(t);
        std::string op = fresh_reg("cops");
        std::string f0 = fresh_reg("co0"), f1 = fresh_reg("co1"), f2 = fresh_reg("co2"), f3 = fresh_reg("co3"), f4 = fresh_reg("co4");
        fn_body_ << std::format("  {} = alloca %cfire.col_ops\n", op);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 0\n  store {} {}, ptr {}\n", f0, op, size_ty_, sz, f0);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n", f1, op, size_ty_, al, f1);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 2\n  store ptr {}, ptr {}\n", f2, op, dfn, f2);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 3\n  store ptr {}, ptr {}\n", f3, op, cfn, f3);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 4\n  store ptr {}, ptr {}\n", f4, op, zfn, f4);
        return op;
    }

    auto ensure_col_hash_tramp(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        std::string h = std::format("@__cf_col_hash_t{}", t.index);
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        fn_body_ << "  %hp = alloca i64\n  store i64 0, ptr %hp\n";
        emit_hash_val_into("%hp", "%elem", t);
        fn_body_ << "  %hr = load i64, ptr %hp\n  ret i64 %hr\n";
        body_ss_ << std::format("define internal i64 {}(ptr %elem, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_eq_tramp(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        std::string h = std::format("@__cf_col_eq_t{}", t.index);
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        std::string eq = emit_eq_val_expr("%a", "%b", t);
        fn_body_ << std::format("  ret i1 {}\n", eq);
        body_ss_ << std::format("define internal zeroext i1 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_less_tramp(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        std::string h = std::format("@__cf_col_less_t{}", t.index);
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        std::string lt = emit_less_val_expr("%a", "%b", t);
        fn_body_ << std::format("  ret i1 {}\n", lt);
        body_ss_ << std::format("define internal zeroext i1 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_closure_pred_tramp(std::string_view kind, frontend::TypeId el_t, frontend::TypeId key_t) -> std::string {
        el_t = resolve_type(el_t);
        key_t = resolve_type(key_t);
        std::string el_ll = llvm_type(el_t);
        std::string key_ll = key_t.is_valid() ? llvm_type(key_t) : el_ll;
        std::string h = std::format("@__cf_col_cp_{}_t{}_k{}", kind, el_t.index, key_t.is_valid() ? key_t.index : 0);
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        if (kind == "less" || kind == "eq") {
            fn_body_ << std::format("  %av = load {}, ptr %a\n  %bv = load {}, ptr %b\n  %r = call i1 %fn_p(ptr %ctx, {} %av, {} %bv)\n  ret i1 %r\n",
                                    el_ll, el_ll, el_ll, el_ll);
            body_ss_ << std::format("define internal zeroext i1 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        } else if (kind == "hash") {
            fn_body_ << std::format("  %av = load {}, ptr %elem\n  %r = call i64 %fn_p(ptr %ctx, {} %av)\n  ret i64 %r\n", el_ll, el_ll);
            body_ss_ << std::format("define internal i64 {}(ptr %elem, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        } else if (kind == "by" || kind == "uniq_eq") {
            fn_body_ << std::format("  %av = load {}, ptr %a\n  %bv = load {}, ptr %b\n  %ka = call {} %fn_p(ptr %ctx, {} %av)\n  %kb = call {} %fn_p(ptr %ctx, {} %bv)\n",
                                    el_ll, el_ll, key_ll, el_ll, key_ll, el_ll);
            fn_body_ << std::format("  %kap = alloca {}\n  store {} %ka, ptr %kap\n  %kbp = alloca {}\n  store {} %kb, ptr %kbp\n",
                                    key_ll, key_ll, key_ll, key_ll);
            std::string cmp = (kind == "by") ? emit_less_val_expr("%kap", "%kbp", key_t) : emit_eq_val_expr("%kap", "%kbp", key_t);
            if (type_needs_drop(key_t)) { emit_drop_ptr("%kap", key_t, {}); emit_drop_ptr("%kbp", key_t, {}); }
            fn_body_ << std::format("  ret i1 {}\n", cmp);
            body_ss_ << std::format("define internal zeroext i1 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        } else { // uniq_hash
            fn_body_ << std::format("  %av = load {}, ptr %elem\n  %ka = call {} %fn_p(ptr %ctx, {} %av)\n", el_ll, key_ll, el_ll);
            fn_body_ << std::format("  %kap = alloca {}\n  store {} %ka, ptr %kap\n  %hp = alloca i64\n  store i64 0, ptr %hp\n", key_ll, key_ll);
            emit_hash_val_into("%hp", "%kap", key_t);
            if (type_needs_drop(key_t)) emit_drop_ptr("%kap", key_t, {});
            fn_body_ << "  %hr = load i64, ptr %hp\n  ret i64 %hr\n";
            body_ss_ << std::format("define internal i64 {}(ptr %elem, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        }
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto emit_col_pred_alloca(const std::string& tramp, const std::string& cl_val) -> std::string {
        std::string pp = fresh_reg("cprd");
        std::string p0 = fresh_reg("cp0"), p1 = fresh_reg("cp1");
        fn_body_ << std::format("  {} = alloca %cfire.col_pred\n  {} = getelementptr inbounds %cfire.col_pred, ptr {}, i32 0, i32 0\n  store ptr {}, ptr {}\n  {} = getelementptr inbounds %cfire.col_pred, ptr {}, i32 0, i32 1\n  store %cfire.closure {}, ptr {}\n",
                                pp, p0, pp, tramp, p0, p1, pp, cl_val, p1);
        return pp;
    }

    auto inspect_closure_ret_type(const ir::MirOperand& op) -> frontend::TypeId {
        std::optional<ir::LocalId> lid = take_local_id_of(op);
        if (lid) {
            if (auto it = cur_closure_locals_.find(*lid); it != cur_closure_locals_.end()) {
                auto cid = it->second;
                if (cid < mir_.closure_envs.size()) {
                    if (auto fit = fns_by_sym_.find(mir_.closure_envs[cid].fn_sym); fit != fns_by_sym_.end()) {
                        return resolve_type(fit->second->return_type);
                    }
                }
            }
        }
        frontend::TypeId ft = resolve_type(operand_type(op));
        if (ft.is_valid() && tt_.get(ft).kind == frontend::TypeKind::Function && tt_.get(ft).ret_type.is_valid()) {
            return resolve_type(tt_.get(ft).ret_type);
        }
        return frontend::TypeId::Unknown();
    }

    auto emit_col_make(const ir::MirRvMakeContainer& r, frontend::TypeId dst_t, const ir::IrSpan& span) -> std::string {
        std::string dbg = dbg_suffix(span);
        const bool is_map = (r.kind == ir::IrMakeKind::Map || r.kind == ir::IrMakeKind::SortedMap);
        frontend::TypeId k_or_el = col_arg0(dst_t);
        frontend::TypeId v_t = is_map ? col_arg1(dst_t) : frontend::TypeId::Void();
        std::string ops0 = emit_col_ops_alloca(k_or_el);
        std::string ops1 = is_map ? emit_col_ops_alloca(v_t) : std::string{};
        const ir::MirOperand* op_less = nullptr;
        const ir::MirOperand* op_by = nullptr;
        const ir::MirOperand* op_uniq = nullptr;
        const ir::MirOperand* op_eq = nullptr;
        const ir::MirOperand* op_hash = nullptr;
        for (std::size_t ai = 0; ai < r.args.size(); ++ai) {
            std::string lbl = (ai < r.arg_labels.size()) ? r.arg_labels[ai] : std::string{};
            if (lbl == "less") op_less = &r.args[ai];
            else if (lbl == "by") op_by = &r.args[ai];
            else if (lbl == "unique_by") op_uniq = &r.args[ai];
            else if (lbl == "eq") op_eq = &r.args[ai];
            else if (lbl == "hash") op_hash = &r.args[ai];
        }
        auto emit_zero_pred = [&]() -> std::string {
            std::string zp = fresh_reg("zprd");
            fn_body_ << std::format("  {} = alloca %cfire.col_pred\n  store %cfire.col_pred zeroinitializer, ptr {}\n", zp, zp);
            return zp;
        };
        auto emit_custom_pred = [&](std::string_view kind, const ir::MirOperand* cop) -> std::string {
            frontend::TypeId kt = inspect_closure_ret_type(*cop);
            std::string tr = ensure_col_closure_pred_tramp(kind, k_or_el, kt);
            std::string clv = emit_operand(*cop, operand_type(*cop), span);
            if (const auto* mv = std::get_if<ir::MirOpMove>(cop)) {
                fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", cur_locals_.at(mv->local).alloca_name);
            }
            return emit_col_pred_alloca(tr, clv);
        };
        std::string less_p = "null";
        if (op_less) less_p = emit_custom_pred("less", op_less);
        else if (op_by) less_p = emit_custom_pred("by", op_by);
        else if (r.kind == ir::IrMakeKind::SortedSet || r.kind == ir::IrMakeKind::SortedMap ||
                 r.kind == ir::IrMakeKind::PriorityQueue || r.kind == ir::IrMakeKind::MinQueue) {
            less_p = emit_col_pred_alloca(ensure_col_less_tramp(k_or_el), "zeroinitializer");
        }
        bool has_uniq = (op_uniq != nullptr || op_eq != nullptr);
        std::string hash_p = "null", eq_p = "null";
        if (op_uniq) {
            frontend::TypeId kt = inspect_closure_ret_type(*op_uniq);
            std::string htr = ensure_col_closure_pred_tramp("uniq_hash", k_or_el, kt);
            std::string etr = ensure_col_closure_pred_tramp("uniq_eq", k_or_el, kt);
            std::string clv = emit_operand(*op_uniq, operand_type(*op_uniq), span);
            if (const auto* mv = std::get_if<ir::MirOpMove>(op_uniq)) {
                fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", cur_locals_.at(mv->local).alloca_name);
            }
            hash_p = emit_col_pred_alloca(htr, clv);
            std::string ctx = fresh_reg("uctx"), drp = fresh_reg("udrp"), hd = fresh_reg("uhd");
            std::string lr = fresh_lbl("ur.r"), ld = fresh_lbl("ur.d");
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n  {} = extractvalue %cfire.closure {}, 2\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_arc_retain(ptr {})\n  br label %{}\n{}:\n",
                                    ctx, clv, drp, clv, hd, drp, hd, lr, ld, lr, ctx, ld, ld);
            eq_p = emit_col_pred_alloca(etr, clv);
        } else if (op_eq || op_hash) {
            eq_p = op_eq ? emit_custom_pred("eq", op_eq) : emit_col_pred_alloca(ensure_col_eq_tramp(k_or_el), "zeroinitializer");
            hash_p = op_hash ? emit_custom_pred("hash", op_hash) : emit_zero_pred();
        } else if (r.kind == ir::IrMakeKind::Set || r.kind == ir::IrMakeKind::Map) {
            hash_p = emit_col_pred_alloca(ensure_col_hash_tramp(k_or_el), "zeroinitializer");
            eq_p = emit_col_pred_alloca(ensure_col_eq_tramp(k_or_el), "zeroinitializer");
        }
        std::string res = fresh_reg("col");
        if (r.kind == ir::IrMakeKind::Set) {
            extern_c_decls_.try_emplace("cfire_ll_col_set_new", "declare ptr @cfire_ll_col_set_new(ptr, ptr, ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_set_new(ptr {}, ptr {}, ptr {}){}\n", res, ops0, hash_p, eq_p, dbg);
        } else if (r.kind == ir::IrMakeKind::Map) {
            extern_c_decls_.try_emplace("cfire_ll_col_map_new", "declare ptr @cfire_ll_col_map_new(ptr, ptr, ptr, ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_map_new(ptr {}, ptr {}, ptr {}, ptr {}){}\n", res, ops0, ops1, hash_p, eq_p, dbg);
        } else if (r.kind == ir::IrMakeKind::SortedSet) {
            extern_c_decls_.try_emplace("cfire_ll_col_sorted_set_new", "declare ptr @cfire_ll_col_sorted_set_new(ptr, ptr, i8, ptr, ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_sorted_set_new(ptr {}, ptr {}, i8 {}, ptr {}, ptr {}){}\n",
                                    res, ops0, less_p, has_uniq ? 1 : 0, hash_p, eq_p, dbg);
        } else if (r.kind == ir::IrMakeKind::SortedMap) {
            extern_c_decls_.try_emplace("cfire_ll_col_sorted_map_new", "declare ptr @cfire_ll_col_sorted_map_new(ptr, ptr, ptr, i8, ptr, ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_sorted_map_new(ptr {}, ptr {}, ptr {}, i8 {}, ptr {}, ptr {}){}\n",
                                    res, ops0, ops1, less_p, has_uniq ? 1 : 0, hash_p, eq_p, dbg);
        } else if (r.kind == ir::IrMakeKind::PriorityQueue || r.kind == ir::IrMakeKind::MinQueue) {
            extern_c_decls_.try_emplace("cfire_ll_col_pq_new", "declare ptr @cfire_ll_col_pq_new(ptr, ptr, i8)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_pq_new(ptr {}, ptr {}, i8 {}){}\n",
                                    res, ops0, less_p, r.kind == ir::IrMakeKind::MinQueue ? 1 : 0, dbg);
        } else {
            extern_c_decls_.try_emplace("cfire_ll_col_deque_new", "declare ptr @cfire_ll_col_deque_new(ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_deque_new(ptr {}){}\n", res, ops0, dbg);
        }
        return res;
    }

    auto load_handle_no_clone(const ir::MirOperand& op, frontend::TypeId t, const ir::IrSpan& span) -> std::string {
        std::string p;
        if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) p = cur_locals_.at(cp->local).alloca_name;
        else if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) p = cur_locals_.at(mv->local).alloca_name;
        else if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&op)) p = cur_locals_.at(mb->local).alloca_name;
        else if (const auto* br = std::get_if<ir::MirOpBorrow>(&op)) p = cur_locals_.at(br->local).alloca_name;
        else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) p = emit_place_ptr(pr->place, span);
        if (!p.empty()) {
            std::string r = fresh_reg("hdl");
            fn_body_ << std::format("  {} = load ptr, ptr {}{}\n", r, p, dbg_suffix(span));
            return r;
        }
        return emit_operand(op, t, span);
    }

    void emit_col_method_call(
        frontend::TypeId rt,
        const std::string& m,
        const ir::MirOperand& recv,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::string hv = load_handle_no_clone(recv, rt, span);
        auto spill_val = [&](const ir::MirOperand& op, frontend::TypeId t, bool consume_move) -> std::string {
            std::string ll = llvm_type(t);
            std::string v = emit_operand(op, t, span);
            std::string p = fresh_reg("csp");
            fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", p, ll, ll, v, p);
            if (consume_move) {
                if (const auto* mv = std::get_if<ir::MirOpMove>(&op); mv && type_needs_drop(t)) {
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ll, cur_locals_.at(mv->local).alloca_name);
                }
            }
            return p;
        };
        auto emit_opt_from_bool_out = [&](const std::string& fn_nm, const std::string& arg_list, const std::string& decl) {
            extern_c_decls_.try_emplace(fn_nm, decl);
            if (!dest) return;
            std::string dp = emit_place_ptr(*dest, span, true);
            std::string oll = llvm_type(place_type(*dest));
            std::string vp = fresh_reg("covp"), ok = fresh_reg("cook"), o8 = fresh_reg("coo8"), tp = fresh_reg("cotp");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", oll, dp, vp, oll, dp);
            fn_body_ << std::format("  {} = call zeroext i1 @{}({}ptr {})\n", ok, fn_nm, arg_list, vp);
            fn_body_ << std::format("  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n", o8, ok, tp, oll, dp, o8, tp);
        };
        auto emit_vec_out = [&](const std::string& fn_nm, const std::string& arg_list, const std::string& decl) {
            extern_c_decls_.try_emplace(fn_nm, decl);
            if (!dest) return;
            std::string vp = fresh_reg("cvp");
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr {}\n  call void @{}({}ptr {})\n", vp, vp, fn_nm, arg_list, vp);
            std::string v = fresh_reg("cvv");
            fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  store %cfire.vec {}, ptr {}\n", v, vp, v, emit_place_ptr(*dest, span, true));
        };
        auto emit_len_empty = [&](const std::string& pfx) {
            if (m == "length" || m == "len" || m == "size") {
                std::string fn_nm = pfx + "_length";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare i64 @{}(ptr)", fn_nm));
                std::string lv = fresh_reg("clen");
                fn_body_ << std::format("  {} = call i64 @{}(ptr {}){}\n", lv, fn_nm, hv, dbg);
                if (dest) {
                    frontend::TypeId dt = place_type(*dest);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), coerce_val(lv, frontend::TypeId::Int64(), dt, span), emit_place_ptr(*dest, span, true));
                }
                return true;
            }
            if (m == "is_empty") {
                std::string fn_nm = pfx + "_is_empty";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr)", fn_nm));
                std::string ev = fresh_reg("cemp");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}){}\n", ev, fn_nm, hv, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ev, emit_place_ptr(*dest, span, true));
                return true;
            }
            if (m == "clear") {
                std::string fn_nm = pfx + "_clear";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr)", fn_nm));
                fn_body_ << std::format("  call void @{}(ptr {}){}\n", fn_nm, hv, dbg);
                return true;
            }
            return false;
        };

        if (is_col_set_type(rt) || is_col_sorted_set_type(rt)) {
            const bool is_s = is_col_sorted_set_type(rt);
            const std::string pfx = is_s ? "cfire_col_sorted_set" : "cfire_col_set";
            frontend::TypeId el_t = col_arg0(rt);
            if (emit_len_empty(pfx)) return;
            if ((m == "insert" || m == "upsert") && !args.empty()) {
                std::string fn_nm = pfx + "_" + m + "_take";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                std::string ep = spill_val(args[0], el_t, true);
                std::string ok = fresh_reg("csok");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}){}\n", ok, fn_nm, hv, ep, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span, true));
                return;
            }
            if ((m == "contains" || m == "remove") && !args.empty()) {
                std::string fn_nm = pfx + "_" + m;
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                std::string ep = spill_val(args[0], el_t, false);
                std::string ok = fresh_reg("csok");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}){}\n", ok, fn_nm, hv, ep, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span, true));
                return;
            }
            if (m == "extend" && !args.empty()) {
                std::string fn_nm = pfx + "_extend";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr, ptr)", fn_nm));
                std::string ov = load_handle_no_clone(args[0], rt, span);
                fn_body_ << std::format("  call void @{}(ptr {}, ptr {}){}\n", fn_nm, hv, ov, dbg);
                return;
            }
            if ((m == "union" || m == "intersection" || m == "difference" || m == "symmetric_difference") && !args.empty()) {
                std::string fn_nm = pfx + "_" + m;
                extern_c_decls_.try_emplace(fn_nm, std::format("declare ptr @{}(ptr, ptr)", fn_nm));
                std::string ov = load_handle_no_clone(args[0], rt, span);
                std::string res = fresh_reg("csalg");
                fn_body_ << std::format("  {} = call ptr @{}(ptr {}, ptr {}){}\n", res, fn_nm, hv, ov, dbg);
                if (dest) fn_body_ << std::format("  store ptr {}, ptr {}\n", res, emit_place_ptr(*dest, span, true));
                return;
            }
            if ((m == "is_subset" || m == "is_superset" || m == "is_disjoint") && !args.empty()) {
                std::string fn_nm = pfx + "_" + m;
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                std::string ov = load_handle_no_clone(args[0], rt, span);
                std::string ok = fresh_reg("cspred");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}){}\n", ok, fn_nm, hv, ov, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span, true));
                return;
            }
            if (m == "to_slice") {
                std::string fn_nm = is_s ? "cfire_ll_col_sorted_set_to_vec" : "cfire_ll_col_set_to_vec";
                emit_vec_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare void @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (is_s && (m == "first" || m == "last")) {
                std::string fn_nm = pfx + "_" + m + "_clone";
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                return;
            }
        } else if (is_col_map_type(rt) || is_col_sorted_map_type(rt)) {
            const bool is_s = is_col_sorted_map_type(rt);
            const std::string pfx = is_s ? "cfire_col_sorted_map" : "cfire_col_map";
            frontend::TypeId kt = col_arg0(rt), vt = col_arg1(rt);
            if (emit_len_empty(pfx)) return;
            if (m == "contains" && !args.empty()) {
                std::string fn_nm = pfx + "_contains";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                std::string kp = spill_val(args[0], kt, false);
                std::string ok = fresh_reg("cmok");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}){}\n", ok, fn_nm, hv, kp, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span, true));
                return;
            }
            if (m == "get" && !args.empty()) {
                std::string fn_nm = pfx + "_get_clone";
                std::string kp = spill_val(args[0], kt, false);
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ptr {}, ", hv, kp), std::format("declare zeroext i1 @{}(ptr, ptr, ptr)", fn_nm));
                return;
            }
            if ((m == "insert" || m == "upsert") && args.size() >= 2) {
                std::string fn_nm = pfx + "_insert_take";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr, ptr, ptr)", fn_nm));
                std::string kp = spill_val(args[0], kt, true);
                std::string vp = spill_val(args[1], vt, true);
                std::string vll = llvm_type(vt);
                std::string prev = fresh_reg("cmprv"), had = fresh_reg("cmhd");
                fn_body_ << std::format("  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n", prev, vll, vll, prev);
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}, ptr {}, ptr {}){}\n", had, fn_nm, hv, kp, vp, prev, dbg);
                if (type_needs_drop(vt)) {
                    std::string ld = fresh_lbl("cmi.d"), lc = fresh_lbl("cmi.c");
                    fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", had, ld, lc, ld);
                    emit_drop_ptr(prev, vt, span);
                    fn_body_ << std::format("  br label %{}\n{}:\n", lc, lc);
                }
                if (dest) {
                    frontend::TypeId dt = place_type(*dest);
                    if (tt_.get(dt).kind == frontend::TypeKind::Bool) {
                        std::string ins = fresh_reg("cmins");
                        fn_body_ << std::format("  {} = xor i1 {}, true\n  store i1 {}, ptr {}\n", ins, had, ins, emit_place_ptr(*dest, span, true));
                    } else if (tt_.get(dt).kind == frontend::TypeKind::Optional) {
                        std::string dp = emit_place_ptr(*dest, span, true), oll = llvm_type(dt);
                        std::string l_s = fresh_lbl("cmo.s"), l_n = fresh_lbl("cmo.n"), l_d = fresh_lbl("cmo.d");
                        std::string tp = fresh_reg("cmt"), opv = fresh_reg("cmov"), pv = fresh_reg("cmpv");
                        fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n  store {} {}, ptr {}\n  br label %{}\n{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n",
                                                had, l_s, l_n, l_s, tp, oll, dp, tp, opv, oll, dp, pv, vll, prev, vll, pv, opv, l_d, l_n, oll, dp, l_d, l_d);
                    }
                }
                return;
            }
            if (m == "remove" && !args.empty()) {
                std::string fn_nm = pfx + "_remove_take";
                std::string kp = spill_val(args[0], kt, false);
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ptr {}, ", hv, kp), std::format("declare zeroext i1 @{}(ptr, ptr, ptr)", fn_nm));
                return;
            }
            if (m == "keys") {
                std::string fn_nm = is_s ? "cfire_ll_col_sorted_map_keys_vec" : "cfire_ll_col_map_keys_vec";
                emit_vec_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare void @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (m == "values") {
                std::string fn_nm = is_s ? "cfire_ll_col_sorted_map_values_vec" : "cfire_ll_col_map_values_vec";
                emit_vec_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare void @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (m == "entries") {
                auto [ks, ka] = type_size_align(kt);
                auto [vs, va] = type_size_align(vt);
                std::size_t ma = std::max(ka, va);
                std::size_t voff = align_up(ks, va);
                std::size_t esz = align_up(voff + vs, ma);
                std::string fn_nm = is_s ? "cfire_ll_col_sorted_map_entries_vec" : "cfire_ll_col_map_entries_vec";
                emit_vec_out(fn_nm,
                    std::format("ptr {}, {} {}, {} {}, {} 0, {} {}, ", hv, size_ty_, esz, size_ty_, ma, size_ty_, size_ty_, voff),
                    std::format("declare void @{}(ptr, {}, {}, {}, {}, ptr)", fn_nm, size_ty_, size_ty_, size_ty_, size_ty_));
                return;
            }
            if (is_s && (m == "first" || m == "last")) {
                auto [ks, ka] = type_size_align(kt);
                auto [vs, va] = type_size_align(vt);
                std::size_t ma = std::max(ka, va);
                std::size_t voff = align_up(ks, va);
                std::size_t esz = align_up(voff + vs, ma);
                std::string fn_nm = std::format("cfire_col_sorted_map_{}_entry_clone", m);
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr, {}, {}, {})", fn_nm, size_ty_, size_ty_, size_ty_));
                if (!dest) return;
                std::string dp = emit_place_ptr(*dest, span, true), oll = llvm_type(place_type(*dest));
                std::string vp = fresh_reg("smvp"), ok = fresh_reg("smok"), o8 = fresh_reg("smo8"), tp = fresh_reg("smtp");
                fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", oll, dp, vp, oll, dp);
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}, {} {}, {} 0, {} {})\n", ok, fn_nm, hv, vp, size_ty_, esz, size_ty_, size_ty_, voff);
                fn_body_ << std::format("  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n", o8, ok, tp, oll, dp, o8, tp);
                return;
            }
        } else if (is_col_pq_type(rt) || is_col_minq_type(rt)) {
            frontend::TypeId el_t = col_arg0(rt);
            if (emit_len_empty("cfire_col_pq")) return;
            if (m == "push" && !args.empty()) {
                extern_c_decls_.try_emplace("cfire_col_pq_push_take", "declare void @cfire_col_pq_push_take(ptr, ptr)");
                std::string ep = spill_val(args[0], el_t, true);
                fn_body_ << std::format("  call void @cfire_col_pq_push_take(ptr {}, ptr {}){}\n", hv, ep, dbg);
                return;
            }
            if (m == "peek" || m == "top") {
                emit_opt_from_bool_out("cfire_col_pq_peek_clone", std::format("ptr {}, ", hv), "declare zeroext i1 @cfire_col_pq_peek_clone(ptr, ptr)");
                return;
            }
            if (m == "pop") {
                emit_opt_from_bool_out("cfire_col_pq_pop_take", std::format("ptr {}, ", hv), "declare zeroext i1 @cfire_col_pq_pop_take(ptr, ptr)");
                return;
            }
            if (m == "to_sorted_slice") {
                emit_vec_out("cfire_ll_col_pq_to_sorted_vec", std::format("ptr {}, ", hv), "declare void @cfire_ll_col_pq_to_sorted_vec(ptr, ptr)");
                return;
            }
        } else if (is_col_deque_type(rt)) {
            frontend::TypeId el_t = col_arg0(rt);
            if (emit_len_empty("cfire_col_deque")) return;
            if ((m == "push_back" || m == "push_front") && !args.empty()) {
                std::string fn_nm = "cfire_col_deque_" + m + "_take";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr, ptr)", fn_nm));
                std::string ep = spill_val(args[0], el_t, true);
                fn_body_ << std::format("  call void @{}(ptr {}, ptr {}){}\n", fn_nm, hv, ep, dbg);
                return;
            }
            if (m == "pop_back" || m == "pop_front") {
                std::string fn_nm = "cfire_col_deque_" + m + "_take";
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (m == "front" || m == "back") {
                std::string fn_nm = "cfire_col_deque_" + m + "_clone";
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (m == "get" && !args.empty()) {
                std::string idx = coerce_to_i64(emit_operand(args[0], frontend::TypeId::Int64(), span), operand_type(args[0]));
                emit_opt_from_bool_out("cfire_col_deque_get_clone", std::format("ptr {}, i64 {}, ", hv, idx), "declare zeroext i1 @cfire_col_deque_get_clone(ptr, i64, ptr)");
                return;
            }
        }
        record_error(std::format("unsupported collection method '{}' on type '{}' in --backend=llvm", m, tt_.to_string(rt)));
    }

    void emit_json_value_method_call(
        frontend::TypeId rt,
        const std::string& m,
        const ir::MirOperand& recv,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::string jv = load_handle_no_clone(recv, rt, span);
        if (m == "is_null" || m == "is_bool" || m == "is_int" || m == "is_float" ||
            m == "is_number" || m == "is_string" || m == "is_array" || m == "is_object" || m == "as_bool") {
            std::string fn_nm = "cfire_ll_json_" + m;
            extern_c_decls_.try_emplace(fn_nm, std::format("declare i8 @{}(ptr)", fn_nm));
            std::string r8 = fresh_reg("jb8"), r1 = fresh_reg("jb1");
            fn_body_ << std::format("  {} = call i8 @{}(ptr {}){}\n  {} = icmp ne i8 {}, 0\n", r8, fn_nm, jv, dbg, r1, r8);
            if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", r1, emit_place_ptr(*dest, span, true));
            return;
        }
        if (m == "as_int") {
            extern_c_decls_.try_emplace("cfire_ll_json_as_int", "declare i64 @cfire_ll_json_as_int(ptr)");
            std::string r = fresh_reg("ji");
            fn_body_ << std::format("  {} = call i64 @cfire_ll_json_as_int(ptr {}){}\n", r, jv, dbg);
            if (dest) fn_body_ << std::format("  store i64 {}, ptr {}\n", r, emit_place_ptr(*dest, span, true));
            return;
        }
        if (m == "as_float") {
            extern_c_decls_.try_emplace("cfire_ll_json_as_float", "declare double @cfire_ll_json_as_float(ptr)");
            std::string r = fresh_reg("jf");
            fn_body_ << std::format("  {} = call double @cfire_ll_json_as_float(ptr {}){}\n", r, jv, dbg);
            if (dest) fn_body_ << std::format("  store double {}, ptr {}\n", r, emit_place_ptr(*dest, span, true));
            return;
        }
        if (m == "size" || m == "length") {
            extern_c_decls_.try_emplace("cfire_ll_json_size", std::format("declare {} @cfire_ll_json_size(ptr)", size_ty_));
            std::string r = fresh_reg("jsz");
            fn_body_ << std::format("  {} = call {} @cfire_ll_json_size(ptr {}){}\n", r, size_ty_, jv, dbg);
            if (dest) {
                frontend::TypeId dt = place_type(*dest);
                fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), coerce_val(r, frontend::TypeId::Usize(), dt, span), emit_place_ptr(*dest, span, true));
            }
            return;
        }
        if (m == "as_str") {
            if (!dest) return;
            frontend::TypeId dt = place_type(*dest);
            if (is_str_view_type(dt)) {
                extern_c_decls_.try_emplace("cfire_ll_json_as_str_view", "declare void @cfire_ll_json_as_str_view(ptr, ptr, ptr)");
                std::string pp = fresh_reg("jsp"), np = fresh_reg("jsn"), pv = fresh_reg("pv"), nv = fresh_reg("nv"), s0 = fresh_reg("s0"), s1 = fresh_reg("s1");
                fn_body_ << std::format("  {} = alloca ptr\n  {} = alloca {}\n  call void @cfire_ll_json_as_str_view(ptr {}, ptr {}, ptr {})\n  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n",
                                        pp, np, size_ty_, jv, pp, np, pv, pp, nv, size_ty_, np);
                fn_body_ << std::format("  {} = insertvalue %cfire.str_view zeroinitializer, ptr {}, 0\n  {} = insertvalue %cfire.str_view {}, {} {}, 1\n  store %cfire.str_view {}, ptr {}\n",
                                        s0, pv, s1, s0, size_ty_, nv, s1, emit_place_ptr(*dest, span, true));
            } else {
                extern_c_decls_.try_emplace("cfire_ll_json_as_str_owned", "declare void @cfire_ll_json_as_str_owned(ptr, ptr)");
                std::string sp = fresh_reg("jso"), sv = fresh_reg("jsv");
                fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n  call void @cfire_ll_json_as_str_owned(ptr {}, ptr {})\n  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n",
                                        sp, sp, jv, sp, sv, sp, sv, emit_place_ptr(*dest, span, true));
            }
            return;
        }
        if (m == "keys" || m == "as_array") {
            std::string fn_nm = "cfire_ll_json_" + m;
            extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr, ptr)", fn_nm));
            if (!dest) return;
            std::string vp = fresh_reg("jvp"), vv = fresh_reg("jvv");
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr {}\n  call void @{}(ptr {}, ptr {})\n  {} = load %cfire.vec, ptr {}\n  store %cfire.vec {}, ptr {}\n",
                                    vp, vp, fn_nm, jv, vp, vv, vp, vv, emit_place_ptr(*dest, span, true));
            return;
        }
        if (m == "get" && !args.empty() && dest) {
            extern_c_decls_.try_emplace("cfire_ll_json_get_opt", std::format("declare i8 @cfire_ll_json_get_opt(ptr, ptr, {}, ptr)", size_ty_));
            auto [kp, kl] = str_data_and_len(args[0], span);
            std::string dp = emit_place_ptr(*dest, span, true), oll = llvm_type(place_type(*dest));
            std::string vp = fresh_reg("jgvp"), ok = fresh_reg("jgok"), tp = fresh_reg("jgtp");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = call i8 @cfire_ll_json_get_opt(ptr {}, ptr {}, {} {}, ptr {}){}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                    oll, dp, vp, oll, dp, ok, jv, kp, size_ty_, kl, vp, dbg, tp, oll, dp, ok, tp);
            return;
        }
        if (m == "at" && !args.empty() && dest) {
            extern_c_decls_.try_emplace("cfire_ll_json_at_opt", std::format("declare i8 @cfire_ll_json_at_opt(ptr, {}, ptr)", size_ty_));
            std::string i64v = coerce_to_i64(emit_operand(args[0], frontend::TypeId::Int64(), span), operand_type(args[0]));
            std::string isz = i64v;
            if (ptr_bits_ == 32) { isz = fresh_reg("ja32"); fn_body_ << std::format("  {} = trunc i64 {} to i32\n", isz, i64v); }
            std::string dp = emit_place_ptr(*dest, span, true), oll = llvm_type(place_type(*dest));
            std::string vp = fresh_reg("javp"), ok = fresh_reg("jaok"), tp = fresh_reg("jatp");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = call i8 @cfire_ll_json_at_opt(ptr {}, {} {}, ptr {}){}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                    oll, dp, vp, oll, dp, ok, jv, size_ty_, isz, vp, dbg, tp, oll, dp, ok, tp);
            return;
        }
        record_error(std::format("unsupported json.Value method '{}' in --backend=llvm", m));
    }

    auto ensure_json_parse_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!t.is_valid() || t.is_unknown()) t = frontend::TypeId::Int64();
        if (auto it = json_parse_helper_cache_.find(t.index); it != json_parse_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_json_parse_t{}", t.index);
        json_parse_helper_cache_[t.index] = h;
        pending_json_parse_types_.emplace_back(t, h);
        return h;
    }

    auto ensure_json_stringify_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!t.is_valid() || t.is_unknown()) t = frontend::TypeId::Int64();
        if (auto it = json_str_helper_cache_.find(t.index); it != json_str_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_json_str_t{}", t.index);
        json_str_helper_cache_[t.index] = h;
        pending_json_str_types_.emplace_back(t, h);
        return h;
    }

    void emit_json_parse_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        auto set_err_lit = [&](std::string_view msg) {
            extern_c_decls_.try_emplace("cfire_ll_json_set_err", std::format("declare void @cfire_ll_json_set_err(ptr, ptr, {})", size_ty_));
            fn_body_ << std::format("  call void @cfire_ll_json_set_err(ptr %err, ptr {}, {} {})\n", intern_str(msg), size_ty_, msg.size());
        };
        const auto& td = tt_.get(t);
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_release", "declare void @cfire_ll_json_release(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_json_retain", "declare ptr @cfire_ll_json_retain(ptr)");
            fn_body_ << "  call void @cfire_ll_json_release(ptr %out)\n  %r = call ptr @cfire_ll_json_retain(ptr %jv)\n  store ptr %r, ptr %out\n  ret i32 0\n";
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId et = resolve_type(td.elem_type);
            extern_c_decls_.try_emplace("cfire_ll_json_is_null", "declare i8 @cfire_ll_json_is_null(ptr)");
            fn_body_ << "  %isn = call i8 @cfire_ll_json_is_null(ptr %jv)\n  %nc = icmp ne i8 %isn, 0\n  br i1 %nc, label %j.null, label %j.some\nj.null:\n";
            if (type_needs_drop(t)) emit_drop_ptr("%out", t, {});
            fn_body_ << std::format("  store {} zeroinitializer, ptr %out\n  ret i32 0\nj.some:\n", ll);
            std::string fh = ensure_json_parse_helper(et);
            fn_body_ << std::format("  %vp = getelementptr inbounds {}, ptr %out, i32 0, i32 1\n  %st = call i32 {}(ptr %jv, ptr %kp, {} %kn, ptr %vp, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %tp = getelementptr inbounds {}, ptr %out, i32 0, i32 0\n  store i8 1, ptr %tp\n  ret i32 0\nj.err:\n  ret i32 1\n",
                                    ll, fh, size_ty_, ll);
        } else if (is_str_owned_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_decode_str", std::format("declare i32 @cfire_ll_json_decode_str(ptr, ptr, {}, ptr, ptr)", size_ty_));
            fn_body_ << std::format("  %st = call i32 @cfire_ll_json_decode_str(ptr %jv, ptr %kp, {} %kn, ptr %out, ptr %err)\n  ret i32 %st\n", size_ty_);
        } else if (td.kind == frontend::TypeKind::Bool) {
            extern_c_decls_.try_emplace("cfire_ll_json_decode_bool", std::format("declare i32 @cfire_ll_json_decode_bool(ptr, ptr, {}, ptr, ptr)", size_ty_));
            fn_body_ << std::format("  %ba = alloca i8\n  %st = call i32 @cfire_ll_json_decode_bool(ptr %jv, ptr %kp, {} %kn, ptr %ba, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %b8 = load i8, ptr %ba\n  %b1 = icmp ne i8 %b8, 0\n  store i1 %b1, ptr %out\n  ret i32 0\nj.err:\n  ret i32 1\n", size_ty_);
        } else if (is_float_kind(td.kind)) {
            extern_c_decls_.try_emplace("cfire_ll_json_decode_f64", std::format("declare i32 @cfire_ll_json_decode_f64(ptr, ptr, {}, ptr, ptr)", size_ty_));
            fn_body_ << std::format("  %da = alloca double\n  %st = call i32 @cfire_ll_json_decode_f64(ptr %jv, ptr %kp, {} %kn, ptr %da, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %dv = load double, ptr %da\n", size_ty_);
            if (td.kind == frontend::TypeKind::Float32) fn_body_ << "  %fv = fptrunc double %dv to float\n  store float %fv, ptr %out\n";
            else fn_body_ << "  store double %dv, ptr %out\n";
            fn_body_ << "  ret i32 0\nj.err:\n  ret i32 1\n";
        } else if (is_int_kind(td.kind)) {
            unsigned bits = int_bits(td.kind, ptr_bits_);
            if (is_unsigned_int_kind(td.kind)) {
                extern_c_decls_.try_emplace("cfire_ll_json_decode_u64_range", std::format("declare i32 @cfire_ll_json_decode_u64_range(ptr, ptr, {}, i64, ptr, {}, ptr, ptr)", size_ty_, size_ty_));
                std::uint64_t mx = (bits >= 64) ? UINT64_MAX : ((std::uint64_t{1} << bits) - 1u);
                std::string lbl = tt_.to_string(t);
                fn_body_ << std::format("  %ua = alloca i64\n  %st = call i32 @cfire_ll_json_decode_u64_range(ptr %jv, ptr %kp, {} %kn, i64 {}, ptr {}, {} {}, ptr %ua, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %uv = load i64, ptr %ua\n",
                                        size_ty_, static_cast<std::int64_t>(mx), intern_str(lbl), size_ty_, lbl.size());
                if (bits < 64) fn_body_ << std::format("  %tr = trunc i64 %uv to {}\n  store {} %tr, ptr %out\n", ll, ll);
                else fn_body_ << "  store i64 %uv, ptr %out\n";
                fn_body_ << "  ret i32 0\nj.err:\n  ret i32 1\n";
            } else {
                extern_c_decls_.try_emplace("cfire_ll_json_decode_i64_range", std::format("declare i32 @cfire_ll_json_decode_i64_range(ptr, ptr, {}, i64, i64, ptr, {}, ptr, ptr)", size_ty_, size_ty_));
                std::int64_t mn = (bits >= 64) ? INT64_MIN : -(std::int64_t{1} << (bits - 1));
                std::int64_t mx = (bits >= 64) ? INT64_MAX : ((std::int64_t{1} << (bits - 1)) - 1);
                std::string lbl = tt_.to_string(t);
                fn_body_ << std::format("  %ia = alloca i64\n  %st = call i32 @cfire_ll_json_decode_i64_range(ptr %jv, ptr %kp, {} %kn, i64 {}, i64 {}, ptr {}, {} {}, ptr %ia, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %iv = load i64, ptr %ia\n",
                                        size_ty_, mn, mx, intern_str(lbl), size_ty_, lbl.size());
                if (bits < 64) fn_body_ << std::format("  %tr = trunc i64 %iv to {}\n  store {} %tr, ptr %out\n", ll, ll);
                else fn_body_ << "  store i64 %iv, ptr %out\n";
                fn_body_ << "  ret i32 0\nj.err:\n  ret i32 1\n";
            }
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = resolve_type(td.elem_type);
            std::string el_ll = llvm_type(el_t);
            auto [esz, ea] = type_size_align(el_t);
            std::string fh = ensure_json_parse_helper(el_t);
            extern_c_decls_.try_emplace("cfire_ll_json_is_array", "declare i8 @cfire_ll_json_is_array(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_json_size", std::format("declare {} @cfire_ll_json_size(ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_ll_json_index_at_borrowed", std::format("declare ptr @cfire_ll_json_index_at_borrowed(ptr, {})", size_ty_));
            fn_body_ << "  %isa = call i8 @cfire_ll_json_is_array(ptr %jv)\n  %ac = icmp ne i8 %isa, 0\n  br i1 %ac, label %j.arr, label %j.bad\nj.bad:\n";
            set_err_lit("expected json array");
            fn_body_ << std::format("  ret i32 1\nj.arr:\n  %n = call {} @cfire_ll_json_size(ptr %jv)\n  %vp = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr %vp\n  call void @cfire_ll_vec_init_cap(ptr %vp, {} {}, {} {}, {} %n, {} %n)\n",
                                    size_ty_, size_ty_, esz, size_ty_, ea, size_ty_, size_ty_);
            fn_body_ << std::format("  %bp = getelementptr inbounds %cfire.vec, ptr %vp, i32 0, i32 0\n  %base = load ptr, ptr %bp\n  %ia = alloca {}\n  store {} 0, ptr %ia\n  br label %j.lh\nj.lh:\n",
                                    size_ty_, size_ty_);
            fn_body_ << std::format("  %ci = load {}, ptr %ia\n  %lt = icmp ult {} %ci, %n\n  br i1 %lt, label %j.lb, label %j.done\nj.lb:\n  %ev = call ptr @cfire_ll_json_index_at_borrowed(ptr %jv, {} %ci)\n  %ep = getelementptr inbounds {}, ptr %base, {} %ci\n  %est = call i32 {}(ptr %ev, ptr null, {} 0, ptr %ep, ptr %err)\n  %eok = icmp eq i32 %est, 0\n  br i1 %eok, label %j.nx, label %j.fail\nj.nx:\n  %ni = add {} %ci, 1\n  store {} %ni, ptr %ia\n  br label %j.lh\nj.fail:\n",
                                    size_ty_, size_ty_, size_ty_, el_ll, size_ty_, fh, size_ty_, size_ty_, size_ty_);
            if (type_needs_drop(t)) emit_drop_ptr("%vp", t, {});
            fn_body_ << "  ret i32 1\nj.done:\n";
            if (type_needs_drop(t)) emit_drop_ptr("%out", t, {});
            fn_body_ << "  %fv = load %cfire.vec, ptr %vp\n  store %cfire.vec %fv, ptr %out\n  ret i32 0\n";
        } else if (const auto* sm = find_struct_meta(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_is_object", "declare i8 @cfire_ll_json_is_object(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_json_obj_lookup_borrowed", std::format("declare i8 @cfire_ll_json_obj_lookup_borrowed(ptr, ptr, {}, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_ll_json_is_null", "declare i8 @cfire_ll_json_is_null(ptr)");
            fn_body_ << "  %iso = call i8 @cfire_ll_json_is_object(ptr %jv)\n  %oc = icmp ne i8 %iso, 0\n  br i1 %oc, label %j.obj, label %j.bad\nj.bad:\n";
            set_err_lit("expected json object");
            fn_body_ << std::format("  ret i32 1\nj.obj:\n  %st_buf = alloca {}\n  store {} zeroinitializer, ptr %st_buf\n", ll, ll);
            auto fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < sm->fields.size() && i < fs.size(); ++i) {
                const auto& f = sm->fields[i];
                std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                if (jkey.empty()) continue;
                frontend::TypeId ft = resolve_type(fs[i].second);
                const bool is_opt = (tt_.get(ft).kind == frontend::TypeKind::Optional);
                frontend::TypeId base_t = is_opt ? resolve_type(tt_.get(ft).elem_type) : ft;
                std::string fh = ensure_json_parse_helper(ft);
                std::string fp = fresh_reg("jfp"), fv_a = fresh_reg("jfva"), fnd8 = fresh_reg("jfnd"), fnd = fresh_reg("jfc");
                std::string fv = fresh_reg("jfv"), isn8 = fresh_reg("jisn"), go = fresh_reg("jgo");
                std::string l_parse = fresh_lbl("jf.p"), l_after = fresh_lbl("jf.a"), l_fail = fresh_lbl("jf.e");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %st_buf, i32 0, i32 {}\n", fp, ll, i);
                fn_body_ << std::format("  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = call i8 @cfire_ll_json_obj_lookup_borrowed(ptr %jv, ptr {}, {} {}, ptr {})\n",
                                        fv_a, fv_a, fnd8, intern_str(jkey), size_ty_, jkey.size(), fv_a);
                fn_body_ << std::format("  {} = icmp ne i8 {}, 0\n  {} = load ptr, ptr {}\n  {} = call i8 @cfire_ll_json_is_null(ptr {})\n  {} = select i1 {}, i8 {}, i8 1\n  %nn{} = icmp eq i8 {}, 0\n  br i1 %nn{}, label %{}, label %{}\n",
                                        fnd, fnd8, fv, fv_a, isn8, fv, go, fnd, isn8, i, go, i, l_parse, l_after);
                fn_body_ << std::format("{}:\n  %pst{} = call i32 {}(ptr {}, ptr {}, {} {}, ptr {}, ptr %err)\n  %pok{} = icmp eq i32 %pst{}, 0\n  br i1 %pok{}, label %{}, label %{}\n{}:\n",
                                        l_parse, i, fh, fv, intern_str(jkey), size_ty_, jkey.size(), fp, i, i, i, l_after, l_fail, l_fail);
                if (type_needs_drop(t)) emit_drop_ptr("%st_buf", t, {});
                fn_body_ << std::format("  ret i32 1\n{}:\n", l_after);
                if (f.validation.has_rules) {
                    const auto& vr = f.validation;
                    std::string l_vok = fresh_lbl("jv.ok"), l_vbad = fresh_lbl("jv.bad"), l_vdone = fresh_lbl("jv.done");
                    std::string vptr = fp;
                    if (is_opt) {
                        std::string tp = fresh_reg("jvtp"), tv = fresh_reg("jvtv"), hc = fresh_reg("jvhc");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                                tp, llvm_type(ft), fp, tv, tp, hc, tv, hc, l_vok, l_vdone, l_vok);
                        vptr = fresh_reg("jvvp");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", vptr, llvm_type(ft), fp);
                    }
                    auto fail_if = [&](const std::string& cond_reg, const std::string& msg) {
                        std::string l_nxt = fresh_lbl("jvn");
                        fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", cond_reg, l_vbad, l_nxt, l_vbad);
                        set_err_lit(msg);
                        if (type_needs_drop(t)) emit_drop_ptr("%st_buf", t, {});
                        fn_body_ << std::format("  ret i32 1\n{}:\n", l_nxt);
                        l_vbad = fresh_lbl("jv.bad");
                    };
                    std::string bll = llvm_type(base_t);
                    if (vr.has_min && (is_int_kind(tt_.get(base_t).kind) || is_float_kind(tt_.get(base_t).kind))) {
                        std::string vv = fresh_reg("jvv"), cmp = fresh_reg("jvc");
                        fn_body_ << std::format("  {} = load {}, ptr {}\n", vv, bll, vptr);
                        if (is_float_kind(tt_.get(base_t).kind)) fn_body_ << std::format("  {} = fcmp olt {} {}, {}\n", cmp, bll, vv, std::stod(vr.min_raw));
                        else fn_body_ << std::format("  {} = icmp {} {} {}, {}\n", cmp, is_signed_int_kind(tt_.get(base_t).kind) ? "slt" : "ult", bll, vv, vr.min_raw);
                        fail_if(cmp, std::format("validation failed for field '{}': value below min {}", jkey, vr.min_raw));
                    }
                    if (vr.has_max && (is_int_kind(tt_.get(base_t).kind) || is_float_kind(tt_.get(base_t).kind))) {
                        std::string vv = fresh_reg("jvv"), cmp = fresh_reg("jvc");
                        fn_body_ << std::format("  {} = load {}, ptr {}\n", vv, bll, vptr);
                        if (is_float_kind(tt_.get(base_t).kind)) fn_body_ << std::format("  {} = fcmp ogt {} {}, {}\n", cmp, bll, vv, std::stod(vr.max_raw));
                        else fn_body_ << std::format("  {} = icmp {} {} {}, {}\n", cmp, is_signed_int_kind(tt_.get(base_t).kind) ? "sgt" : "ugt", bll, vv, vr.max_raw);
                        fail_if(cmp, std::format("validation failed for field '{}': value exceeds max {}", jkey, vr.max_raw));
                    }
                    if ((vr.non_empty || vr.has_min_len || vr.has_max_len) && (is_str_owned_type(base_t) || is_slice_like_type(base_t))) {
                        std::string lp = fresh_reg("jvlp"), ln = fresh_reg("jvl");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n", lp, bll, vptr, ln, size_ty_, lp);
                        if (vr.non_empty) {
                            std::string cmp = fresh_reg("jvc");
                            fn_body_ << std::format("  {} = icmp eq {} {}, 0\n", cmp, size_ty_, ln);
                            fail_if(cmp, std::format("validation failed for field '{}': must not be empty", jkey));
                        }
                        if (vr.has_min_len) {
                            std::string cmp = fresh_reg("jvc");
                            fn_body_ << std::format("  {} = icmp ult {} {}, {}\n", cmp, size_ty_, ln, vr.min_len);
                            fail_if(cmp, std::format("validation failed for field '{}': length below min_len {}", jkey, vr.min_len));
                        }
                        if (vr.has_max_len) {
                            std::string cmp = fresh_reg("jvc");
                            fn_body_ << std::format("  {} = icmp ugt {} {}, {}\n", cmp, size_ty_, ln, vr.max_len);
                            fail_if(cmp, std::format("validation failed for field '{}': length exceeds max_len {}", jkey, vr.max_len));
                        }
                    }
                    if (is_opt) fn_body_ << std::format("  br label %{}\n{}:\n", l_vdone, l_vdone);
                }
            }
            if (type_needs_drop(t)) emit_drop_ptr("%out", t, {});
            fn_body_ << std::format("  %sres = load {}, ptr %st_buf\n  store {} %sres, ptr %out\n  ret i32 0\n", ll, ll);
        } else if (const auto* em = find_enum_meta(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_is_string", "declare i8 @cfire_ll_json_is_string(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_json_as_str_view", "declare void @cfire_ll_json_as_str_view(ptr, ptr, ptr)");
            fn_body_ << "  %iss = call i8 @cfire_ll_json_is_string(ptr %jv)\n  %sc = icmp ne i8 %iss, 0\n  br i1 %sc, label %j.es, label %j.ebad\nj.ebad:\n";
            set_err_lit("expected json string for enum");
            fn_body_ << std::format("  ret i32 1\nj.es:\n  %pa = alloca ptr\n  %na = alloca {}\n  call void @cfire_ll_json_as_str_view(ptr %jv, ptr %pa, ptr %na)\n  %sp = load ptr, ptr %pa\n  %sn = load {}, ptr %na\n", size_ty_, size_ty_);
            for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                const auto& v = em->variants[vi];
                fn_body_ << std::format("  %e{} = call i8 @cfire_ll_str_eq(ptr %sp, {} %sn, ptr {}, {} {})\n  %m{} = icmp ne i8 %e{}, 0\n  br i1 %m{}, label %j.ev{}, label %j.en{}\nj.ev{}:\n  store i32 {}, ptr %out\n  ret i32 0\nj.en{}:\n",
                                        vi, size_ty_, intern_str(v.name), size_ty_, v.name.size(), vi, vi, vi, vi, vi, vi, v.discriminant, vi);
            }
            set_err_lit("unknown enum variant");
            fn_body_ << "  ret i32 1\n";
        } else {
            set_err_lit("unsupported type in json.parse");
            fn_body_ << "  ret i32 1\n";
        }

        body_ss_ << std::format("define internal i32 {}(ptr %jv, ptr %kp, {} %kn, ptr %out, ptr %err) {{\nentry:\n", hname, size_ty_);
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
    }

    void emit_json_stringify_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        auto append_lit = [&](std::string_view lit) {
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr %buf, ptr {}, {} {})\n",
                                    intern_str(lit), size_ty_, lit.size());
        };
        const auto& td = tt_.get(t);
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_stringify_dynamic", "declare void @cfire_ll_json_stringify_dynamic(ptr, i32, ptr)");
            fn_body_ << "  %jv = load ptr, ptr %val\n  %js = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr %js\n  call void @cfire_ll_json_stringify_dynamic(ptr %jv, i32 0, ptr %js)\n  call void @cfire_ll_fmt_buf_append_str(ptr %buf, ptr %js, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n  call void @cfire_ll_str_free(ptr %js)\n";
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId et = resolve_type(td.elem_type);
            std::string sh = ensure_json_stringify_helper(et);
            fn_body_ << std::format("  %tp = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  %h = load i8, ptr %tp\n  %c = icmp ne i8 %h, 0\n  br i1 %c, label %js.s, label %js.n\njs.n:\n", ll);
            append_lit("null");
            fn_body_ << std::format("  br label %js.d\njs.s:\n  %vp = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n  call void {}(ptr %buf, ptr %vp)\n  br label %js.d\njs.d:\n", ll, sh);
        } else if (is_any_str_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_escape_string", std::format("declare void @cfire_ll_json_escape_string(ptr, {}, ptr)", size_ty_));
            append_lit("\"");
            fn_body_ << std::format("  %sv = load {}, ptr %val\n  %sp = extractvalue {} %sv, 0\n  %sn = extractvalue {} %sv, 1\n  %es = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr %es\n  call void @cfire_ll_json_escape_string(ptr %sp, {} %sn, ptr %es)\n  call void @cfire_ll_fmt_buf_append_str(ptr %buf, ptr %es, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n  call void @cfire_ll_str_free(ptr %es)\n",
                                    ll, ll, ll, size_ty_);
            append_lit("\"");
        } else if (td.kind == frontend::TypeKind::Bool) {
            fn_body_ << "  %b = load i1, ptr %val\n  br i1 %b, label %jt, label %jf\njt:\n";
            append_lit("true");
            fn_body_ << "  br label %jd\njf:\n";
            append_lit("false");
            fn_body_ << "  br label %jd\njd:\n";
        } else if (is_float_kind(td.kind)) {
            fn_body_ << std::format("  %fv = load {}, ptr %val\n", ll);
            std::string vd = (td.kind == frontend::TypeKind::Float32) ? "%fd" : "%fv";
            if (td.kind == frontend::TypeKind::Float32) fn_body_ << "  %fd = fpext float %fv to double\n";
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_f64(ptr %buf, double {}, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n", vd);
        } else if (is_signed_int_kind(td.kind)) {
            std::string iv = fresh_reg("iv");
            fn_body_ << std::format("  {} = load {}, ptr %val\n", iv, ll);
            std::string v64 = coerce_to_i64(iv, t);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_i64(ptr %buf, i64 {}, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n", v64);
        } else if (is_unsigned_int_kind(td.kind)) {
            std::string uv = fresh_reg("uv");
            fn_body_ << std::format("  {} = load {}, ptr %val\n", uv, ll);
            std::string v64 = coerce_to_i64(uv, t);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_u64(ptr %buf, i64 {}, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n", v64);
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = resolve_type(td.elem_type);
            std::string el_ll = llvm_type(el_t);
            std::string sh = ensure_json_stringify_helper(el_t);
            append_lit("[");
            fn_body_ << std::format("  %bp = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 0\n  %base = load ptr, ptr %bp\n  %lp = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 1\n  %len = load {}, ptr %lp\n  %ia = alloca {}\n  store {} 0, ptr %ia\n  br label %js.h\njs.h:\n",
                                    size_ty_, size_ty_, size_ty_);
            fn_body_ << std::format("  %ci = load {}, ptr %ia\n  %lt = icmp ult {} %ci, %len\n  br i1 %lt, label %js.b, label %js.d\njs.b:\n  %g0 = icmp ugt {} %ci, 0\n  br i1 %g0, label %js.sep, label %js.el\njs.sep:\n",
                                    size_ty_, size_ty_, size_ty_);
            append_lit(",");
            fn_body_ << std::format("  br label %js.el\njs.el:\n  %ep = getelementptr inbounds {}, ptr %base, {} %ci\n  call void {}(ptr %buf, ptr %ep)\n  %ni = add {} %ci, 1\n  store {} %ni, ptr %ia\n  br label %js.h\njs.d:\n",
                                    el_ll, size_ty_, sh, size_ty_, size_ty_);
            append_lit("]");
        } else if (const auto* sm = find_struct_meta(t)) {
            append_lit("{");
            auto fs = concrete_struct_fields(t);
            bool first = true;
            for (std::size_t i = 0; i < sm->fields.size() && i < fs.size(); ++i) {
                const auto& f = sm->fields[i];
                std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                if (jkey.empty()) continue;
                std::string sh = ensure_json_stringify_helper(fs[i].second);
                std::string fp = fresh_reg("jsfp");
                append_lit((first ? "\"" : ",\"") + llvm_json_escape_str(jkey) + "\":");
                first = false;
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n  call void {}(ptr %buf, ptr {})\n", fp, ll, i, sh, fp);
            }
            append_lit("}");
        } else if (const auto* em = find_enum_meta(t)) {
            fn_body_ << "  %dv = load i32, ptr %val\n  switch i32 %dv, label %je.d [\n";
            for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                fn_body_ << std::format("    i32 {}, label %je.v{}\n", em->variants[vi].discriminant, vi);
            }
            fn_body_ << "  ]\n";
            for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                fn_body_ << std::format("je.v{}:\n", vi);
                append_lit("\"" + llvm_json_escape_str(em->variants[vi].name) + "\"");
                fn_body_ << "  br label %je.end\n";
            }
            fn_body_ << "je.d:\n";
            append_lit("\"\"");
            fn_body_ << "  br label %je.end\nje.end:\n";
        } else {
            append_lit("null");
        }

        body_ss_ << std::format("define internal void {}(ptr %buf, ptr %val) {{\nentry:\n", hname);
        body_ss_ << fn_body_.str() << "  ret void\n}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
    }

    auto build_json_schema_string(frontend::TypeId t, std::unordered_set<std::uint32_t>& visiting) const -> std::string {
        t = resolve_type(t);
        if (!t.is_valid() || t.is_unknown() || is_json_value_type(t)) return "{}";
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Optional) return build_json_schema_string(td.elem_type, visiting);
        if (is_any_str_type(t)) return R"({"type":"string"})";
        if (td.kind == frontend::TypeKind::Bool) return R"({"type":"boolean"})";
        if (is_float_kind(td.kind)) return R"({"type":"number"})";
        if (is_int_kind(td.kind)) return R"({"type":"integer"})";
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::Array) {
            return std::format(R"({{"type":"array","items":{}}})", build_json_schema_string(td.elem_type, visiting));
        }
        if (const auto* em = find_enum_meta(t)) {
            std::string elist;
            for (std::size_t i = 0; i < em->variants.size(); ++i) {
                if (i > 0) elist += ",";
                elist += std::format("\"{}\"", llvm_json_escape_str(em->variants[i].name));
            }
            return std::format(R"({{"type":"string","enum":[{}]}})", elist);
        }
        if (const auto* sm = find_struct_meta(t)) {
            if (!visiting.insert(t.index).second) return R"({"type":"object","properties":{},"additionalProperties":false})";
            std::string props = "{", req = "[";
            bool fp = true, fr = true;
            for (const auto& f : sm->fields) {
                std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                if (jkey.empty()) continue;
                std::string base = build_json_schema_string(f.type, visiting);
                const bool is_opt = (tt_.get(resolve_type(f.type)).kind == frontend::TypeKind::Optional);
                std::string extra;
                if (f.validation.has_rules) {
                    const auto& vr = f.validation;
                    auto add = [&](std::string_view kv) { if (!extra.empty()) extra += ","; extra += kv; };
                    if (vr.has_min) add(std::format("\"minimum\":{}", vr.min_raw));
                    if (vr.has_max) add(std::format("\"maximum\":{}", vr.max_raw));
                    std::size_t emin = vr.has_min_len ? vr.min_len : (vr.non_empty ? 1u : 0u);
                    if (emin > 0) add(std::format("\"minLength\":{}", emin));
                    if (vr.has_max_len) add(std::format("\"maxLength\":{}", vr.max_len));
                }
                if (!f.desc.empty()) {
                    if (!extra.empty()) extra += ",";
                    extra += std::format("\"description\":\"{}\"", llvm_json_escape_str(f.desc));
                }
                if (!extra.empty() && base.size() >= 2 && base.back() == '}') {
                    base.pop_back();
                    base += "," + extra + "}";
                }
                if (!fp) props += ",";
                fp = false;
                props += std::format("\"{}\":{}", llvm_json_escape_str(jkey), base);
                if (!is_opt && f.default_val.empty()) {
                    if (!fr) req += ",";
                    fr = false;
                    req += std::format("\"{}\"", llvm_json_escape_str(jkey));
                }
            }
            props += "}";
            req += "]";
            visiting.erase(t.index);
            return std::format(R"({{"type":"object","properties":{},"required":{},"additionalProperties":false}})", props, req);
        }
        return "{}";
    }

    void emit_json_direct_call(
        std::string_view sn,
        const std::vector<frontend::TypeId>& type_args,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        if (sn == "cfire::json::escape_string" && !args.empty()) {
            extern_c_decls_.try_emplace("cfire_ll_json_escape_string", std::format("declare void @cfire_ll_json_escape_string(ptr, {}, ptr)", size_ty_));
            auto [sp, sl] = str_data_and_len(args[0], span);
            std::string op = fresh_reg("jeo"), ov = fresh_reg("jev");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n  call void @cfire_ll_json_escape_string(ptr {}, {} {}, ptr {}){}\n",
                                    op, op, sp, size_ty_, sl, op, dbg);
            if (dest) fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", ov, op, ov, emit_place_ptr(*dest, span, true));
            return;
        }
        if (sn == "cfire::json::parse_dynamic" && !args.empty() && dest) {
            extern_c_decls_.try_emplace("cfire_ll_json_parse_dynamic", std::format("declare i32 @cfire_ll_json_parse_dynamic(ptr, {}, ptr, ptr)", size_ty_));
            auto [sp, sl] = str_data_and_len(args[0], span);
            std::string dp = emit_place_ptr(*dest, span, true), rll = llvm_type(place_type(*dest));
            std::string okp = fresh_reg("jpdok"), ep = fresh_reg("jpde"), st = fresh_reg("jpds"), isok = fresh_reg("jpdi"), ok8 = fresh_reg("jpd8"), tp = fresh_reg("jpdt");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 2\n", rll, dp, okp, rll, dp, ep, rll, dp);
            fn_body_ << std::format("  {} = call i32 @cfire_ll_json_parse_dynamic(ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                    st, sp, size_ty_, sl, okp, ep, dbg, isok, st, ok8, isok, tp, rll, dp, ok8, tp);
            return;
        }
        if (sn == "cfire::json::stringify_dynamic" && !args.empty()) {
            extern_c_decls_.try_emplace("cfire_ll_json_stringify_dynamic", "declare void @cfire_ll_json_stringify_dynamic(ptr, i32, ptr)");
            std::string jv = emit_operand(args[0], operand_type(args[0]), span);
            std::string ind = (args.size() >= 2) ? coerce_val(emit_operand(args[1], frontend::TypeId::Int32(), span), operand_type(args[1]), frontend::TypeId::Int32(), span) : "0";
            std::string op = fresh_reg("jsdo"), ov = fresh_reg("jsdv");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n  call void @cfire_ll_json_stringify_dynamic(ptr {}, i32 {}, ptr {}){}\n", op, op, jv, ind, op, dbg);
            if (dest) fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", ov, op, ov, emit_place_ptr(*dest, span, true));
            return;
        }
        if (sn == "cfire::json::schema" && dest) {
            frontend::TypeId tt = (!type_args.empty() && type_args[0].is_valid()) ? type_args[0] : frontend::TypeId::Unknown();
            std::unordered_set<std::uint32_t> vis;
            std::string sch = build_json_schema_string(tt, vis);
            std::string sp = fresh_reg("jscp"), sv = fresh_reg("jscv");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_from_lit(ptr {}, {} {}, ptr {})\n  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n",
                                    sp, intern_str(sch), size_ty_, sch.size(), sp, sv, sp, sv, emit_place_ptr(*dest, span, true));
            return;
        }
        if (sn == "cfire::json::stringify" && !args.empty()) {
            frontend::TypeId tt = (!type_args.empty() && type_args[0].is_valid()) ? resolve_type(type_args[0]) : resolve_type(operand_type(args[0]));
            std::string ll = llvm_type(tt);
            std::string sh = ensure_json_stringify_helper(tt);
            std::string av = emit_operand(args[0], tt, span);
            std::string vp = fresh_reg("jsv"), bp = fresh_reg("jsb"), op = fresh_reg("jso"), ov = fresh_reg("jsr");
            fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n  {} = alloca %cfire.fmt_buf\n  call void @cfire_ll_fmt_buf_init(ptr {})\n  call void {}(ptr {}, ptr {}){}\n  {} = alloca %cfire.str\n  call void @cfire_ll_fmt_buf_finish(ptr {}, ptr {})\n",
                                    vp, ll, ll, av, vp, bp, bp, sh, bp, vp, dbg, op, bp, op);
            if (dest) fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", ov, op, ov, emit_place_ptr(*dest, span, true));
            return;
        }
        if (sn == "cfire::json::parse" && !args.empty() && dest) {
            extern_c_decls_.try_emplace("cfire_ll_json_parse_dynamic", std::format("declare i32 @cfire_ll_json_parse_dynamic(ptr, {}, ptr, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_ll_json_release", "declare void @cfire_ll_json_release(ptr)");
            frontend::TypeId dst_t = place_type(*dest);
            frontend::TypeId tt = (!type_args.empty() && type_args[0].is_valid()) ? resolve_type(type_args[0])
                : ((tt_.get(dst_t).kind == frontend::TypeKind::Fallible) ? resolve_type(tt_.unwrap_fallible(dst_t)) : frontend::TypeId::Unknown());
            auto [sp, sl] = is_slice_like_type(operand_type(args[0]))
                ? [&]() {
                      std::string vv = emit_operand(args[0], operand_type(args[0]), span);
                      std::string p = fresh_reg("jpbp"), n = fresh_reg("jpbl");
                      fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n", p, vv, n, vv);
                      return std::pair<std::string, std::string>{p, n};
                  }()
                : str_data_and_len(args[0], span);
            std::string dp = emit_place_ptr(*dest, span, true), rll = llvm_type(dst_t);
            std::string okp = fresh_reg("jpok"), ep = fresh_reg("jpe");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 2\n", rll, dp, okp, rll, dp, ep, rll, dp);
            if (is_json_value_type(tt)) {
                std::string st = fresh_reg("jpst"), isok = fresh_reg("jpi"), ok8 = fresh_reg("jp8"), tp = fresh_reg("jpt");
                fn_body_ << std::format("  {} = call i32 @cfire_ll_json_parse_dynamic(ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                        st, sp, size_ty_, sl, okp, ep, dbg, isok, st, ok8, isok, tp, rll, dp, ok8, tp);
            } else {
                std::string fh = ensure_json_parse_helper(tt);
                std::string root_a = fresh_reg("jrta"), st1 = fresh_reg("jps1"), ok1 = fresh_reg("jpo1");
                std::string l_dec = fresh_lbl("jp.dec"), l_d = fresh_lbl("jp.d"), l_ok = fresh_lbl("jp.ok");
                fn_body_ << std::format("  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = call i32 @cfire_ll_json_parse_dynamic(ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                        root_a, root_a, st1, sp, size_ty_, sl, root_a, ep, dbg, ok1, st1, ok1, l_dec, l_d, l_dec);
                std::string rv = fresh_reg("jrtv"), st2 = fresh_reg("jps2"), ok2 = fresh_reg("jpo2"), tp = fresh_reg("jpt");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = call i32 {}(ptr {}, ptr null, {} 0, ptr {}, ptr {})\n  call void @cfire_ll_json_release(ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  br label %{}\n{}:\n",
                                        rv, root_a, st2, fh, rv, size_ty_, okp, ep, root_a, ok2, st2, ok2, l_ok, l_d, l_ok, tp, rll, dp, tp, l_d, l_d);
            }
            return;
        }
        record_error(std::format("unsupported json function '{}' in --backend=llvm", sn));
    }

    // -----------------------------------------------------------------------
    // ext:db/sqlite lowering (Wave 8B-2e)
    // -----------------------------------------------------------------------

    auto fallible_err_idx(frontend::TypeId ft) const -> int {
        frontend::TypeId ok_t = tt_.unwrap_fallible(ft);
        return (!ok_t.is_valid() || tt_.get(ok_t).kind == frontend::TypeKind::Void) ? 1 : 2;
    }

    auto sqlite_conn_addr(const ir::MirOperand& op, const ir::IrSpan& span) -> std::string {
        if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) return cur_locals_.at(cp->local).alloca_name;
        if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) return cur_locals_.at(mv->local).alloca_name;
        if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&op)) return cur_locals_.at(mb->local).alloca_name;
        if (const auto* br = std::get_if<ir::MirOpBorrow>(&op)) return cur_locals_.at(br->local).alloca_name;
        if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) return emit_place_ptr(pr->place, span);
        if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&op)) return global_ir_name(gs->sym);
        std::string tmp = fresh_reg("sqtmp");
        std::string val = emit_operand(op, operand_type(op), span);
        fn_body_ << std::format("  {} = alloca ptr\n  store ptr {}, ptr {}\n", tmp, val, tmp);
        return tmp;
    }

    auto sqlite_key_bytes(const ir::MirOperand& op, const ir::IrSpan& span) -> std::tuple<std::string, std::string, int> {
        frontend::TypeId kt = resolve_type(operand_type(op));
        if (is_any_str_type(kt)) {
            auto [kp, kl] = str_data_and_len(op, span);
            return {kp, kl, 0};
        }
        std::string kv = emit_operand(op, kt, span);
        std::string kp = fresh_reg("sqkp"), kl = fresh_reg("sqkl");
        fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n", kp, kv, kl, kv);
        return {kp, kl, 1};
    }

    void emit_sqlite_direct_call(
        std::string_view sn,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        if (!dest || args.empty()) {
            record_error(std::format("unsupported sqlite function '{}' in --backend=llvm", sn));
            return;
        }
        frontend::TypeId dst_t = place_type(*dest);
        std::string dp = emit_place_ptr(*dest, span, true);
        std::string rll = llvm_type(dst_t);
        int eidx = fallible_err_idx(dst_t);
        std::string okp = fresh_reg("sqook"), ep = fresh_reg("sqoe");
        fn_body_ << std::format(
            "  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
            rll, dp, okp, rll, dp, ep, rll, dp, eidx);
        auto [pp, pl] = str_data_and_len(args[0], span);
        std::string st = fresh_reg("sqost");
        if (sn == "cfire::sqlite::open") {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_open",
                std::format("declare i32 @cfire_ll_sqlite_open(ptr, {}, ptr, ptr)", size_ty_));
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_open(ptr {}, {} {}, ptr {}, ptr {}){}\n",
                st, pp, size_ty_, pl, okp, ep, dbg);
        } else if (sn == "cfire::sqlite::open_encrypted") {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_open_encrypted",
                std::format("declare i32 @cfire_ll_sqlite_open_encrypted(ptr, {}, ptr, {}, i8, ptr, ptr)", size_ty_, size_ty_));
            std::string kp, kl;
            int is_hex = 0;
            if (args.size() > 1) {
                std::tie(kp, kl, is_hex) = sqlite_key_bytes(args[1], span);
            } else {
                kp = intern_str("");
                kl = "0";
                is_hex = 0;
            }
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_open_encrypted(ptr {}, {} {}, ptr {}, {} {}, i8 {}, ptr {}, ptr {}){}\n",
                st, pp, size_ty_, pl, kp, size_ty_, kl, is_hex, okp, ep, dbg);
        } else {
            record_error(std::format("unsupported sqlite function '{}' in --backend=llvm", sn));
            return;
        }
        std::string isok = fresh_reg("sqoi"), ok8 = fresh_reg("sqo8"), tp = fresh_reg("sqot");
        fn_body_ << std::format(
            "  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
            isok, st, ok8, isok, tp, rll, dp, ok8, tp);
    }

    void emit_sqlite_bind_args(
        const std::string& stmt_v,
        const std::vector<ir::MirOperand>& args,
        std::size_t start_idx,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        int bind_idx = 1;
        for (std::size_t ai = start_idx; ai < args.size(); ++ai, ++bind_idx) {
            frontend::TypeId at = resolve_type(operand_type(args[ai]));
            const auto& atd = tt_.get(at);
            frontend::TypeId uat = unwrap_borrows(at);
            const auto& uatd = tt_.get(uat);
            if (is_any_str_type(at)) {
                extern_c_decls_.try_emplace(
                    "cfire_ll_sqlite_bind_text",
                    std::format("declare void @cfire_ll_sqlite_bind_text(ptr, i32, ptr, {})", size_ty_));
                auto [sp, sl] = str_data_and_len(args[ai], span);
                fn_body_ << std::format(
                    "  call void @cfire_ll_sqlite_bind_text(ptr {}, i32 {}, ptr {}, {} {}){}\n",
                    stmt_v, bind_idx, sp, size_ty_, sl, dbg);
            } else if (uat == frontend::TypeId::Bool()) {
                extern_c_decls_.try_emplace("cfire_sqlite_bind_i32", "declare void @cfire_sqlite_bind_i32(ptr, i32, i32)");
                std::string av = emit_operand(args[ai], frontend::TypeId::Bool(), span);
                std::string v32 = fresh_reg("sqb");
                fn_body_ << std::format(
                    "  {} = zext i1 {} to i32\n  call void @cfire_sqlite_bind_i32(ptr {}, i32 {}, i32 {}){}\n",
                    v32, av, stmt_v, bind_idx, v32, dbg);
            } else if (uatd.kind == frontend::TypeKind::Float32 || uatd.kind == frontend::TypeKind::Float64) {
                extern_c_decls_.try_emplace("cfire_sqlite_bind_f64", "declare void @cfire_sqlite_bind_f64(ptr, i32, double)");
                std::string av = coerce_val(emit_operand(args[ai], uat, span), uat, frontend::TypeId::Float64(), span);
                fn_body_ << std::format(
                    "  call void @cfire_sqlite_bind_f64(ptr {}, i32 {}, double {}){}\n",
                    stmt_v, bind_idx, av, dbg);
            } else if (uatd.kind == frontend::TypeKind::Slice) {
                extern_c_decls_.try_emplace(
                    "cfire_ll_sqlite_bind_blob",
                    std::format("declare void @cfire_ll_sqlite_bind_blob(ptr, i32, ptr, {})", size_ty_));
                frontend::TypeId el = resolve_type(elem_type_of_seq(uat));
                std::string av = emit_operand(args[ai], uat, span);
                std::string bp = fresh_reg("sqbp"), bl = fresh_reg("sqbl");
                fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n", bp, av, bl, av);
                std::string nbytes = bl;
                if (el == frontend::TypeId::Float32()) {
                    nbytes = fresh_reg("sqbn");
                    fn_body_ << std::format("  {} = shl {} {}, 2\n", nbytes, size_ty_, bl);
                }
                fn_body_ << std::format(
                    "  call void @cfire_ll_sqlite_bind_blob(ptr {}, i32 {}, ptr {}, {} {}){}\n",
                    stmt_v, bind_idx, bp, size_ty_, nbytes, dbg);
            } else if (atd.kind == frontend::TypeKind::Int8 || atd.kind == frontend::TypeKind::Int16 ||
                       atd.kind == frontend::TypeKind::Int32 || atd.kind == frontend::TypeKind::Uint8 ||
                       atd.kind == frontend::TypeKind::Uint16 || atd.kind == frontend::TypeKind::Byte ||
                       uatd.kind == frontend::TypeKind::Int8 || uatd.kind == frontend::TypeKind::Int16 ||
                       uatd.kind == frontend::TypeKind::Int32 || uatd.kind == frontend::TypeKind::Uint8 ||
                       uatd.kind == frontend::TypeKind::Uint16 || uatd.kind == frontend::TypeKind::Byte) {
                extern_c_decls_.try_emplace("cfire_sqlite_bind_i32", "declare void @cfire_sqlite_bind_i32(ptr, i32, i32)");
                std::string av = coerce_val(emit_operand(args[ai], uat, span), uat, frontend::TypeId::Int32(), span);
                fn_body_ << std::format(
                    "  call void @cfire_sqlite_bind_i32(ptr {}, i32 {}, i32 {}){}\n",
                    stmt_v, bind_idx, av, dbg);
            } else {
                extern_c_decls_.try_emplace("cfire_sqlite_bind_i64", "declare void @cfire_sqlite_bind_i64(ptr, i32, i64)");
                std::string av = coerce_val(emit_operand(args[ai], uat, span), uat, frontend::TypeId::Int64(), span);
                fn_body_ << std::format(
                    "  call void @cfire_sqlite_bind_i64(ptr {}, i32 {}, i64 {}){}\n",
                    stmt_v, bind_idx, av, dbg);
            }
        }
    }

    void emit_sqlite_map_row(
        frontend::TypeId row_t,
        const ir::MirStructMeta* sm,
        const std::string& stmt_v,
        const std::string& row_slot_ptr,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::string row_ll = llvm_type(row_t);
        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", row_ll, row_slot_ptr);
        if (!sm) return;
        std::string memcpy_nm = std::format("llvm.memcpy.p0.p0.{}", size_ty_);
        int col = 0;
        for (std::size_t fidx = 0; fidx < sm->fields.size(); ++fidx) {
            const auto& f = sm->fields[fidx];
            if (f.db_column.empty()) continue;
            frontend::TypeId ft = resolve_type(f.type);
            const auto& ftd = tt_.get(ft);
            std::string fp = fresh_reg("sqrf");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, row_ll, row_slot_ptr, fidx);
            if (ftd.kind == frontend::TypeKind::Slice) {
                extern_c_decls_.try_emplace("cfire_ll_sqlite_column_bytes", "declare void @cfire_ll_sqlite_column_bytes(ptr, i32, ptr)");
                extern_c_decls_.try_emplace("cfire_owned_bytes_free", "declare void @cfire_owned_bytes_free(ptr)");
                extern_c_decls_.try_emplace(
                    memcpy_nm,
                    std::format("declare void @{}(ptr noalias writeonly, ptr noalias readonly, {}, i1 immarg)", memcpy_nm, size_ty_));
                frontend::TypeId el = resolve_type(elem_type_of_seq(ft));
                std::string ba = fresh_reg("sqba"), bv = fresh_reg("sqbv"), bp = fresh_reg("sqbbp"), bl = fresh_reg("sqbbl");
                fn_body_ << std::format(
                    "  {} = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr {}\n  call void @cfire_ll_sqlite_column_bytes(ptr {}, i32 {}, ptr {}){}\n",
                    ba, ba, stmt_v, col, ba, dbg);
                fn_body_ << std::format(
                    "  {} = load %cfire.vec, ptr {}\n  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n",
                    bv, ba, bp, bv, bl, bv);
                std::string cnt = bl, nbytes = bl;
                std::size_t esz = 1, eal = 1;
                if (el == frontend::TypeId::Float32()) {
                    esz = 4; eal = 4;
                    cnt = fresh_reg("sqfc");
                    nbytes = fresh_reg("sqfn");
                    fn_body_ << std::format("  {} = udiv {} {}, 4\n  {} = mul {} {}, 4\n", cnt, size_ty_, bl, nbytes, size_ty_, cnt);
                }
                fn_body_ << std::format(
                    "  call void @cfire_ll_vec_init_cap(ptr {}, {} {}, {} {}, {} {}, {} {})\n",
                    fp, size_ty_, esz, size_ty_, eal, size_ty_, cnt, size_ty_, cnt);
                std::string has_n = fresh_reg("sqhn"), has_p = fresh_reg("sqhp"), docp = fresh_reg("sqdc");
                std::string l_cp = fresh_lbl("sqmc.c"), l_d = fresh_lbl("sqmc.d");
                fn_body_ << std::format(
                    "  {} = icmp ugt {} {}, 0\n  {} = icmp ne ptr {}, null\n  {} = and i1 {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                    has_n, size_ty_, nbytes, has_p, bp, docp, has_n, has_p, docp, l_cp, l_d, l_cp);
                std::string dstp = fresh_reg("sqdp");
                fn_body_ << std::format(
                    "  {} = load ptr, ptr {}\n  call void @{}(ptr {}, ptr {}, {} {}, i1 false)\n  br label %{}\n{}:\n  call void @cfire_owned_bytes_free(ptr {})\n",
                    dstp, fp, memcpy_nm, dstp, bp, size_ty_, nbytes, l_d, l_d, ba);
            } else if (ft == frontend::TypeId::Uint64() || ft == frontend::TypeId::Usize() ||
                       ft == frontend::TypeId::Int64() || ft == frontend::TypeId::Isize()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_i64", "declare i64 @cfire_sqlite_column_i64(ptr, i32)");
                std::string v = fresh_reg("sqi64");
                fn_body_ << std::format("  {} = call i64 @cfire_sqlite_column_i64(ptr {}, i32 {}){}\n", v, stmt_v, col, dbg);
                std::string cv = coerce_val(v, frontend::TypeId::Int64(), ft, span);
                fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(ft), cv, fp);
            } else if (ft == frontend::TypeId::Int32() || ft == frontend::TypeId::Int16() ||
                       ft == frontend::TypeId::Int8() || ft == frontend::TypeId::Uint32() ||
                       ft == frontend::TypeId::Uint16() || ft == frontend::TypeId::Uint8() ||
                       ft == frontend::TypeId::Byte()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_i32", "declare i32 @cfire_sqlite_column_i32(ptr, i32)");
                std::string v = fresh_reg("sqi32");
                fn_body_ << std::format("  {} = call i32 @cfire_sqlite_column_i32(ptr {}, i32 {}){}\n", v, stmt_v, col, dbg);
                std::string cv = coerce_val(v, frontend::TypeId::Int32(), ft, span);
                fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(ft), cv, fp);
            } else if (ft == frontend::TypeId::Float64()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_f64", "declare double @cfire_sqlite_column_f64(ptr, i32)");
                std::string v = fresh_reg("sqf64");
                fn_body_ << std::format("  {} = call double @cfire_sqlite_column_f64(ptr {}, i32 {}){}\n  store double {}, ptr {}\n", v, stmt_v, col, dbg, v, fp);
            } else if (ft == frontend::TypeId::Float32()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_f64", "declare double @cfire_sqlite_column_f64(ptr, i32)");
                std::string v = fresh_reg("sqf64d"), vf = fresh_reg("sqf32");
                fn_body_ << std::format("  {} = call double @cfire_sqlite_column_f64(ptr {}, i32 {}){}\n  {} = fptrunc double {} to float\n  store float {}, ptr {}\n", v, stmt_v, col, dbg, vf, v, vf, fp);
            } else if (ft == frontend::TypeId::Bool()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_i32", "declare i32 @cfire_sqlite_column_i32(ptr, i32)");
                std::string v = fresh_reg("sqbi"), vb = fresh_reg("sqbb");
                fn_body_ << std::format("  {} = call i32 @cfire_sqlite_column_i32(ptr {}, i32 {}){}\n  {} = icmp ne i32 {}, 0\n  store i1 {}, ptr {}\n", v, stmt_v, col, dbg, vb, v, vb, fp);
            } else {
                extern_c_decls_.try_emplace("cfire_ll_sqlite_column_str", "declare void @cfire_ll_sqlite_column_str(ptr, i32, ptr)");
                fn_body_ << std::format("  call void @cfire_ll_sqlite_column_str(ptr {}, i32 {}, ptr {}){}\n", stmt_v, col, fp, dbg);
            }
            ++col;
        }
    }

    void emit_sqlite_method_call(
        frontend::TypeId /*rt*/,
        const std::string& m,
        const std::vector<frontend::TypeId>& type_args,
        const ir::MirOperand& recv,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::string conn_a = sqlite_conn_addr(recv, span);
        if (m == "close") {
            extern_c_decls_.try_emplace("cfire_sqlite_close", "declare void @cfire_sqlite_close(ptr)");
            std::string p = fresh_reg("sqcp"), nn = fresh_reg("sqcn");
            std::string l_c = fresh_lbl("sqc.c"), l_d = fresh_lbl("sqc.d");
            fn_body_ << std::format(
                "  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_sqlite_close(ptr {}){}\n  br label %{}\n{}:\n",
                p, conn_a, conn_a, nn, p, nn, l_c, l_d, l_c, p, dbg, l_d, l_d);
            return;
        }
        std::string dbp = fresh_reg("sqdb");
        fn_body_ << std::format("  {} = load ptr, ptr {}\n", dbp, conn_a);
        if (m == "has_cipher_support") {
            extern_c_decls_.try_emplace("cfire_ll_sqlite_has_cipher_support", "declare i8 @cfire_ll_sqlite_has_cipher_support(ptr)");
            std::string v = fresh_reg("sqhc"), b = fresh_reg("sqhcb");
            fn_body_ << std::format("  {} = call i8 @cfire_ll_sqlite_has_cipher_support(ptr {}){}\n  {} = icmp ne i8 {}, 0\n", v, dbp, dbg, b, v);
            if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", b, emit_place_ptr(*dest, span, true));
            return;
        }

        frontend::TypeId dst_t = dest ? place_type(*dest) : frontend::TypeId::Unknown();
        if (!dest || !dst_t.is_valid() || tt_.get(dst_t).kind != frontend::TypeKind::Fallible) {
            record_error(std::format("unsupported sqlite method '{}' in --backend=llvm", m));
            return;
        }
        std::string dp = emit_place_ptr(*dest, span, true);
        std::string rll = llvm_type(dst_t);
        int eidx = fallible_err_idx(dst_t);
        std::string tp = fresh_reg("sqmt"), ep = fresh_reg("sqme");
        fn_body_ << std::format(
            "  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
            rll, dp, tp, rll, dp, ep, rll, dp, eidx);

        if (m == "exec" && !args.empty()) {
            auto [sp, sl] = str_data_and_len(args[0], span);
            if (args.size() == 1) {
                extern_c_decls_.try_emplace(
                    "cfire_ll_sqlite_exec_raw",
                    std::format("declare i32 @cfire_ll_sqlite_exec_raw(ptr, ptr, {}, ptr)", size_ty_));
                std::string st = fresh_reg("sqex"), isok = fresh_reg("sqeo"), ok8 = fresh_reg("sqe8");
                fn_body_ << std::format(
                    "  {} = call i32 @cfire_ll_sqlite_exec_raw(ptr {}, ptr {}, {} {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                    st, dbp, sp, size_ty_, sl, ep, dbg, isok, st, ok8, isok, ok8, tp);
            } else {
                extern_c_decls_.try_emplace(
                    "cfire_ll_sqlite_prepare",
                    std::format("declare i32 @cfire_ll_sqlite_prepare(ptr, ptr, {}, ptr, ptr)", size_ty_));
                extern_c_decls_.try_emplace("cfire_sqlite_step", "declare i32 @cfire_sqlite_step(ptr, ptr, ptr, ptr)");
                extern_c_decls_.try_emplace("cfire_sqlite_finalize", "declare void @cfire_sqlite_finalize(ptr)");
                std::string sa = fresh_reg("sqsa"), ca = fresh_reg("sqca"), pst = fresh_reg("sqps"), pok = fresh_reg("sqpo");
                std::string l_b = fresh_lbl("sqex.b"), l_d = fresh_lbl("sqex.d");
                fn_body_ << std::format(
                    "  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = alloca i32\n  store i32 -1, ptr {}\n  {} = call i32 @cfire_ll_sqlite_prepare(ptr {}, ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                    sa, sa, ca, ca, pst, dbp, sp, size_ty_, sl, sa, ep, dbg, pok, pst, pok, l_b, l_d, l_b);
                std::string sv = fresh_reg("sqsv");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sa);
                emit_sqlite_bind_args(sv, args, 1, span);
                std::string sst = fresh_reg("sqss"), sok = fresh_reg("sqso"), s8 = fresh_reg("sqs8");
                fn_body_ << std::format(
                    "  {} = call i32 @cfire_sqlite_step(ptr {}, ptr {}, ptr {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n  call void @cfire_sqlite_finalize(ptr {})\n  br label %{}\n{}:\n",
                    sst, dbp, sv, ca, ep, sok, sst, s8, sok, s8, tp, sv, l_d, l_d);
            }
            return;
        }
        if (m == "query" && !args.empty()) {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_prepare",
                std::format("declare i32 @cfire_ll_sqlite_prepare(ptr, ptr, {}, ptr, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_sqlite_step", "declare i32 @cfire_sqlite_step(ptr, ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_sqlite_finalize", "declare void @cfire_sqlite_finalize(ptr)");
            frontend::TypeId ok_slice = tt_.unwrap_fallible(dst_t);
            frontend::TypeId row_t = !type_args.empty() ? resolve_type(type_args[0]) : resolve_type(elem_type_of_seq(ok_slice));
            const ir::MirStructMeta* sm = find_struct_meta(row_t);
            auto [rsz, ral] = type_size_align(row_t);
            auto [sp, sl] = str_data_and_len(args[0], span);
            std::string sa = fresh_reg("sqsa"), ra = fresh_reg("sqra"), ca = fresh_reg("sqca"), oka = fresh_reg("sqoka");
            std::string pst = fresh_reg("sqqp"), pok = fresh_reg("sqqo");
            std::string l_b = fresh_lbl("sqq.b"), l_lp = fresh_lbl("sqq.lp"), l_row = fresh_lbl("sqq.row");
            std::string l_err = fresh_lbl("sqq.err"), l_fin = fresh_lbl("sqq.fin"), l_ok = fresh_lbl("sqq.ok");
            std::string l_drop = fresh_lbl("sqq.drp"), l_d = fresh_lbl("sqq.d");
            fn_body_ << std::format(
                "  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr {}\n  {} = alloca i32\n  {} = alloca i1\n  store i1 true, ptr {}\n",
                sa, sa, ra, ra, ca, oka, oka);
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_prepare(ptr {}, ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                pst, dbp, sp, size_ty_, sl, sa, ep, dbg, pok, pst, pok, l_b, l_d, l_b);
            std::string sv = fresh_reg("sqsv");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sa);
            emit_sqlite_bind_args(sv, args, 1, span);
            fn_body_ << std::format("  br label %{}\n{}:\n", l_lp, l_lp);
            std::string sst = fresh_reg("sqqs"), sok = fresh_reg("sqqso");
            fn_body_ << std::format(
                "  store i32 -1, ptr {}\n  {} = call i32 @cfire_sqlite_step(ptr {}, ptr {}, ptr {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n",
                ca, sst, dbp, sv, ca, ep, sok, sst, sok, l_lp + "_ck", l_err);
            std::string cdv = fresh_reg("sqqc"), isrow = fresh_reg("sqqr");
            fn_body_ << std::format(
                "{}:\n  {} = load i32, ptr {}\n  {} = icmp eq i32 {}, 1\n  br i1 {}, label %{}, label %{}\n",
                l_lp + "_ck", cdv, ca, isrow, cdv, isrow, l_row, l_fin);
            fn_body_ << std::format("{}:\n  store i1 false, ptr {}\n  br label %{}\n{}:\n", l_err, oka, l_fin, l_row);
            std::string slot = fresh_reg("sqsl");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_vec_push_slot(ptr {}, {} {}, {} {})\n", slot, ra, size_ty_, rsz, size_ty_, ral);
            emit_sqlite_map_row(row_t, sm, sv, slot, span);
            fn_body_ << std::format("  br label %{}\n{}:\n  call void @cfire_sqlite_finalize(ptr {})\n", l_lp, l_fin, sv);
            std::string okv = fresh_reg("sqqov");
            fn_body_ << std::format("  {} = load i1, ptr {}\n  br i1 {}, label %{}, label %{}\n{}:\n", okv, oka, okv, l_ok, l_drop, l_ok);
            std::string vecv = fresh_reg("sqqv"), okp = fresh_reg("sqqokp");
            fn_body_ << std::format(
                "  {} = load %cfire.vec, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store %cfire.vec {}, ptr {}\n  store i8 1, ptr {}\n  br label %{}\n{}:\n",
                vecv, ra, okp, rll, dp, vecv, okp, tp, l_d, l_drop);
            if (ok_slice.is_valid() && type_needs_drop(ok_slice)) {
                emit_drop_ptr(ra, ok_slice, span);
            }
            fn_body_ << std::format("  br label %{}\n{}:\n", l_d, l_d);
            return;
        }
        if ((m == "query_scalar_i64" || m == "query_scalar_f64" || m == "query_scalar_str") && !args.empty()) {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_prepare",
                std::format("declare i32 @cfire_ll_sqlite_prepare(ptr, ptr, {}, ptr, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_sqlite_step", "declare i32 @cfire_sqlite_step(ptr, ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_sqlite_finalize", "declare void @cfire_sqlite_finalize(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_sqlite_column_is_null", "declare i8 @cfire_ll_sqlite_column_is_null(ptr, i32)");
            auto [sp, sl] = str_data_and_len(args[0], span);
            std::string isnull_db = fresh_reg("sqnd");
            std::string l_cl = fresh_lbl("sqs.cl"), l_go = fresh_lbl("sqs.go"), l_b = fresh_lbl("sqs.b");
            std::string l_st = fresh_lbl("sqs.st"), l_val = fresh_lbl("sqs.v"), l_fin = fresh_lbl("sqs.fin"), l_d = fresh_lbl("sqs.d");
            fn_body_ << std::format("  {} = icmp eq ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n", isnull_db, dbp, isnull_db, l_cl, l_go, l_cl);
            constexpr std::string_view kClosed = "sqlite connection is closed";
            fn_body_ << std::format("  call void @cfire_ll_error_make_code(i32 1, ptr {}, {} {}, ptr {})\n  br label %{}\n{}:\n",
                                    intern_str(kClosed), size_ty_, kClosed.size(), ep, l_d, l_go);
            std::string sa = fresh_reg("sqsa"), ca = fresh_reg("sqca"), pst = fresh_reg("sqsp"), pok = fresh_reg("sqspo");
            fn_body_ << std::format(
                "  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = alloca i32\n  store i32 -1, ptr {}\n  {} = call i32 @cfire_ll_sqlite_prepare(ptr {}, ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                sa, sa, ca, ca, pst, dbp, sp, size_ty_, sl, sa, ep, dbg, pok, pst, pok, l_b, l_d, l_b);
            std::string sv = fresh_reg("sqsv");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sa);
            emit_sqlite_bind_args(sv, args, 1, span);
            std::string sst = fresh_reg("sqss"), sok = fresh_reg("sqso");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_sqlite_step(ptr {}, ptr {}, ptr {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n  store i8 1, ptr {}\n",
                sst, dbp, sv, ca, ep, sok, sst, sok, l_st, l_fin, l_st, tp);
            std::string cdv = fresh_reg("sqsc"), isrow = fresh_reg("sqsr"), cnl = fresh_reg("sqsn"), notnl = fresh_reg("sqsnn"), hasv = fresh_reg("sqsh");
            fn_body_ << std::format(
                "  {} = load i32, ptr {}\n  {} = icmp eq i32 {}, 1\n  {} = call i8 @cfire_ll_sqlite_column_is_null(ptr {}, i32 0)\n  {} = icmp eq i8 {}, 0\n  {} = and i1 {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                cdv, ca, isrow, cdv, cnl, sv, notnl, cnl, hasv, isrow, notnl, hasv, l_val, l_fin, l_val);
            frontend::TypeId opt_t = tt_.unwrap_fallible(dst_t);
            std::string opt_ll = llvm_type(opt_t);
            std::string optp = fresh_reg("sqop"), hvp = fresh_reg("sqhv"), valp = fresh_reg("sqvp");
            fn_body_ << std::format(
                "  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n",
                optp, rll, dp, hvp, opt_ll, optp, hvp, valp, opt_ll, optp);
            if (m == "query_scalar_i64") {
                extern_c_decls_.try_emplace("cfire_sqlite_column_i64", "declare i64 @cfire_sqlite_column_i64(ptr, i32)");
                std::string v = fresh_reg("sqvi");
                fn_body_ << std::format("  {} = call i64 @cfire_sqlite_column_i64(ptr {}, i32 0)\n  store i64 {}, ptr {}\n", v, sv, v, valp);
            } else if (m == "query_scalar_f64") {
                extern_c_decls_.try_emplace("cfire_sqlite_column_f64", "declare double @cfire_sqlite_column_f64(ptr, i32)");
                std::string v = fresh_reg("sqvf");
                fn_body_ << std::format("  {} = call double @cfire_sqlite_column_f64(ptr {}, i32 0)\n  store double {}, ptr {}\n", v, sv, v, valp);
            } else {
                extern_c_decls_.try_emplace("cfire_ll_sqlite_column_text_len", "declare void @cfire_ll_sqlite_column_text_len(ptr, i32, ptr)");
                fn_body_ << std::format("  call void @cfire_ll_sqlite_column_text_len(ptr {}, i32 0, ptr {})\n", sv, valp);
            }
            fn_body_ << std::format("  br label %{}\n{}:\n  call void @cfire_sqlite_finalize(ptr {})\n  br label %{}\n{}:\n", l_fin, l_fin, sv, l_d, l_d);
            return;
        }
        if (m == "user_version") {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_prepare",
                std::format("declare i32 @cfire_ll_sqlite_prepare(ptr, ptr, {}, ptr, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_sqlite_step", "declare i32 @cfire_sqlite_step(ptr, ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_sqlite_finalize", "declare void @cfire_sqlite_finalize(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_sqlite_column_is_null", "declare i8 @cfire_ll_sqlite_column_is_null(ptr, i32)");
            extern_c_decls_.try_emplace("cfire_sqlite_column_i64", "declare i64 @cfire_sqlite_column_i64(ptr, i32)");
            constexpr std::string_view kClosed = "sqlite connection is closed";
            constexpr std::string_view kPragma = "PRAGMA user_version;";
            std::string isnull_db = fresh_reg("sqund");
            std::string l_cl = fresh_lbl("squ.cl"), l_go = fresh_lbl("squ.go"), l_b = fresh_lbl("squ.b");
            std::string l_st = fresh_lbl("squ.st"), l_val = fresh_lbl("squ.v"), l_fin = fresh_lbl("squ.fin"), l_d = fresh_lbl("squ.d");
            fn_body_ << std::format("  {} = icmp eq ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_error_make_code(i32 1, ptr {}, {} {}, ptr {})\n  br label %{}\n{}:\n",
                                    isnull_db, dbp, isnull_db, l_cl, l_go, l_cl, intern_str(kClosed), size_ty_, kClosed.size(), ep, l_d, l_go);
            std::string sa = fresh_reg("sqsa"), ca = fresh_reg("sqca"), pst = fresh_reg("sqsp"), pok = fresh_reg("sqspo");
            fn_body_ << std::format(
                "  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = alloca i32\n  store i32 -1, ptr {}\n  {} = call i32 @cfire_ll_sqlite_prepare(ptr {}, ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                sa, sa, ca, ca, pst, dbp, intern_str(kPragma), size_ty_, kPragma.size(), sa, ep, dbg, pok, pst, pok, l_b, l_d, l_b);
            std::string sv = fresh_reg("sqsv"), sst = fresh_reg("sqss"), sok = fresh_reg("sqso");
            fn_body_ << std::format(
                "  {} = load ptr, ptr {}\n  {} = call i32 @cfire_sqlite_step(ptr {}, ptr {}, ptr {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n  store i8 1, ptr {}\n",
                sv, sa, sst, dbp, sv, ca, ep, sok, sst, sok, l_st, l_fin, l_st, tp);
            std::string cdv = fresh_reg("sqsc"), isrow = fresh_reg("sqsr"), cnl = fresh_reg("sqsn"), notnl = fresh_reg("sqsnn"), hasv = fresh_reg("sqsh");
            fn_body_ << std::format(
                "  {} = load i32, ptr {}\n  {} = icmp eq i32 {}, 1\n  {} = call i8 @cfire_ll_sqlite_column_is_null(ptr {}, i32 0)\n  {} = icmp eq i8 {}, 0\n  {} = and i1 {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                cdv, ca, isrow, cdv, cnl, sv, notnl, cnl, hasv, isrow, notnl, hasv, l_val, l_fin, l_val);
            std::string v = fresh_reg("squv"), okp = fresh_reg("squokp");
            fn_body_ << std::format(
                "  {} = call i64 @cfire_sqlite_column_i64(ptr {}, i32 0)\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store i64 {}, ptr {}\n  br label %{}\n{}:\n  call void @cfire_sqlite_finalize(ptr {})\n  br label %{}\n{}:\n",
                v, sv, okp, rll, dp, v, okp, l_fin, l_fin, sv, l_d, l_d);
            return;
        }
        if (m == "set_user_version" && !args.empty()) {
            extern_c_decls_.try_emplace("cfire_ll_sqlite_set_user_version", "declare i32 @cfire_ll_sqlite_set_user_version(ptr, i64, ptr)");
            std::string vv = coerce_val(emit_operand(args[0], operand_type(args[0]), span), operand_type(args[0]), frontend::TypeId::Int64(), span);
            std::string st = fresh_reg("sqsu"), isok = fresh_reg("sqsuo"), ok8 = fresh_reg("sqsu8");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_set_user_version(ptr {}, i64 {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                st, dbp, vv, ep, dbg, isok, st, ok8, isok, ok8, tp);
            return;
        }
        if (m == "load_extension" && !args.empty()) {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_load_extension",
                std::format("declare i32 @cfire_ll_sqlite_load_extension(ptr, ptr, {}, ptr, {}, ptr)", size_ty_, size_ty_));
            auto [pp, pl] = str_data_and_len(args[0], span);
            auto [epp, epl] = (args.size() > 1) ? str_data_and_len(args[1], span) : std::pair<std::string, std::string>{intern_str(""), "0"};
            std::string st = fresh_reg("sqle"), isok = fresh_reg("sqleo"), ok8 = fresh_reg("sqle8");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_load_extension(ptr {}, ptr {}, {} {}, ptr {}, {} {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                st, dbp, pp, size_ty_, pl, epp, size_ty_, epl, ep, dbg, isok, st, ok8, isok, ok8, tp);
            return;
        }
        if ((m == "apply_key" || m == "rekey") && !args.empty()) {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_apply_key",
                std::format("declare i32 @cfire_ll_sqlite_apply_key(ptr, ptr, {}, i8, i8, ptr)", size_ty_));
            auto [kp, kl, is_hex] = sqlite_key_bytes(args[0], span);
            int is_rekey = (m == "rekey") ? 1 : 0;
            std::string st = fresh_reg("sqak"), isok = fresh_reg("sqako"), ok8 = fresh_reg("sqak8");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_apply_key(ptr {}, ptr {}, {} {}, i8 {}, i8 {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                st, dbp, kp, size_ty_, kl, is_hex, is_rekey, ep, dbg, isok, st, ok8, isok, ok8, tp);
            return;
        }
        record_error(std::format("unsupported sqlite method '{}' in --backend=llvm", m));
    }

    void emit_sqlite_tx(
        const ir::MirCallBuiltin& cb,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        if (!dest || !cb.receiver) {
            record_error("sqlite transaction missing destination or receiver in --backend=llvm");
            return;
        }
        extern_c_decls_.try_emplace(
            "cfire_ll_sqlite_exec_raw",
            std::format("declare i32 @cfire_ll_sqlite_exec_raw(ptr, ptr, {}, ptr)", size_ty_));
        frontend::TypeId dst_t = place_type(*dest);
        frontend::TypeId ok_t = tt_.unwrap_fallible(dst_t);
        const bool is_void_ok = !ok_t.is_valid() || tt_.get(ok_t).kind == frontend::TypeKind::Void;
        int eidx = is_void_ok ? 1 : 2;
        std::string dp = emit_place_ptr(*dest, span, true);
        std::string rll = llvm_type(dst_t);
        std::string ep = fresh_reg("txe");
        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", rll, dp, ep, rll, dp, eidx);
        std::string conn_a = sqlite_conn_addr(*cb.receiver, span);
        std::string dbp = fresh_reg("txdb");
        fn_body_ << std::format("  {} = load ptr, ptr {}\n", dbp, conn_a);
        constexpr std::string_view kBegin = "BEGIN IMMEDIATE";
        constexpr std::string_view kRollback = "ROLLBACK";
        constexpr std::string_view kCommit = "COMMIT";
        std::string bst = fresh_reg("txbs"), bok = fresh_reg("txbo");
        std::string l_in = fresh_lbl("tx.in"), l_rb = fresh_lbl("tx.rb"), l_cm = fresh_lbl("tx.cm");
        std::string l_cok = fresh_lbl("tx.cok"), l_cerr = fresh_lbl("tx.cerr"), l_d = fresh_lbl("tx.d");
        fn_body_ << std::format(
            "  {} = call i32 @cfire_ll_sqlite_exec_raw(ptr {}, ptr {}, {} {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
            bst, dbp, intern_str(kBegin), size_ty_, kBegin.size(), ep, dbg, bok, bst, bok, l_in, l_d, l_in);
        std::string cl_val = fresh_reg("txcl"), fn_p = fresh_reg("txfn"), ctx_p = fresh_reg("txctx");
        if (cb.closure_arg) {
            fn_body_ << std::format("  {} = load %cfire.closure, ptr {}\n", cl_val, cur_locals_.at(*cb.closure_arg).alloca_name);
        } else {
            fn_body_ << std::format("  {} = insertvalue %cfire.closure zeroinitializer, ptr null, 0\n", cl_val);
        }
        fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 0\n  {} = extractvalue %cfire.closure {}, 1\n", fn_p, cl_val, ctx_p, cl_val);
        std::string in_r = fresh_reg("txir"), in_ok = fresh_reg("txio"), in_fail = fresh_reg("txif");
        fn_body_ << std::format(
            "  {} = call {} {}(ptr {}, ptr {}){}\n  {} = extractvalue {} {}, 0\n  {} = icmp eq i8 {}, 0\n  br i1 {}, label %{}, label %{}\n",
            in_r, rll, fn_p, ctx_p, conn_a, dbg, in_ok, rll, in_r, in_fail, in_ok, in_fail, l_rb, l_cm);
        std::string rbe = fresh_reg("txrbe"), in_err = fresh_reg("txie");
        fn_body_ << std::format(
            "{}:\n  {} = alloca %cfire.error\n  store %cfire.error zeroinitializer, ptr {}\n  call i32 @cfire_ll_sqlite_exec_raw(ptr {}, ptr {}, {} {}, ptr {})\n  call void @cfire_ll_error_free(ptr {})\n  {} = extractvalue {} {}, {}\n  store %cfire.error {}, ptr {}\n  br label %{}\n",
            l_rb, rbe, rbe, dbp, intern_str(kRollback), size_ty_, kRollback.size(), rbe, rbe, in_err, rll, in_r, eidx, in_err, ep, l_d);
        std::string cst = fresh_reg("txcs"), cok = fresh_reg("txco");
        fn_body_ << std::format(
            "{}:\n  {} = call i32 @cfire_ll_sqlite_exec_raw(ptr {}, ptr {}, {} {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n",
            l_cm, cst, dbp, intern_str(kCommit), size_ty_, kCommit.size(), ep, cok, cst, cok, l_cok, l_cerr);
        fn_body_ << std::format("{}:\n  store {} {}, ptr {}\n  br label %{}\n{}:\n", l_cok, rll, in_r, dp, l_d, l_cerr);
        if (!is_void_ok && type_needs_drop(ok_t)) {
            std::string tmp_a = fresh_reg("txdrop"), ok_p = fresh_reg("txokp");
            fn_body_ << std::format(
                "  {} = alloca {}\n  store {} {}, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n",
                tmp_a, rll, rll, in_r, tmp_a, ok_p, rll, tmp_a);
            emit_drop_ptr(ok_p, ok_t, span);
        }
        fn_body_ << std::format("  br label %{}\n{}:\n", l_d, l_d);
    }

    // -----------------------------------------------------------------------
    // Drop Glue
    // -----------------------------------------------------------------------

    void emit_drop_ptr(const std::string& ptr, frontend::TypeId t, const ir::IrSpan& span) {
        t = resolve_type(t);
        if (!type_needs_drop(t)) return;
        std::string dbg = dbg_suffix(span);
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Str) {
            fn_body_ << std::format("  call void @cfire_ll_str_free(ptr {}){}\n", ptr, dbg);
            return;
        }
        if (td.kind == frontend::TypeKind::Error) {
            fn_body_ << std::format("  call void @cfire_ll_error_free(ptr {}){}\n", ptr, dbg);
            return;
        }
        if (is_async_task_type(t)) {
            std::string tp = fresh_reg("tkdp");
            std::string nn = fresh_reg("tkdn");
            std::string l_r = fresh_lbl("tkd.r");
            std::string l_d = fresh_lbl("tkd.d");
            extern_c_decls_.try_emplace("cfire_async_task_release", "declare void @cfire_async_task_release(ptr)");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_async_task_release(ptr {}){}\n  br label %{}\n{}:\n",
                                    tp, ptr, ptr, nn, tp, nn, l_r, l_d, l_r, tp, dbg, l_d, l_d);
            return;
        }
        if (is_sync_handle_type(t)) {
            std::string p = fresh_reg("sydp"), nn = fresh_reg("sydn");
            std::string l_r = fresh_lbl("syd.r"), l_d = fresh_lbl("syd.d");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                    p, ptr, ptr, nn, p, nn, l_r, l_d, l_r);
            if (is_sync_channel_type(t)) {
                extern_c_decls_.try_emplace("cfire_chan_release", "declare void @cfire_chan_release(ptr)");
                fn_body_ << std::format("  call void @cfire_chan_release(ptr {}){}\n", p, dbg);
            } else if (is_sync_mutex_type(t)) {
                if (sync_generic_arg(t).is_void()) {
                    extern_c_decls_.try_emplace("cfire_mutex_release", "declare void @cfire_mutex_release(ptr)");
                    fn_body_ << std::format("  call void @cfire_mutex_release(ptr {}){}\n", p, dbg);
                } else {
                    extern_c_decls_.try_emplace("cfire_mutex_box_release", "declare void @cfire_mutex_box_release(ptr)");
                    fn_body_ << std::format("  call void @cfire_mutex_box_release(ptr {}){}\n", p, dbg);
                }
            } else if (is_sync_mutex_guard_type(t)) {
                extern_c_decls_.try_emplace("cfire_mutex_box_unlock", "declare void @cfire_mutex_box_unlock(ptr)");
                extern_c_decls_.try_emplace("cfire_mutex_box_release", "declare void @cfire_mutex_box_release(ptr)");
                fn_body_ << std::format("  call void @cfire_mutex_box_unlock(ptr {})\n  call void @cfire_mutex_box_release(ptr {}){}\n", p, p, dbg);
            } else if (is_sync_atomic_type(t)) {
                extern_c_decls_.try_emplace("cfire_atomic_release", "declare void @cfire_atomic_release(ptr)");
                fn_body_ << std::format("  call void @cfire_atomic_release(ptr {}){}\n", p, dbg);
            } else if (is_opaque_sync_context_type(t)) {
                extern_c_decls_.try_emplace("cfire_ctx_release", "declare void @cfire_ctx_release(ptr)");
                fn_body_ << std::format("  call void @cfire_ctx_release(ptr {}){}\n", p, dbg);
            }
            fn_body_ << std::format("  br label %{}\n{}:\n", l_d, l_d);
            return;
        }
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_release", "declare void @cfire_ll_json_release(ptr)");
            fn_body_ << std::format("  call void @cfire_ll_json_release(ptr {}){}\n", ptr, dbg);
            return;
        }
        if (is_sqlite_conn_type(t)) {
            extern_c_decls_.try_emplace("cfire_sqlite_close", "declare void @cfire_sqlite_close(ptr)");
            std::string p = fresh_reg("sqdp"), nn = fresh_reg("sqdn");
            std::string l_c = fresh_lbl("sqd.c"), l_d = fresh_lbl("sqd.d");
            fn_body_ << std::format(
                "  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_sqlite_close(ptr {}){}\n  br label %{}\n{}:\n",
                p, ptr, ptr, nn, p, nn, l_c, l_d, l_c, p, dbg, l_d, l_d);
            return;
        }
        if (is_col_container_type(t)) {
            std::string p = fresh_reg("cldp"), nn = fresh_reg("cldn");
            std::string l_r = fresh_lbl("cld2.r"), l_d = fresh_lbl("cld2.d");
            std::string fn_nm = is_col_set_type(t) ? "cfire_col_set_free"
                : is_col_map_type(t) ? "cfire_col_map_free"
                : is_col_sorted_set_type(t) ? "cfire_col_sorted_set_free"
                : is_col_sorted_map_type(t) ? "cfire_col_sorted_map_free"
                : (is_col_pq_type(t) || is_col_minq_type(t)) ? "cfire_col_pq_free"
                : "cfire_col_deque_free";
            extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr)", fn_nm));
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @{}(ptr {}){}\n  br label %{}\n{}:\n",
                                    p, ptr, ptr, nn, p, nn, l_r, l_d, l_r, fn_nm, p, dbg, l_d, l_d);
            return;
        }
        if (td.kind == frontend::TypeKind::Function) {
            std::string cv = fresh_reg("cldv");
            std::string ctx = fresh_reg("cldctx");
            std::string drp = fresh_reg("clddrp");
            std::string hd = fresh_reg("cldhd");
            std::string l_c = fresh_lbl("cld.c");
            std::string l_d = fresh_lbl("cld.d");
            fn_body_ << std::format("  {} = load %cfire.closure, ptr {}{}\n", cv, ptr, dbg);
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n", ctx, cv);
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 2\n", drp, cv);
            fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", ptr);
            fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void {}(ptr {})\n  br label %{}\n{}:\n",
                                    hd, drp, hd, l_c, l_d, l_c, drp, ctx, l_d, l_d);
            return;
        }
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = elem_type_of_seq(t);
            auto [esz, ea] = type_size_align(el_t);
            if (!type_needs_drop(el_t)) {
                fn_body_ << std::format("  call void @cfire_ll_vec_free(ptr {}, {} {}, {} {}){}\n",
                                        ptr, size_ty_, esz, size_ty_, ea, dbg);
                return;
            }
        }
        std::string hname = ensure_drop_helper(t);
        fn_body_ << std::format("  call void {}(ptr {}){}\n", hname, ptr, dbg);
    }

    auto ensure_drop_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (auto it = drop_helper_cache_.find(t.index); it != drop_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_drop_t{}", t.index);
        drop_helper_cache_[t.index] = h;
        pending_drop_types_.emplace_back(t, h);
        return h;
    }

    void emit_composite_drop_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_;
        auto saved_lbl = next_lbl_;
        auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = elem_type_of_seq(t);
            auto [esz, ea] = type_size_align(el_t);
            std::string el_ll = llvm_type(el_t);
            std::string p0 = fresh_reg("dp0");
            std::string p1 = fresh_reg("dp1");
            std::string p2 = fresh_reg("dp2");
            std::string cap = fresh_reg("dcap");
            std::string is_own = fresh_reg("down");
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 2\n  {} = load {}, ptr {}\n  {} = icmp ugt {} {}, 0\n  br i1 {}, label %d.own, label %d.done\nd.own:\n",
                                    p2, cap, size_ty_, p2, is_own, size_ty_, cap, is_own);
            std::string base = fresh_reg("db");
            std::string len = fresh_reg("dl");
            std::string idx_a = fresh_reg("di");
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 0\n  {} = load ptr, ptr {}\n", p0, base, p0);
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 1\n  {} = load {}, ptr {}\n", p1, len, size_ty_, p1);
            fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  br label %d.hdr\nd.hdr:\n", idx_a, size_ty_, size_ty_, idx_a);
            std::string ci = fresh_reg("ci");
            std::string cond = fresh_reg("cc");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %d.body, label %d.free\nd.body:\n",
                                    ci, size_ty_, idx_a, cond, size_ty_, ci, len, cond);
            std::string ep = fresh_reg("ep");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n", ep, el_ll, base, size_ty_, ci);
            emit_drop_ptr(ep, el_t, {});
            std::string nx = fresh_reg("nx");
            fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %d.hdr\nd.free:\n",
                                    nx, size_ty_, ci, size_ty_, nx, idx_a);
            fn_body_ << std::format("  call void @cfire_ll_vec_free(ptr %val, {} {}, {} {})\n  br label %d.done\nd.done:\n",
                                    size_ty_, esz, size_ty_, ea);
        } else if (td.kind == frontend::TypeKind::Own) {
            frontend::TypeId inner = resolve_type(td.elem_type);
            auto [isz, ia] = type_size_align(inner);
            std::string p = fresh_reg("op");
            std::string nn = fresh_reg("nn");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %d.nn, label %d.done\nd.nn:\n", p, nn, p, nn);
            emit_drop_ptr(p, inner, {});
            fn_body_ << std::format("  call void @cfire_ll_free(ptr {}, {} {}, {} {})\n  store ptr null, ptr %val\n  br label %d.done\nd.done:\n", p, size_ty_, isz, size_ty_, ia);
        } else if (td.kind == frontend::TypeKind::Shared) {
            frontend::TypeId inner = resolve_type(td.elem_type);
            std::string box_ll = shared_box_ll_type(inner);
            auto [bsz, ba] = shared_box_size_align(inner);
            std::string p = fresh_reg("sp");
            std::string nn = fresh_reg("snn");
            std::string rel = fresh_reg("srel");
            std::string dead = fresh_reg("sdead");
            std::string vp = fresh_reg("svp");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  store ptr null, ptr %val\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %d.chk, label %d.done\nd.chk:\n", p, nn, p, nn);
            fn_body_ << std::format("  {} = call i8 @cfire_ll_arc_release(ptr {})\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %d.free, label %d.done\nd.free:\n", rel, p, dead, rel, dead);
            if (type_needs_drop(inner)) {
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", vp, box_ll, p);
                emit_drop_ptr(vp, inner, {});
            }
            fn_body_ << std::format("  call void @cfire_ll_free(ptr {}, {} {}, {} {})\n  br label %d.done\nd.done:\n", p, size_ty_, bsz, size_ty_, ba);
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId et = resolve_type(td.elem_type);
            if (type_needs_drop(et)) {
                std::string p0 = fresh_reg("p0");
                std::string h = fresh_reg("oh");
                std::string c = fresh_reg("oc");
                std::string p1 = fresh_reg("p1");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %d.s, label %d.done\nd.s:\n",
                                        p0, ll, h, p0, c, h, c);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n", p1, ll);
                emit_drop_ptr(p1, et, {});
                fn_body_ << "  br label %d.done\nd.done:\n";
            }
        } else if (td.kind == frontend::TypeKind::Fallible) {
            std::string p0 = fresh_reg("p0");
            std::string h = fresh_reg("fh");
            std::string c = fresh_reg("fc");
            bool has_val = td.elem_type.is_valid() && tt_.get(td.elem_type).kind != frontend::TypeKind::Void;
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %d.ok, label %d.err\nd.ok:\n",
                                    p0, ll, h, p0, c, h, c);
            if (has_val && type_needs_drop(td.elem_type)) {
                std::string p1 = fresh_reg("p1");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n", p1, ll);
                emit_drop_ptr(p1, td.elem_type, {});
            }
            std::string pe = fresh_reg("pe");
            fn_body_ << std::format("  br label %d.done\nd.err:\n  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n  call void @cfire_ll_error_free(ptr {})\n  br label %d.done\nd.done:\n",
                                    pe, ll, has_val ? 2 : 1, pe);
        } else if (const auto* em = find_enum_meta(t); em && em->is_tagged_union) {
            std::string tp = fresh_reg("tp");
            std::string dv = fresh_reg("dv");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i32, ptr {}\n  switch i32 {}, label %d.done [\n", tp, ll, dv, tp, dv);
            for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                fn_body_ << std::format("    i32 {}, label %d.v{}\n", em->variants[i].discriminant, i);
            }
            fn_body_ << "  ]\n";
            for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                fn_body_ << std::format("d.v{}:\n", i);
                auto pts = concrete_variant_payloads(*em, t, i);
                std::string pay_ptr = fresh_reg("ep");
                bool any_d = false;
                for (auto pt : pts) if (type_needs_drop(pt)) any_d = true;
                if (any_d) {
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n", pay_ptr, ll);
                    std::string pay_ll = variant_payload_ll_type(*em, t, i);
                    for (std::size_t pi = 0; pi < pts.size(); ++pi) {
                        if (!type_needs_drop(pts[pi])) continue;
                        std::string fp = fresh_reg("epf");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, pay_ll, pay_ptr, pi);
                        emit_drop_ptr(fp, pts[pi], {});
                    }
                }
                fn_body_ << "  br label %d.done\n";
            }
            fn_body_ << "d.done:\n";
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (!type_needs_drop(td.param_types[i])) continue;
                std::string fp = fresh_reg("tf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n", fp, ll, i);
                emit_drop_ptr(fp, td.param_types[i], {});
            }
        } else if (const auto* sm = find_struct_meta(t); sm != nullptr) {
            if (sm->has_drop) {
                std::string stripped = frontend::CheckedFile::strip_pkg_mangle(sm->name);
                for (const auto& fn : mir_.functions) {
                    if (fn.debug_name != "drop" || !fn.receiver_local) continue;
                    if (*fn.receiver_local >= fn.locals.size()) continue;
                    const auto& rd = tt_.get(fn.locals[*fn.receiver_local].type);
                    std::string rname = (rd.kind == frontend::TypeKind::GenericInst) ? rd.base_name : rd.name;
                    if (rname == sm->name || frontend::CheckedFile::strip_pkg_mangle(rname) == stripped) {
                        fn_body_ << std::format("  call void {}(ptr %val)\n", fn_ir_name(fn.sym));
                        break;
                    }
                }
            }
            const auto& fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                if (!type_needs_drop(fs[i].second)) continue;
                std::string fp = fresh_reg("sf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n", fp, ll, i);
                emit_drop_ptr(fp, fs[i].second, {});
            }
        }

        body_ss_ << std::format("define internal void {}(ptr %val) {{\nentry:\n", hname);
        body_ss_ << fn_body_.str();
        body_ss_ << "  ret void\n}\n\n";

        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg;
        next_lbl_ = saved_lbl;
        current_sp_id_ = saved_sp;
    }

    auto ensure_clone_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (auto it = clone_helper_cache_.find(t.index); it != clone_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_clone_t{}", t.index);
        clone_helper_cache_[t.index] = h;
        pending_clone_types_.emplace_back(t, h);
        return h;
    }

    void emit_clone_ptr(const std::string& src, const std::string& dst, frontend::TypeId t) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        if (!type_needs_drop(t)) {
            std::string v = fresh_reg("cpv");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  store {} {}, ptr {}\n", v, ll, src, ll, v, dst);
            return;
        }
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Str) {
            fn_body_ << std::format("  call void @cfire_ll_str_clone(ptr {}, ptr {})\n", src, dst);
            return;
        }
        if (td.kind == frontend::TypeKind::Error) {
            fn_body_ << std::format("  call void @cfire_ll_error_clone(ptr {}, ptr {})\n", src, dst);
            return;
        }
        if (td.kind == frontend::TypeKind::Function) {
            std::string cv = fresh_reg("ccv"), ctx = fresh_reg("cctx"), drp = fresh_reg("cdrp"), hd = fresh_reg("chd");
            std::string l_r = fresh_lbl("ccl.r"), l_d = fresh_lbl("ccl.d");
            fn_body_ << std::format("  {} = load %cfire.closure, ptr {}\n  store %cfire.closure {}, ptr {}\n", cv, src, cv, dst);
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n  {} = extractvalue %cfire.closure {}, 2\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_arc_retain(ptr {})\n  br label %{}\n{}:\n",
                                    ctx, cv, drp, cv, hd, drp, hd, l_r, l_d, l_r, ctx, l_d, l_d);
            return;
        }
        if (is_async_task_type(t)) {
            std::string p = fresh_reg("ctp"), nn = fresh_reg("ctn"), l_r = fresh_lbl("ctk.r"), l_d = fresh_lbl("ctk.d");
            extern_c_decls_.try_emplace("cfire_async_task_retain", "declare void @cfire_async_task_retain(ptr)");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr {}, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_async_task_retain(ptr {})\n  br label %{}\n{}:\n",
                                    p, src, p, dst, nn, p, nn, l_r, l_d, l_r, p, l_d, l_d);
            return;
        }
        if (td.kind == frontend::TypeKind::Own || is_move_only_or_own_type(t)) {
            if (is_sync_mutex_guard_type(t)) {
                fn_body_ << std::format("  store ptr null, ptr {}\n", dst);
            } else {
                std::string v = fresh_reg("opv");
                fn_body_ << std::format("  {} = load {}, ptr {}\n  store {} {}, ptr {}\n", v, ll, src, ll, v, dst);
            }
            return;
        }
        if (is_handle_with_clone_ret(t)) {
            std::string v = fresh_reg("cjv");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n", v, src);
            std::string cl = emit_col_or_json_clone_val(v, t);
            fn_body_ << std::format("  store ptr {}, ptr {}\n", cl, dst);
            return;
        }
        if (td.kind == frontend::TypeKind::Shared || is_sync_handle_type(t)) {
            if (is_sync_mutex_guard_type(t)) {
                fn_body_ << std::format("  store ptr null, ptr {}\n", dst);
            } else {
                std::string v = fresh_reg("hcv");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr {}, ptr {}\n", v, src, v, dst);
                emit_retain_handle_val(v, t);
            }
            return;
        }
        std::string h = ensure_clone_helper(t);
        fn_body_ << std::format("  call void {}(ptr {}, ptr {})\n", h, src, dst);
    }

    void emit_composite_clone_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_;
        auto saved_lbl = next_lbl_;
        auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = elem_type_of_seq(t);
            auto [esz, ea] = type_size_align(el_t);
            std::string el_ll = llvm_type(el_t);
            if (!type_needs_drop(el_t)) {
                fn_body_ << std::format("  call void @cfire_ll_vec_clone_raw(ptr %src, {} {}, {} {}, ptr %dst)\n", size_ty_, esz, size_ty_, ea);
            } else {
                std::string p0 = fresh_reg("sp0"), p1 = fresh_reg("sp1"), db = fresh_reg("sb"), len = fresh_reg("sl");
                std::string d0 = fresh_reg("dp0"), dbase = fresh_reg("db"), ia = fresh_reg("ci");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %src, i32 0, i32 0\n  {} = load ptr, ptr {}\n", p0, db, p0);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %src, i32 0, i32 1\n  {} = load {}, ptr {}\n", p1, len, size_ty_, p1);
                fn_body_ << std::format("  call void @cfire_ll_vec_init_cap(ptr %dst, {} {}, {} {}, {} {}, {} {})\n", size_ty_, esz, size_ty_, ea, size_ty_, len, size_ty_, len);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %dst, i32 0, i32 0\n  {} = load ptr, ptr {}\n", d0, dbase, d0);
                fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  br label %c.hdr\nc.hdr:\n", ia, size_ty_, size_ty_, ia);
                std::string ci = fresh_reg("i"), cond = fresh_reg("cc");
                fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %c.body, label %c.done\nc.body:\n", ci, size_ty_, ia, cond, size_ty_, ci, len, cond);
                std::string sep = fresh_reg("se"), dep = fresh_reg("de");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = getelementptr inbounds {}, ptr {}, {} {}\n", sep, el_ll, db, size_ty_, ci, dep, el_ll, dbase, size_ty_, ci);
                emit_clone_ptr(sep, dep, el_t);
                std::string nx = fresh_reg("nx");
                fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %c.hdr\nc.done:\n", nx, size_ty_, ci, size_ty_, nx, ia);
            }
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId et = resolve_type(td.elem_type);
            std::string p0 = fresh_reg("p0"), h = fresh_reg("oh"), c = fresh_reg("oc"), sp1 = fresh_reg("sp1"), dp1 = fresh_reg("dp1"), d0 = fresh_reg("d0");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %c.s, label %c.n\nc.s:\n",
                                    p0, ll, h, p0, c, h, c);
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 0\n  store i8 1, ptr {}\n", d0, ll, d0);
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 1\n", sp1, ll, dp1, ll);
            emit_clone_ptr(sp1, dp1, et);
            fn_body_ << std::format("  br label %c.done\nc.n:\n  store {} zeroinitializer, ptr %dst\n  br label %c.done\nc.done:\n", ll);
        } else if (td.kind == frontend::TypeKind::Fallible) {
            bool has_val = td.elem_type.is_valid() && tt_.get(td.elem_type).kind != frontend::TypeKind::Void;
            std::string p0 = fresh_reg("p0"), h = fresh_reg("fh"), c = fresh_reg("fc"), d0 = fresh_reg("d0");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %c.ok, label %c.err\nc.ok:\n",
                                    p0, ll, h, p0, c, h, c);
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 0\n  store i8 1, ptr {}\n", d0, ll, d0);
            if (has_val) {
                std::string sp1 = fresh_reg("sp1"), dp1 = fresh_reg("dp1");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 1\n", sp1, ll, dp1, ll);
                emit_clone_ptr(sp1, dp1, td.elem_type);
            }
            std::string spe = fresh_reg("spe"), dpe = fresh_reg("dpe");
            fn_body_ << std::format("  br label %c.done\nc.err:\n  store {} zeroinitializer, ptr %dst\n  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 {}\n  call void @cfire_ll_error_clone(ptr {}, ptr {})\n  br label %c.done\nc.done:\n",
                                    ll, spe, ll, has_val ? 2 : 1, dpe, ll, has_val ? 2 : 1, spe, dpe);
        } else if (const auto* em = find_enum_meta(t); em && em->is_tagged_union) {
            std::string tp = fresh_reg("tp"), dv = fresh_reg("dv"), dtp = fresh_reg("dtp");
            fn_body_ << std::format("  store {} zeroinitializer, ptr %dst\n  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 0\n  {} = load i32, ptr {}\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 0\n  store i32 {}, ptr {}\n  switch i32 {}, label %c.done [\n",
                                    ll, tp, ll, dv, tp, dtp, ll, dv, dtp, dv);
            for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                fn_body_ << std::format("    i32 {}, label %c.v{}\n", em->variants[i].discriminant, i);
            }
            fn_body_ << "  ]\n";
            for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                fn_body_ << std::format("c.v{}:\n", i);
                auto pts = concrete_variant_payloads(*em, t, i);
                if (!pts.empty()) {
                    std::string sp = fresh_reg("esp"), dp = fresh_reg("edp");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 1\n", sp, ll, dp, ll);
                    std::string pay_ll = variant_payload_ll_type(*em, t, i);
                    for (std::size_t pi = 0; pi < pts.size(); ++pi) {
                        std::string sf = fresh_reg("esf"), df = fresh_reg("edf");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", sf, pay_ll, sp, pi, df, pay_ll, dp, pi);
                        emit_clone_ptr(sf, df, pts[pi]);
                    }
                }
                fn_body_ << "  br label %c.done\n";
            }
            fn_body_ << "c.done:\n";
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string sf = fresh_reg("tsf"), df = fresh_reg("tdf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 {}\n", sf, ll, i, df, ll, i);
                emit_clone_ptr(sf, df, td.param_types[i]);
            }
        } else if (find_struct_meta(t) != nullptr) {
            const auto& fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                std::string sf = fresh_reg("ssf"), df = fresh_reg("sdf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 {}\n", sf, ll, i, df, ll, i);
                emit_clone_ptr(sf, df, fs[i].second);
            }
        } else {
            std::string v = fresh_reg("fbv");
            fn_body_ << std::format("  {} = load {}, ptr %src\n  store {} {}, ptr %dst\n", v, ll, ll, v);
        }

        body_ss_ << std::format("define internal void {}(ptr %src, ptr %dst) {{\nentry:\n", hname);
        body_ss_ << fn_body_.str();
        body_ss_ << "  ret void\n}\n\n";

        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg;
        next_lbl_ = saved_lbl;
        current_sp_id_ = saved_sp;
    }
};

} // namespace llvm_detail

[[nodiscard]] CFIRE_LLVM_INLINE auto check_llvm_eligibility(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan,
    bool collect_all
) -> LlvmEligibility {
    llvm_detail::LlvmEligibilityChecker checker(hir, mir, plan, collect_all);
    return checker.run();
}

[[nodiscard]] CFIRE_LLVM_INLINE auto emit_llvm_ir(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<std::string, std::string> {
    llvm_detail::LlvmEmitter emitter(hir, mir, plan);
    return emitter.emit();
}

} // namespace cfire::codegen
