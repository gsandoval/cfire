#pragma once
// src/codegen/mir_type_queries.hpp — Shared MIR type predicates & JSON Schema builder
// used by both C11 (`c11_emitter_impl.hpp`) and LLVM IR (`llvm_emitter_impl.hpp`) emitters.

#include "../ir/mir.hpp"
#include "detail/cfire_encoding_util.hpp"

#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <unordered_set>

namespace cfire::codegen::mir_queries {

[[nodiscard]] inline auto is_cursor_type_name(std::string_view name) -> bool {
    return name.starts_with("__mir_cursor");
}

[[nodiscard]] inline auto is_fmt_buf_type_name(std::string_view name) -> bool {
    return name == "__mir_fmt_buf";
}

[[nodiscard]] inline auto is_async_scope_type_name(std::string_view name) -> bool {
    return name == "__mir_async_scope" || name == "async.Scope" ||
           name == "async::Scope" || name == "cfire::async::Scope";
}

[[nodiscard]] inline auto is_async_task_type_name(std::string_view name) -> bool {
    return name == "async.Task" || name == "async::Task" || name == "cfire::async::Task";
}

[[nodiscard]] inline auto is_abi_named_type(std::string_view name) -> bool {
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

[[nodiscard]] inline auto abi_named_short(std::string_view name) -> std::string_view {
    if (name.starts_with("abi.")) return name.substr(4);
    if (name.starts_with("abi::")) return name.substr(5);
    return name;
}

[[nodiscard]] inline auto is_sync_channel_type_name(std::string_view h) -> bool {
    return h == "Channel" || h == "sync.Channel" || h == "sync::Channel" || h == "core:sync.Channel" ||
           h == "cfire::sync::Channel" || h.ends_with("__Channel") || h.ends_with(".Channel");
}
[[nodiscard]] inline auto is_sync_mutex_type_name(std::string_view h) -> bool {
    return h == "Mutex" || h == "sync.Mutex" || h == "sync::Mutex" || h == "core:sync.Mutex" ||
           h == "cfire::sync::Mutex" || h.ends_with("__Mutex") || h.ends_with(".Mutex");
}
[[nodiscard]] inline auto is_sync_mutex_guard_type_name(std::string_view h) -> bool {
    return h == "MutexGuard" || h == "sync.MutexGuard" || h == "sync::MutexGuard" || h == "core:sync.MutexGuard" ||
           h == "cfire::sync::MutexGuard" || h.ends_with("__MutexGuard") || h.ends_with(".MutexGuard");
}
[[nodiscard]] inline auto is_sync_atomic_type_name(std::string_view h) -> bool {
    return h == "Atomic" || h == "sync.Atomic" || h == "sync::Atomic" || h == "core:sync.Atomic" ||
           h == "cfire::sync::Atomic" || h.ends_with("__Atomic") || h.ends_with(".Atomic");
}
[[nodiscard]] inline auto is_sync_context_type_name(std::string_view h) -> bool {
    return h == "sync.Context" || h == "sync::Context" || h == "core:sync.Context" ||
           h == "context.Context" || h == "context::Context" || h == "core:sync/context.Context" ||
           h == "cfire::sync::Context" || h.ends_with("__Context");
}

[[nodiscard]] inline auto is_col_set_type_name(std::string_view h) -> bool {
    return h == "Set" || h == "collections.Set" || h == "collections::Set" ||
           h == "core:collections.Set" || h == "cfire::collections::Set" ||
           h.ends_with("__Set") || h.ends_with(".Set");
}
[[nodiscard]] inline auto is_col_map_type_name(std::string_view h) -> bool {
    return h == "Map" || h == "collections.Map" || h == "collections::Map" ||
           h == "core:collections.Map" || h == "cfire::collections::Map" ||
           h.ends_with("__Map") || h.ends_with(".Map");
}
[[nodiscard]] inline auto is_col_sorted_set_type_name(std::string_view h) -> bool {
    return h == "SortedSet" || h == "collections.SortedSet" || h == "collections::SortedSet" ||
           h == "core:collections.SortedSet" || h == "cfire::collections::SortedSet" ||
           h.ends_with("__SortedSet") || h.ends_with(".SortedSet");
}
[[nodiscard]] inline auto is_col_sorted_map_type_name(std::string_view h) -> bool {
    return h == "SortedMap" || h == "collections.SortedMap" || h == "collections::SortedMap" ||
           h == "core:collections.SortedMap" || h == "cfire::collections::SortedMap" ||
           h.ends_with("__SortedMap") || h.ends_with(".SortedMap");
}
[[nodiscard]] inline auto is_col_pq_type_name(std::string_view h) -> bool {
    return h == "PriorityQueue" || h == "collections.PriorityQueue" || h == "collections::PriorityQueue" ||
           h == "core:collections.PriorityQueue" || h == "cfire::collections::PriorityQueue" ||
           h.ends_with("__PriorityQueue") || h.ends_with(".PriorityQueue");
}
[[nodiscard]] inline auto is_col_minq_type_name(std::string_view h) -> bool {
    return h == "MinQueue" || h == "collections.MinQueue" || h == "collections::MinQueue" ||
           h == "core:collections.MinQueue" || h == "cfire::collections::MinQueue" ||
           h.ends_with("__MinQueue") || h.ends_with(".MinQueue");
}
[[nodiscard]] inline auto is_col_deque_type_name(std::string_view h) -> bool {
    return h == "Deque" || h == "collections.Deque" || h == "collections::Deque" ||
           h == "core:collections.Deque" || h == "cfire::collections::Deque" ||
           h.ends_with("__Deque") || h.ends_with(".Deque");
}
[[nodiscard]] inline auto is_map_entry_type_name(std::string_view h) -> bool {
    return h == "MapEntry" || h == "collections.MapEntry" || h == "collections::MapEntry" ||
           h == "cfire::collections::MapEntry" ||
           h.ends_with("__MapEntry") || h.ends_with(".MapEntry");
}
[[nodiscard]] inline auto is_json_value_type_name(std::string_view h) -> bool {
    return h == "json.Value" || h == "json::Value" || h == "cfire::json::Value" ||
           h == "core:json.Value" || h.ends_with("json__Value");
}
[[nodiscard]] inline auto is_sqlite_conn_type_name(std::string_view h) -> bool {
    return h == "sqlite.Conn" || h == "sqlite::Conn" || h == "cfire::sqlite::Conn" ||
           h == "ext:db/sqlite.Conn" || h.ends_with("sqlite__Conn");
}

template <typename ResolveTypeFn, typename IsJsonValueFn, typename FindEnumFn, typename FindStructFn>
[[nodiscard]] auto build_json_schema_string(
    const frontend::TypeTable& tt,
    frontend::TypeId tid,
    std::unordered_set<std::uint32_t>& visiting,
    ResolveTypeFn&& resolve_type,
    IsJsonValueFn&& is_json_value,
    FindEnumFn&& find_enum,
    FindStructFn&& find_struct,
    bool skip_defaulted_from_required = false
) -> std::string {
    tid = resolve_type(tid);
    if (!tid.is_valid() || tid.is_unknown() || is_json_value(tid)) return "{}";
    const auto& td = tt.get(tid);
    if (td.kind == frontend::TypeKind::Optional) {
        return build_json_schema_string(tt, td.elem_type, visiting, resolve_type, is_json_value, find_enum, find_struct, skip_defaulted_from_required);
    }
    if (tid == frontend::TypeId::Str() ||
        (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str())) {
        return R"({"type":"string"})";
    }
    if (tid == frontend::TypeId::Bool()) return R"({"type":"boolean"})";
    if (td.kind == frontend::TypeKind::Float32 || td.kind == frontend::TypeKind::Float64) {
        return R"({"type":"number"})";
    }
    if (td.kind == frontend::TypeKind::Int8 || td.kind == frontend::TypeKind::Int16 ||
        td.kind == frontend::TypeKind::Int32 || td.kind == frontend::TypeKind::Int64 ||
        td.kind == frontend::TypeKind::Isize ||
        td.kind == frontend::TypeKind::Uint8 || td.kind == frontend::TypeKind::Byte ||
        td.kind == frontend::TypeKind::Uint16 || td.kind == frontend::TypeKind::Uint32 ||
        td.kind == frontend::TypeKind::Uint64 || td.kind == frontend::TypeKind::Usize) {
        return R"({"type":"integer"})";
    }
    if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::Array) {
        return std::format(R"({{"type":"array","items":{}}})",
            build_json_schema_string(tt, td.elem_type, visiting, resolve_type, is_json_value, find_enum, find_struct, skip_defaulted_from_required));
    }
    if (const auto* em = find_enum(tid)) {
        std::string elist;
        for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
            if (vi > 0) elist += ",";
            elist += std::format("\"{}\"", cfire::detail::json_escape(em->variants[vi].name));
        }
        return std::format(R"({{"type":"string","enum":[{}]}})", elist);
    }
    if (const auto* sm = find_struct(tid)) {
        if (!visiting.insert(tid.index).second) {
            return R"({"type":"object","properties":{},"additionalProperties":false})";
        }
        std::string props = "{";
        std::string req = "[";
        bool first_p = true;
        bool first_r = true;
        for (const auto& f : sm->fields) {
            std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
            if (jkey.empty()) continue;
            std::string base = build_json_schema_string(tt, f.type, visiting, resolve_type, is_json_value, find_enum, find_struct, skip_defaulted_from_required);
            const auto& ftd = tt.get(resolve_type(f.type));
            const bool is_opt = (ftd.kind == frontend::TypeKind::Optional);
            frontend::TypeId un_t = is_opt ? resolve_type(ftd.elem_type) : resolve_type(f.type);
            const bool is_seq = un_t.is_valid() && (tt.get(un_t).kind == frontend::TypeKind::Slice || tt.get(un_t).kind == frontend::TypeKind::Array);
            std::string extra;
            if (f.validation.has_rules) {
                const auto& v = f.validation;
                auto add_kv = [&](std::string_view kv) {
                    if (!extra.empty()) extra += ",";
                    extra += kv;
                };
                if (v.has_min) add_kv(std::format("\"minimum\":{}", v.min_raw));
                if (v.has_max) add_kv(std::format("\"maximum\":{}", v.max_raw));
                std::size_t eff_min = v.has_min_len ? v.min_len : (v.non_empty ? 1u : 0u);
                if (eff_min > 0) add_kv(std::format("\"{}\":{}", is_seq ? "minItems" : "minLength", eff_min));
                if (v.has_max_len) add_kv(std::format("\"{}\":{}", is_seq ? "maxItems" : "maxLength", v.max_len));
                if (!v.oneof.empty()) {
                    std::string earr = "\"enum\":[";
                    for (std::size_t oi = 0; oi < v.oneof.size(); ++oi) {
                        if (oi > 0) earr += ",";
                        earr += std::format("\"{}\"", cfire::detail::json_escape(v.oneof[oi]));
                    }
                    earr += "]";
                    add_kv(earr);
                }
            }
            if ((!f.desc.empty() || !extra.empty()) && base.size() >= 2 && base.back() == '}') {
                base.pop_back();
                if (!f.desc.empty()) {
                    base += std::format(",\"description\":\"{}\"", cfire::detail::json_escape(f.desc));
                }
                if (!extra.empty()) {
                    base += "," + extra;
                }
                base.push_back('}');
            }
            if (!first_p) props += ",";
            first_p = false;
            props += std::format("\"{}\":{}", cfire::detail::json_escape(jkey), base);
            if (!is_opt && (!skip_defaulted_from_required || f.default_val.empty())) {
                if (!first_r) req += ",";
                first_r = false;
                req += std::format("\"{}\"", cfire::detail::json_escape(jkey));
            }
        }
        props += "}";
        req += "]";
        visiting.erase(tid.index);
        return std::format(R"({{"type":"object","properties":{},"required":{},"additionalProperties":false}})", props, req);
    }
    return "{}";
}

} // namespace cfire::codegen::mir_queries
