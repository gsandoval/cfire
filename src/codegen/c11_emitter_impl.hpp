// src/codegen/c11_emitter_impl.hpp — Sound Eligibility Checker & Strict ISO C11 PureBackend Emitter

#include "../build/pch.hpp"
#include "../frontend/display_path.hpp"
#include "../ir/layout.hpp"
#include "../stdlib_registry.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cfire::codegen {

namespace c11_detail {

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
    if (const auto* entry = cfire::StdlibRegistry::instance().find(path)) {
        if (entry->origin == cfire::StdlibOrigin::CppHeader ||
            entry->origin == cfire::StdlibOrigin::ManifestStub) {
            return true;
        }
    }
    if (path == "core:collections" || path == "core:json" || path == "core:encoding/json" ||
        path == "core:cli" || path == "core:sync" ||
        path == "core:net/http" || path == "core:net/websocket" ||
        path == "ext:db/sqlite" || path == "ext:webui" || path == "ext:ai" ||
        path == "ext:tako" || path == "ext:gfx/surface" || path == "core:build" ||
        path == "core:net") {
        return true;
    }
    return false;
}

[[nodiscard]] inline auto is_supported_abi_named_type(std::string_view name) -> bool {
    if (!name.starts_with("abi.") && !name.starts_with("abi::")) return false;
    std::string_view s = name.starts_with("abi.") ? name.substr(4) : name.substr(5);
    static const std::unordered_set<std::string_view> kAbiNames = {
        "StrView", "OwnedStr", "OwnedStrPtr", "StrViewsPtr",
        "BytesView", "OwnedBytes", "Slice", "OwnedVec",
        "KvView", "KvOwned", "Error", "Status", "StatusT",
        "FmtSpec", "Handle", "Ptr", "MutPtr", "ByteMutPtr", "BytePtr",
        "F32Ptr", "F32MutPtr", "ErrorTrace", "Ctx",
        "TcpConn", "TcpListener", "TlsConn", "WsConn", "IpcConn", "IpcServer",
        "SqliteDb", "SqliteStmt", "SshSession", "SshChannel", "WebuiApp", "Proc", "Poller"
    };
    return kAbiNames.contains(s);
}

[[nodiscard]] inline auto abi_named_c_type(std::string_view name) -> std::string {
    std::string_view s = name.starts_with("abi.") ? name.substr(4) : (name.starts_with("abi::") ? name.substr(5) : name);
    if (s == "StrView") return "cfire_str_view";
    if (s == "OwnedStr") return "cfire_owned_str";
    if (s == "OwnedStrPtr") return "cfire_owned_str*";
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

[[nodiscard]] inline auto find_concrete_struct(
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
    for (const auto& sm : mir.structs) {
        if (sm.is_generic_template) continue;
        if (mir.sym_name(sm.struct_sym) == name || sm.name == name || sm.name == stripped ||
            (!sm.package_name.empty() && (sm.package_name + "." + sm.name) == name)) {
            return &sm;
        }
    }
    return nullptr;
}

[[nodiscard]] inline auto find_concrete_enum(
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
    for (const auto& em : mir.enums) {
        if (em.is_generic_template) continue;
        if (mir.sym_name(em.enum_sym) == name || em.name == name || em.name == stripped ||
            (!em.package_name.empty() && (em.package_name + "." + em.name) == name)) {
            return &em;
        }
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
        "cfire::abi::to_str", "cfire::abi::null_owned_str_ptr", "cfire::abi::slice_data",
        "cfire::abi::app_version", "cfire::abi::app_build",
        "cfire::abi::f32_ptr", "cfire::abi::f32_mut_ptr",
        "cfire::abi::fs_stat_into", "cfire::abi::take_owned_str_array",
        "cfire::str_from_utf8", "cfire::str_from_utf8_lossy"
    };
    return kAbiFns.contains(sym);
}

[[nodiscard]] inline auto is_supported_builtin_method_name(std::string_view m, bool include_static_utf8) -> bool {
    if (include_static_utf8 && (m == "from_utf8" || m == "from_utf8_lossy")) return true;
    static const std::unordered_set<std::string_view> kBm = {
        "length", "is_empty", "bytes", "char_at", "contains",
        "starts_with", "ends_with", "trim", "index_of", "last_index_of",
        "push", "pop", "clear",
        "abs", "min", "max", "clamp", "signum",
        "checked_add", "checked_sub", "checked_mul", "checked_div",
        "is_some", "is_none", "unwrap", "unwrap_or",
        "is_ok", "is_err", "message", "code"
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
            return true;
        case Op::BuiltinMethod:
            return is_supported_builtin_method_name(cb.name, true);
        default:
            return false;
    }
}

class EligibilityChecker {
public:
    EligibilityChecker(const ir::IrProgram& hir, const ir::MirProgram& mir, const build::BuildPlan& plan)
        : hir_(hir), mir_(mir), plan_(plan) {}

    [[nodiscard]] auto check() -> C11Eligibility {
        if (!hir_.cf || !mir_.cf_types) {
            return {false, "missing CheckedFile for C11 emission"};
        }
        if (mir_.stage != ir::MirStage::Stage3C) {
            return {false, "MIR must reach Stage 3C before C11 emission"};
        }
        if (mir_.has_cpp_interop || plan_.has_cpp_interop) {
            return {false, "uses C++ interop (import cpp / cpp {})"};
        }
        if (plan_.uses_objc || !plan_.cpp_headers.empty() || !hir_.cf->vendor_aliases.empty()) {
            return {false, "uses Objective-C++ or C++ header interop"};
        }
        if (!plan_.external_deps.empty() || plan_.use_vendored_simdjson || plan_.use_vendored_sqlite3) {
            return {false, "uses native C++/external package dependencies"};
        }
        for (const auto& imp : hir_.cf->ast.imports) {
            if (imp.is_cpp || imp.path.starts_with("vendor:")) {
                return {false, std::format("imports non-pure module '{}'", imp.path)};
            }
            if (is_header_backed_import(imp.path)) {
                return {false, std::format("imports HeaderBacked C++ stdlib module '{}'", imp.path)};
            }
        }
        for (const auto& imp_path : plan_.auto_linked) {
            if (is_header_backed_import(imp_path)) {
                return {false, std::format("transitively uses HeaderBacked C++ stdlib module '{}'", imp_path)};
            }
        }
        if (mir_.test_mode) {
            if (plan_.backend_mode == "auto") {
                return {false, "test mode defaults to C++ test harness under --backend=auto"};
            }
            for (const auto& td : hir_.tests) {
                if (td.ast.is_fuzz || td.ast.is_bench || !td.param_types.empty() || !td.bench_variations.empty()) {
                    return {false, "fuzz/bench/parameterized test harnesses require C++ runtime"};
                }
            }
        }

        // Verify structs & enums
        for (const auto& sm : mir_.structs) {
            if (sm.is_generic_template || sm.name == "Error") continue;
            for (const auto& f : sm.fields) {
                std::string why;
                if (!type_supported(f.type, why)) {
                    return {false, std::format("struct '{}' field '{}' uses unsupported type: {}", sm.name, f.name, why)};
                }
            }
        }
        for (const auto& em : mir_.enums) {
            if (em.is_generic_template) continue;
            for (const auto& v : em.variants) {
                for (frontend::TypeId pt : v.payload_types) {
                    std::string why;
                    if (!type_supported(pt, why)) {
                        return {false, std::format("enum '{}::{}' payload uses unsupported type: {}", em.name, v.name, why)};
                    }
                }
            }
        }
        for (const auto& ce : mir_.closure_envs) {
            for (const auto& f : ce.fields) {
                if (f.is_mut_ref) {
                    return {false, "mutable-by-ref closure captures are kept on C++23 backend"};
                }
                std::string why;
                if (!type_supported(f.type, why)) {
                    return {false, std::format("closure capture '{}' uses unsupported type: {}", f.name, why)};
                }
            }
        }
        for (const auto& gv : mir_.globals) {
            std::string why;
            if (!type_supported(gv.type, why)) {
                return {false, std::format("global '{}' uses unsupported type: {}", gv.debug_name, why)};
            }
            if (gv.init && !std::holds_alternative<ir::MirRvUse>(*gv.init)) {
                return {false, std::format("global '{}' requires non-constant initializer", gv.debug_name)};
            }
        }
        for (const auto& hgv : hir_.globals) {
            if (hgv.value && !std::holds_alternative<ir::IrLiteral>(hgv.value->node)) {
                return {false, std::format("global '{}' requires runtime initializer on C++ backend", hgv.ast.name)};
            }
        }

        // Verify every reachable non-template concrete function
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template) continue;
            std::string why;
            if (!type_supported(fn.return_type, why)) {
                return {false, std::format("fn '{}' return type unsupported: {}", fn.debug_name, why)};
            }
            if (fn.is_ptr_return) {
                return {false, std::format("fn '{}' pointer return handled on C++ backend", fn.debug_name)};
            }
            for (const auto& l : fn.locals) {
                if (l.type.is_unknown()) continue; // cursor/temp inferred per-assign below
                if (!type_supported(l.type, why)) {
                    return {false, std::format("fn '{}' local '{}' unsupported type: {}", fn.debug_name, l.debug_name, why)};
                }
            }
            for (const auto& bb : fn.blocks) {
                for (const auto& st : bb.stmts) {
                    if (!stmt_supported(fn, st, why)) {
                        return {false, std::format("fn '{}': {}", fn.debug_name, why)};
                    }
                }
                if (!term_supported(fn, bb.terminator, why)) {
                    return {false, std::format("fn '{}': {}", fn.debug_name, why)};
                }
            }
        }

        return {true, {}};
    }

private:
    const ir::IrProgram& hir_;
    const ir::MirProgram& mir_;
    const build::BuildPlan& plan_;
    std::unordered_set<std::uint32_t> checking_types_{};

    [[nodiscard]] auto type_supported(frontend::TypeId tid, std::string& why) -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return true;
        if (!checking_types_.insert(tid.index).second) return true;
        const auto& tt = mir_.cf_types->type_table;
        const auto& td = tt.get(tid);
        bool ok = false;
        switch (td.kind) {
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
            case frontend::TypeKind::Str:
            case frontend::TypeKind::Byte:
            case frontend::TypeKind::Char:
            case frontend::TypeKind::Error:
                ok = true;
                break;
            case frontend::TypeKind::Slice:
            case frontend::TypeKind::Array:
            case frontend::TypeKind::Optional:
            case frontend::TypeKind::Fallible:
            case frontend::TypeKind::RawPtr:
            case frontend::TypeKind::MutPtr:
            case frontend::TypeKind::Borrow:
            case frontend::TypeKind::MutBorrow:
                ok = type_supported(td.elem_type, why);
                break;
            case frontend::TypeKind::Tuple:
                ok = true;
                for (frontend::TypeId p : td.param_types) {
                    if (!type_supported(p, why)) { ok = false; break; }
                }
                break;
            case frontend::TypeKind::Function:
                ok = type_supported(td.ret_type, why);
                if (ok) {
                    for (frontend::TypeId p : td.param_types) {
                        if (!type_supported(p, why)) { ok = false; break; }
                    }
                }
                break;
            case frontend::TypeKind::NominalStruct:
            case frontend::TypeKind::NominalEnum:
            case frontend::TypeKind::GenericInst: {
                if (td.name == "Error") {
                    ok = true;
                    break;
                }
                std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (is_supported_abi_named_type(td.name)) {
                    ok = true;
                } else if (find_concrete_struct(mir_, qname, td.type_args) != nullptr ||
                           find_concrete_enum(mir_, qname, td.type_args) != nullptr) {
                    ok = true;
                } else {
                    why = std::format("external/unlowered type '{}'", td.name);
                }
                break;
            }
            default:
                why = std::format("type '{}' requires C++ runtime", td.name);
                break;
        }
        checking_types_.erase(tid.index);
        return ok;
    }

    [[nodiscard]] static auto place_supported(const ir::MirPlace& p, std::string& why) -> bool {
        for (const auto& pr : p.projections) {
            if (std::holds_alternative<ir::MirProjDowncast>(pr)) continue;
            if (std::holds_alternative<ir::MirProjField>(pr)) continue;
            if (std::holds_alternative<ir::MirProjTupleElem>(pr)) continue;
            if (std::holds_alternative<ir::MirProjIndex>(pr)) continue;
            if (std::holds_alternative<ir::MirProjDeref>(pr)) continue;
            why = "unsupported place projection";
            return false;
        }
        return true;
    }

    [[nodiscard]] auto rvalue_supported(const ir::MirRValue& rv, std::string& why) -> bool {
        return std::visit([&](const auto& r) -> bool {
            using T = std::decay_t<decltype(r)>;
            if constexpr (std::is_same_v<T, ir::MirRvOpaqueForeign> ||
                          std::is_same_v<T, ir::MirRvMakePendingClosure>) {
                why = "foreign/pending MIR rvalue";
                return false;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeContainer>) {
                if (r.kind != ir::IrMakeKind::Slice && r.kind != ir::IrMakeKind::Array) {
                    why = "container make requires C++ collection runtime";
                    return false;
                }
                return true;
            } else if constexpr (std::is_same_v<T, ir::MirRvCursorInit> ||
                                 std::is_same_v<T, ir::MirRvCursorNext>) {
                switch (r.kind) {
                    case ir::IrForKind::Slice:
                    case ir::IrForKind::Array:
                    case ir::IrForKind::StrRunes:
                    case ir::IrForKind::Range:
                    case ir::IrForKind::WhileCond:
                    case ir::IrForKind::UnwrapOptOrChan:
                        return true;
                    default:
                        why = "collection/channel cursor requires C++ runtime";
                        return false;
                }
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeClosure>) {
                if (r.closure_id >= mir_.closure_envs.size()) {
                    why = "invalid closure id";
                    return false;
                }
                return true;
            } else {
                (void)r;
                return true;
            }
        }, rv);
    }

    [[nodiscard]] auto stmt_supported(const ir::MirFn&, const ir::MirStmt& st, std::string& why) -> bool {
        return std::visit([&](const auto& s) -> bool {
            using T = std::decay_t<decltype(s)>;
            if constexpr (std::is_same_v<T, ir::MirStmtAssign>) {
                return place_supported(s.place, why) && rvalue_supported(s.rvalue, why);
            } else if constexpr (std::is_same_v<T, ir::MirStmtStorageLive> ||
                                 std::is_same_v<T, ir::MirStmtStorageDead> ||
                                 std::is_same_v<T, ir::MirStmtFmtAppendLit> ||
                                 std::is_same_v<T, ir::MirStmtFmtAppendVal> ||
                                 std::is_same_v<T, ir::MirStmtDrop>) {
                return true;
            } else {
                why = "unsupported statement (async.scope / foreign / pending)";
                return false;
            }
        }, st);
    }

    [[nodiscard]] auto resolve_method_fn(const ir::MirCallMethod& cm) const -> const ir::MirFn* {
        if (!cm.owner_type.is_valid()) return nullptr;
        const auto& od = mir_.cf_types->type_table.get(cm.owner_type);
        std::string_view raw_owner = od.base_name.empty() ? std::string_view(od.name) : std::string_view(od.base_name);
        std::string owner_short = frontend::CheckedFile::strip_pkg_mangle(raw_owner);
        if (auto dot = owner_short.rfind('.'); dot != std::string::npos) {
            owner_short = owner_short.substr(dot + 1);
        }
        std::vector<frontend::TypeId> targs = cm.type_args;
        if (targs.empty() && od.kind == frontend::TypeKind::GenericInst) targs = od.type_args;

        if (!targs.empty()) {
            std::string cand_sym = "cfire_method_" + owner_short + "_" + cm.name;
            for (const auto& inst : mir_.mono_instances) {
                if (!inst.is_fn || inst.type_args != targs) continue;
                std::string_view orig = mir_.sym_name(inst.origin_sym);
                if (orig == cand_sym || orig == (owner_short + "." + cm.name)) {
                    if (const auto* f = find_fn_by_sym(mir_, inst.instance_sym)) return f;
                }
            }
        }
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.debug_name != cm.name || !fn.receiver_local) continue;
            if (*fn.receiver_local < fn.locals.size()) {
                const auto& rd = mir_.cf_types->type_table.get(fn.locals[*fn.receiver_local].type);
                std::string_view rn = rd.base_name.empty() ? std::string_view(rd.name) : std::string_view(rd.base_name);
                std::string rs = frontend::CheckedFile::strip_pkg_mangle(rn);
                if (rs == owner_short || rn == raw_owner) return &fn;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto term_supported(const ir::MirFn&, const ir::MirTerminator& tm, std::string& why) -> bool {
        if (std::holds_alternative<ir::MirTermCall>(tm)) {
            const auto& mc = std::get<ir::MirTermCall>(tm);
            return std::visit([&](const auto& c) -> bool {
                using C = std::decay_t<decltype(c)>;
                if constexpr (std::is_same_v<C, ir::MirCallDirect>) {
                    if (find_fn_by_sym(mir_, c.sym) != nullptr) return true;
                    std::string_view sn = mir_.sym_name(c.sym);
                    if (is_supported_abi_intrinsic(sn) || is_scalar_ctor_name(sn)) return true;
                    why = std::format("direct call to external/C++ symbol '{}'", sn);
                    return false;
                } else if constexpr (std::is_same_v<C, ir::MirCallMethod>) {
                    if (resolve_method_fn(c) != nullptr) return true;
                    if (is_supported_builtin_method_name(c.name, false)) return true;
                    why = std::format("unsupported method '.{}'", c.name);
                    return false;
                } else if constexpr (std::is_same_v<C, ir::MirCallBuiltin>) {
                    if (is_supported_builtin_op(c)) return true;
                    why = std::format("unsupported builtin '{}'", c.name);
                    return false;
                } else if constexpr (std::is_same_v<C, ir::MirCallClosure>) {
                    return true;
                } else {
                    why = "foreign C++ call";
                    return false;
                }
            }, mc.callee);
        }
        return true;
    }
};

class C11Emitter {
public:
    C11Emitter(const ir::IrProgram& hir, const ir::MirProgram& mir, const build::BuildPlan& plan)
        : hir_(hir), mir_(mir), plan_(plan), tt_(mir.cf_types->type_table) {}

    [[nodiscard]] auto emit() -> std::expected<std::string, std::string> {
        prepare_fn_c_names();
        prepare_inferred_local_types();

        std::ostringstream out;
        out << "// Generated by cfire Flat-C11 PureBackend (Zero STL, Zero C++, Strict ISO C11)\n";
        out << "#include \"cfire_c11_rt.h\"\n\n";

        // 1. Pre-declare built-in cursor structs & composite types topologically
        collect_all_types();
        emit_type_decls(out);
        emit_layout_static_asserts(out);

        // 2. Drop / Move / Assign / Clone helpers per droppable composite/primitive type
        emit_ownership_helpers(out);

        // 3. Extern "C" prototypes (non-cfire_abi.h functions)
        emit_extern_c_decls(out);

        // 4. Globals
        emit_globals(out);

        // 5. Function bodies first (registers any on-demand ownership/equality helpers)
        std::ostringstream fn_bodies;
        for (std::size_t fi = 0; fi < mir_.functions.size(); ++fi) {
            const auto& fn = mir_.functions[fi];
            if (fn.is_generic_template || fn.is_extern_c) continue;
            emit_fn_body(fn_bodies, fi);
        }

        // 6. Function forward declarations + deferred helpers + closure env drop callbacks
        emit_fn_forward_decls(out);

        // 7. Function definitions & entry point `int main(int argc, char** argv)`
        out << fn_bodies.str();
        emit_c_entry_point(out);

        return out.str();
    }

private:
    const ir::IrProgram& hir_;
    const ir::MirProgram& mir_;
    const build::BuildPlan& plan_;
    const frontend::TypeTable& tt_;

    struct CursorLocalInfo {
        enum class Kind { None, Cursor, Step, IterVal };
        Kind kind = Kind::None;
        ir::IrForKind for_kind = ir::IrForKind::Range;
        bool is_indexed = false;
        frontend::TypeId iter_type{};
    };

    struct LocalCInfo {
        std::string c_type{};
        frontend::TypeId mir_type{};
        bool is_mut_param_ptr = false;
        CursorLocalInfo cursor_info{};
    };

    std::unordered_map<ir::SymId, std::string> fn_c_name_{};
    std::vector<std::unordered_map<ir::LocalId, LocalCInfo>> fn_locals_{};

    std::vector<frontend::TypeId> ordered_types_{};
    std::unordered_set<std::uint32_t> visited_types_{};
    std::unordered_map<std::uint32_t, std::string> c_type_cache_{};
    std::unordered_set<std::uint32_t> emitted_value_structs_{};
    std::set<std::string> emitted_helper_types_{};
    std::unordered_set<std::uint32_t> eq_helper_emitted_{};
    std::size_t tmp_id_ = 0;

    [[nodiscard]] auto fresh_tmp(std::string_view prefix) -> std::string {
        return std::format("{}_{}", prefix, ++tmp_id_);
    }

    [[nodiscard]] auto is_error_type(frontend::TypeId t) const -> bool {
        if (!t.is_valid() || t.is_unknown()) return false;
        if (t == frontend::TypeId::Error()) return true;
        const auto& td = tt_.get(t);
        return td.kind == frontend::TypeKind::Error || td.name == "Error";
    }

    [[nodiscard]] static auto sanitized_sym_stem(std::string_view s) -> std::string {
        return c_ident(s);
    }

    void prepare_fn_c_names() {
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template) continue;
            if (fn.is_extern_c) {
                fn_c_name_[fn.sym] = fn.debug_name;
            } else if (fn.is_main) {
                fn_c_name_[fn.sym] = "cfire_user_main";
            } else {
                fn_c_name_[fn.sym] = std::format("cfire_f_{}_{}", fn.sym, c_ident(mir_.sym_name(fn.sym)));
            }
        }
    }

    [[nodiscard]] auto cursor_struct_name(ir::IrForKind k, frontend::TypeId iter_t) const -> std::string {
        switch (k) {
            case ir::IrForKind::Range:
                return "cfire_cursor_range";
            case ir::IrForKind::StrRunes:
                return "cfire_cursor_str";
            default:
                return std::format("cfire_cursor_slice_t{}", iter_t.index);
        }
    }

    [[nodiscard]] auto slice_elem_type(frontend::TypeId t) const -> frontend::TypeId {
        if (!t.is_valid()) return frontend::TypeId::Int64();
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Borrow && td.elem_type.is_valid()) {
            return slice_elem_type(td.elem_type);
        }
        if ((td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::Array) && td.elem_type.is_valid()) {
            return td.elem_type;
        }
        if (td.kind == frontend::TypeKind::Str) return frontend::TypeId::Uint8();
        return frontend::TypeId::Int64();
    }

    [[nodiscard]] auto cursor_step_value_type(ir::IrForKind k, frontend::TypeId iter_t, bool is_indexed) -> frontend::TypeId {
        switch (k) {
            case ir::IrForKind::Range:
                return frontend::TypeId::Int64();
            case ir::IrForKind::StrRunes: {
                frontend::TypeId elem = (iter_t.is_valid() && tt_.get(iter_t).kind == frontend::TypeKind::Slice)
                    ? frontend::TypeId::Uint8()
                    : frontend::TypeId::Char();
                return is_indexed ? tt_.make_tuple({frontend::TypeId::Isize(), elem}) : elem;
            }
            case ir::IrForKind::Slice:
            case ir::IrForKind::Array: {
                frontend::TypeId elem = slice_elem_type(iter_t);
                return is_indexed ? tt_.make_tuple({frontend::TypeId::Isize(), elem}) : elem;
            }
            default:
                return frontend::TypeId::Int64();
        }
    }

    [[nodiscard]] auto operand_mir_type(const ir::MirFn& fn, const std::unordered_map<ir::LocalId, LocalCInfo>& lmap, const ir::MirOperand& op) const -> frontend::TypeId {
        return std::visit([&](const auto& x) -> frontend::TypeId {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, ir::MirConstInt>) return frontend::TypeId::Int64();
            if constexpr (std::is_same_v<T, ir::MirConstFloat>) return frontend::TypeId::Float64();
            if constexpr (std::is_same_v<T, ir::MirConstBool>) return frontend::TypeId::Bool();
            if constexpr (std::is_same_v<T, ir::MirConstChar>) return frontend::TypeId::Char();
            if constexpr (std::is_same_v<T, ir::MirConstByte>) return frontend::TypeId::Uint8();
            if constexpr (std::is_same_v<T, ir::MirConstStr>) return frontend::TypeId::Str();
            if constexpr (std::is_same_v<T, ir::MirOpCopy> || std::is_same_v<T, ir::MirOpMove> ||
                          std::is_same_v<T, ir::MirOpBorrow> || std::is_same_v<T, ir::MirOpMutBorrow>) {
                auto it = lmap.find(x.local);
                return (it != lmap.end() && it->second.mir_type.is_valid()) ? it->second.mir_type : frontend::TypeId::Int64();
            }
            if constexpr (std::is_same_v<T, ir::MirOpPlaceRead>) {
                return place_mir_type(fn, lmap, x.place);
            }
            if constexpr (std::is_same_v<T, ir::MirOpGlobalSym>) {
                for (const auto& gv : mir_.globals) {
                    if (gv.sym == x.sym) return gv.type;
                }
                return frontend::TypeId::Unknown();
            }
            if constexpr (std::is_same_v<T, ir::MirOpEnumTag>) {
                for (const auto& em : mir_.enums) {
                    if (!em.is_generic_template && em.enum_sym == x.enum_sym) {
                        return tt_.from_name(em.name);
                    }
                }
                return frontend::TypeId::Int32();
            }
            return frontend::TypeId::Unknown();
        }, op);
    }

    [[nodiscard]] auto place_mir_type(const ir::MirFn& fn, const std::unordered_map<ir::LocalId, LocalCInfo>& lmap, const ir::MirPlace& p) const -> frontend::TypeId {
        frontend::TypeId cur = frontend::TypeId::Unknown();
        if (auto it = lmap.find(p.base); it != lmap.end()) cur = it->second.mir_type;
        if (p.base < fn.locals.size() && fn.locals[p.base].debug_name == "_env" && p.projections.size() >= 2) {
            if (const auto* fld = std::get_if<ir::MirProjField>(&p.projections[1])) {
                for (const auto& ce : mir_.closure_envs) {
                    if (ce.fn_sym == fn.sym && fld->idx < ce.fields.size()) {
                        cur = ce.fields[fld->idx].type;
                        break;
                    }
                }
                if (cur.is_valid() && p.projections.size() == 2) return cur;
            }
        }
        for (std::size_t i = 0; i < p.projections.size(); ++i) {
            const auto& pr = p.projections[i];
            if (std::holds_alternative<ir::MirProjDeref>(pr)) {
                if (cur.is_valid()) {
                    const auto& td = tt_.get(cur);
                    if (td.elem_type.is_valid()) cur = td.elem_type;
                }
            } else if (const auto* te = std::get_if<ir::MirProjTupleElem>(&pr)) {
                if (cur.is_valid()) {
                    const auto& td = tt_.get(cur);
                    if (td.kind == frontend::TypeKind::Tuple && te->idx < td.param_types.size()) {
                        cur = td.param_types[te->idx];
                    }
                }
            } else if (std::holds_alternative<ir::MirProjIndex>(pr)) {
                if (cur.is_valid()) {
                    const auto& td = tt_.get(cur);
                    if (td.kind == frontend::TypeKind::Str) cur = frontend::TypeId::Char();
                    else if (td.elem_type.is_valid()) cur = td.elem_type;
                }
            } else if (const auto* dc = std::get_if<ir::MirProjDowncast>(&pr)) {
                if (i + 1 < p.projections.size()) {
                    if (const auto* fld = std::get_if<ir::MirProjField>(&p.projections[i + 1])) {
                        if (cur.is_valid()) {
                            const auto& td = tt_.get(cur);
                            std::string_view en = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                            if (const auto* em = find_concrete_enum(mir_, en, td.type_args)) {
                                if (dc->variant_idx < em->variants.size() &&
                                    fld->idx < em->variants[dc->variant_idx].payload_types.size()) {
                                    cur = em->variants[dc->variant_idx].payload_types[fld->idx];
                                    ++i;
                                    continue;
                                }
                            }
                        }
                    }
                }
            } else if (const auto* fld = std::get_if<ir::MirProjField>(&pr)) {
                if (cur.is_valid()) {
                    const auto& td = tt_.get(cur);
                    std::string_view sn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                    if (const auto* sm = find_concrete_struct(mir_, sn, td.type_args)) {
                        for (const auto& f : sm->fields) {
                            if (f.name == fld->name) { cur = f.type; break; }
                        }
                    }
                }
            }
        }
        return cur;
    }

    void prepare_inferred_local_types() {
        fn_locals_.resize(mir_.functions.size());
        for (std::size_t fi = 0; fi < mir_.functions.size(); ++fi) {
            const auto& fn = mir_.functions[fi];
            if (fn.is_generic_template) continue;
            auto& lmap = fn_locals_[fi];
            for (const auto& l : fn.locals) {
                LocalCInfo info;
                info.mir_type = l.type;
                info.is_mut_param_ptr = l.is_param && l.is_mut;
                lmap[l.id] = std::move(info);
            }
            // Detect which `_iter_val` / `_step` locals are unpacked as (idx, item) tuples
            std::unordered_set<ir::LocalId> tuple_indexed_locals;
            std::unordered_map<ir::LocalId, ir::LocalId> step_to_payload;
            for (const auto& bb : fn.blocks) {
                for (const auto& st : bb.stmts) {
                    const auto* asg = std::get_if<ir::MirStmtAssign>(&st);
                    if (!asg) continue;
                    if (const auto* us = std::get_if<ir::MirRvUnwrapSome>(&asg->rvalue)) {
                        if (const auto* mv = std::get_if<ir::MirOpMove>(&us->opt)) {
                            step_to_payload[mv->local] = asg->place.base;
                        } else if (const auto* cp = std::get_if<ir::MirOpCopy>(&us->opt)) {
                            step_to_payload[cp->local] = asg->place.base;
                        }
                    } else if (const auto* uv = std::get_if<ir::MirRvUse>(&asg->rvalue)) {
                        if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&uv->operand)) {
                            if (!pr->place.projections.empty() &&
                                std::holds_alternative<ir::MirProjTupleElem>(pr->place.projections[0])) {
                                tuple_indexed_locals.insert(pr->place.base);
                            }
                        }
                    }
                }
            }
            // Infer cursor / _step / _iter_val / _block_cl unknown temp types in two passes
            for (int pass = 0; pass < 3; ++pass) {
                for (const auto& bb : fn.blocks) {
                    for (const auto& st : bb.stmts) {
                        const auto* asg = std::get_if<ir::MirStmtAssign>(&st);
                        if (!asg || !asg->place.projections.empty()) continue;
                        auto& dst = lmap[asg->place.base];
                        if (const auto* ci = std::get_if<ir::MirRvCursorInit>(&asg->rvalue)) {
                            dst.cursor_info.kind = CursorLocalInfo::Kind::Cursor;
                            dst.cursor_info.for_kind = ci->kind;
                            dst.cursor_info.iter_type = operand_mir_type(fn, lmap, ci->iterable);
                        } else if (const auto* cn = std::get_if<ir::MirRvCursorNext>(&asg->rvalue)) {
                            const auto& ci = lmap[cn->cursor].cursor_info;
                            bool is_idx = step_to_payload.contains(asg->place.base) &&
                                          tuple_indexed_locals.contains(step_to_payload[asg->place.base]);
                            frontend::TypeId val_t = cursor_step_value_type(cn->kind, ci.iter_type, is_idx);
                            dst.cursor_info.kind = CursorLocalInfo::Kind::Step;
                            dst.cursor_info.for_kind = cn->kind;
                            dst.cursor_info.is_indexed = is_idx;
                            dst.cursor_info.iter_type = ci.iter_type;
                            dst.mir_type = tt_.make_optional(val_t);
                        } else if (const auto* us = std::get_if<ir::MirRvUnwrapSome>(&asg->rvalue)) {
                            if (dst.mir_type.is_unknown()) {
                                frontend::TypeId ot = operand_mir_type(fn, lmap, us->opt);
                                if (ot.is_valid()) dst.mir_type = tt_.unwrap_optional(ot);
                            }
                        } else if (const auto* uo = std::get_if<ir::MirRvUnwrapOk>(&asg->rvalue)) {
                            if (dst.mir_type.is_unknown()) {
                                frontend::TypeId rt = operand_mir_type(fn, lmap, uo->res);
                                if (rt.is_valid()) dst.mir_type = tt_.unwrap_fallible(rt);
                            }
                        } else if (std::holds_alternative<ir::MirRvUnwrapErr>(asg->rvalue)) {
                            if (dst.mir_type.is_unknown()) {
                                dst.mir_type = frontend::TypeId::Error();
                            }
                        } else if (const auto* mo = std::get_if<ir::MirRvMaterializeOwned>(&asg->rvalue)) {
                            if (mo->is_text && dst.mir_type.is_valid() &&
                                tt_.get(dst.mir_type).kind == frontend::TypeKind::Borrow &&
                                tt_.get(dst.mir_type).elem_type == frontend::TypeId::Str()) {
                                dst.mir_type = frontend::TypeId::Str();
                            }
                        } else if (std::holds_alternative<ir::MirRvMakeClosure>(asg->rvalue)) {
                            if (dst.mir_type.is_unknown()) {
                                dst.mir_type = tt_.make_function({}, frontend::TypeId::Void());
                            }
                        } else if (const auto* pr = std::get_if<ir::MirRvUse>(&asg->rvalue)) {
                            if (dst.mir_type.is_unknown()) {
                                frontend::TypeId ot = operand_mir_type(fn, lmap, pr->operand);
                                if (ot.is_valid()) dst.mir_type = ot;
                            }
                        }
                    }
                }
            }
            for (auto& [lid, info] : lmap) {
                if (info.cursor_info.kind == CursorLocalInfo::Kind::Cursor) {
                    info.c_type = cursor_struct_name(info.cursor_info.for_kind, info.cursor_info.iter_type);
                } else {
                    info.c_type = c_type_name(info.mir_type);
                }
            }
        }
    }

    [[nodiscard]] auto type_needs_drop(frontend::TypeId tid) const -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        if (const auto* lay = ir::find_mir_type_layout(mir_, tid)) {
            return lay->needs_drop;
        }
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Str || td.kind == frontend::TypeKind::Slice ||
            td.kind == frontend::TypeKind::Error || td.kind == frontend::TypeKind::Fallible ||
            td.kind == frontend::TypeKind::Function || td.name == "Error") {
            return true;
        }
        if (td.kind == frontend::TypeKind::Optional) return type_needs_drop(td.elem_type);
        if (td.kind == frontend::TypeKind::Tuple) {
            for (frontend::TypeId p : td.param_types) if (type_needs_drop(p)) return true;
        }
        return false;
    }

    [[nodiscard]] auto c_type_name(frontend::TypeId tid) -> std::string {
        if (!tid.is_valid() || tid.is_unknown()) return "int64_t";
        if (auto it = c_type_cache_.find(tid.index); it != c_type_cache_.end()) return it->second;
        const auto& td = tt_.get(tid);
        std::string res;
        switch (td.kind) {
            case frontend::TypeKind::Void:
            case frontend::TypeKind::Never:
                res = "void"; break;
            case frontend::TypeKind::Bool:
                res = "bool"; break;
            case frontend::TypeKind::Int8:
                res = "int8_t"; break;
            case frontend::TypeKind::Int16:
                res = "int16_t"; break;
            case frontend::TypeKind::Int32:
                res = "int32_t"; break;
            case frontend::TypeKind::Int64:
                res = "int64_t"; break;
            case frontend::TypeKind::Uint8:
            case frontend::TypeKind::Byte:
                res = "uint8_t"; break;
            case frontend::TypeKind::Uint16:
                res = "uint16_t"; break;
            case frontend::TypeKind::Uint32:
            case frontend::TypeKind::Char:
                res = "uint32_t"; break;
            case frontend::TypeKind::Uint64:
                res = "uint64_t"; break;
            case frontend::TypeKind::Isize:
                res = "ptrdiff_t"; break;
            case frontend::TypeKind::Usize:
                res = "size_t"; break;
            case frontend::TypeKind::Float32:
                res = "float"; break;
            case frontend::TypeKind::Float64:
                res = "double"; break;
            case frontend::TypeKind::Str:
                res = "cfire_owned_str"; break;
            case frontend::TypeKind::Error:
                res = "cfire_error"; break;
            case frontend::TypeKind::Slice:
                res = "cfire_owned_vec"; break;
            case frontend::TypeKind::Borrow:
                if (td.elem_type == frontend::TypeId::Str()) res = "cfire_str_view";
                else if (td.elem_type.is_valid() && tt_.get(td.elem_type).kind == frontend::TypeKind::Slice) res = "cfire_owned_vec";
                else res = "const " + c_type_name(td.elem_type) + "*";
                break;
            case frontend::TypeKind::MutBorrow:
                res = c_type_name(td.elem_type) + "*"; break;
            case frontend::TypeKind::RawPtr:
                res = (td.elem_type.is_void() ? "const void*" : "const " + c_type_name(td.elem_type) + "*"); break;
            case frontend::TypeKind::MutPtr:
                res = (td.elem_type.is_void() ? "void*" : c_type_name(td.elem_type) + "*"); break;
            case frontend::TypeKind::Function:
                res = "cfire_closure_void"; break;
            case frontend::TypeKind::Array:
                res = std::format("cfire_arr_t{}", tid.index); break;
            case frontend::TypeKind::Tuple:
                res = std::format("cfire_tup_t{}", tid.index); break;
            case frontend::TypeKind::Optional:
                res = std::format("cfire_opt_t{}", tid.index); break;
            case frontend::TypeKind::Fallible:
                res = std::format("cfire_res_t{}", tid.index); break;
            case frontend::TypeKind::NominalStruct:
            case frontend::TypeKind::NominalEnum:
            case frontend::TypeKind::GenericInst: {
                if (td.name == "Error") {
                    res = "cfire_error";
                    break;
                }
                if (is_supported_abi_named_type(td.name)) {
                    res = abi_named_c_type(td.name);
                    break;
                }
                std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                    res = std::format("cfire_st_{}", c_ident(mir_.sym_name(sm->struct_sym)));
                } else if (const auto* em = find_concrete_enum(mir_, qname, td.type_args)) {
                    res = std::format("cfire_en_{}", c_ident(mir_.sym_name(em->enum_sym)));
                } else {
                    res = std::format("cfire_ty_t{}", tid.index);
                }
                break;
            }
            default:
                res = "int64_t"; break;
        }
        c_type_cache_[tid.index] = res;
        return res;
    }

    void visit_type_deps(frontend::TypeId tid) {
        if (!tid.is_valid() || tid.is_unknown() || !visited_types_.insert(tid.index).second) return;
        const auto& td = tt_.get(tid);
        if (td.elem_type.is_valid()) visit_type_deps(td.elem_type);
        if (td.key_type.is_valid()) visit_type_deps(td.key_type);
        if (td.ret_type.is_valid()) visit_type_deps(td.ret_type);
        for (frontend::TypeId p : td.param_types) visit_type_deps(p);
        for (frontend::TypeId a : td.type_args) visit_type_deps(a);
        if (td.kind == frontend::TypeKind::NominalStruct ||
            td.kind == frontend::TypeKind::NominalEnum ||
            td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                for (const auto& f : sm->fields) visit_type_deps(f.type);
            } else if (const auto* em = find_concrete_enum(mir_, qname, td.type_args)) {
                for (const auto& v : em->variants) {
                    for (frontend::TypeId pt : v.payload_types) visit_type_deps(pt);
                }
            }
        }
        ordered_types_.push_back(tid);
    }

    void collect_all_types() {
        for (const auto& lay : mir_.layouts) visit_type_deps(lay.type);
        for (const auto& gv : mir_.globals) visit_type_deps(gv.type);
        for (const auto& sm : mir_.structs) {
            if (sm.is_generic_template || sm.name == "Error") continue;
            for (const auto& f : sm.fields) visit_type_deps(f.type);
        }
        for (const auto& em : mir_.enums) {
            if (em.is_generic_template) continue;
            for (const auto& v : em.variants) {
                for (frontend::TypeId pt : v.payload_types) visit_type_deps(pt);
            }
        }
        for (const auto& ce : mir_.closure_envs) {
            for (const auto& f : ce.fields) visit_type_deps(f.type);
        }
        for (std::size_t fi = 0; fi < mir_.functions.size(); ++fi) {
            const auto& fn = mir_.functions[fi];
            if (fn.is_generic_template) continue;
            visit_type_deps(fn.return_type);
            for (const auto& [_, linfo] : fn_locals_[fi]) {
                visit_type_deps(linfo.mir_type);
                if (linfo.cursor_info.iter_type.is_valid()) visit_type_deps(linfo.cursor_info.iter_type);
            }
        }
    }

    void emit_type_decls(std::ostringstream& out) {
        // Built-in loop cursors
        out << "typedef struct cfire_cursor_range { int64_t cur; int64_t end; uint8_t inclusive; uint8_t done; } cfire_cursor_range;\n";
        out << "typedef struct cfire_cursor_str { const char* ptr; size_t pos; size_t len; size_t cp_idx; } cfire_cursor_str;\n";

        std::set<std::string> emitted_slice_cursors;
        for (const auto& lmap : fn_locals_) {
            for (const auto& [_, linfo] : lmap) {
                if (linfo.cursor_info.kind == CursorLocalInfo::Kind::Cursor &&
                    (linfo.cursor_info.for_kind == ir::IrForKind::Slice ||
                     linfo.cursor_info.for_kind == ir::IrForKind::Array)) {
                    std::string cs = cursor_struct_name(linfo.cursor_info.for_kind, linfo.cursor_info.iter_type);
                    if (emitted_slice_cursors.insert(cs).second) {
                        out << std::format("typedef struct {} {{ const uint8_t* ptr; size_t idx; size_t len; size_t elem_size; }} {};\n", cs, cs);
                    }
                }
            }
        }

        // Emit value type definitions in topological dependency order
        std::set<std::string> emitted_c_names;
        for (frontend::TypeId tid : ordered_types_) {
            const auto& td = tt_.get(tid);
            std::string cname = c_type_name(tid);
            if (td.kind == frontend::TypeKind::Array) {
                if (!emitted_c_names.insert(cname).second) continue;
                std::size_t n = std::max<std::size_t>(1, td.array_len);
                out << std::format("typedef struct {} {{ {} data[{}]; }} {};\n",
                    cname, c_type_name(td.elem_type), n, cname);
            } else if (td.kind == frontend::TypeKind::Tuple) {
                if (!emitted_c_names.insert(cname).second) continue;
                out << "typedef struct " << cname << " {\n";
                if (td.param_types.empty()) {
                    out << "    uint8_t _empty;\n";
                } else {
                    for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                        out << std::format("    {} _{};\n", c_type_name(td.param_types[i]), i);
                    }
                }
                out << "} " << cname << ";\n";
            } else if (td.kind == frontend::TypeKind::Optional) {
                if (!emitted_c_names.insert(cname).second) continue;
                std::string inner = td.elem_type.is_void() ? "uint8_t" : c_type_name(td.elem_type);
                out << std::format("typedef struct {} {{ uint8_t has_val; {} value; }} {};\n",
                    cname, inner, cname);
            } else if (td.kind == frontend::TypeKind::Fallible) {
                if (!emitted_c_names.insert(cname).second) continue;
                std::string ok_t = (td.elem_type.is_valid() && !td.elem_type.is_void())
                    ? c_type_name(td.elem_type)
                    : "uint8_t";
                out << std::format("typedef struct {} {{ uint8_t is_ok; union {{ {} ok; cfire_error err; }} data; }} {};\n",
                    cname, ok_t, cname);
            } else if (td.kind == frontend::TypeKind::NominalStruct ||
                       td.kind == frontend::TypeKind::NominalEnum ||
                       td.kind == frontend::TypeKind::GenericInst) {
                if (is_supported_abi_named_type(td.name)) continue;
                if (!emitted_c_names.insert(cname).second) continue;
                std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                    out << "typedef struct " << cname << " {\n";
                    if (sm->fields.empty()) {
                        out << "    uint8_t _empty;\n";
                    } else {
                        for (const auto& f : sm->fields) {
                            out << std::format("    {} {};\n", c_type_name(f.type), c_ident(f.name));
                        }
                    }
                    out << "} " << cname << ";\n";
                } else if (const auto* em = find_concrete_enum(mir_, qname, td.type_args)) {
                    if (!em->is_tagged_union) {
                        out << std::format("typedef int32_t {};\n", cname);
                    } else {
                        out << "typedef struct " << cname << " {\n    int32_t tag;\n    union {\n";
                        bool any_variant_struct = false;
                        for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                            const auto& v = em->variants[vi];
                            if (v.payload_types.empty()) continue;
                            any_variant_struct = true;
                            out << "        struct {\n";
                            for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                                out << std::format("            {} _{};\n", c_type_name(v.payload_types[pi]), pi);
                            }
                            out << std::format("        }} v{};\n", vi);
                        }
                        if (!any_variant_struct) out << "        uint8_t _empty;\n";
                        out << "    } payload;\n} " << cname << ";\n";
                    }
                }
            }
        }

        // Also emit any structs/enums defined in mir_.structs/mir_.enums not reached via ordered_types_
        for (const auto& sm : mir_.structs) {
            if (sm.is_generic_template || sm.name == "Error") continue;
            std::string cname = std::format("cfire_st_{}", c_ident(mir_.sym_name(sm.struct_sym)));
            if (!emitted_c_names.insert(cname).second) continue;
            out << "typedef struct " << cname << " {\n";
            if (sm.fields.empty()) {
                out << "    uint8_t _empty;\n";
            } else {
                for (const auto& f : sm.fields) {
                    out << std::format("    {} {};\n", c_type_name(f.type), c_ident(f.name));
                }
            }
            out << "} " << cname << ";\n";
        }
        for (const auto& em : mir_.enums) {
            if (em.is_generic_template) continue;
            std::string cname = std::format("cfire_en_{}", c_ident(mir_.sym_name(em.enum_sym)));
            if (!emitted_c_names.insert(cname).second) continue;
            if (!em.is_tagged_union) {
                out << std::format("typedef int32_t {};\n", cname);
            } else {
                out << "typedef struct " << cname << " {\n    int32_t tag;\n    union {\n";
                bool any_vs = false;
                for (std::size_t vi = 0; vi < em.variants.size(); ++vi) {
                    const auto& v = em.variants[vi];
                    if (v.payload_types.empty()) continue;
                    any_vs = true;
                    out << "        struct {\n";
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        out << std::format("            {} _{};\n", c_type_name(v.payload_types[pi]), pi);
                    }
                    out << std::format("        }} v{};\n", vi);
                }
                if (!any_vs) out << "        uint8_t _empty;\n";
                out << "    } payload;\n} " << cname << ";\n";
            }
        }

        // Closure environment structs + drop callbacks
        for (const auto& ce : mir_.closure_envs) {
            std::string ec = std::format("cfire_cenv_{}", ce.id);
            out << "typedef struct " << ec << " {\n";
            if (ce.fields.empty()) {
                out << "    uint8_t _empty;\n";
            } else {
                for (std::size_t fi = 0; fi < ce.fields.size(); ++fi) {
                    out << std::format("    {} {};\n", c_type_name(ce.fields[fi].type), c_ident(ce.fields[fi].name));
                }
            }
            out << "} " << ec << ";\n";
        }
        out << "\n";
    }

    void emit_layout_static_asserts(std::ostringstream& out) {
        if (mir_.target_abi != ir::host_mir_target_abi()) return;
        std::set<std::string> asserted_types;
        for (const auto& lay : mir_.layouts) {
            if (!lay.type.is_valid() || lay.type.is_unknown() || lay.type.is_void() || lay.type.is_never()) continue;
            if (lay.size == 0) continue;
            const auto& td = tt_.get(lay.type);
            if (td.kind == frontend::TypeKind::TypeParam || td.kind == frontend::TypeKind::Foreign) continue;
            std::string cname = c_type_name(lay.type);
            if (cname == "void" || !asserted_types.insert(cname).second) continue;
            out << std::format("_Static_assert(sizeof({}) == {}u, \"C11 layout size mismatch for {}\");\n", cname, lay.size, cname);
            out << std::format("_Static_assert(_Alignof({}) == {}u, \"C11 layout align mismatch for {}\");\n", cname, lay.align, cname);
        }
        out << "\n";
    }

    [[nodiscard]] auto find_user_drop_fn_for_struct(const ir::MirStructMeta* sm) const -> const ir::MirFn* {
        if (!sm || !sm->has_drop) return nullptr;
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.debug_name != "drop" || !fn.receiver_local) continue;
            if (*fn.receiver_local < fn.locals.size()) {
                frontend::TypeId rt = fn.locals[*fn.receiver_local].type;
                const auto& rd = tt_.get(rt);
                std::string rs = frontend::CheckedFile::strip_pkg_mangle(rd.name);
                if (rs == sm->name || rd.name == mir_.sym_name(sm->struct_sym)) return &fn;
            }
        }
        return nullptr;
    }

    void emit_drop_stmt_body(std::ostringstream& out, frontend::TypeId tid, const std::string& ptr_expr) {
        if (!tid.is_valid() || tid.is_unknown()) return;
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Str) {
            out << std::format("    cfire_owned_str_free({});\n", ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Slice) {
            frontend::TypeId el = td.elem_type.is_valid() ? td.elem_type : frontend::TypeId::Int64();
            std::string ec = c_type_name(el);
            if (type_needs_drop(el)) {
                std::string edrop = ensure_type_helpers(el);
                out << std::format("    if (({}).ptr && ({}).cap > 0) {{\n", "*" + ptr_expr, "*" + ptr_expr);
                out << std::format("        {}* _elems = ({}*)({})->ptr;\n", ec, ec, ptr_expr);
                out << std::format("        for (size_t _di = 0; _di < ({})->len; ++_di) {{ {}(&_elems[_di]); }}\n", ptr_expr, edrop);
                out << "    }\n";
            }
            out << std::format("    cfire_c11_vec_free_elems({}, sizeof({}), _Alignof({}));\n", ptr_expr, ec, ec);
            return;
        }
        if (is_error_type(tid)) {
            out << std::format("    cfire_error_free({});\n", ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Function) {
            out << std::format("    if (({})->drop) ({})->drop(({})->ctx);\n", ptr_expr, ptr_expr, ptr_expr);
            out << std::format("    memset({}, 0, sizeof(*{}));\n", ptr_expr, ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Optional) {
            if (type_needs_drop(td.elem_type)) {
                std::string ih = ensure_type_helpers(td.elem_type);
                out << std::format("    if (({})->has_val) {{ {}(&({})->value); }}\n", ptr_expr, ih, ptr_expr);
            }
            out << std::format("    memset({}, 0, sizeof(*{}));\n", ptr_expr, ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Fallible) {
            out << std::format("    if (({})->is_ok) {{\n", ptr_expr);
            if (td.elem_type.is_valid() && !td.elem_type.is_void() && type_needs_drop(td.elem_type)) {
                std::string oh = ensure_type_helpers(td.elem_type);
                out << std::format("        {}(&({})->data.ok);\n", oh, ptr_expr);
            }
            out << "    } else {\n";
            out << std::format("        cfire_error_free(&({})->data.err);\n", ptr_expr);
            out << "    }\n";
            out << std::format("    memset({}, 0, sizeof(*{}));\n", ptr_expr, ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (type_needs_drop(td.param_types[i])) {
                    std::string fh = ensure_type_helpers(td.param_types[i]);
                    out << std::format("    {}(&({})->_{});\n", fh, ptr_expr, i);
                }
            }
            return;
        }
        if (td.kind == frontend::TypeKind::Array && type_needs_drop(td.elem_type)) {
            std::string eh = ensure_type_helpers(td.elem_type);
            out << std::format("    for (size_t _ai = 0; _ai < {}u; ++_ai) {{ {}(&({})->data[_ai]); }}\n",
                std::max<std::size_t>(1, td.array_len), eh, ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            if (td.name == "abi.OwnedStr") { out << std::format("    cfire_owned_str_free({});\n", ptr_expr); return; }
            if (td.name == "abi.OwnedBytes") { out << std::format("    cfire_owned_bytes_free({});\n", ptr_expr); return; }
            if (td.name == "abi.Error" || td.name == "Error") { out << std::format("    cfire_error_free({});\n", ptr_expr); return; }
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                if (const auto* dfn = find_user_drop_fn_for_struct(sm)) {
                    out << std::format("    {}({});\n", fn_c_name_.at(dfn->sym), ptr_expr);
                }
                for (const auto& f : sm->fields) {
                    if (type_needs_drop(f.type)) {
                        std::string fh = ensure_type_helpers(f.type);
                        out << std::format("    {}(&({})->{});\n", fh, ptr_expr, c_ident(f.name));
                    }
                }
            }
        } else if (td.kind == frontend::TypeKind::NominalEnum) {
            if (const auto* em = find_concrete_enum(mir_, td.name, td.type_args); em && em->is_tagged_union) {
                out << std::format("    switch (({})->tag) {{\n", ptr_expr);
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& v = em->variants[vi];
                    bool vdrop = false;
                    for (frontend::TypeId pt : v.payload_types) if (type_needs_drop(pt)) vdrop = true;
                    if (!vdrop) continue;
                    out << std::format("        case {}: {{\n", vi);
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        if (type_needs_drop(v.payload_types[pi])) {
                            std::string ph = ensure_type_helpers(v.payload_types[pi]);
                            out << std::format("            {}(&({})->payload.v{}._{});\n", ph, ptr_expr, vi, pi);
                        }
                    }
                    out << "            break;\n        }\n";
                }
                out << "        default: break;\n    }\n";
            }
        }
    }

    std::ostringstream deferred_helpers_{};

    auto ensure_type_helpers(frontend::TypeId tid) -> std::string {
        std::string cname = c_type_name(tid);
        std::string tag = c_ident(cname) + std::format("_t{}", tid.index);
        std::string drop_fn = "cfire_drop_" + tag;
        if (!emitted_helper_types_.insert(tag).second) return drop_fn;

        // First recursively ensure child helpers BEFORE emitting parent helper
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Slice && type_needs_drop(td.elem_type)) (void)ensure_type_helpers(td.elem_type);
        else if (td.kind == frontend::TypeKind::Optional && type_needs_drop(td.elem_type)) (void)ensure_type_helpers(td.elem_type);
        else if (td.kind == frontend::TypeKind::Fallible && td.elem_type.is_valid() && !td.elem_type.is_void() && type_needs_drop(td.elem_type)) (void)ensure_type_helpers(td.elem_type);
        else if (td.kind == frontend::TypeKind::Tuple) {
            for (frontend::TypeId p : td.param_types) if (type_needs_drop(p)) (void)ensure_type_helpers(p);
        } else if (td.kind == frontend::TypeKind::Array && type_needs_drop(td.elem_type)) {
            (void)ensure_type_helpers(td.elem_type);
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                for (const auto& f : sm->fields) if (type_needs_drop(f.type)) (void)ensure_type_helpers(f.type);
            }
        } else if (td.kind == frontend::TypeKind::NominalEnum) {
            if (const auto* em = find_concrete_enum(mir_, td.name, td.type_args); em && em->is_tagged_union) {
                for (const auto& v : em->variants) {
                    for (frontend::TypeId pt : v.payload_types) if (type_needs_drop(pt)) (void)ensure_type_helpers(pt);
                }
            }
        }

        // Prototype in forward section if user drop fn is involved (deferred_helpers_ emitted after forward decls!)
        std::ostringstream hb;
        hb << std::format("static inline void {}({}* p) {{\n", drop_fn, cname);
        hb << "    if (!p) return;\n";
        emit_drop_stmt_body(hb, tid, "p");
        hb << "}\n";

        hb << std::format("static inline {} cfire_move_{}({}* p) {{\n", cname, tag, cname);
        hb << std::format("    {} v = *p;\n", cname);
        hb << "    memset(p, 0, sizeof(*p));\n";
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args); sm && sm->has_drop) {
                for (const auto& ir_st : hir_.structs) {
                    if (ir_st.ast.name == sm->name) {
                        for (std::size_t fi = 0; fi < ir_st.ast.fields.size() && fi < ir_st.field_defaults.size(); ++fi) {
                            if (ir_st.field_defaults[fi]) {
                                const auto& fld = ir_st.ast.fields[fi];
                                if (const auto* lit = std::get_if<ir::IrLiteral>(&ir_st.field_defaults[fi]->node)) {
                                    if (lit->kind == frontend::TokenKind::Int) {
                                        hb << std::format("    p->{} = {};\n", c_ident(fld.name), lit->value);
                                    } else if (lit->kind == frontend::TokenKind::KwFalse) {
                                        hb << std::format("    p->{} = false;\n", c_ident(fld.name));
                                    }
                                } else if (const auto* un = std::get_if<ir::IrUnary>(&ir_st.field_defaults[fi]->node)) {
                                    if (un->op == "-" && un->operand) {
                                        if (const auto* lit2 = std::get_if<ir::IrLiteral>(&un->operand->node)) {
                                            hb << std::format("    p->{} = -{};\n", c_ident(fld.name), lit2->value);
                                        }
                                    }
                                }
                            }
                        }
                        break;
                    }
                }
            }
        }
        hb << "    return v;\n}\n";

        hb << std::format("static inline void cfire_assign_{}({}* dst, {} val) {{\n", tag, cname, cname);
        hb << std::format("    {}(dst);\n", drop_fn);
        hb << "    *dst = val;\n}\n";

        // Clone helper (returns an independent copy for owned resources)
        hb << std::format("static inline {} cfire_clone_{}({} v) {{\n", cname, tag, cname);
        if (td.kind == frontend::TypeKind::Str) {
            hb << "    return cfire_c11_str_copy_if_owned(v);\n";
        } else if (td.kind == frontend::TypeKind::Slice) {
            frontend::TypeId el = td.elem_type.is_valid() ? td.elem_type : frontend::TypeId::Int64();
            std::string ec = c_type_name(el);
            if (type_needs_drop(el)) {
                std::string el_tag = c_ident(ec) + std::format("_t{}", el.index);
                hb << std::format("    cfire_owned_vec out = cfire_c11_vec_clone(v, sizeof({}), _Alignof({}));\n", ec, ec);
                hb << std::format("    {}* _el = ({}*)out.ptr;\n", ec, ec);
                hb << std::format("    for (size_t _ci = 0; _ci < out.len; ++_ci) {{ _el[_ci] = cfire_clone_{}(_el[_ci]); }}\n", el_tag);
                hb << "    return out;\n";
            } else {
                hb << std::format("    return cfire_c11_vec_clone(v, sizeof({}), _Alignof({}));\n", ec, ec);
            }
        } else if (is_error_type(tid)) {
            hb << "    cfire_error out = v;\n";
            hb << "    out.message = cfire_c11_str_copy_if_owned(v.message);\n";
            hb << "    out.trace = NULL;\n";
            hb << "    return out;\n";
        } else if (td.kind == frontend::TypeKind::Optional && type_needs_drop(td.elem_type)) {
            std::string el_tag = c_ident(c_type_name(td.elem_type)) + std::format("_t{}", td.elem_type.index);
            hb << std::format("    if (v.has_val) {{ v.value = cfire_clone_{}(v.value); }}\n", el_tag);
            hb << "    return v;\n";
        } else if (td.kind == frontend::TypeKind::Fallible) {
            hb << "    if (v.is_ok) {\n";
            if (td.elem_type.is_valid() && !td.elem_type.is_void() && type_needs_drop(td.elem_type)) {
                std::string el_tag = c_ident(c_type_name(td.elem_type)) + std::format("_t{}", td.elem_type.index);
                hb << std::format("        v.data.ok = cfire_clone_{}(v.data.ok);\n", el_tag);
            }
            hb << "    } else {\n";
            hb << "        v.data.err.message = cfire_c11_str_copy_if_owned(v.data.err.message);\n";
            hb << "        v.data.err.trace = NULL;\n";
            hb << "    }\n    return v;\n";
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (type_needs_drop(td.param_types[i])) {
                    std::string ftag = c_ident(c_type_name(td.param_types[i])) + std::format("_t{}", td.param_types[i].index);
                    hb << std::format("    v._{} = cfire_clone_{}(v._{});\n", i, ftag, i);
                }
            }
            hb << "    return v;\n";
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                for (const auto& f : sm->fields) {
                    if (type_needs_drop(f.type)) {
                        std::string ftag = c_ident(c_type_name(f.type)) + std::format("_t{}", f.type.index);
                        hb << std::format("    v.{} = cfire_clone_{}(v.{});\n", c_ident(f.name), ftag, c_ident(f.name));
                    }
                }
            }
            hb << "    return v;\n";
        } else if (td.kind == frontend::TypeKind::NominalEnum) {
            if (const auto* em = find_concrete_enum(mir_, td.name, td.type_args); em && em->is_tagged_union) {
                hb << "    switch (v.tag) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& v = em->variants[vi];
                    bool vdrop = false;
                    for (frontend::TypeId pt : v.payload_types) if (type_needs_drop(pt)) vdrop = true;
                    if (!vdrop) continue;
                    hb << std::format("        case {}: {{\n", vi);
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        if (type_needs_drop(v.payload_types[pi])) {
                            std::string ptag = c_ident(c_type_name(v.payload_types[pi])) + std::format("_t{}", v.payload_types[pi].index);
                            hb << std::format("            v.payload.v{}._{} = cfire_clone_{}(v.payload.v{}._{});\n",
                                vi, pi, ptag, vi, pi);
                        }
                    }
                    hb << "            break;\n        }\n";
                }
                hb << "        default: break;\n    }\n";
            }
            hb << "    return v;\n";
        } else {
            hb << "    return v;\n";
        }
        hb << "}\n\n";
        deferred_helpers_ << hb.str();
        return drop_fn;
    }

    [[nodiscard]] auto type_helper_tag(frontend::TypeId tid) -> std::string {
        (void)ensure_type_helpers(tid);
        return c_ident(c_type_name(tid)) + std::format("_t{}", tid.index);
    }

    [[nodiscard]] auto needs_eq_helper(frontend::TypeId tid) const -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst ||
            td.kind == frontend::TypeKind::Tuple || td.kind == frontend::TypeKind::Optional ||
            td.kind == frontend::TypeKind::Array || td.kind == frontend::TypeKind::Slice) {
            return true;
        }
        if (td.kind == frontend::TypeKind::NominalEnum) {
            std::string_view en = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            const auto* em = find_concrete_enum(mir_, en, td.type_args);
            return em && em->is_tagged_union;
        }
        return false;
    }

    auto ensure_eq_helper(frontend::TypeId tid) -> std::string {
        std::string tag = c_ident(c_type_name(tid)) + std::format("_t{}", tid.index);
        std::string eq_fn = "cfire_eq_" + tag;
        if (!eq_helper_emitted_.insert(tid.index).second) return eq_fn;

        const auto& td = tt_.get(tid);
        std::string ct = c_type_name(tid);
        auto child_eq = [&](frontend::TypeId ft, std::string_view a, std::string_view b) -> std::string {
            return emit_eq_cmp_expr(ft, a, b);
        };

        std::ostringstream hb;
        hb << std::format("static inline bool {}({} a, {} b) {{\n", eq_fn, ct, ct);
        if (td.kind == frontend::TypeKind::Optional) {
            hb << "    if (a.has_val != b.has_val) return false;\n";
            hb << "    if (!a.has_val) return true;\n";
            if (td.elem_type.is_valid() && !td.elem_type.is_void()) {
                hb << std::format("    return {};\n", child_eq(td.elem_type, "a.value", "b.value"));
            } else {
                hb << "    return true;\n";
            }
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string fa = std::format("a._{}", i);
                std::string fb = std::format("b._{}", i);
                hb << std::format("    if (!({})) return false;\n", child_eq(td.param_types[i], fa, fb));
            }
            hb << "    return true;\n";
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args)) {
                for (const auto& f : sm->fields) {
                    std::string fnm = c_ident(f.name);
                    hb << std::format("    if (!({})) return false;\n", child_eq(f.type, "a." + fnm, "b." + fnm));
                }
            }
            hb << "    return true;\n";
        } else if (td.kind == frontend::TypeKind::NominalEnum) {
            std::string_view en = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* em = find_concrete_enum(mir_, en, td.type_args); em && em->is_tagged_union) {
                hb << "    if (a.tag != b.tag) return false;\n";
                hb << "    switch (a.tag) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& v = em->variants[vi];
                    if (v.payload_types.empty()) continue;
                    hb << std::format("        case {}:\n", vi);
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        std::string va = std::format("a.payload.v{}._{}", vi, pi);
                        std::string vb = std::format("b.payload.v{}._{}", vi, pi);
                        hb << std::format("            if (!({})) return false;\n", child_eq(v.payload_types[pi], va, vb));
                    }
                    hb << "            return true;\n";
                }
                hb << "        default: return true;\n    }\n";
            } else {
                hb << "    return a == b;\n";
            }
        } else if (td.kind == frontend::TypeKind::Array) {
            hb << std::format("    for (size_t _i = 0; _i < {}u; ++_i) {{\n", td.array_len);
            hb << std::format("        if (!({})) return false;\n", child_eq(td.elem_type, "a.data[_i]", "b.data[_i]"));
            hb << "    }\n    return true;\n";
        } else if (td.kind == frontend::TypeKind::Slice) {
            std::string ec = c_type_name(td.elem_type);
            hb << "    if (a.len != b.len) return false;\n";
            hb << "    for (size_t _i = 0; _i < a.len; ++_i) {\n";
            hb << std::format("        if (!({})) return false;\n",
                child_eq(td.elem_type, std::format("((const {}*)a.ptr)[_i]", ec), std::format("((const {}*)b.ptr)[_i]", ec)));
            hb << "    }\n    return true;\n";
        } else {
            hb << "    return a == b;\n";
        }
        hb << "}\n\n";
        deferred_helpers_ << hb.str();
        return eq_fn;
    }

    [[nodiscard]] auto emit_eq_cmp_expr(frontend::TypeId tid, std::string_view a, std::string_view b) -> std::string {
        if (!tid.is_valid() || tid.is_unknown()) return std::format("(({}) == ({}))", a, b);
        const auto& td = tt_.get(tid);
        if (tid == frontend::TypeId::Str()) return std::format("cfire_c11_str_eq({}, {})", a, b);
        if (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str()) {
            return std::format("cfire_c11_str_eq(cfire_c11_str_from_view({}), cfire_c11_str_from_view({}))", a, b);
        }
        if (needs_eq_helper(tid)) {
            std::string fn_nm = ensure_eq_helper(tid);
            return std::format("{}({}, {})", fn_nm, a, b);
        }
        return std::format("(({}) == ({}))", a, b);
    }

    void emit_ownership_helpers(std::ostringstream&) {
        for (frontend::TypeId tid : ordered_types_) {
            if (type_needs_drop(tid)) (void)ensure_type_helpers(tid);
        }
        for (const auto& dg : mir_.drop_glues) {
            if (type_needs_drop(dg.type)) (void)ensure_type_helpers(dg.type);
        }
    }

    void emit_extern_c_decls(std::ostringstream& out) {
        static const std::unordered_set<std::string_view> kInAbiH = {
            "cfire_alloc", "cfire_realloc", "cfire_free",
            "cfire_owned_str_alloc", "cfire_owned_str_copy", "cfire_owned_str_free",
            "cfire_owned_bytes_alloc", "cfire_owned_bytes_copy", "cfire_owned_bytes_free",
            "cfire_owned_vec_free",
            "cfire_error_make", "cfire_error_push_frame", "cfire_error_format_trace", "cfire_error_free",
            "cfire_rt_init", "cfire_rt_set_test_mode", "cfire_rt_is_test_mode",
            "cfire_rt_set_release_build", "cfire_rt_is_release_build",
            "cfire_rt_set_app_icon_path", "cfire_rt_app_icon_path",
            "cfire_fmt_i64", "cfire_fmt_u64", "cfire_fmt_f64", "cfire_fmt_bool", "cfire_fmt_str", "cfire_fmt_ptr",
            "cfire_simd_dot_f32", "cfire_simd_cosine_f32", "cfire_simd_l2_f32",
            "cfire_simd_dot_f32_f64", "cfire_simd_cosine_f32_f64", "cfire_simd_l2_f32_f64",
            "cfire_ct_memeq", "cfire_ct_bytes_eq", "cfire_demangle",
            "cfire_math_atan2", "cfire_math_hypot",
            "cfire_rand_u64", "cfire_rand_f64_unit", "cfire_rand_range_i64", "cfire_rand_bytes",
            "cfire_log_get_level", "cfire_log_set_level", "cfire_log_get_format", "cfire_log_set_format", "cfire_log_write_stderr",
            "cfire_rt_set_process_args", "cfire_cli_argc", "cfire_cli_arg", "cfire_cli_prompt", "cfire_cli_prompt_password"
        };
        std::set<std::string> emitted;
        for (const auto& fn : mir_.functions) {
            if (!fn.is_extern_c) continue;
            if (kInAbiH.contains(fn.debug_name) || !emitted.insert(fn.debug_name).second) continue;
            out << "extern " << c_type_name(fn.return_type) << " " << fn.debug_name << "(";
            if (fn.param_locals.empty()) {
                out << "void";
            } else {
                for (std::size_t i = 0; i < fn.param_locals.size(); ++i) {
                    if (i > 0) out << ", ";
                    const auto& pl = fn.locals[fn.param_locals[i]];
                    out << c_type_name(pl.type) << (pl.is_mut ? "*" : "");
                }
            }
            out << ");\n";
        }
        bool needs_fs_stat = false;
        for (const auto& fn : mir_.functions) {
            if (needs_fs_stat) break;
            if (fn.is_generic_template) continue;
            for (const auto& bb : fn.blocks) {
                if (!std::holds_alternative<ir::MirTermCall>(bb.terminator)) continue;
                const auto& mc = std::get<ir::MirTermCall>(bb.terminator);
                if (const auto* cd = std::get_if<ir::MirCallDirect>(&mc.callee)) {
                    if (mir_.sym_name(cd->sym) == "cfire::abi::fs_stat_into") {
                        needs_fs_stat = true;
                        break;
                    }
                }
            }
        }
        if (needs_fs_stat) {
            out << "#ifndef CFIRE_FS_STAT_INFO_DEFINED\n"
                   "#define CFIRE_FS_STAT_INFO_DEFINED 1\n"
                   "typedef struct cfire_fs_stat_info {\n"
                   "    uint64_t size;\n"
                   "    int64_t  mtime_ms;\n"
                   "    uint32_t mode;\n"
                   "    uint8_t  is_dir;\n"
                   "    uint8_t  is_symlink;\n"
                   "    uint8_t  _pad[2];\n"
                   "} cfire_fs_stat_info;\n"
                   "#endif\n";
            if (!emitted.contains("cfire_fs_stat")) {
                out << "extern cfire_status_t cfire_fs_stat(cfire_str_view path, cfire_fs_stat_info* out_info, cfire_error* out_err);\n";
            }
        }
        out << "\n";
    }

    void emit_globals(std::ostringstream& out) {
        for (const auto& gv : mir_.globals) {
            std::string cname = std::format("cfire_gv_{}", gv.sym);
            out << "static " << c_type_name(gv.type) << " " << cname;
            if (gv.init) {
                if (const auto* uv = std::get_if<ir::MirRvUse>(&*gv.init)) {
                    if (const auto* ci = std::get_if<ir::MirConstInt>(&uv->operand)) {
                        out << " = " << ci->value << ";\n"; continue;
                    }
                    if (const auto* cf = std::get_if<ir::MirConstFloat>(&uv->operand)) {
                        out << " = " << cf->value << ";\n"; continue;
                    }
                    if (const auto* cb = std::get_if<ir::MirConstBool>(&uv->operand)) {
                        out << " = " << (cb->value ? "true" : "false") << ";\n"; continue;
                    }
                    if (const auto* cs = std::get_if<ir::MirConstStr>(&uv->operand)) {
                        std::string dec = decode_cfire_str(cs->value, cs->is_raw);
                        out << " = { (char*)" << c_escape_string(dec)
                            << ", " << dec.size() << "u, 0u };\n";
                        continue;
                    }
                }
            }
            out << " = {0};\n";
        }
        if (!mir_.globals.empty()) out << "\n";
    }

    [[nodiscard]] auto fn_signature_decl(const ir::MirFn& fn, bool for_def) -> std::string {
        std::ostringstream ss;
        ss << c_type_name(fn.return_type) << " " << fn_c_name_.at(fn.sym) << "(";
        std::vector<std::string> params;
        if (fn.is_lifted_closure) {
            params.push_back(for_def ? "void* _ctx" : "void*");
        }
        if (fn.receiver_local) {
            const auto& rl = fn.locals[*fn.receiver_local];
            std::string pt = c_type_name(rl.type) + (rl.is_mut ? "*" : "");
            params.push_back(for_def ? std::format("{} _l{}", pt, rl.id) : pt);
        }
        for (ir::LocalId lid : fn.param_locals) {
            const auto& pl = fn.locals[lid];
            if (fn.is_lifted_closure && pl.debug_name == "_env") continue;
            std::string pt = c_type_name(pl.type) + (pl.is_mut ? "*" : "");
            params.push_back(for_def ? std::format("{} _l{}", pt, pl.id) : pt);
        }
        if (params.empty()) ss << "void";
        else {
            for (std::size_t i = 0; i < params.size(); ++i) {
                if (i > 0) ss << ", ";
                ss << params[i];
            }
        }
        ss << ")";
        return ss.str();
    }

    void emit_fn_forward_decls(std::ostringstream& out) {
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.is_extern_c) continue;
            out << fn_signature_decl(fn, false) << ";\n";
        }
        out << "\n";
        for (const auto& ce : mir_.closure_envs) {
            if (ce.drop_sym == ir::kInvalidId) continue;
            for (const auto& f : ce.fields) {
                if (type_needs_drop(f.type)) (void)ensure_type_helpers(f.type);
            }
        }
        // Emit deferred drop/move/assign/clone/eq inline helpers AFTER user function forward decls (so custom drop() fns are in scope)
        out << deferred_helpers_.str();
        // Emit closure env drop callbacks
        for (const auto& ce : mir_.closure_envs) {
            if (ce.drop_sym == ir::kInvalidId) continue;
            std::string ec = std::format("cfire_cenv_{}", ce.id);
            out << std::format("static void cfire_cenv_drop_{}(void* _ctx) {{\n", ce.id);
            out << "    if (!_ctx) return;\n";
            out << std::format("    {}* _env = ({}*)_ctx;\n", ec, ec);
            for (const auto& f : ce.fields) {
                if (type_needs_drop(f.type)) {
                    std::string dfn = ensure_type_helpers(f.type);
                    out << std::format("    {}(&_env->{});\n", dfn, c_ident(f.name));
                }
            }
            out << std::format("    cfire_free(_ctx, sizeof({}), _Alignof({}));\n", ec, ec);
            out << "}\n";
        }
        if (!mir_.closure_envs.empty()) out << "\n";
    }

    [[nodiscard]] auto local_expr(std::size_t fi, ir::LocalId lid) const -> std::string {
        const auto& lmap = fn_locals_[fi];
        auto it = lmap.find(lid);
        if (it != lmap.end() && it->second.is_mut_param_ptr) {
            return std::format("(*_l{})", lid);
        }
        return std::format("_l{}", lid);
    }

    [[nodiscard]] auto local_addr_expr(std::size_t fi, ir::LocalId lid) const -> std::string {
        const auto& lmap = fn_locals_[fi];
        auto it = lmap.find(lid);
        if (it != lmap.end() && it->second.is_mut_param_ptr) {
            return std::format("_l{}", lid);
        }
        return std::format("&_l{}", lid);
    }

    [[nodiscard]] auto emit_place_expr(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirPlace& p,
        bool is_lvalue_target,
        std::ostringstream& pre,
        const ir::IrSpan& sp
    ) -> std::string {
        std::string cur_expr = local_expr(fi, p.base);
        const auto& lmap = fn_locals_[fi];
        frontend::TypeId cur_t = lmap.at(p.base).mir_type;
        for (std::size_t i = 0; i < p.projections.size(); ++i) {
            const auto& pr = p.projections[i];
            if (std::holds_alternative<ir::MirProjDeref>(pr)) {
                cur_expr = std::format("(*({}))", cur_expr);
                if (cur_t.is_valid()) cur_t = tt_.get(cur_t).elem_type;
            } else if (const auto* te = std::get_if<ir::MirProjTupleElem>(&pr)) {
                cur_expr = std::format("({})._{}", cur_expr, te->idx);
                if (cur_t.is_valid()) {
                    const auto& td = tt_.get(cur_t);
                    if (td.kind == frontend::TypeKind::Tuple && te->idx < td.param_types.size()) cur_t = td.param_types[te->idx];
                }
            } else if (const auto* ix = std::get_if<ir::MirProjIndex>(&pr)) {
                std::string idx_s = local_expr(fi, ix->index_local);
                std::string fesc = c_escape_string(sp.source_path);
                if (cur_t.is_valid() && tt_.get(cur_t).kind == frontend::TypeKind::Array) {
                    const auto& td = tt_.get(cur_t);
                    std::string tmp_idx = fresh_tmp("_ix");
                    pre << std::format("        int64_t {} = (int64_t)({});\n", tmp_idx, idx_s);
                    pre << std::format("        if ({} < 0 || (uint64_t){} >= {}ULL) cfire_c11_panic_at(\"index out of bounds\", {}, {});\n",
                        tmp_idx, tmp_idx, td.array_len, fesc, sp.line);
                    cur_expr = std::format("({}).data[{}]", cur_expr, tmp_idx);
                    cur_t = td.elem_type;
                } else if (cur_t.is_valid() && (tt_.get(cur_t).kind == frontend::TypeKind::Str ||
                           (tt_.get(cur_t).kind == frontend::TypeKind::Borrow && tt_.get(cur_t).elem_type == frontend::TypeId::Str()))) {
                    std::string sv = (tt_.get(cur_t).kind == frontend::TypeKind::Borrow)
                        ? std::format("cfire_c11_str_from_view({})", cur_expr)
                        : cur_expr;
                    cur_expr = std::format("cfire_c11_str_char_at({}, (int64_t)({}), {}, {})", sv, idx_s, fesc, sp.line);
                    cur_t = frontend::TypeId::Char();
                } else {
                    frontend::TypeId el_t = slice_elem_type(cur_t);
                    std::string ec = c_type_name(el_t);
                    if (is_lvalue_target && i + 1 == p.projections.size()) {
                        cur_expr = std::format("((*({}*)cfire_c11_vec_mut_ptr(&({}), (int64_t)({}), sizeof({}), {}, {})))",
                            ec, cur_expr, idx_s, ec, fesc, sp.line);
                    } else {
                        cur_expr = std::format("((*(const {}*)cfire_c11_vec_get_ptr(&({}), (int64_t)({}), sizeof({}), {}, {})))",
                            ec, cur_expr, idx_s, ec, fesc, sp.line);
                    }
                    cur_t = el_t;
                }
            } else if (const auto* dc = std::get_if<ir::MirProjDowncast>(&pr)) {
                if (i + 1 < p.projections.size()) {
                    if (const auto* fld = std::get_if<ir::MirProjField>(&p.projections[i + 1])) {
                        std::string vfield = std::format(".payload.v{}._{}", dc->variant_idx, fld->idx);
                        cur_expr = std::format("({}){}", cur_expr, vfield);
                        if (cur_t.is_valid()) {
                            const auto& td = tt_.get(cur_t);
                            std::string_view en = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                            if (const auto* em = find_concrete_enum(mir_, en, td.type_args)) {
                                if (dc->variant_idx < em->variants.size() && fld->idx < em->variants[dc->variant_idx].payload_types.size()) {
                                    cur_t = em->variants[dc->variant_idx].payload_types[fld->idx];
                                }
                            }
                        }
                        ++i;
                        continue;
                    }
                }
            } else if (const auto* fld = std::get_if<ir::MirProjField>(&pr)) {
                cur_expr = std::format("({}).{}", cur_expr, c_ident(fld->name));
                if (cur_t.is_valid()) {
                    const auto& td = tt_.get(cur_t);
                    std::string_view sn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                    if (const auto* sm = find_concrete_struct(mir_, sn, td.type_args)) {
                        for (const auto& f : sm->fields) {
                            if (f.name == fld->name) { cur_t = f.type; break; }
                        }
                    }
                }
            }
        }
        (void)fn;
        return cur_expr;
    }

    [[nodiscard]] auto emit_operand(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirOperand& op,
        std::ostringstream& pre,
        const ir::IrSpan& sp,
        bool consume_move = true
    ) -> std::string {
        return std::visit([&](const auto& x) -> std::string {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, ir::MirConstInt>) {
                return std::format("((int64_t){})", x.value);
            } else if constexpr (std::is_same_v<T, ir::MirConstFloat>) {
                return std::format("((double)({}))", x.value);
            } else if constexpr (std::is_same_v<T, ir::MirConstBool>) {
                return x.value ? "true" : "false";
            } else if constexpr (std::is_same_v<T, ir::MirConstChar>) {
                auto cp = frontend::decode_char_literal(x.value);
                if (cp) return std::format("((uint32_t)0x{:X}u)", *cp);
                if (!x.value.empty() && std::isdigit(static_cast<unsigned char>(x.value[0]))) {
                    return std::format("((uint32_t){}u)", x.value);
                }
                uint32_t c0 = x.value.empty() ? 0u : static_cast<unsigned char>(x.value[0]);
                return std::format("((uint32_t){}u)", c0);
            } else if constexpr (std::is_same_v<T, ir::MirConstByte>) {
                auto bv = frontend::decode_byte_literal(x.value);
                if (bv) return std::format("((uint8_t)0x{:02X}u)", *bv);
                return std::format("((uint8_t){})", x.value);
            } else if constexpr (std::is_same_v<T, ir::MirConstStr>) {
                std::string dec = decode_cfire_str(x.value, x.is_raw);
                return std::format("cfire_c11_str_lit({}, {}u)", c_escape_string(dec), dec.size());
            } else if constexpr (std::is_same_v<T, ir::MirConstNone>) {
                return "0";
            } else if constexpr (std::is_same_v<T, ir::MirOpCopy>) {
                const auto& linfo = fn_locals_[fi].at(x.local);
                if (linfo.c_type == "void") return "0";
                std::string le = local_expr(fi, x.local);
                if (consume_move && linfo.mir_type.is_valid() && type_needs_drop(linfo.mir_type)) {
                    // Check if move-only struct (can't clone safely without move, only shallow read)
                    const auto& td = tt_.get(linfo.mir_type);
                    std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                    if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args); sm && (sm->has_drop || sm->is_move_only)) {
                        return le;
                    }
                    return std::format("cfire_clone_{}({})", type_helper_tag(linfo.mir_type), le);
                }
                return le;
            } else if constexpr (std::is_same_v<T, ir::MirOpMove>) {
                const auto& linfo = fn_locals_[fi].at(x.local);
                if (linfo.c_type == "void") return "0";
                std::string addr = local_addr_expr(fi, x.local);
                if (consume_move && linfo.mir_type.is_valid() && type_needs_drop(linfo.mir_type)) {
                    if (fn.locals[x.local].is_param && fn.locals[x.local].ownership != ir::MirOwnershipKind::MoveOnly) {
                        const auto& td = tt_.get(linfo.mir_type);
                        std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                        if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args); sm && (sm->has_drop || sm->is_move_only)) {
                            return local_expr(fi, x.local);
                        }
                        return std::format("cfire_clone_{}({})", type_helper_tag(linfo.mir_type), local_expr(fi, x.local));
                    }
                    return std::format("cfire_move_{}({})", type_helper_tag(linfo.mir_type), addr);
                }
                return local_expr(fi, x.local);
            } else if constexpr (std::is_same_v<T, ir::MirOpBorrow> || std::is_same_v<T, ir::MirOpMutBorrow>) {
                const auto& linfo = fn_locals_[fi].at(x.local);
                if (linfo.mir_type == frontend::TypeId::Str()) {
                    return std::format("cfire_c11_str_view_of({})", local_expr(fi, x.local));
                }
                if (linfo.mir_type.is_valid() && tt_.get(linfo.mir_type).kind == frontend::TypeKind::Slice) {
                    return local_expr(fi, x.local);
                }
                return local_addr_expr(fi, x.local);
            } else if constexpr (std::is_same_v<T, ir::MirOpPlaceRead>) {
                std::string pe = emit_place_expr(fi, fn, x.place, false, pre, sp);
                frontend::TypeId pt = place_mir_type(fn, fn_locals_[fi], x.place);
                if (x.is_move && consume_move && pt.is_valid() && type_needs_drop(pt)) {
                    return std::format("cfire_move_{}(&({}))", type_helper_tag(pt), pe);
                }
                if (consume_move && !x.is_move && pt.is_valid() && type_needs_drop(pt)) {
                    const auto& td = tt_.get(pt);
                    std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                    if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args); !(sm && (sm->has_drop || sm->is_move_only))) {
                        return std::format("cfire_clone_{}({})", type_helper_tag(pt), pe);
                    }
                }
                return pe;
            } else if constexpr (std::is_same_v<T, ir::MirOpFnSym>) {
                if (auto it = fn_c_name_.find(x.sym); it != fn_c_name_.end()) return it->second;
                return c_ident(mir_.sym_name(x.sym));
            } else if constexpr (std::is_same_v<T, ir::MirOpGlobalSym>) {
                return std::format("cfire_gv_{}", x.sym);
            } else if constexpr (std::is_same_v<T, ir::MirOpEnumTag>) {
                for (const auto& em : mir_.enums) {
                    if (!em.is_generic_template && em.enum_sym == x.enum_sym) {
                        if (!em.is_tagged_union) {
                            return std::format("((int32_t){})", x.variant_idx);
                        }
                        std::string ec = std::format("cfire_en_{}", c_ident(mir_.sym_name(em.enum_sym)));
                        return std::format("(({}){{ .tag = {} }})", ec, x.variant_idx);
                    }
                }
                return std::format("{}", x.variant_idx);
            }
            return "0";
        }, op);
    }

    [[nodiscard]] static auto coerce_str_arg(const std::string& expr, frontend::TypeId actual, frontend::TypeId target) -> std::string {
        if (!actual.is_valid() || !target.is_valid()) return expr;
        if (actual == target) return expr;
        return expr;
    }

    [[nodiscard]] auto coerce_value_to_type(
        const std::string& expr,
        frontend::TypeId src_t,
        frontend::TypeId dst_t
    ) -> std::string {
        if (!dst_t.is_valid() || dst_t.is_unknown() || dst_t.is_void() || dst_t == src_t) return expr;
        const auto& dtd = tt_.get(dst_t);
        if (dtd.kind == frontend::TypeKind::Borrow && dtd.elem_type == frontend::TypeId::Str()) {
            if (src_t == frontend::TypeId::Str()) return std::format("cfire_c11_str_view_of({})", expr);
        }
        if (dst_t == frontend::TypeId::Str() && src_t.is_valid()) {
            const auto& std_ = tt_.get(src_t);
            if (std_.kind == frontend::TypeKind::Borrow && std_.elem_type == frontend::TypeId::Str()) {
                return std::format("cfire_c11_str_materialize_view({})", expr);
            }
        }
        if (dtd.kind == frontend::TypeKind::Slice &&
            (dtd.elem_type == frontend::TypeId::Uint8() || dtd.elem_type == frontend::TypeId::Byte()) &&
            src_t.is_valid()) {
            const auto& std_ = tt_.get(src_t);
            if (src_t == frontend::TypeId::Str()) {
                return std::format("cfire_c11_bytes_view_from_str({})", expr);
            }
            if (std_.kind == frontend::TypeKind::Borrow && std_.elem_type == frontend::TypeId::Str()) {
                return std::format("cfire_c11_bytes_view_from_view({})", expr);
            }
        }
        if (dtd.kind == frontend::TypeKind::Optional) {
            if (src_t.is_unknown() || (src_t.is_valid() && tt_.get(src_t).kind != frontend::TypeKind::Optional)) {
                std::string inner = (dtd.elem_type.is_valid() && !dtd.elem_type.is_void())
                    ? coerce_value_to_type(expr, src_t, dtd.elem_type)
                    : expr;
                return std::format("(({}){{ .has_val = 1, .value = {} }})", c_type_name(dst_t), inner);
            }
        }
        if (dtd.kind == frontend::TypeKind::Fallible) {
            if (is_error_type(src_t)) {
                return std::format("(({}){{ .is_ok = 0, .data = {{ .err = {} }} }})", c_type_name(dst_t), expr);
            }
            if (src_t.is_valid() && tt_.get(src_t).kind != frontend::TypeKind::Fallible) {
                std::string inner = (dtd.elem_type.is_valid() && !dtd.elem_type.is_void())
                    ? coerce_value_to_type(expr, src_t, dtd.elem_type)
                    : expr;
                return std::format("(({}){{ .is_ok = 1, .data = {{ .ok = {} }} }})", c_type_name(dst_t), inner);
            }
        }
        return expr;
    }

    [[nodiscard]] auto emit_assign_to_place(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirPlace& dst,
        frontend::TypeId dst_t,
        const std::string& rhs_expr,
        std::ostringstream& pre,
        const ir::IrSpan& sp
    ) -> std::string {
        const auto& lmap = fn_locals_[fi];
        auto lit = lmap.find(dst.base);
        if ((lit != lmap.end() && lit->second.c_type == "void") ||
            (dst_t.is_valid() && (dst_t.is_void() || dst_t.is_never()))) {
            return (rhs_expr.empty() || rhs_expr == "0")
                ? std::string{}
                : std::format("        (void)({});\n", rhs_expr);
        }
        std::string pe = emit_place_expr(fi, fn, dst, true, pre, sp);
        if (dst_t.is_valid() && type_needs_drop(dst_t)) {
            return std::format("        cfire_assign_{}(&({}), {});\n", type_helper_tag(dst_t), pe, rhs_expr);
        }
        return std::format("        {} = {};\n", pe, rhs_expr);
    }

    [[nodiscard]] static auto parse_spec_str(std::string_view spec) -> ir::MirFmtSpec {
        ir::MirFmtSpec s{};
        std::size_t pos = 0;
        if (spec.size() >= 2 && (spec[1] == '<' || spec[1] == '>' || spec[1] == '^') &&
            spec[0] != '{' && spec[0] != '}') {
            s.fill = spec[0];
            s.align = spec[1];
            pos += 2;
        } else if (!spec.empty() && (spec[0] == '<' || spec[0] == '>' || spec[0] == '^')) {
            s.align = spec[0];
            pos += 1;
        }
        if (pos < spec.size() && (spec[pos] == '+' || spec[pos] == '-' || spec[pos] == ' ')) s.sign = spec[pos++];
        if (pos < spec.size() && spec[pos] == '#') { s.alt = true; ++pos; }
        if (pos < spec.size() && spec[pos] == '0') { s.zero = true; ++pos; }
        if (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
            std::int32_t w = 0;
            while (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
                if (w < 1000000) w = w * 10 + static_cast<std::int32_t>(spec[pos] - '0');
                ++pos;
            }
            s.width = w;
        }
        if (pos < spec.size() && spec[pos] == '.') {
            ++pos;
            std::int32_t p = 0;
            while (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
                if (p < 1000000) p = p * 10 + static_cast<std::int32_t>(spec[pos] - '0');
                ++pos;
            }
            s.prec = p;
        }
        if (pos < spec.size()) s.type = spec[pos];
        return s;
    }

    void emit_fmt_append_val_buf_name(
        std::size_t fi,
        const ir::MirFn& fn,
        std::ostringstream& out,
        const std::string& buf_var,
        const ir::MirOperand& val_op,
        const ir::MirFmtSpec& spec,
        const ir::IrSpan& sp
    ) {
        std::string spec_init = std::format(
            "((cfire_fmt_spec){{ .fill = {}, .align = {}, .sign = {}, .type = {}, .alt = {}, .zero = {}, ._pad = 0, .width = {}, .prec = {} }})",
            static_cast<int>(static_cast<unsigned char>(spec.fill)),
            static_cast<int>(static_cast<unsigned char>(spec.align)),
            static_cast<int>(static_cast<unsigned char>(spec.sign)),
            static_cast<int>(static_cast<unsigned char>(spec.type)),
            spec.alt ? 1 : 0,
            spec.zero ? 1 : 0,
            spec.width,
            spec.prec);
        frontend::TypeId vt = operand_mir_type(fn, fn_locals_[fi], val_op);
        std::string val_s = emit_operand(fi, fn, val_op, out, sp, false);
        const auto& vd = tt_.get(vt);
        if (vt == frontend::TypeId::Str()) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str(cfire_c11_str_view_of({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::Borrow && vd.elem_type == frontend::TypeId::Str()) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str({}, {}));\n", buf_var, val_s, spec_init);
        } else if (vt == frontend::TypeId::Bool()) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_bool(({}) ? 1 : 0, {}));\n", buf_var, val_s, spec_init);
        } else if (vt == frontend::TypeId::Char()) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_c11_fmt_char_val((uint32_t)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::Float32 || vd.kind == frontend::TypeKind::Float64) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_f64((double)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::Uint8 || vd.kind == frontend::TypeKind::Uint16 ||
                   vd.kind == frontend::TypeKind::Uint32 || vd.kind == frontend::TypeKind::Uint64 ||
                   vd.kind == frontend::TypeKind::Usize || vd.kind == frontend::TypeKind::Byte) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_u64((uint64_t)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::RawPtr || vd.kind == frontend::TypeKind::MutPtr) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_ptr((const void*)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vt == frontend::TypeId::Error() || vd.name == "Error") {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str(cfire_c11_str_view_of(({}).message), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::NominalEnum) {
            if (const auto* em = find_concrete_enum(mir_, vd.name, vd.type_args)) {
                out << std::format("        {{ const char* _ename = \"?\"; int32_t _etag = {};\n",
                    em->is_tagged_union ? std::format("({}).tag", val_s) : val_s);
                out << "          switch (_etag) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    out << std::format("            case {}: _ename = {}; break;\n", vi, c_escape_string(em->variants[vi].name));
                }
                out << "            default: break;\n          }\n";
                out << std::format("          cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str((cfire_str_view){{ _ename, strlen(_ename) }}, {})); }}\n",
                    buf_var, spec_init);
            }
        } else {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_i64((int64_t)({}), {}));\n", buf_var, val_s, spec_init);
        }
    }

    void emit_fmt_append_val(
        std::size_t fi,
        const ir::MirFn& fn,
        std::ostringstream& out,
        const ir::MirStmtFmtAppendVal& fv
    ) {
        emit_fmt_append_val_buf_name(fi, fn, out, std::format("_fmt_{}", fv.buf), fv.value, fv.spec, fv.span);
    }

    void emit_binary_rvalue(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirPlace& dst,
        frontend::TypeId dst_t,
        const ir::MirRvBinary& b,
        std::ostringstream& out,
        const ir::IrSpan& sp
    ) {
        frontend::TypeId lt = operand_mir_type(fn, fn_locals_[fi], b.left);
        frontend::TypeId rt = operand_mir_type(fn, fn_locals_[fi], b.right);
        std::string ls = emit_operand(fi, fn, b.left, out, sp, false);
        std::string rs = emit_operand(fi, fn, b.right, out, sp, false);
        std::string fesc = c_escape_string(sp.source_path);
        const auto& ltd = tt_.get(lt);
        const auto& rtd = tt_.get(rt);

        auto is_unsigned_kind = [](frontend::TypeKind k) {
            return k == frontend::TypeKind::Uint8 || k == frontend::TypeKind::Uint16 ||
                   k == frontend::TypeKind::Uint32 || k == frontend::TypeKind::Uint64 ||
                   k == frontend::TypeKind::Usize || k == frontend::TypeKind::Byte;
        };
        auto is_signed_kind = [](frontend::TypeKind k) {
            return k == frontend::TypeKind::Int8 || k == frontend::TypeKind::Int16 ||
                   k == frontend::TypeKind::Int32 || k == frontend::TypeKind::Int64 ||
                   k == frontend::TypeKind::Isize;
        };
        auto is_str_like = [](const frontend::TypeDesc& td, frontend::TypeId t) {
            return t == frontend::TypeId::Str() || (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str());
        };
        auto as_owned_str = [&](const std::string& s, frontend::TypeId t, const frontend::TypeDesc& td) {
            return (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str())
                ? std::format("cfire_c11_str_from_view({})", s)
                : ((void)t, s);
        };

        std::string expr;
        if (b.str_concat || (b.op == "+" && (is_str_like(ltd, lt) || is_str_like(rtd, rt)))) {
            expr = std::format("cfire_c11_str_concat({}, {})", as_owned_str(ls, lt, ltd), as_owned_str(rs, rt, rtd));
        } else if ((b.op == "==" || b.op == "!=" || b.op == "<" || b.op == "<=" || b.op == ">" || b.op == ">=") &&
                   is_str_like(ltd, lt) && is_str_like(rtd, rt)) {
            std::string a = as_owned_str(ls, lt, ltd);
            std::string c = as_owned_str(rs, rt, rtd);
            if (b.op == "==") expr = std::format("cfire_c11_str_eq({}, {})", a, c);
            else if (b.op == "!=") expr = std::format("!cfire_c11_str_eq({}, {})", a, c);
            else expr = std::format("(cfire_c11_str_cmp({}, {}) {} 0)", a, c, b.op);
        } else if (ltd.kind == frontend::TypeKind::Float32 || ltd.kind == frontend::TypeKind::Float64 ||
                   rtd.kind == frontend::TypeKind::Float32 || rtd.kind == frontend::TypeKind::Float64) {
            if (b.op == "%") {
                expr = (ltd.kind == frontend::TypeKind::Float32 && rtd.kind == frontend::TypeKind::Float32)
                    ? std::format("fmodf((float)({}), (float)({}))", ls, rs)
                    : std::format("fmod((double)({}), (double)({}))", ls, rs);
            } else {
                expr = std::format("(({}) {} ({}))", ls, b.op, rs);
            }
        } else if (b.op == "==" || b.op == "!=" || b.op == "<" || b.op == "<=" || b.op == ">" || b.op == ">=") {
            // Handle Optional == / != and signed vs unsigned cmp cleanly
            if (ltd.kind == frontend::TypeKind::Optional || rtd.kind == frontend::TypeKind::Optional) {
                if (std::holds_alternative<ir::MirConstNone>(b.right)) {
                    expr = std::format("(({}).has_val {} 0)", ls, b.op == "==" ? "==" : "!=");
                } else if (std::holds_alternative<ir::MirConstNone>(b.left)) {
                    expr = std::format("(({}).has_val {} 0)", rs, b.op == "==" ? "==" : "!=");
                } else {
                    expr = emit_eq_cmp_expr(lt, ls, rs);
                    if (b.op == "!=") expr = "!(" + expr + ")";
                }
            } else if ((b.op == "==" || b.op == "!=") && (needs_eq_helper(lt) || needs_eq_helper(rt))) {
                frontend::TypeId cmp_t = needs_eq_helper(lt) ? lt : rt;
                expr = emit_eq_cmp_expr(cmp_t, ls, rs);
                if (b.op == "!=") expr = "!(" + expr + ")";
            } else if (is_signed_kind(ltd.kind) && is_unsigned_kind(rtd.kind)) {
                if (b.op == "==") expr = std::format("((int64_t)({}) >= 0 && (uint64_t)((int64_t)({})) == (uint64_t)({}))", ls, ls, rs);
                else if (b.op == "!=") expr = std::format("((int64_t)({}) < 0 || (uint64_t)((int64_t)({})) != (uint64_t)({}))", ls, ls, rs);
                else if (b.op == "<") expr = std::format("((int64_t)({}) < 0 || (uint64_t)((int64_t)({})) < (uint64_t)({}))", ls, ls, rs);
                else if (b.op == "<=") expr = std::format("((int64_t)({}) < 0 || (uint64_t)((int64_t)({})) <= (uint64_t)({}))", ls, ls, rs);
                else if (b.op == ">") expr = std::format("((int64_t)({}) >= 0 && (uint64_t)((int64_t)({})) > (uint64_t)({}))", ls, ls, rs);
                else expr = std::format("((int64_t)({}) >= 0 && (uint64_t)((int64_t)({})) >= (uint64_t)({}))", ls, ls, rs);
            } else if (is_unsigned_kind(ltd.kind) && is_signed_kind(rtd.kind)) {
                if (b.op == "==") expr = std::format("((int64_t)({}) >= 0 && (uint64_t)({}) == (uint64_t)((int64_t)({})))", rs, ls, rs);
                else if (b.op == "!=") expr = std::format("((int64_t)({}) < 0 || (uint64_t)({}) != (uint64_t)((int64_t)({})))", rs, ls, rs);
                else if (b.op == "<") expr = std::format("((int64_t)({}) >= 0 && (uint64_t)({}) < (uint64_t)((int64_t)({})))", rs, ls, rs);
                else if (b.op == "<=") expr = std::format("((int64_t)({}) >= 0 && (uint64_t)({}) <= (uint64_t)((int64_t)({})))", rs, ls, rs);
                else if (b.op == ">") expr = std::format("((int64_t)({}) < 0 || (uint64_t)({}) > (uint64_t)((int64_t)({})))", rs, ls, rs);
                else expr = std::format("((int64_t)({}) < 0 || (uint64_t)({}) >= (uint64_t)((int64_t)({})))", rs, ls, rs);
            } else {
                expr = std::format("(({}) {} ({}))", ls, b.op, rs);
            }
        } else if (is_unsigned_kind(ltd.kind) || is_unsigned_kind(dst_t.is_valid() ? tt_.get(dst_t).kind : frontend::TypeKind::Unknown)) {
            unsigned width = (dst_t == frontend::TypeId::Uint8() || dst_t == frontend::TypeId::Byte()) ? 8u
                : (dst_t == frontend::TypeId::Uint16() ? 16u : (dst_t == frontend::TypeId::Uint32() ? 32u : 64u));
            uint64_t mask = (width == 64u) ? UINT64_MAX : ((UINT64_C(1) << width) - 1u);
            if (b.op == "+") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_add_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_unsigned_val((uint64_t)({}) + (uint64_t)({}), {}ULL, \"+\", {}, {})", ls, rs, mask, fesc, sp.line);
            } else if (b.op == "-") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_sub_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_unsigned_val((uint64_t)({}) - (uint64_t)({}), {}ULL, \"-\", {}, {})", ls, rs, mask, fesc, sp.line);
            } else if (b.op == "*") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_mul_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_unsigned_val((uint64_t)({}) * (uint64_t)({}), {}ULL, \"*\", {}, {})", ls, rs, mask, fesc, sp.line);
            } else if (b.op == "/") {
                expr = std::format("cfire_c11_div_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line);
            } else if (b.op == "%") {
                expr = std::format("cfire_c11_mod_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line);
            } else if (b.op == "<<") {
                expr = std::format("(cfire_c11_shl_u64((uint64_t)({}), (uint64_t)({}), {}u, {}, {}) & {}ULL)", ls, rs, width, fesc, sp.line, mask);
            } else if (b.op == ">>") {
                expr = std::format("cfire_c11_shr_u64((uint64_t)({}), (uint64_t)({}), {}u, {}, {})", ls, rs, width, fesc, sp.line);
            } else {
                expr = std::format("((uint64_t)({}) {} (uint64_t)({}))", ls, b.op, rs);
            }
            if (dst_t.is_valid() && !dst_t.is_void() && dst_t != frontend::TypeId::Bool()) {
                expr = std::format("(({})({}))", c_type_name(dst_t), expr);
            }
        } else {
            unsigned width = (dst_t == frontend::TypeId::Int8()) ? 8u
                : (dst_t == frontend::TypeId::Int16() ? 16u : (dst_t == frontend::TypeId::Int32() ? 32u : 64u));
            int64_t lo = (width == 8u) ? -128 : ((width == 16u) ? -32768 : INT32_MIN);
            int64_t hi = (width == 8u) ? 127 : ((width == 16u) ? 32767 : INT32_MAX);
            if (b.op == "+") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_add_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_signed_val((int64_t)({}) + (int64_t)({}), {}LL, {}LL, \"+\", {}, {})", ls, rs, lo, hi, fesc, sp.line);
            } else if (b.op == "-") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_sub_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_signed_val((int64_t)({}) - (int64_t)({}), {}LL, {}LL, \"-\", {}, {})", ls, rs, lo, hi, fesc, sp.line);
            } else if (b.op == "*") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_mul_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_signed_val((int64_t)({}) * (int64_t)({}), {}LL, {}LL, \"*\", {}, {})", ls, rs, lo, hi, fesc, sp.line);
            } else if (b.op == "/") {
                expr = std::format("cfire_c11_div_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line);
            } else if (b.op == "%") {
                expr = std::format("cfire_c11_mod_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line);
            } else if (b.op == "<<") {
                expr = std::format("cfire_c11_shl_i64((int64_t)({}), (int64_t)({}), {}u, {}, {})", ls, rs, width, fesc, sp.line);
            } else if (b.op == ">>") {
                expr = std::format("cfire_c11_shr_i64((int64_t)({}), (int64_t)({}), {}u, {}, {})", ls, rs, width, fesc, sp.line);
            } else {
                expr = std::format("(({}) {} ({}))", ls, b.op, rs);
            }
            if (dst_t.is_valid() && !dst_t.is_void() && dst_t != frontend::TypeId::Bool()) {
                expr = std::format("(({})({}))", c_type_name(dst_t), expr);
            }
        }
        out << emit_assign_to_place(fi, fn, dst, dst_t, expr, out, sp);
    }

    [[nodiscard]] auto emit_checked_scalar_cast_expr(
        const std::string& val,
        frontend::TypeId st,
        frontend::TypeId dt,
        std::string_view op_name,
        const std::string& fesc,
        int line
    ) -> std::string {
        const auto& std_ = tt_.get(st);
        const auto& dtd = tt_.get(dt);
        std::string dc = c_type_name(dt);
        if (op_name == "wrapping_as") {
            return std::format("(({})({}))", dc, val);
        }
        if (dtd.kind == frontend::TypeKind::Float32 || dtd.kind == frontend::TypeKind::Float64) {
            return std::format("(({})({}))", dc, val);
        }
        if (std_.kind == frontend::TypeKind::Float32 || std_.kind == frontend::TypeKind::Float64) {
            bool is_u = (dtd.kind == frontend::TypeKind::Uint8 || dtd.kind == frontend::TypeKind::Uint16 ||
                         dtd.kind == frontend::TypeKind::Uint32 || dtd.kind == frontend::TypeKind::Uint64 ||
                         dtd.kind == frontend::TypeKind::Usize || dtd.kind == frontend::TypeKind::Byte ||
                         dtd.kind == frontend::TypeKind::Char);
            if (is_u) {
                uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                    : (dt == frontend::TypeId::Uint16() ? 65535ULL
                    : (dt == frontend::TypeId::Uint32() || dt == frontend::TypeId::Char() ? 4294967295ULL : UINT64_MAX));
                return std::format("(({})cfire_c11_f64_to_unsigned((double)({}), {}ULL, {}, {}))", dc, val, hi, fesc, line);
            }
            std::string lo_s = (dt == frontend::TypeId::Int8()) ? "-128LL" : (dt == frontend::TypeId::Int16() ? "-32768LL" : (dt == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
            std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
            return std::format("(({})cfire_c11_f64_to_signed((double)({}), {}, {}, {}, {}))", dc, val, lo_s, hi_s, fesc, line);
        }
        if (op_name == "byte_cast" || op_name == "char_cast" || dtd.kind != frontend::TypeKind::Bool) {
            bool dst_u = (dtd.kind == frontend::TypeKind::Uint8 || dtd.kind == frontend::TypeKind::Uint16 ||
                          dtd.kind == frontend::TypeKind::Uint32 || dtd.kind == frontend::TypeKind::Uint64 ||
                          dtd.kind == frontend::TypeKind::Usize || dtd.kind == frontend::TypeKind::Byte ||
                          dtd.kind == frontend::TypeKind::Char);
            bool src_u = (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                          std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                          std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte ||
                          std_.kind == frontend::TypeKind::Char);
            if (!src_u && dst_u) {
                uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                    : (dt == frontend::TypeId::Uint16() ? 65535ULL
                    : (dt == frontend::TypeId::Uint32() ? 4294967295ULL
                    : (dt == frontend::TypeId::Char() ? 0x10FFFFULL : UINT64_MAX)));
                return std::format("(({})cfire_c11_narrow_s2u((int64_t)({}), {}ULL, {}, {}))", dc, val, hi, fesc, line);
            }
            if (src_u && !dst_u) {
                std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
                return std::format("(({})cfire_c11_narrow_u2s((uint64_t)({}), {}, {}, {}))", dc, val, hi_s, fesc, line);
            }
            if (dst_u && src_u) {
                uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                    : (dt == frontend::TypeId::Uint16() ? 65535ULL
                    : (dt == frontend::TypeId::Uint32() ? 4294967295ULL
                    : (dt == frontend::TypeId::Char() ? 0x10FFFFULL : UINT64_MAX)));
                return std::format("(({})cfire_c11_narrow_u2u((uint64_t)({}), {}ULL, {}, {}))", dc, val, hi, fesc, line);
            }
            std::string lo_s = (dt == frontend::TypeId::Int8()) ? "-128LL" : (dt == frontend::TypeId::Int16() ? "-32768LL" : (dt == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
            std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
            return std::format("(({})cfire_c11_narrow_signed((int64_t)({}), {}, {}, {}, {}))", dc, val, lo_s, hi_s, fesc, line);
        }
        return std::format("(({})({}))", dc, val);
    }

    void emit_assign_stmt(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirStmtAssign& asg,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        frontend::TypeId dst_t = place_mir_type(fn, lmap, asg.place);
        std::string fesc = c_escape_string(asg.span.source_path);

        if (const auto* uv = std::get_if<ir::MirRvUse>(&asg.rvalue)) {
            if (std::holds_alternative<ir::MirConstNone>(uv->operand) &&
                dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional) {
                std::string z = std::format("(({}){{0}})", c_type_name(dst_t));
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, z, out, asg.span);
                return;
            }
            frontend::TypeId src_t = operand_mir_type(fn, lmap, uv->operand);
            bool dst_is_borrow = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Borrow) ||
                                 (asg.place.projections.empty() && asg.place.base < fn.locals.size() &&
                                  fn.locals[asg.place.base].ownership == ir::MirOwnershipKind::Borrow);
            std::string val = emit_operand(fi, fn, uv->operand, out, asg.span, !dst_is_borrow);
            val = coerce_value_to_type(val, src_t, dst_t);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, val, out, asg.span);
            return;
        }
        if (const auto* mo = std::get_if<ir::MirRvMaterializeOwned>(&asg.rvalue)) {
            frontend::TypeId st = operand_mir_type(fn, lmap, mo->operand);
            const bool src_is_borrow_str = st.is_valid() && tt_.get(st).kind == frontend::TypeKind::Borrow &&
                                           tt_.get(st).elem_type == frontend::TypeId::Str();
            std::string val = emit_operand(fi, fn, mo->operand, out, asg.span, !src_is_borrow_str);
            if (mo->is_text || dst_t == frontend::TypeId::Str()) {
                if (src_is_borrow_str) {
                    val = std::format("cfire_c11_str_materialize_view({})", val);
                } else if (st.is_valid() && tt_.get(st).kind == frontend::TypeKind::Borrow) {
                    val = std::format("cfire_c11_str_materialize(cfire_c11_str_from_view({}))", val);
                } else {
                    val = std::format("cfire_c11_str_materialize({})", val);
                }
            } else if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Slice) {
                frontend::TypeId el = slice_elem_type(dst_t);
                std::string ec = c_type_name(el);
                val = std::format("cfire_c11_vec_materialize_owned({}, sizeof({}), _Alignof({}))", val, ec, ec);
            }
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, val, out, asg.span);
            return;
        }
        if (const auto* un = std::get_if<ir::MirRvUnary>(&asg.rvalue)) {
            frontend::TypeId ot = operand_mir_type(fn, lmap, un->operand);
            std::string expr;
            if (un->op == "-") {
                if (const auto* ci = std::get_if<ir::MirConstInt>(&un->operand)) {
                    if (ci->value == "9223372036854775808") {
                        expr = (dst_t.is_valid() && dst_t != frontend::TypeId::Int64())
                            ? std::format("(({})INT64_MIN)", c_type_name(dst_t))
                            : std::string("INT64_MIN");
                    } else {
                        expr = (dst_t.is_valid() && dst_t != frontend::TypeId::Int64())
                            ? std::format("(({})(-((int64_t){})))", c_type_name(dst_t), ci->value)
                            : std::format("(-((int64_t){}))", ci->value);
                    }
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                    return;
                }
                std::string val = emit_operand(fi, fn, un->operand, out, asg.span);
                const auto& otd = tt_.get(ot);
                if (otd.kind == frontend::TypeKind::Float32 || otd.kind == frontend::TypeKind::Float64) {
                    expr = std::format("(-({}))", val);
                } else if (ot == frontend::TypeId::Int64()) {
                    expr = std::format("cfire_c11_neg_i64((int64_t)({}), {}, {})", val, fesc, asg.span.line);
                } else {
                    expr = std::format("(({})cfire_c11_neg_i64((int64_t)({}), {}, {}))", c_type_name(dst_t), val, fesc, asg.span.line);
                }
            } else {
                std::string val = emit_operand(fi, fn, un->operand, out, asg.span);
                expr = std::format("({}({}))", un->op, val);
            }
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            return;
        }
        if (const auto* b = std::get_if<ir::MirRvBinary>(&asg.rvalue)) {
            emit_binary_rvalue(fi, fn, asg.place, dst_t, *b, out, asg.span);
            return;
        }
        if (const auto* ca = std::get_if<ir::MirRvCast>(&asg.rvalue)) {
            frontend::TypeId st = operand_mir_type(fn, lmap, ca->operand);
            frontend::TypeId dt = ca->target_type.is_valid() ? ca->target_type : dst_t;
            std::string val = emit_operand(fi, fn, ca->operand, out, asg.span);
            std::string dc = c_type_name(dt);
            const auto& dtd = tt_.get(dt);
            const auto& std_ = tt_.get(st);
            std::string expr;
            if (ca->op == "try_as") {
                frontend::TypeId it = (dtd.kind == frontend::TypeKind::Optional && dtd.elem_type.is_valid()) ? dtd.elem_type : dt;
                const auto& itd = tt_.get(it);
                std::string ic = c_type_name(it);
                std::string oc = (dtd.kind == frontend::TypeKind::Optional) ? dc : c_type_name(dst_t);
                std::string ov = fresh_tmp("_try");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                bool dst_u = (itd.kind == frontend::TypeKind::Uint8 || itd.kind == frontend::TypeKind::Uint16 ||
                              itd.kind == frontend::TypeKind::Uint32 || itd.kind == frontend::TypeKind::Uint64 ||
                              itd.kind == frontend::TypeKind::Usize || itd.kind == frontend::TypeKind::Byte ||
                              itd.kind == frontend::TypeKind::Char);
                bool src_u = (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                              std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                              std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte ||
                              std_.kind == frontend::TypeKind::Char);
                if (std_.kind == frontend::TypeKind::Float32 || std_.kind == frontend::TypeKind::Float64) {
                    if (dst_u) {
                        uint64_t hi = (it == frontend::TypeId::Uint8() || it == frontend::TypeId::Byte()) ? 255ULL
                            : (it == frontend::TypeId::Uint16() ? 65535ULL
                            : (it == frontend::TypeId::Uint32() || it == frontend::TypeId::Char() ? 4294967295ULL : UINT64_MAX));
                        std::string iv = fresh_tmp("_tiu");
                        out << std::format("        uint64_t {} = 0; if (cfire_c11_try_f64_to_unsigned((double)({}), {}ULL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                            iv, val, hi, iv, ov, ov, ic, iv);
                    } else {
                        int64_t lo = (it == frontend::TypeId::Int8()) ? -128LL : (it == frontend::TypeId::Int16() ? -32768LL : (it == frontend::TypeId::Int32() ? INT32_MIN : INT64_MIN));
                        int64_t hi = (it == frontend::TypeId::Int8()) ? 127LL : (it == frontend::TypeId::Int16() ? 32767LL : (it == frontend::TypeId::Int32() ? INT32_MAX : INT64_MAX));
                        std::string iv = fresh_tmp("_tis");
                        out << std::format("        int64_t {} = 0; if (cfire_c11_try_f64_to_signed((double)({}), {}LL, {}LL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                            iv, val, lo, hi, iv, ov, ov, ic, iv);
                    }
                } else if (!src_u && dst_u) {
                    uint64_t hi = (it == frontend::TypeId::Uint8() || it == frontend::TypeId::Byte()) ? 255ULL
                        : (it == frontend::TypeId::Uint16() ? 65535ULL
                        : (it == frontend::TypeId::Uint32() ? 4294967295ULL : (it == frontend::TypeId::Char() ? 0x10FFFFULL : UINT64_MAX)));
                    std::string iv = fresh_tmp("_tiu");
                    out << std::format("        uint64_t {} = 0; if (cfire_c11_try_s2u((int64_t)({}), {}ULL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                        iv, val, hi, iv, ov, ov, ic, iv);
                } else if (src_u && !dst_u) {
                    int64_t hi = (it == frontend::TypeId::Int8()) ? 127LL : (it == frontend::TypeId::Int16() ? 32767LL : (it == frontend::TypeId::Int32() ? INT32_MAX : INT64_MAX));
                    std::string iv = fresh_tmp("_tis");
                    out << std::format("        int64_t {} = 0; if (cfire_c11_try_u2s((uint64_t)({}), {}LL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                        iv, val, hi, iv, ov, ov, ic, iv);
                } else if (dst_u && src_u) {
                    uint64_t hi = (it == frontend::TypeId::Uint8() || it == frontend::TypeId::Byte()) ? 255ULL
                        : (it == frontend::TypeId::Uint16() ? 65535ULL
                        : (it == frontend::TypeId::Uint32() ? 4294967295ULL : (it == frontend::TypeId::Char() ? 0x10FFFFULL : UINT64_MAX)));
                    std::string iv = fresh_tmp("_tiu");
                    out << std::format("        uint64_t {} = 0; if (cfire_c11_try_u2u((uint64_t)({}), {}ULL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                        iv, val, hi, iv, ov, ov, ic, iv);
                } else {
                    std::string iv = fresh_tmp("_tis");
                    std::string lo_s = (it == frontend::TypeId::Int8()) ? "-128LL" : (it == frontend::TypeId::Int16() ? "-32768LL" : (it == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
                    std::string hi_s = (it == frontend::TypeId::Int8()) ? "127LL" : (it == frontend::TypeId::Int16() ? "32767LL" : (it == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
                    out << std::format("        int64_t {} = 0; if (cfire_c11_try_signed((int64_t)({}), {}, {}, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                        iv, val, lo_s, hi_s, iv, ov, ov, ic, iv);
                }
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, ov, out, asg.span);
                return;
            }
            if (ca->op == "str_cast" || dt == frontend::TypeId::Str()) {
                const std::string def_spec = "((cfire_fmt_spec){ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 })";
                if (st == frontend::TypeId::Str()) expr = std::format("cfire_c11_str_copy_if_owned({})", val);
                else if (std_.kind == frontend::TypeKind::Borrow && std_.elem_type == frontend::TypeId::Str()) expr = std::format("cfire_c11_str_from_view({})", val);
                else if (st == frontend::TypeId::Char()) expr = std::format("cfire_c11_fmt_char_val((uint32_t)({}), {})", val, def_spec);
                else if (st == frontend::TypeId::Bool()) expr = std::format("cfire_fmt_bool(({}) ? 1 : 0, {})", val, def_spec);
                else if (std_.kind == frontend::TypeKind::Float32 || std_.kind == frontend::TypeKind::Float64) expr = std::format("cfire_fmt_f64((double)({}), {})", val, def_spec);
                else if (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                         std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                         std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte) {
                    expr = std::format("cfire_fmt_u64((uint64_t)({}), {})", val, def_spec);
                } else {
                    expr = std::format("cfire_fmt_i64((int64_t)({}), {})", val, def_spec);
                }
            } else if (ca->op == "wrapping_as") {
                expr = std::format("(({})({}))", dc, val);
            } else if (ca->op == "saturating_as") {
                if (std_.kind == frontend::TypeKind::Float32 || std_.kind == frontend::TypeKind::Float64) {
                    if (dtd.kind == frontend::TypeKind::Uint8 || dtd.kind == frontend::TypeKind::Uint16 ||
                        dtd.kind == frontend::TypeKind::Uint32 || dtd.kind == frontend::TypeKind::Uint64 ||
                        dtd.kind == frontend::TypeKind::Usize || dtd.kind == frontend::TypeKind::Byte) {
                        uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                            : (dt == frontend::TypeId::Uint16() ? 65535ULL : (dt == frontend::TypeId::Uint32() ? 4294967295ULL : UINT64_MAX));
                        expr = std::format("(({})(isnan((double)({})) || (double)({}) <= 0.0 ? 0ULL : ((double)({}) >= (double){}ULL ? {}ULL : (uint64_t)trunc((double)({})))))",
                            dc, val, val, val, hi, hi, val);
                    } else if (dtd.kind == frontend::TypeKind::Float32 || dtd.kind == frontend::TypeKind::Float64) {
                        expr = std::format("(({})({}))", dc, val);
                    } else {
                        std::string lo_s = (dt == frontend::TypeId::Int8()) ? "-128LL" : (dt == frontend::TypeId::Int16() ? "-32768LL" : (dt == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
                        std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
                        expr = std::format("(({})(isnan((double)({})) ? 0LL : ((double)({}) <= (double){} ? {} : ((double)({}) >= (double){} ? {} : (int64_t)trunc((double)({}))))))",
                            dc, val, val, lo_s, lo_s, val, hi_s, hi_s, val);
                    }
                } else {
                    if (dtd.kind == frontend::TypeKind::Uint8 || dtd.kind == frontend::TypeKind::Uint16 ||
                        dtd.kind == frontend::TypeKind::Uint32 || dtd.kind == frontend::TypeKind::Uint64 ||
                        dtd.kind == frontend::TypeKind::Usize || dtd.kind == frontend::TypeKind::Byte) {
                        uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                            : (dt == frontend::TypeId::Uint16() ? 65535ULL : (dt == frontend::TypeId::Uint32() ? 4294967295ULL : UINT64_MAX));
                        bool su = (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                                   std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                                   std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte);
                        if (su) expr = std::format("(({})((uint64_t)({}) > {}ULL ? {}ULL : (uint64_t)({})))", dc, val, hi, hi, val);
                        else expr = std::format("(({})((int64_t)({}) < 0 ? 0ULL : ((uint64_t)({}) > {}ULL ? {}ULL : (uint64_t)({}))))", dc, val, val, hi, hi, val);
                    } else {
                        std::string lo_s = (dt == frontend::TypeId::Int8()) ? "-128LL" : (dt == frontend::TypeId::Int16() ? "-32768LL" : (dt == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
                        std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
                        bool su = (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                                   std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                                   std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte);
                        if (su) expr = std::format("(({})((uint64_t)({}) > (uint64_t){} ? {} : (int64_t)({})))", dc, val, hi_s, hi_s, val);
                        else expr = std::format("(({})((int64_t)({}) < {} ? {} : ((int64_t)({}) > {} ? {} : (int64_t)({}))))", dc, val, lo_s, lo_s, val, hi_s, hi_s, val);
                    }
                }
            } else {
                expr = emit_checked_scalar_cast_expr(val, st, dt, ca->op, fesc, asg.span.line);
            }
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            return;
        }
        if (const auto* ms = std::get_if<ir::MirRvMakeStruct>(&asg.rvalue)) {
            std::string sc = c_type_name(dst_t);
            const auto& dtd = tt_.get(dst_t);
            std::string_view qn = dtd.base_name.empty() ? std::string_view(dtd.name) : std::string_view(dtd.base_name);
            const auto* sm = find_concrete_struct(mir_, qn, dtd.type_args);
            std::vector<std::string> vals;
            for (const auto& [fnm, fv] : ms->fields) {
                frontend::TypeId st = operand_mir_type(fn, lmap, fv);
                std::string v = emit_operand(fi, fn, fv, out, asg.span);
                if (sm) {
                    for (const auto& sf : sm->fields) {
                        if (sf.name == fnm) {
                            v = coerce_value_to_type(v, st, sf.type);
                            break;
                        }
                    }
                }
                vals.push_back(std::move(v));
            }
            std::ostringstream lit;
            lit << "((" << sc << "){";
            if (ms->fields.empty()) lit << "0";
            else {
                for (std::size_t i = 0; i < ms->fields.size(); ++i) {
                    if (i > 0) lit << ", ";
                    lit << "." << c_ident(ms->fields[i].first) << " = " << vals[i];
                }
            }
            lit << "})";
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit.str(), out, asg.span);
            return;
        }
        if (const auto* mt = std::get_if<ir::MirRvMakeTuple>(&asg.rvalue)) {
            std::string tc = c_type_name(dst_t);
            std::vector<std::string> vals;
            for (const auto& el : mt->elems) vals.push_back(emit_operand(fi, fn, el, out, asg.span));
            std::ostringstream lit;
            lit << "((" << tc << "){";
            for (std::size_t i = 0; i < vals.size(); ++i) {
                if (i > 0) lit << ", ";
                lit << std::format("._{} = {}", i, vals[i]);
            }
            if (vals.empty()) lit << "0";
            lit << "})";
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit.str(), out, asg.span);
            return;
        }
        if (const auto* ma = std::get_if<ir::MirRvMakeArray>(&asg.rvalue)) {
            frontend::TypeId el_t = (dst_t.is_valid() && (tt_.get(dst_t).kind == frontend::TypeKind::Array || tt_.get(dst_t).kind == frontend::TypeKind::Slice) &&
                                    tt_.get(dst_t).elem_type.is_valid())
                ? tt_.get(dst_t).elem_type
                : (ma->elem_type.is_valid() ? ma->elem_type : slice_elem_type(dst_t));
            std::vector<std::string> vals;
            for (const auto& el : ma->elems) {
                frontend::TypeId et = operand_mir_type(fn, lmap, el);
                std::string ev = emit_operand(fi, fn, el, out, asg.span);
                vals.push_back(coerce_value_to_type(ev, et, el_t));
            }
            if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Array) {
                std::string ac = c_type_name(dst_t);
                std::ostringstream lit;
                lit << "((" << ac << "){ .data = { ";
                for (std::size_t i = 0; i < vals.size(); ++i) {
                    if (i > 0) lit << ", ";
                    lit << vals[i];
                }
                if (vals.empty()) lit << "0";
                lit << " } })";
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit.str(), out, asg.span);
            } else {
                std::string ec = c_type_name(el_t);
                if (vals.empty()) {
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, "((cfire_owned_vec){ NULL, 0u, 0u })", out, asg.span);
                } else {
                    std::string tmpv = fresh_tmp("_mkarr");
                    out << std::format("        cfire_owned_vec {} = cfire_c11_vec_alloc_exact(sizeof({}), _Alignof({}), {}u, {}u);\n",
                        tmpv, ec, ec, vals.size(), vals.size());
                    for (std::size_t i = 0; i < vals.size(); ++i) {
                        out << std::format("        (({}*){}.ptr)[{}] = {};\n", ec, tmpv, i, vals[i]);
                    }
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, tmpv, out, asg.span);
                }
            }
            return;
        }
        if (const auto* mc = std::get_if<ir::MirRvMakeContainer>(&asg.rvalue)) {
            if (mc->kind == ir::IrMakeKind::Slice) {
                frontend::TypeId el = slice_elem_type(dst_t);
                std::string ec = c_type_name(el);
                if (mc->args.empty()) {
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, "((cfire_owned_vec){ NULL, 0u, 0u })", out, asg.span);
                } else {
                    std::string l_s = emit_operand(fi, fn, mc->args[0], out, asg.span);
                    std::string c_s = (mc->args.size() > 1) ? emit_operand(fi, fn, mc->args[1], out, asg.span) : l_s;
                    std::string expr = std::format("cfire_c11_vec_make_len_cap((int64_t)({}), (int64_t)({}), sizeof({}), _Alignof({}), {}, {})",
                        l_s, c_s, ec, ec, fesc, asg.span.line);
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                }
            } else {
                std::string z = std::format("(({}){{0}})", c_type_name(dst_t));
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, z, out, asg.span);
            }
            return;
        }
        if (const auto* me = std::get_if<ir::MirRvMakeEnum>(&asg.rvalue)) {
            const ir::MirEnumMeta* em = nullptr;
            if (dst_t.is_valid()) {
                const auto& dtd = tt_.get(dst_t);
                std::string_view en = dtd.base_name.empty() ? std::string_view(dtd.name) : std::string_view(dtd.base_name);
                em = find_concrete_enum(mir_, en, dtd.type_args);
            }
            if (!em) em = find_concrete_enum(mir_, mir_.sym_name(me->enum_sym), me->type_args);
            if (em && !em->is_tagged_union) {
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, std::format("((int32_t){})", me->variant_idx), out, asg.span);
            } else {
                std::string ec = c_type_name(dst_t);
                std::vector<std::string> pvals;
                for (const auto& pv : me->payload) pvals.push_back(emit_operand(fi, fn, pv, out, asg.span));
                std::ostringstream lit;
                lit << std::format("(({}){{ .tag = {}", ec, me->variant_idx);
                if (!pvals.empty()) {
                    lit << std::format(", .payload = {{ .v{} = {{ ", me->variant_idx);
                    for (std::size_t i = 0; i < pvals.size(); ++i) {
                        if (i > 0) lit << ", ";
                        lit << std::format("._{} = {}", i, pvals[i]);
                    }
                    lit << " } }";
                }
                lit << " })";
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit.str(), out, asg.span);
            }
            return;
        }
        if (const auto* sr = std::get_if<ir::MirRvSliceRange>(&asg.rvalue)) {
            frontend::TypeId ot = operand_mir_type(fn, lmap, sr->object);
            std::string os = emit_operand(fi, fn, sr->object, out, asg.span, false);
            std::string st_s = sr->start ? emit_operand(fi, fn, *sr->start, out, asg.span) : "0";
            std::string en_s = sr->end ? emit_operand(fi, fn, *sr->end, out, asg.span) : "0";
            const auto& otd = tt_.get(ot);
            if (ot == frontend::TypeId::Str() || (otd.kind == frontend::TypeKind::Borrow && otd.elem_type == frontend::TypeId::Str())) {
                std::string s_in = (otd.kind == frontend::TypeKind::Borrow) ? std::format("cfire_c11_str_from_view({})", os) : os;
                std::string expr;
                if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Borrow) {
                    expr = std::format("cfire_c11_str_slice_view({}, {}, (int64_t)({}), {}, (int64_t)({}), {}, {})",
                        s_in, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, fesc, asg.span.line);
                } else {
                    expr = std::format("cfire_c11_str_slice({}, {}, (int64_t)({}), {}, (int64_t)({}), {}, {})",
                        s_in, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, fesc, asg.span.line);
                }
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            } else {
                frontend::TypeId el = slice_elem_type(ot);
                std::string ec = c_type_name(el);
                const bool dst_is_borrow = asg.place.projections.empty() && asg.place.base < fn.locals.size() &&
                                           fn.locals[asg.place.base].ownership == ir::MirOwnershipKind::Borrow;
                if (otd.kind == frontend::TypeKind::Array) {
                    const bool src_is_lval =
                        std::holds_alternative<ir::MirOpCopy>(sr->object) ||
                        std::holds_alternative<ir::MirOpMove>(sr->object) ||
                        std::holds_alternative<ir::MirOpBorrow>(sr->object) ||
                        std::holds_alternative<ir::MirOpPlaceRead>(sr->object);
                    std::string av = fresh_tmp("_arrslice");
                    if (dst_is_borrow && src_is_lval) {
                        out << std::format("        cfire_owned_vec {} = {{ ({}).data, {}u, 0u }};\n", av, os, otd.array_len);
                    } else {
                        std::string lv = fresh_tmp("_arrval");
                        out << std::format("        {} {} = {};\n", c_type_name(ot), lv, os);
                        out << std::format("        cfire_owned_vec {} = {{ {}.data, {}u, 0u }};\n", av, lv, otd.array_len);
                    }
                    std::string expr = dst_is_borrow
                        ? std::format("cfire_c11_vec_slice_view({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), {}, {})",
                              av, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, fesc, asg.span.line)
                        : std::format("cfire_c11_vec_slice({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), _Alignof({}), {}, {})",
                              av, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, ec, fesc, asg.span.line);
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                } else {
                    std::string expr = dst_is_borrow
                        ? std::format("cfire_c11_vec_slice_view({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), {}, {})",
                              os, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, fesc, asg.span.line)
                        : std::format("cfire_c11_vec_slice({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), _Alignof({}), {}, {})",
                              os, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, ec, fesc, asg.span.line);
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                }
            }
            return;
        }
        if (const auto* ln = std::get_if<ir::MirRvLen>(&asg.rvalue)) {
            frontend::TypeId ot = operand_mir_type(fn, lmap, ln->object);
            std::string os = emit_operand(fi, fn, ln->object, out, asg.span, false);
            const auto& otd = tt_.get(ot);
            std::string expr;
            if (ln->is_str || ot == frontend::TypeId::Str() || (otd.kind == frontend::TypeKind::Borrow && otd.elem_type == frontend::TypeId::Str())) {
                std::string sv = (otd.kind == frontend::TypeKind::Borrow) ? std::format("cfire_c11_str_from_view({})", os) : os;
                expr = std::format("cfire_c11_str_char_len({})", sv);
            } else if (otd.kind == frontend::TypeKind::Array) {
                expr = std::format("((int64_t){}ULL)", otd.array_len);
            } else {
                expr = std::format("((int64_t)({}).len)", os);
            }
            if (dst_t.is_valid() && dst_t != frontend::TypeId::Int64()) {
                expr = std::format("(({})({}))", c_type_name(dst_t), expr);
            }
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            return;
        }
        if (const auto* is_s = std::get_if<ir::MirRvIsSome>(&asg.rvalue)) {
            std::string os = emit_operand(fi, fn, is_s->opt, out, asg.span, false);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, std::format("((bool)({}).has_val)", os), out, asg.span);
            return;
        }
        if (const auto* us = std::get_if<ir::MirRvUnwrapSome>(&asg.rvalue)) {
            frontend::TypeId ot = operand_mir_type(fn, lmap, us->opt);
            std::string os = emit_operand(fi, fn, us->opt, out, asg.span, true);
            frontend::TypeId el_t = (ot.is_valid() && tt_.get(ot).kind == frontend::TypeKind::Optional) ? tt_.get(ot).elem_type : dst_t;
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, coerce_value_to_type(std::format("({}).value", os), el_t, dst_t), out, asg.span);
            return;
        }
        if (const auto* io = std::get_if<ir::MirRvIsOk>(&asg.rvalue)) {
            std::string rs = emit_operand(fi, fn, io->res, out, asg.span, false);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, std::format("((bool)({}).is_ok)", rs), out, asg.span);
            return;
        }
        if (const auto* uo = std::get_if<ir::MirRvUnwrapOk>(&asg.rvalue)) {
            frontend::TypeId rt = operand_mir_type(fn, lmap, uo->res);
            std::string rs = emit_operand(fi, fn, uo->res, out, asg.span, true);
            frontend::TypeId ok_t = (rt.is_valid() && tt_.get(rt).kind == frontend::TypeKind::Fallible) ? tt_.unwrap_fallible(rt) : dst_t;
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, coerce_value_to_type(std::format("({}).data.ok", rs), ok_t, dst_t), out, asg.span);
            return;
        }
        if (const auto* ue = std::get_if<ir::MirRvUnwrapErr>(&asg.rvalue)) {
            std::string rs = emit_operand(fi, fn, ue->res, out, asg.span, true);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, std::format("({}).data.err", rs), out, asg.span);
            return;
        }
        if (const auto* ed = std::get_if<ir::MirRvEnumDiscriminant>(&asg.rvalue)) {
            frontend::TypeId et = operand_mir_type(fn, lmap, ed->enum_val);
            std::string es = emit_operand(fi, fn, ed->enum_val, out, asg.span, false);
            const auto& etd = tt_.get(et);
            std::string_view en = etd.base_name.empty() ? std::string_view(etd.name) : std::string_view(etd.base_name);
            const auto* em = find_concrete_enum(mir_, en, etd.type_args);
            std::string expr = (em && em->is_tagged_union) ? std::format("({}).tag", es) : es;
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            return;
        }
        if (const auto* ep = std::get_if<ir::MirRvErrorPushFrame>(&asg.rvalue)) {
            std::string es = emit_operand(fi, fn, ep->err, out, asg.span);
            std::string pe = emit_place_expr(fi, fn, asg.place, true, out, asg.span);
            out << std::format("        {{ cfire_error _pe = {};\n", es);
            out << std::format("          cfire_error_push_frame(&_pe, (cfire_str_view){{ {}, {}u }}, (cfire_str_view){{ {}, {}u }}, {}u);\n",
                c_escape_string(ep->fn_name), ep->fn_name.size(), c_escape_string(ep->file), ep->file.size(), ep->line);
            if (dst_t.is_valid() && type_needs_drop(dst_t)) {
                out << std::format("          cfire_assign_{}(&({}), _pe); }}\n", type_helper_tag(dst_t), pe);
            } else {
                out << std::format("          {} = _pe; }}\n", pe);
            }
            return;
        }
        if (std::holds_alternative<ir::MirRvFmtBufInit>(asg.rvalue)) {
            out << std::format("        _fmt_{} = cfire_c11_fmt_buf_init();\n", asg.place.base);
            return;
        }
        if (const auto* ff = std::get_if<ir::MirRvFmtBufFinish>(&asg.rvalue)) {
            std::string fbv = fresh_tmp("_fbfin");
            out << std::format("        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&_fmt_{});\n", fbv, ff->buf);
            out << std::format("        memset(&_fmt_{}, 0, sizeof(_fmt_{}));\n", ff->buf, ff->buf);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, fbv, out, asg.span);
            return;
        }
        if (const auto* ci = std::get_if<ir::MirRvCursorInit>(&asg.rvalue)) {
            std::string cname = lmap.at(asg.place.base).c_type;
            std::string cur_v = emit_place_expr(fi, fn, asg.place, true, out, asg.span);
            std::string it_s = emit_operand(fi, fn, ci->iterable, out, asg.span, false);
            if (ci->kind == ir::IrForKind::Range) {
                std::string en_s = ci->range_end ? emit_operand(fi, fn, *ci->range_end, out, asg.span) : "0";
                out << std::format("        {} = ({}){{ .cur = (int64_t)({}), .end = (int64_t)({}), .inclusive = {}, .done = 0 }};\n",
                    cur_v, cname, it_s, en_s, ci->inclusive ? 1 : 0);
            } else if (ci->kind == ir::IrForKind::StrRunes) {
                frontend::TypeId it_t = operand_mir_type(fn, lmap, ci->iterable);
                const auto& itd = tt_.get(it_t);
                std::string sv = (itd.kind == frontend::TypeKind::Borrow) ? std::format("cfire_c11_str_from_view({})", it_s) : it_s;
                out << std::format("        {{ cfire_owned_str _cs = {}; {} = (cfire_cursor_str){{ _cs.ptr, 0u, _cs.len, 0u }}; }}\n", sv, cur_v);
            } else {
                frontend::TypeId it_t = lmap.at(asg.place.base).cursor_info.iter_type;
                frontend::TypeId el_t = slice_elem_type(it_t);
                std::string ec = c_type_name(el_t);
                if (it_t.is_valid() && tt_.get(it_t).kind == frontend::TypeKind::Array) {
                    out << std::format("        {{ const {}* _ap = ({}).data; {} = ({}){{ (const uint8_t*)_ap, 0u, {}u, sizeof({}) }}; }}\n",
                        ec, it_s, cur_v, cname, tt_.get(it_t).array_len, ec);
                } else {
                    out << std::format("        {{ cfire_owned_vec _cv = {}; {} = ({}){{ (const uint8_t*)_cv.ptr, 0u, _cv.len, sizeof({}) }}; }}\n",
                        it_s, cur_v, cname, ec);
                }
            }
            return;
        }
        if (const auto* cn = std::get_if<ir::MirRvCursorNext>(&asg.rvalue)) {
            std::string sc = c_type_name(dst_t);
            std::string pe = emit_place_expr(fi, fn, asg.place, true, out, asg.span);
            std::string cur_v = local_expr(fi, cn->cursor);
            const auto& step_info = lmap.at(asg.place.base).cursor_info;
            if (cn->kind == ir::IrForKind::Range) {
                out << std::format("        if (!{}.done && ({}.inclusive ? ({}.cur <= {}.end) : ({}.cur < {}.end))) {{\n",
                    cur_v, cur_v, cur_v, cur_v, cur_v, cur_v);
                out << std::format("            {} = ({}){{ .has_val = 1, .value = {}.cur }};\n", pe, sc, cur_v);
                out << std::format("            if ({}.cur == INT64_MAX) {{ {}.done = 1; }} else {{ {}.cur += 1; }}\n", cur_v, cur_v, cur_v);
                out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
            } else if (cn->kind == ir::IrForKind::StrRunes) {
                out << std::format("        if ({}.pos < {}.len) {{\n", cur_v, cur_v);
                out << std::format("            uint32_t _cp = cfire_c11_utf8_decode_one({}.ptr, {}.len, &{}.pos);\n", cur_v, cur_v, cur_v);
                if (step_info.is_indexed) {
                    std::string vt = c_type_name(tt_.unwrap_optional(dst_t));
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = ({}){{ ._0 = (ptrdiff_t)({}.cp_idx++), ._1 = _cp }} }};\n",
                        pe, sc, vt, cur_v);
                } else {
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = _cp }};\n", pe, sc);
                }
                out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
            } else {
                if (step_info.is_indexed) {
                    frontend::TypeId pair_t = tt_.unwrap_optional(dst_t);
                    std::string pt_c = c_type_name(pair_t);
                    frontend::TypeId el_t = tt_.get(pair_t).param_types[1];
                    std::string ec = c_type_name(el_t);
                    out << std::format("        if ({}.idx < {}.len) {{\n", cur_v, cur_v);
                    out << std::format("            size_t _ci = {}.idx++;\n", cur_v);
                    out << std::format("            {} _ev = (({}*)({}.ptr))[_ci];\n", ec, ec, cur_v);
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = ({}){{ ._0 = (ptrdiff_t)_ci, ._1 = _ev }} }};\n",
                        pe, sc, pt_c);
                    out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
                } else {
                    frontend::TypeId el_t = tt_.unwrap_optional(dst_t);
                    std::string ec = c_type_name(el_t);
                    out << std::format("        if ({}.idx < {}.len) {{\n", cur_v, cur_v);
                    out << std::format("            {} _v = (({}*)({}.ptr))[{}.idx++];\n", ec, ec, cur_v, cur_v);
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = _v }};\n", pe, sc);
                    out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
                }
            }
            return;
        }
        if (const auto* mcl = std::get_if<ir::MirRvMakeClosure>(&asg.rvalue)) {
            const auto& env = mir_.closure_envs[mcl->closure_id];
            std::string ec = std::format("cfire_cenv_{}", env.id);
            std::string fn_c = fn_c_name_.at(mcl->fn_sym);
            if (env.fields.empty()) {
                std::string expr = std::format("((cfire_closure_void){{ .fn = (void (*)(void*))({}), .ctx = NULL, .drop = NULL }})", fn_c);
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            } else {
                std::string ev = std::format("_cenv_{}", asg.place.base);
                out << std::format("        {}* {} = ({}*)cfire_alloc(sizeof({}), _Alignof({}));\n", ec, ev, ec, ec, ec);
                out << std::format("        memset({}, 0, sizeof({}));\n", ev, ec);
                for (std::size_t ci = 0; ci < mcl->captures.size() && ci < env.fields.size(); ++ci) {
                    std::string cap_v = emit_operand(fi, fn, mcl->captures[ci], out, asg.span);
                    out << std::format("        {}->{} = {};\n", ev, c_ident(env.fields[ci].name), cap_v);
                }
                std::string drop_arg = (mcl->drop_sym != ir::kInvalidId)
                    ? std::format("cfire_cenv_drop_{}", env.id)
                    : "NULL";
                std::string expr = std::format("((cfire_closure_void){{ .fn = (void (*)(void*))({}), .ctx = {}, .drop = {} }})",
                    fn_c, ev, drop_arg);
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            }
            return;
        }
    }

    void emit_call_term(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        frontend::TypeId dst_t = mc.dest ? place_mir_type(fn, lmap, *mc.dest) : frontend::TypeId::Void();
        std::string fesc = c_escape_string(mc.span.source_path);

        auto store_call_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                std::string coerced = expr;
                if (const auto* df = std::holds_alternative<ir::MirCallDirect>(mc.callee)
                        ? find_fn_by_sym(mir_, std::get<ir::MirCallDirect>(mc.callee).sym)
                        : nullptr) {
                    coerced = coerce_value_to_type(expr, df->return_type, dst_t);
                }
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, coerced, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };

        if (const auto* cd = std::get_if<ir::MirCallDirect>(&mc.callee)) {
            std::string_view sn = mir_.sym_name(cd->sym);
            if (is_supported_abi_intrinsic(sn)) {
                auto arg_s = [&](std::size_t idx) {
                    return idx < mc.args.size() ? emit_operand(fi, fn, mc.args[idx], out, mc.span, false) : std::string("0");
                };
                if (sn == "cfire::abi::empty_error" || sn == "cfire::abi::error") {
                    if (mc.args.empty()) store_call_res("((cfire_error){0})");
                    else {
                        std::string m = arg_s(0);
                        std::string c = (mc.args.size() > 1) ? arg_s(1) : "0";
                        store_call_res(std::format("cfire_error_make((cfire_status_t)({}), cfire_c11_str_view_of({}))", c, m));
                    }
                    return;
                }
                if (sn == "cfire::abi::ok") { store_call_res(std::format("((int32_t)({}) == CFIRE_OK)", arg_s(0))); return; }
                if (sn == "cfire::abi::view" || sn == "cfire::abi::str_view") {
                    store_call_res(std::format("cfire_c11_str_view_of({})", arg_s(0))); return;
                }
                if (sn == "cfire::abi::bytes_view") {
                    std::string v = arg_s(0);
                    frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                    if (at == frontend::TypeId::Str()) {
                        store_call_res(std::format("((cfire_bytes_view){{ (const uint8_t*)(({}).ptr), ({}).len }})", v, v));
                    } else if (tt_.get(at).kind == frontend::TypeKind::Borrow && tt_.get(at).elem_type == frontend::TypeId::Str()) {
                        store_call_res(std::format("((cfire_bytes_view){{ (const uint8_t*)(({}).ptr), ({}).len }})", v, v));
                    } else {
                        store_call_res(std::format("((cfire_bytes_view){{ (const uint8_t*)(({}).ptr), ({}).len }})", v, v));
                    }
                    return;
                }
                if (sn == "cfire::abi::bytes_mut_ptr") {
                    std::string v = arg_s(0);
                    store_call_res(std::format("((uint8_t*)(({}).ptr))", v)); return;
                }
                if (sn == "cfire::abi::owned_str_empty") { store_call_res("((cfire_owned_str){ (char*)\"\", 0u, 0u })"); return; }
                if (sn == "cfire::abi::owned_bytes_empty") { store_call_res("((cfire_owned_bytes){ NULL, 0u, 0u })"); return; }
                auto take_local_id = [](const ir::MirOperand& op) -> std::optional<ir::LocalId> {
                    if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) return cp->local;
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) return mv->local;
                    return std::nullopt;
                };
                if (sn == "cfire::abi::take_str" && !mc.args.empty()) {
                    if (auto lid = take_local_id(mc.args[0])) {
                        std::string a = local_addr_expr(fi, *lid);
                        std::string tv = fresh_tmp("_ts");
                        out << std::format("        cfire_owned_str {} = *{}; memset({}, 0, sizeof(*{}));\n", tv, a, a, a);
                        store_call_res(tv);
                    } else {
                        store_call_res(emit_operand(fi, fn, mc.args[0], out, mc.span, true));
                    }
                    return;
                }
                if (sn == "cfire::abi::take_bytes" && !mc.args.empty()) {
                    std::string tv = fresh_tmp("_ob");
                    if (auto lid = take_local_id(mc.args[0])) {
                        std::string a = local_addr_expr(fi, *lid);
                        out << std::format("        cfire_owned_bytes {} = *{}; memset({}, 0, sizeof(*{}));\n", tv, a, a, a);
                    } else {
                        std::string ob = emit_operand(fi, fn, mc.args[0], out, mc.span, true);
                        out << std::format("        cfire_owned_bytes {} = {};\n", tv, ob);
                    }
                    store_call_res(std::format("((cfire_owned_vec){{ (void*){}.ptr, {}.len, {}.cap }})", tv, tv, tv));
                    return;
                }
                if (sn == "cfire::abi::take_err" && !mc.args.empty()) {
                    if (auto lid = take_local_id(mc.args[0])) {
                        std::string a = local_addr_expr(fi, *lid);
                        std::string tv = fresh_tmp("_te");
                        out << std::format("        cfire_error {} = *{}; memset({}, 0, sizeof(*{}));\n", tv, a, a, a);
                        store_call_res(tv);
                    } else {
                        store_call_res(emit_operand(fi, fn, mc.args[0], out, mc.span, true));
                    }
                    return;
                }
                if (sn == "cfire::abi::null_handle") { store_call_res("((cfire_handle_t)NULL)"); return; }
                if (sn == "cfire::abi::is_null") { store_call_res(std::format("(({}) == NULL)", arg_s(0))); return; }
                if (sn == "cfire::abi::borrow_handle") { store_call_res(std::format("((cfire_handle_t)({}))", arg_s(0))); return; }
                if (sn == "cfire::abi::null_owned_str_ptr") { store_call_res("((cfire_owned_str*)NULL)"); return; }
                if (sn == "cfire::abi::to_str") { store_call_res(std::format("cfire_c11_str_from_view({})", arg_s(0))); return; }
                if (sn == "cfire::abi::app_version" || sn == "cfire::abi::app_build") {
                    store_call_res("((cfire_owned_str){ (char*)\"\", 0u, 0u })"); return;
                }
                if (sn == "cfire::abi::slice_data") { store_call_res(std::format("(({}).ptr)", arg_s(0))); return; }
                if (sn == "cfire::abi::f32_ptr") { store_call_res(std::format("((const float*)(({}).ptr))", arg_s(0))); return; }
                if (sn == "cfire::abi::f32_mut_ptr") { store_call_res(std::format("((float*)(({}).ptr))", arg_s(0))); return; }
                if (sn == "cfire::abi::take_owned_str_array") {
                    store_call_res(std::format("cfire_c11_take_owned_str_array({}, (size_t)({}))", arg_s(0), arg_s(1)));
                    return;
                }
                if (sn == "cfire::abi::fs_stat_into" && mc.args.size() >= 7) {
                    std::string p = arg_s(0), osz = arg_s(1), omt = arg_s(2), omd = arg_s(3);
                    std::string odir = arg_s(4), osym = arg_s(5), oerr = arg_s(6);
                    std::string iv = fresh_tmp("_fsi");
                    std::string sv = fresh_tmp("_fss");
                    out << std::format("        cfire_fs_stat_info {} = {{0}};\n", iv);
                    out << std::format("        cfire_status_t {} = cfire_fs_stat({}, &{}, {});\n", sv, p, iv, oerr);
                    out << std::format("        if ({} == CFIRE_OK) {{\n", sv);
                    out << std::format("            uint64_t* _ps = (uint64_t*)({}); if (_ps) *_ps = {}.size;\n", osz, iv);
                    out << std::format("            int64_t* _pm = (int64_t*)({}); if (_pm) *_pm = {}.mtime_ms;\n", omt, iv);
                    out << std::format("            uint32_t* _po = (uint32_t*)({}); if (_po) *_po = {}.mode;\n", omd, iv);
                    out << std::format("            bool* _pd = (bool*)({}); if (_pd) *_pd = ({}.is_dir != 0);\n", odir, iv);
                    out << std::format("            bool* _py = (bool*)({}); if (_py) *_py = ({}.is_symlink != 0);\n", osym, iv);
                    out << "        }\n";
                    store_call_res(sv);
                    return;
                }
                if (sn == "cfire::str_from_utf8_lossy") {
                    store_call_res(std::format("cfire_c11_str_from_utf8_lossy({})", arg_s(0)));
                    return;
                }
                if (sn == "cfire::str_from_utf8") {
                    std::string a0 = arg_s(0);
                    std::string rc = c_type_name(dst_t);
                    std::string v = fresh_tmp("_fu8");
                    out << std::format("        {} {} = {{0}};\n", rc, v);
                    out << std::format("        {}.is_ok = cfire_c11_str_from_utf8({}, &{}.data.ok, &{}.data.err) ? 1 : 0;\n", v, a0, v, v);
                    store_call_res(v);
                    return;
                }
            }

            const ir::MirFn* target_fn = find_fn_by_sym(mir_, cd->sym);
            if (!target_fn && is_scalar_ctor_name(sn) && !mc.args.empty()) {
                frontend::TypeId st = operand_mir_type(fn, lmap, mc.args[0]);
                frontend::TypeId dt = dst_t.is_valid() && !dst_t.is_unknown() ? dst_t : tt_.from_name(sn);
                std::string av = emit_operand(fi, fn, mc.args[0], out, mc.span);
                std::string op_nm = (sn == "byte") ? "byte_cast" : (sn == "char" ? "char_cast" : "cast");
                store_call_res(emit_checked_scalar_cast_expr(av, st, dt, op_nm, c_escape_string(mc.span.source_path), mc.span.line));
                return;
            }
            std::string callee_name = target_fn ? fn_c_name_.at(target_fn->sym) : std::string(sn);
            auto is_byte_slice_type = [&](frontend::TypeId t) {
                if (!t.is_valid()) return false;
                const auto& d = tt_.get(t);
                return d.kind == frontend::TypeKind::Slice &&
                       (d.elem_type == frontend::TypeId::Uint8() || d.elem_type == frontend::TypeId::Byte());
            };
            auto is_borrow_str = [&](frontend::TypeId t) {
                return t.is_valid() && tt_.get(t).kind == frontend::TypeKind::Borrow && tt_.get(t).elem_type == frontend::TypeId::Str();
            };
            std::vector<std::string> a_exprs;
            std::vector<frontend::TypeId> a_types;
            std::vector<bool> a_is_mut;
            std::vector<bool> a_temp_owned_str;
            bool has_temp_owned_str = false;
            for (std::size_t ai = 0; ai < mc.args.size(); ++ai) {
                bool param_is_mut = false;
                bool param_is_move = false;
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[ai]);
                frontend::TypeId pt = at;
                if (target_fn && ai < target_fn->param_locals.size()) {
                    const auto& pl = target_fn->locals[target_fn->param_locals[ai]];
                    param_is_mut = pl.is_mut;
                    param_is_move = (pl.ownership == ir::MirOwnershipKind::MoveOnly);
                    pt = pl.type;
                }
                if (param_is_mut) {
                    if (const auto* cp = std::get_if<ir::MirOpCopy>(&mc.args[ai])) {
                        a_exprs.push_back(local_addr_expr(fi, cp->local)); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                    }
                    if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&mc.args[ai])) {
                        a_exprs.push_back(local_addr_expr(fi, mb->local)); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                    }
                    if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&mc.args[ai])) {
                        a_exprs.push_back("&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")");
                        a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                    }
                }
                bool src_is_str = (at == frontend::TypeId::Str() || is_borrow_str(at));
                bool need_own = param_is_move && !(src_is_str && is_byte_slice_type(pt));
                std::string ae = emit_operand(fi, fn, mc.args[ai], out, mc.span, need_own);
                ae = coerce_value_to_type(ae, at, pt);
                bool coerced_borrow_str = (!param_is_move && is_borrow_str(at) && pt == frontend::TypeId::Str());
                if (coerced_borrow_str) has_temp_owned_str = true;
                a_exprs.push_back(std::move(ae));
                a_types.push_back(pt);
                a_is_mut.push_back(false);
                a_temp_owned_str.push_back(coerced_borrow_str);
            }
            std::vector<std::string> free_str_temps;
            if (a_exprs.size() >= 2 || has_temp_owned_str) {
                for (std::size_t ai = 0; ai < a_exprs.size(); ++ai) {
                    if (a_exprs.size() < 2 && !a_temp_owned_str[ai]) continue;
                    std::string ct = a_is_mut[ai] ? (c_type_name(a_types[ai]) + "*") : c_type_name(a_types[ai]);
                    if (ct == "void") continue;
                    std::string tv = fresh_tmp("_ca");
                    out << std::format("        {} {} = {};\n", ct, tv, a_exprs[ai]);
                    if (a_temp_owned_str[ai]) free_str_temps.push_back(tv);
                    a_exprs[ai] = tv;
                }
            }
            std::ostringstream call_s;
            call_s << callee_name << "(";
            for (std::size_t i = 0; i < a_exprs.size(); ++i) {
                if (i > 0) call_s << ", ";
                call_s << a_exprs[i];
            }
            call_s << ")";
            if (!free_str_temps.empty()) {
                if (!target_fn || !target_fn->return_type.is_void()) {
                    frontend::TypeId rtid = target_fn ? target_fn->return_type : dst_t;
                    std::string rc = c_type_name(rtid);
                    if (rc != "void") {
                        std::string cr = fresh_tmp("_cr");
                        out << std::format("        {} {} = {};\n", rc, cr, call_s.str());
                        for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                        store_call_res(cr);
                    } else {
                        out << "        " << call_s.str() << ";\n";
                        for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                        out << "        goto bb" << mc.next_bb << ";\n";
                    }
                } else {
                    out << "        " << call_s.str() << ";\n";
                    for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                    out << "        goto bb" << mc.next_bb << ";\n";
                }
                return;
            }
            if (!target_fn || !target_fn->return_type.is_void()) {
                store_call_res(call_s.str());
            } else {
                out << "        " << call_s.str() << ";\n";
                out << "        goto bb" << mc.next_bb << ";\n";
            }
            return;
        }

        if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc.callee)) {
            EligibilityChecker ec(hir_, mir_, plan_);
            (void)ec;
            // Find matching user/stdlib method first
            const ir::MirFn* mfn = nullptr;
            if (cm->owner_type.is_valid()) {
                const auto& od = tt_.get(cm->owner_type);
                std::string_view raw_owner = od.base_name.empty() ? std::string_view(od.name) : std::string_view(od.base_name);
                std::string owner_short = frontend::CheckedFile::strip_pkg_mangle(raw_owner);
                if (auto dot = owner_short.rfind('.'); dot != std::string::npos) owner_short = owner_short.substr(dot + 1);
                std::vector<frontend::TypeId> targs = cm->type_args;
                if (targs.empty() && od.kind == frontend::TypeKind::GenericInst) targs = od.type_args;
                if (!targs.empty()) {
                    std::string cs = "cfire_method_" + owner_short + "_" + cm->name;
                    for (const auto& inst : mir_.mono_instances) {
                        if (!inst.is_fn || inst.type_args != targs) continue;
                        std::string_view orig = mir_.sym_name(inst.origin_sym);
                        if (orig == cs || orig == (owner_short + "." + cm->name)) {
                            mfn = find_fn_by_sym(mir_, inst.instance_sym);
                            break;
                        }
                    }
                }
                if (!mfn) {
                    for (const auto& f : mir_.functions) {
                        if (f.is_generic_template || f.debug_name != cm->name || !f.receiver_local) continue;
                        if (*f.receiver_local < f.locals.size()) {
                            const auto& rd = tt_.get(f.locals[*f.receiver_local].type);
                            std::string_view rn = rd.base_name.empty() ? std::string_view(rd.name) : std::string_view(rd.base_name);
                            std::string rs = frontend::CheckedFile::strip_pkg_mangle(rn);
                            if (rs == owner_short || rn == raw_owner) { mfn = &f; break; }
                        }
                    }
                }
            }
            if (mfn) {
                std::vector<std::string> a_exprs;
                std::vector<frontend::TypeId> a_types;
                std::vector<bool> a_is_mut;
                std::vector<bool> a_temp_owned_str;
                bool has_temp_owned_str = false;
                auto is_borrow_str_m = [&](frontend::TypeId t) {
                    return t.is_valid() && tt_.get(t).kind == frontend::TypeKind::Borrow && tt_.get(t).elem_type == frontend::TypeId::Str();
                };
                if (cm->receiver) {
                    bool rmut = mfn->receiver_local && mfn->locals[*mfn->receiver_local].is_mut;
                    frontend::TypeId rvt = operand_mir_type(fn, lmap, *cm->receiver);
                    if (mfn->receiver_local) rvt = mfn->locals[*mfn->receiver_local].type;
                    if (rmut) {
                        if (const auto* cp = std::get_if<ir::MirOpCopy>(&*cm->receiver)) a_exprs.push_back(local_addr_expr(fi, cp->local));
                        else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*cm->receiver)) {
                            a_exprs.push_back("&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")");
                        } else a_exprs.push_back(emit_operand(fi, fn, *cm->receiver, out, mc.span));
                        a_types.push_back(rvt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false);
                    } else {
                        bool recv_is_move = mfn->receiver_local &&
                                            mfn->locals[*mfn->receiver_local].ownership == ir::MirOwnershipKind::MoveOnly;
                        a_exprs.push_back(emit_operand(fi, fn, *cm->receiver, out, mc.span, recv_is_move));
                        a_types.push_back(rvt); a_is_mut.push_back(false); a_temp_owned_str.push_back(false);
                    }
                }
                for (std::size_t ai = 0; ai < mc.args.size(); ++ai) {
                    bool pm = (ai < mfn->param_locals.size()) && mfn->locals[mfn->param_locals[ai]].is_mut;
                    frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[ai]);
                    frontend::TypeId pt = (ai < mfn->param_locals.size()) ? mfn->locals[mfn->param_locals[ai]].type : at;
                    if (pm) {
                        if (const auto* cp = std::get_if<ir::MirOpCopy>(&mc.args[ai])) { a_exprs.push_back(local_addr_expr(fi, cp->local)); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue; }
                        if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&mc.args[ai])) {
                            a_exprs.push_back("&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")"); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                        }
                    }
                    bool arg_is_move = (ai < mfn->param_locals.size()) &&
                                       mfn->locals[mfn->param_locals[ai]].ownership == ir::MirOwnershipKind::MoveOnly;
                    std::string ae = emit_operand(fi, fn, mc.args[ai], out, mc.span, arg_is_move);
                    ae = coerce_value_to_type(ae, at, pt);
                    bool coerced_borrow_str = (!arg_is_move && is_borrow_str_m(at) && pt == frontend::TypeId::Str());
                    if (coerced_borrow_str) has_temp_owned_str = true;
                    a_exprs.push_back(std::move(ae));
                    a_types.push_back(pt);
                    a_is_mut.push_back(false);
                    a_temp_owned_str.push_back(coerced_borrow_str);
                }
                std::vector<std::string> free_str_temps;
                if (a_exprs.size() >= 2 || has_temp_owned_str) {
                    for (std::size_t ai = 0; ai < a_exprs.size(); ++ai) {
                        if (a_exprs.size() < 2 && !a_temp_owned_str[ai]) continue;
                        std::string ct = a_is_mut[ai] ? (c_type_name(a_types[ai]) + "*") : c_type_name(a_types[ai]);
                        if (ct == "void") continue;
                        std::string tv = fresh_tmp("_ca");
                        out << std::format("        {} {} = {};\n", ct, tv, a_exprs[ai]);
                        if (a_temp_owned_str[ai]) free_str_temps.push_back(tv);
                        a_exprs[ai] = tv;
                    }
                }
                std::ostringstream call_s;
                call_s << fn_c_name_.at(mfn->sym) << "(";
                for (std::size_t i = 0; i < a_exprs.size(); ++i) { if (i > 0) call_s << ", "; call_s << a_exprs[i]; }
                call_s << ")";
                if (!free_str_temps.empty()) {
                    if (mfn->return_type.is_void()) {
                        out << "        " << call_s.str() << ";\n";
                        for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                        out << "        goto bb" << mc.next_bb << ";\n";
                    } else {
                        std::string rc = c_type_name(mfn->return_type);
                        std::string cr = fresh_tmp("_cr");
                        out << std::format("        {} {} = {};\n", rc, cr, call_s.str());
                        for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                        store_call_res(coerce_value_to_type(cr, mfn->return_type, dst_t));
                    }
                } else if (mfn->return_type.is_void()) {
                    out << "        " << call_s.str() << ";\n        goto bb" << mc.next_bb << ";\n";
                } else {
                    store_call_res(coerce_value_to_type(call_s.str(), mfn->return_type, dst_t));
                }
                return;
            }
            emit_builtin_method_call(fi, fn, mc, cm->name, cm->receiver, mc.args, dst_t, out);
            return;
        }

        if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc.callee)) {
            emit_builtin_call(fi, fn, mc, *cb, dst_t, out);
            return;
        }

        if (const auto* cc = std::get_if<ir::MirCallClosure>(&mc.callee)) {
            frontend::TypeId ct = lmap.at(cc->callee_local).mir_type;
            const auto& ctd = tt_.get(ct);
            std::string ret_c = (ctd.kind == frontend::TypeKind::Function && ctd.ret_type.is_valid())
                ? c_type_name(ctd.ret_type)
                : c_type_name(dst_t);
            std::ostringstream fpt;
            fpt << ret_c << " (*)(void*";
            for (std::size_t i = 0; i < mc.args.size(); ++i) {
                frontend::TypeId pt = (ctd.kind == frontend::TypeKind::Function && i < ctd.param_types.size())
                    ? ctd.param_types[i]
                    : operand_mir_type(fn, lmap, mc.args[i]);
                fpt << ", " << c_type_name(pt);
            }
            fpt << ")";
            std::vector<std::string> args;
            for (std::size_t i = 0; i < mc.args.size(); ++i) {
                std::string ae = emit_operand(fi, fn, mc.args[i], out, mc.span, false);
                if (mc.args.size() >= 2) {
                    frontend::TypeId pt = (ctd.kind == frontend::TypeKind::Function && i < ctd.param_types.size())
                        ? ctd.param_types[i]
                        : operand_mir_type(fn, lmap, mc.args[i]);
                    std::string ct = c_type_name(pt);
                    if (ct != "void") {
                        std::string tv = fresh_tmp("_ca");
                        out << std::format("        {} {} = {};\n", ct, tv, ae);
                        ae = tv;
                    }
                }
                args.push_back(std::move(ae));
            }
            std::string clv = local_expr(fi, cc->callee_local);
            std::ostringstream cs;
            cs << "((" << fpt.str() << ")(" << clv << ".fn))(" << clv << ".ctx";
            for (const auto& a : args) cs << ", " << a;
            cs << ")";
            if (ret_c == "void") {
                out << "        " << cs.str() << ";\n        goto bb" << mc.next_bb << ";\n";
            } else {
                store_call_res(cs.str());
            }
            return;
        }
    }

    void emit_builtin_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view mname,
        const std::optional<ir::MirOperand>& recv,
        const std::vector<ir::MirOperand>& args,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string fesc = c_escape_string(mc.span.source_path);
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        frontend::TypeId rt = recv ? operand_mir_type(fn, lmap, *recv) : frontend::TypeId::Unknown();
        const auto& rtd = tt_.get(rt);

        auto recv_mut_addr = [&]() -> std::string {
            if (!recv) return "NULL";
            if (const auto* cp = std::get_if<ir::MirOpCopy>(&*recv)) return local_addr_expr(fi, cp->local);
            if (const auto* mv = std::get_if<ir::MirOpMove>(&*recv)) return local_addr_expr(fi, mv->local);
            if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*recv)) return "&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")";
            return "NULL";
        };
        std::string rval = recv ? emit_operand(fi, fn, *recv, out, mc.span, false) : "0";
        auto owned_str = [&](const std::string& s, frontend::TypeId t) {
            const auto& d = tt_.get(t);
            return (d.kind == frontend::TypeKind::Borrow && d.elem_type == frontend::TypeId::Str())
                ? std::format("cfire_c11_str_from_view({})", s)
                : s;
        };

        if (mname == "length") {
            if (rt == frontend::TypeId::Str() || (rtd.kind == frontend::TypeKind::Borrow && rtd.elem_type == frontend::TypeId::Str())) {
                store_res(std::format("(({})cfire_c11_str_char_len({}))", c_type_name(dst_t), owned_str(rval, rt)));
            } else if (rtd.kind == frontend::TypeKind::Array) {
                store_res(std::format("(({}){}ULL)", c_type_name(dst_t), rtd.array_len));
            } else {
                store_res(std::format("(({})(({}).len))", c_type_name(dst_t), rval));
            }
            return;
        }
        if (mname == "is_empty") {
            if (rtd.kind == frontend::TypeKind::Array) store_res(rtd.array_len == 0 ? "true" : "false");
            else store_res(std::format("(({}).len == 0u)", rval));
            return;
        }
        if (mname == "bytes") {
            const bool dst_is_borrow = mc.dest && mc.dest->projections.empty() &&
                                       mc.dest->base < fn.locals.size() &&
                                       fn.locals[mc.dest->base].ownership == ir::MirOwnershipKind::Borrow;
            if (dst_is_borrow) {
                store_res(std::format("cfire_c11_bytes_view_from_str({})", owned_str(rval, rt)));
            } else {
                store_res(std::format("cfire_c11_str_bytes({})", owned_str(rval, rt)));
            }
            return;
        }
        if (mname == "contains" && !args.empty()) {
            std::string a0 = owned_str(emit_operand(fi, fn, args[0], out, mc.span, false), operand_mir_type(fn, lmap, args[0]));
            store_res(std::format("cfire_c11_str_contains({}, {})", owned_str(rval, rt), a0)); return;
        }
        if (mname == "starts_with" && !args.empty()) {
            std::string a0 = owned_str(emit_operand(fi, fn, args[0], out, mc.span, false), operand_mir_type(fn, lmap, args[0]));
            store_res(std::format("cfire_c11_str_starts_with({}, {})", owned_str(rval, rt), a0)); return;
        }
        if (mname == "ends_with" && !args.empty()) {
            std::string a0 = owned_str(emit_operand(fi, fn, args[0], out, mc.span, false), operand_mir_type(fn, lmap, args[0]));
            store_res(std::format("cfire_c11_str_ends_with({}, {})", owned_str(rval, rt), a0)); return;
        }
        if (mname == "trim") { store_res(std::format("cfire_c11_str_trim({})", owned_str(rval, rt))); return; }
        if ((mname == "index_of" || mname == "last_index_of") && !args.empty()) {
            frontend::TypeId a0t = operand_mir_type(fn, lmap, args[0]);
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            std::string oc = c_type_name(dst_t);
            std::string v = fresh_tmp("_idx");
            const char* fn_name = (mname == "index_of") ? "cfire_c11_str_index_of" : "cfire_c11_str_last_index_of";
            out << std::format("        {} {} = {{0}};\n", oc, v);
            if (a0t == frontend::TypeId::Char()) {
                std::string ch = fresh_tmp("_ich");
                out << std::format("        {{ cfire_owned_str {} = cfire_c11_fmt_char_val((uint32_t)({}), (cfire_fmt_spec){{0}}); "
                                   "{}.has_val = {}({}, {}, &{}.value) ? 1 : 0; cfire_owned_str_free(&{}); }}\n",
                    ch, a0, v, fn_name, owned_str(rval, rt), ch, v, ch);
            } else {
                out << std::format("        {}.has_val = {}({}, {}, &{}.value) ? 1 : 0;\n",
                    v, fn_name, owned_str(rval, rt), owned_str(a0, a0t), v);
            }
            store_res(v);
            return;
        }
        if (mname == "char_at" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            store_res(std::format("cfire_c11_str_char_at({}, (int64_t)({}), {}, {})", owned_str(rval, rt), a0, fesc, mc.span.line));
            return;
        }
        if (mname == "from_utf8" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            std::string rc = c_type_name(dst_t);
            std::string v = fresh_tmp("_fu8");
            out << std::format("        {} {} = {{0}};\n", rc, v);
            out << std::format("        {}.is_ok = cfire_c11_str_from_utf8({}, &{}.data.ok, &{}.data.err) ? 1 : 0;\n", v, a0, v, v);
            store_res(v);
            return;
        }
        if (mname == "from_utf8_lossy" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            store_res(std::format("cfire_c11_str_from_utf8_lossy({})", a0)); return;
        }
        if (mname == "push" && !args.empty()) {
            frontend::TypeId el_t = slice_elem_type(rt);
            std::string ec = c_type_name(el_t);
            std::string a0 = coerce_value_to_type(emit_operand(fi, fn, args[0], out, mc.span), operand_mir_type(fn, lmap, args[0]), el_t);
            std::string pe = fresh_tmp("_pe");
            out << std::format("        {{ {} {} = {}; cfire_c11_vec_push({}, &{}, sizeof({}), _Alignof({})); }}\n",
                ec, pe, a0, recv_mut_addr(), pe, ec, ec);
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (mname == "pop") {
            frontend::TypeId el_t = slice_elem_type(rt);
            std::string ec = c_type_name(el_t);
            std::string oc = c_type_name(dst_t);
            std::string po = fresh_tmp("_po");
            out << std::format("        {} {} = {{0}};\n", oc, po);
            out << std::format("        {}.has_val = cfire_c11_vec_pop({}, &{}.value, sizeof({})) ? 1 : 0;\n", po, recv_mut_addr(), po, ec);
            store_res(po);
            return;
        }
        if (mname == "clear") {
            std::string ra = recv_mut_addr();
            frontend::TypeId el_t = slice_elem_type(rt);
            if (el_t.is_valid() && type_needs_drop(el_t)) {
                std::string ec = c_type_name(el_t);
                std::string dfn = ensure_type_helpers(el_t);
                std::string vptr = fresh_tmp("_cv");
                std::string idx = fresh_tmp("_ci");
                out << std::format("        {{ cfire_owned_vec* {} = {}; if ({} && {}->len > 0u) {{ for (size_t {} = 0; {} < {}->len; ++{}) {{ {}((({}*)({}->ptr)) + {}); }} {}->len = 0u; }} }}\n",
                    vptr, ra, vptr, vptr, idx, idx, vptr, idx, dfn, ec, vptr, idx, vptr);
            } else {
                out << std::format("        if (({})->len > 0) ({})->len = 0u;\n", ra, ra);
            }
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (mname == "is_some") { store_res(std::format("((bool)({}).has_val)", rval)); return; }
        if (mname == "is_none") { store_res(std::format("(!(bool)({}).has_val)", rval)); return; }
        if (mname == "unwrap") {
            if (rtd.kind == frontend::TypeKind::Optional) {
                out << std::format("        if (!({}).has_val) cfire_c11_panic_at(\"unwrap called on none\", {}, {});\n", rval, fesc, mc.span.line);
                std::string ux = std::format("({}).value", rval);
                if (dst_t.is_valid() && type_needs_drop(dst_t)) ux = std::format("cfire_clone_{}({})", type_helper_tag(dst_t), ux);
                store_res(ux);
            } else {
                out << std::format("        if (!({}).is_ok) cfire_c11_panic_at(\"unwrap called on error\", {}, {});\n", rval, fesc, mc.span.line);
                std::string ux = std::format("({}).data.ok", rval);
                if (dst_t.is_valid() && type_needs_drop(dst_t)) ux = std::format("cfire_clone_{}({})", type_helper_tag(dst_t), ux);
                store_res(ux);
            }
            return;
        }
        if (mname == "unwrap_or" && !args.empty()) {
            std::string a0 = coerce_value_to_type(emit_operand(fi, fn, args[0], out, mc.span), operand_mir_type(fn, lmap, args[0]), dst_t);
            if (rtd.kind == frontend::TypeKind::Optional) {
                std::string okv = std::format("({}).value", rval);
                if (dst_t.is_valid() && type_needs_drop(dst_t)) okv = std::format("cfire_clone_{}({})", type_helper_tag(dst_t), okv);
                store_res(std::format("(({}).has_val ? ({}) : ({}))", rval, okv, a0));
            } else {
                std::string okv = std::format("({}).data.ok", rval);
                if (dst_t.is_valid() && type_needs_drop(dst_t)) okv = std::format("cfire_clone_{}({})", type_helper_tag(dst_t), okv);
                store_res(std::format("(({}).is_ok ? ({}) : ({}))", rval, okv, a0));
            }
            return;
        }
        if (mname == "is_ok") { store_res(std::format("((bool)({}).is_ok)", rval)); return; }
        if (mname == "is_err") { store_res(std::format("(!(bool)({}).is_ok)", rval)); return; }
        if (mname == "message") { store_res(std::format("cfire_c11_str_copy_if_owned(({}).message)", rval)); return; }
        if (mname == "code") { store_res(std::format("((int32_t)({}).code)", rval)); return; }
        if (mname == "abs") {
            if (rtd.kind == frontend::TypeKind::Float32) store_res(std::format("fabsf((float)({}))", rval));
            else if (rtd.kind == frontend::TypeKind::Float64) store_res(std::format("fabs((double)({}))", rval));
            else store_res(std::format("(({})(({}) < 0 ? cfire_c11_neg_i64((int64_t)({}), {}, {}) : (int64_t)({})))",
                c_type_name(dst_t), rval, rval, fesc, mc.span.line, rval));
            return;
        }
        if (mname == "min" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            store_res(std::format("((({}) < ({})) ? ({}) : ({}))", rval, a0, rval, a0)); return;
        }
        if (mname == "max" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            store_res(std::format("((({}) > ({})) ? ({}) : ({}))", rval, a0, rval, a0)); return;
        }
        if (mname == "clamp" && args.size() >= 2) {
            std::string lo = emit_operand(fi, fn, args[0], out, mc.span);
            std::string hi = emit_operand(fi, fn, args[1], out, mc.span);
            out << std::format("        if (({}) > ({})) cfire_c11_panic_at(\"'clamp' called with lo > hi\", {}, {});\n", lo, hi, fesc, mc.span.line);
            store_res(std::format("((({}) < ({})) ? ({}) : ((({}) > ({})) ? ({}) : ({})))", rval, lo, lo, rval, hi, hi, rval));
            return;
        }
        if (mname == "signum") {
            store_res(std::format("(({})((({}) > 0) ? 1 : ((({}) < 0) ? -1 : 0)))", c_type_name(dst_t), rval, rval)); return;
        }
        if ((mname == "checked_add" || mname == "checked_sub" || mname == "checked_mul" || mname == "checked_div") && !args.empty()) {
            std::string rhs = emit_operand(fi, fn, args[0], out, mc.span);
            bool is_u = (rtd.kind == frontend::TypeKind::Uint8 || rtd.kind == frontend::TypeKind::Uint16 ||
                         rtd.kind == frontend::TypeKind::Uint32 || rtd.kind == frontend::TypeKind::Uint64 ||
                         rtd.kind == frontend::TypeKind::Usize || rtd.kind == frontend::TypeKind::Byte);
            frontend::TypeId it = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional)
                ? tt_.unwrap_optional(dst_t) : rt;
            std::string oc = c_type_name(dst_t);
            std::string sv = fresh_tmp("_ck");
            std::string tv = fresh_tmp("_ckv");
            out << std::format("        {} {} = {{0}};\n", oc, sv);
            const char* op_tag = (mname == "checked_add") ? "add"
                : ((mname == "checked_sub") ? "sub" : ((mname == "checked_mul") ? "mul" : "div"));
            if (is_u) {
                uint64_t hi = (rt == frontend::TypeId::Uint8() || rt == frontend::TypeId::Byte()) ? UINT8_MAX
                    : ((rt == frontend::TypeId::Uint16()) ? UINT16_MAX
                    : ((rt == frontend::TypeId::Uint32()) ? UINT32_MAX : UINT64_MAX));
                out << std::format("        uint64_t {} = 0;\n"
                                   "        if (cfire_c11_checked_{}_u64((uint64_t)({}), (uint64_t)({}), {}ULL, &{})) "
                                   "{{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                    tv, op_tag, rval, rhs, hi, tv, sv, sv, c_type_name(it), tv);
            } else {
                int64_t lo = INT64_MIN, hi = INT64_MAX;
                if (rt == frontend::TypeId::Int8()) { lo = -128; hi = 127; }
                else if (rt == frontend::TypeId::Int16()) { lo = -32768; hi = 32767; }
                else if (rt == frontend::TypeId::Int32()) { lo = INT32_MIN; hi = INT32_MAX; }
                std::string lo_lit = (lo == INT64_MIN) ? "INT64_MIN" : std::format("{}LL", lo);
                std::string hi_lit = (hi == INT64_MAX) ? "INT64_MAX" : std::format("{}LL", hi);
                out << std::format("        int64_t {} = 0;\n"
                                   "        if (cfire_c11_checked_{}_i64((int64_t)({}), (int64_t)({}), {}, {}, &{})) "
                                   "{{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                    tv, op_tag, rval, rhs, lo_lit, hi_lit, tv, sv, sv, c_type_name(it), tv);
            }
            store_res(sv);
            return;
        }
    }

    void emit_builtin_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        const ir::MirCallBuiltin& cb,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        using Op = ir::IrBuiltinOp;
        const auto& lmap = fn_locals_[fi];
        std::string fesc = c_escape_string(mc.span.source_path);
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto format_arg_to_owned_str = [&](const ir::MirOperand& op) -> std::string {
            frontend::TypeId t = operand_mir_type(fn, lmap, op);
            std::string v = emit_operand(fi, fn, op, out, mc.span, false);
            const auto& d = tt_.get(t);
            const std::string def_spec = "((cfire_fmt_spec){ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 })";
            if (t == frontend::TypeId::Str()) return std::format("cfire_c11_str_copy_if_owned({})", v);
            if (d.kind == frontend::TypeKind::Borrow && d.elem_type == frontend::TypeId::Str()) return std::format("cfire_c11_str_from_view({})", v);
            if (t == frontend::TypeId::Bool()) return std::format("cfire_fmt_bool(({}) ? 1 : 0, {})", v, def_spec);
            if (t == frontend::TypeId::Char()) return std::format("cfire_c11_fmt_char_val((uint32_t)({}), {})", v, def_spec);
            if (d.kind == frontend::TypeKind::Float32 || d.kind == frontend::TypeKind::Float64) return std::format("cfire_fmt_f64((double)({}), {})", v, def_spec);
            if (d.kind == frontend::TypeKind::Uint8 || d.kind == frontend::TypeKind::Uint16 ||
                d.kind == frontend::TypeKind::Uint32 || d.kind == frontend::TypeKind::Uint64 ||
                d.kind == frontend::TypeKind::Usize || d.kind == frontend::TypeKind::Byte) {
                return std::format("cfire_fmt_u64((uint64_t)({}), {})", v, def_spec);
            }
            return std::format("cfire_fmt_i64((int64_t)({}), {})", v, def_spec);
        };

        auto format_call_args_to_owned_str = [&](const std::string& out_var) {
            if (mc.args.empty()) {
                out << std::format("        cfire_owned_str {} = ((cfire_owned_str){{ (char*)\"\", 0u, 0u }});\n", out_var);
                return;
            }
            if (mc.args.size() == 1) {
                std::string s = format_arg_to_owned_str(mc.args[0]);
                out << std::format("        cfire_owned_str {} = {};\n", out_var, s);
                return;
            }
            std::string fb = fresh_tmp("_fpos");
            out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", fb);
            if (const auto* fstr = std::get_if<ir::MirConstStr>(&mc.args[0])) {
                std::string dec_pat = decode_cfire_str(fstr->value, fstr->is_raw);
                std::string_view pat = dec_pat;
                std::size_t arg_idx = 1;
                std::string lit;
                auto flush_lit = [&]() {
                    if (!lit.empty()) {
                        out << std::format("        cfire_c11_fmt_buf_append_bytes(&{}, {}, {}u);\n",
                            fb, c_escape_string(lit), lit.size());
                        lit.clear();
                    }
                };
                for (std::size_t i = 0; i < pat.size(); ++i) {
                    if (pat[i] == '{') {
                        if (i + 1 < pat.size() && pat[i + 1] == '{') {
                            lit.push_back('{');
                            ++i;
                            continue;
                        }
                        auto close = pat.find('}', i + 1);
                        if (close != std::string_view::npos && arg_idx < mc.args.size()) {
                            flush_lit();
                            std::string_view inside = pat.substr(i + 1, close - (i + 1));
                            std::string_view spec_sv;
                            if (auto colon = inside.find(':'); colon != std::string_view::npos) {
                                spec_sv = inside.substr(colon + 1);
                            }
                            emit_fmt_append_val_buf_name(fi, fn, out, fb, mc.args[arg_idx++], parse_spec_str(spec_sv), mc.span);
                            i = close;
                            continue;
                        }
                    } else if (pat[i] == '}' && i + 1 < pat.size() && pat[i + 1] == '}') {
                        lit.push_back('}');
                        ++i;
                        continue;
                    }
                    lit.push_back(pat[i]);
                }
                flush_lit();
            } else {
                std::string pat = format_arg_to_owned_str(mc.args[0]);
                std::string pvar = fresh_tmp("_rpat");
                out << std::format("        cfire_owned_str {} = {};\n", pvar, pat);
                std::vector<std::string> rvals;
                rvals.reserve(mc.args.size() - 1);
                for (std::size_t ai = 1; ai < mc.args.size(); ++ai) {
                    rvals.push_back(format_arg_to_owned_str(mc.args[ai]));
                }
                std::string arrv = fresh_tmp("_rfa");
                out << std::format("        cfire_owned_str {}[{}] = {{ ", arrv, rvals.size());
                for (std::size_t i = 0; i < rvals.size(); ++i) {
                    if (i > 0) out << ", ";
                    out << rvals[i];
                }
                out << " };\n";
                std::string resv = fresh_tmp("_rfr");
                out << std::format("        cfire_owned_str {} = cfire_c11_fmt_rt({}, {}, {}u);\n", resv, pvar, arrv, rvals.size());
                out << std::format("        cfire_owned_str_free(&{});\n", pvar);
                out << std::format("        for (size_t _ri = 0; _ri < {}u; ++_ri) cfire_owned_str_free(&{}[_ri]);\n", rvals.size(), arrv);
                out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, {});\n", fb, resv);
            }
            out << std::format("        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&{});\n", out_var, fb);
        };

        switch (cb.op) {
            case Op::Println:
            case Op::Print:
            case Op::Eprintln:
            case Op::Eprint: {
                const bool ln = (cb.op == Op::Println || cb.op == Op::Eprintln);
                const bool err = (cb.op == Op::Eprintln || cb.op == Op::Eprint);
                std::string pfn = err ? (ln ? "cfire_c11_eprintln_str" : "cfire_c11_eprint_str")
                                      : (ln ? "cfire_c11_println_str" : "cfire_c11_print_str");
                std::string ps = fresh_tmp("_ps");
                format_call_args_to_owned_str(ps);
                out << std::format("        {}({});\n", pfn, ps);
                out << std::format("        cfire_owned_str_free(&{});\n", ps);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            case Op::Format: {
                std::string fres = fresh_tmp("_fres");
                format_call_args_to_owned_str(fres);
                store_res(fres);
                return;
            }
            case Op::Panic: {
                std::string pm = fresh_tmp("_pm");
                if (mc.args.empty()) {
                    out << std::format("        cfire_owned_str {} = ((cfire_owned_str){{ (char*)\"panic\", 5u, 0u }});\n", pm);
                } else {
                    format_call_args_to_owned_str(pm);
                }
                out << std::format("        cfire_c11_panic_str({}, {}, {});\n", pm, fesc, mc.span.line);
                return;
            }
            case Op::Assert: {
                std::string c = mc.args.empty() ? "false" : emit_operand(fi, fn, mc.args[0], out, mc.span);
                if (mc.args.size() >= 2) {
                    std::string m = format_arg_to_owned_str(mc.args[1]);
                    out << std::format("        cfire_c11_assert_str_at((bool)({}), {}, {}, {});\n", c, m, fesc, mc.span.line);
                } else {
                    out << std::format("        cfire_c11_assert_at((bool)({}), \"assertion failed\", {}, {});\n", c, fesc, mc.span.line);
                }
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            case Op::AssertEq:
            case Op::AssertNe: {
                if (mc.args.size() >= 2) {
                    frontend::TypeId lt = operand_mir_type(fn, lmap, mc.args[0]);
                    frontend::TypeId rt = operand_mir_type(fn, lmap, mc.args[1]);
                    std::string ls = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                    std::string rs = emit_operand(fi, fn, mc.args[1], out, mc.span, false);
                    const auto& ltd = tt_.get(lt);
                    const auto& rtd = tt_.get(rt);
                    bool lstr = (lt == frontend::TypeId::Str() || (ltd.kind == frontend::TypeKind::Borrow && ltd.elem_type == frontend::TypeId::Str()));
                    bool rstr = (rt == frontend::TypeId::Str() || (rtd.kind == frontend::TypeKind::Borrow && rtd.elem_type == frontend::TypeId::Str()));
                    std::string cond;
                    if (lstr && rstr) {
                        std::string al = (ltd.kind == frontend::TypeKind::Borrow) ? std::format("cfire_c11_str_from_view({})", ls) : ls;
                        std::string ar = (rtd.kind == frontend::TypeKind::Borrow) ? std::format("cfire_c11_str_from_view({})", rs) : rs;
                        cond = (cb.op == Op::AssertEq) ? std::format("cfire_c11_str_eq({}, {})", al, ar) : std::format("!cfire_c11_str_eq({}, {})", al, ar);
                    } else {
                        cond = (cb.op == Op::AssertEq) ? std::format("(({}) == ({}))", ls, rs) : std::format("(({}) != ({}))", ls, rs);
                    }
                    out << std::format("        cfire_c11_assert_at({}, \"assertion failed\", {}, {});\n", cond, fesc, mc.span.line);
                }
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            case Op::MakeError: {
                std::string em = fresh_tmp("_em");
                std::string ev = fresh_tmp("_e");
                std::string code_expr = "1";
                if (!mc.args.empty()) {
                    std::string m0 = format_arg_to_owned_str(mc.args[0]);
                    out << std::format("        cfire_owned_str {} = {};\n", em, m0);
                    if (mc.args.size() >= 2) {
                        code_expr = std::format("(int32_t)({})", emit_operand(fi, fn, mc.args[1], out, mc.span));
                    }
                } else {
                    out << std::format("        cfire_owned_str {} = ((cfire_owned_str){{ (char*)\"error\", 5u, 0u }});\n", em);
                }
                out << std::format("        cfire_error {} = cfire_error_make({}, cfire_c11_str_view_of({}));\n", ev, code_expr, em);
                out << std::format("        cfire_owned_str_free(&{});\n", em);
                if (!mc.span.source_path.empty() && mc.span.line > 0) {
                    out << std::format("        cfire_error_push_frame(&{}, (cfire_str_view){{ {}, {}u }}, (cfire_str_view){{ {}, {}u }}, {}u);\n",
                        ev, c_escape_string(fn.debug_name), fn.debug_name.size(),
                        fesc, mc.span.source_path.size(), mc.span.line);
                }
                if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) {
                    store_res(std::format("(({}){{ .is_ok = 0, .data = {{ .err = {} }} }})", c_type_name(dst_t), ev));
                } else {
                    store_res(ev);
                }
                return;
            }
            case Op::OrError: {
                std::string rs = cb.receiver ? emit_operand(fi, fn, *cb.receiver, out, mc.span, false) : "0";
                std::string ms = mc.args.empty() ? "((cfire_owned_str){ (char*)\"missing value\", 13u, 0u })" : format_arg_to_owned_str(mc.args[0]);
                std::string code_expr = (mc.args.size() >= 2) ? std::format("(int32_t)({})", emit_operand(fi, fn, mc.args[1], out, mc.span)) : std::string("1");
                std::string fc = c_type_name(dst_t);
                std::string orv = fresh_tmp("_or");
                std::string omv = fresh_tmp("_om");
                out << std::format("        {} {} = {{0}};\n", fc, orv);
                out << std::format("        if (({}).has_val) {{ {}.is_ok = 1; {}.data.ok = ({}).value; }} else {{ cfire_owned_str {} = {}; {}.is_ok = 0; {}.data.err = cfire_error_make({}, cfire_c11_str_view_of({})); cfire_owned_str_free(&{}); }}\n",
                    rs, orv, orv, rs, omv, ms, orv, orv, code_expr, omv, omv);
                store_res(orv);
                return;
            }
            case Op::IgnoreError: {
                if (cb.receiver && mc.dest && !dst_t.is_void() && tt_.get(dst_t).kind == frontend::TypeKind::Optional) {
                    frontend::TypeId rt = operand_mir_type(fn, lmap, *cb.receiver);
                    std::string rs = emit_operand(fi, fn, *cb.receiver, out, mc.span, true);
                    std::string ig = fresh_tmp("_ig");
                    std::string optv = fresh_tmp("_igopt");
                    out << std::format("        {} {} = {};\n", c_type_name(rt), ig, rs);
                    out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), optv);
                    out << std::format("        if ({}.is_ok) {{ {}.has_val = 1; {}.value = {}.data.ok; }} else {{ cfire_error_free(&{}.data.err); }}\n",
                        ig, optv, optv, ig, ig);
                    store_res(optv);
                } else if (cb.receiver) {
                    std::string rs = emit_operand(fi, fn, *cb.receiver, out, mc.span, true);
                    std::string ig = fresh_tmp("_ig");
                    out << std::format("        {{ {} {} = {}; if (!{}.is_ok) {{ cfire_error_free(&{}.data.err); }} }}\n",
                        c_type_name(operand_mir_type(fn, lmap, *cb.receiver)), ig, rs, ig, ig);
                    out << "        goto bb" << mc.next_bb << ";\n";
                } else {
                    out << "        goto bb" << mc.next_bb << ";\n";
                }
                return;
            }
            case Op::PrimitiveParse: {
                std::string raw_s = mc.args.empty() ? "((cfire_owned_str){ (char*)\"\", 0u, 0u })" : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                frontend::TypeId st_t = mc.args.empty() ? frontend::TypeId::Str() : operand_mir_type(fn, lmap, mc.args[0]);
                std::string s = (!mc.args.empty() && tt_.get(st_t).kind == frontend::TypeKind::Borrow)
                    ? std::format("cfire_c11_str_from_view({})", raw_s)
                    : raw_s;
                frontend::TypeId it = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) ? tt_.unwrap_fallible(dst_t) : dst_t;
                const auto& itd = tt_.get(it);
                std::string rc = c_type_name(dst_t);
                std::string pr = fresh_tmp("_pr");
                std::string pv = fresh_tmp("_pv");
                std::string tname = (!cb.name.empty()) ? cb.name : std::string("i64");
                std::string tesc = c_escape_string(tname);
                out << std::format("        {} {} = {{0}};\n", rc, pr);
                if (it == frontend::TypeId::Bool()) {
                    out << std::format("        bool {} = false;\n        if (cfire_c11_str_parse_bool({}, &{}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = {}; }}\n",
                        pv, s, pv, pr, pr, pr, pv);
                } else if (it == frontend::TypeId::Float32() || it == frontend::TypeId::Float64()) {
                    bool is_f32 = (it == frontend::TypeId::Float32());
                    out << std::format("        double {} = 0.0;\n        if (cfire_c11_str_parse_f64({}, &{}, {}, {}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = ({}){}; }}\n",
                        pv, s, pv, is_f32 ? "true" : "false", tesc, pr, pr, pr, c_type_name(it), pv);
                } else if (itd.kind == frontend::TypeKind::Uint8 || itd.kind == frontend::TypeKind::Uint16 ||
                           itd.kind == frontend::TypeKind::Uint32 || itd.kind == frontend::TypeKind::Uint64 ||
                           itd.kind == frontend::TypeKind::Usize || itd.kind == frontend::TypeKind::Byte) {
                    uint64_t hi = (it == frontend::TypeId::Uint8() || it == frontend::TypeId::Byte()) ? 255ULL
                        : (it == frontend::TypeId::Uint16() ? 65535ULL : (it == frontend::TypeId::Uint32() ? 4294967295ULL : UINT64_MAX));
                    out << std::format("        uint64_t {} = 0;\n        if (cfire_c11_str_parse_u64({}, &{}, {}ULL, {}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = ({}){}; }}\n",
                        pv, s, pv, hi, tesc, pr, pr, pr, c_type_name(it), pv);
                } else if (it == frontend::TypeId::Int8() || it == frontend::TypeId::Int16() || it == frontend::TypeId::Int32()) {
                    std::string lo_s = (it == frontend::TypeId::Int8()) ? "-128LL" : (it == frontend::TypeId::Int16() ? "-32768LL" : "INT32_MIN");
                    std::string hi_s = (it == frontend::TypeId::Int8()) ? "127LL" : (it == frontend::TypeId::Int16() ? "32767LL" : "INT32_MAX");
                    out << std::format("        int64_t {} = 0;\n        if (cfire_c11_str_parse_signed_range({}, &{}, {}, {}, {}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = ({}){}; }}\n",
                        pv, s, pv, lo_s, hi_s, tesc, pr, pr, pr, c_type_name(it), pv);
                } else {
                    out << std::format("        int64_t {} = 0;\n        if (cfire_c11_str_parse_i64({}, &{}, {}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = ({}){}; }}\n",
                        pv, s, pv, tesc, pr, pr, pr, c_type_name(it), pv);
                }
                store_res(pr);
                return;
            }
            case Op::WrappingShl:
            case Op::WrappingShr:
            case Op::CheckedShl:
            case Op::CheckedShr: {
                frontend::TypeId rt = cb.receiver ? operand_mir_type(fn, lmap, *cb.receiver) : frontend::TypeId::Int64();
                std::string a = cb.receiver ? emit_operand(fi, fn, *cb.receiver, out, mc.span) : "0";
                std::string b = mc.args.empty() ? "0" : emit_operand(fi, fn, mc.args[0], out, mc.span);
                const auto& rtd = tt_.get(rt);
                unsigned width = (rt == frontend::TypeId::Int8() || rt == frontend::TypeId::Uint8() || rt == frontend::TypeId::Byte()) ? 8u
                    : ((rt == frontend::TypeId::Int16() || rt == frontend::TypeId::Uint16()) ? 16u
                    : ((rt == frontend::TypeId::Int32() || rt == frontend::TypeId::Uint32()) ? 32u : 64u));
                bool is_u = (rtd.kind == frontend::TypeKind::Uint8 || rtd.kind == frontend::TypeKind::Uint16 ||
                             rtd.kind == frontend::TypeKind::Uint32 || rtd.kind == frontend::TypeKind::Uint64 ||
                             rtd.kind == frontend::TypeKind::Usize || rtd.kind == frontend::TypeKind::Byte);
                if (cb.op == Op::WrappingShl || cb.op == Op::WrappingShr) {
                    const char* fname = (cb.op == Op::WrappingShl)
                        ? (is_u ? "cfire_c11_wrapping_shl_u64" : "cfire_c11_wrapping_shl_i64")
                        : (is_u ? "cfire_c11_wrapping_shr_u64" : "cfire_c11_wrapping_shr_i64");
                    std::string expr = is_u
                        ? std::format("(({}){}((uint64_t)({}), (int64_t)({}), {}u))", c_type_name(dst_t), fname, a, b, width)
                        : std::format("(({}){}((int64_t)({}), (int64_t)({}), {}u))", c_type_name(dst_t), fname, a, b, width);
                    store_res(expr);
                } else {
                    frontend::TypeId it = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional) ? tt_.unwrap_optional(dst_t) : rt;
                    std::string oc = c_type_name(dst_t);
                    std::string sv = fresh_tmp("_sh");
                    std::string tv = fresh_tmp("_shv");
                    out << std::format("        {} {} = {{0}};\n", oc, sv);
                    const char* fname = (cb.op == Op::CheckedShl)
                        ? (is_u ? "cfire_c11_checked_shl_u64" : "cfire_c11_checked_shl_i64")
                        : (is_u ? "cfire_c11_checked_shr_u64" : "cfire_c11_checked_shr_i64");
                    if (is_u) {
                        out << std::format("        uint64_t {} = 0;\n        if ({}((uint64_t)({}), (int64_t)({}), {}u, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                            tv, fname, a, b, width, tv, sv, sv, c_type_name(it), tv);
                    } else {
                        out << std::format("        int64_t {} = 0;\n        if ({}((int64_t)({}), (int64_t)({}), {}u, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                            tv, fname, a, b, width, tv, sv, sv, c_type_name(it), tv);
                    }
                    store_res(sv);
                }
                return;
            }
            case Op::StrBytePtr: {
                std::string s = cb.receiver ? emit_operand(fi, fn, *cb.receiver, out, mc.span, false) : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                store_res(std::format("((const uint8_t*)(({}).ptr))", s));
                return;
            }
            case Op::DataPtr: {
                std::string s = cb.receiver ? emit_operand(fi, fn, *cb.receiver, out, mc.span, false) : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                store_res(std::format("((const void*)(({}).ptr))", s));
                return;
            }
            case Op::BlackBox: {
                if (mc.args.empty()) {
                    store_res("0");
                    return;
                }
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                std::string v = emit_operand(fi, fn, mc.args[0], out, mc.span);
                std::string tc = c_type_name(at);
                if (tc != "void") {
                    std::string bv = fresh_tmp("_bb");
                    out << std::format("        {} {} = {};\n        {{ const volatile unsigned char* _bbp = (const volatile unsigned char*)&{}; (void)*_bbp; }}\n",
                        tc, bv, v, bv);
                    store_res(bv);
                } else {
                    store_res("0");
                }
                return;
            }
            case Op::BuiltinMethod: {
                emit_builtin_method_call(fi, fn, mc, cb.name, cb.receiver, mc.args, dst_t, out);
                return;
            }
            default:
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
        }
    }

    void emit_fn_body(std::ostringstream& out, std::size_t fi) {
        const auto& fn = mir_.functions[fi];
        const auto& lmap = fn_locals_[fi];
        out << fn_signature_decl(fn, true) << " {\n";

        // Unpack lifted closure captures if any
        if (fn.is_lifted_closure) {
            for (const auto& ce : mir_.closure_envs) {
                if (ce.fn_sym == fn.sym) {
                    for (ir::LocalId pl : fn.param_locals) {
                        if (fn.locals[pl].debug_name == "_env") {
                            out << std::format("    cfire_cenv_{}* _l{} = (cfire_cenv_{}*)_ctx;\n", ce.id, pl, ce.id);
                        }
                    }
                    break;
                }
            }
        }

        // Collect all non-param locals & declare zero-initialized at top of C11 function
        std::unordered_set<ir::LocalId> param_set;
        if (fn.receiver_local) param_set.insert(*fn.receiver_local);
        for (ir::LocalId pl : fn.param_locals) param_set.insert(pl);

        for (const auto& l : fn.locals) {
            if (param_set.contains(l.id)) continue;
            const auto& li = lmap.at(l.id);
            if (li.c_type == "void") continue;
            out << std::format("    {} _l{} = {{0}};\n", li.c_type, l.id);
        }

        // Also ensure format buffers referenced in FmtBufInit are zero-init at top for jump safety
        std::unordered_set<ir::LocalId> fmt_bufs;
        for (const auto& bb : fn.blocks) {
            for (const auto& st : bb.stmts) {
                if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                    if (std::holds_alternative<ir::MirRvFmtBufInit>(asg->rvalue) && fmt_bufs.insert(asg->place.base).second) {
                        out << std::format("    cfire_c11_fmt_buf _fmt_{} = {{ NULL, 0u, 0u }};\n", asg->place.base);
                    }
                }
            }
        }

        for (const auto& bb : fn.blocks) {
            out << std::format("bb{}:;\n", bb.id);
            const auto* ret_tm = std::get_if<ir::MirTermReturn>(&bb.terminator);
            const bool defer_trailing_drops =
                ret_tm && ret_tm->value && !fn.return_type.is_void() && c_type_name(fn.return_type) != "void";
            std::size_t trail_drop_start = bb.stmts.size();
            if (defer_trailing_drops) {
                while (trail_drop_start > 0 &&
                       std::holds_alternative<ir::MirStmtDrop>(bb.stmts[trail_drop_start - 1])) {
                    --trail_drop_start;
                }
            }
            auto emit_drop = [&](const ir::MirStmtDrop& dr) {
                if (dr.place.base < fn.locals.size()) {
                    const auto& li = lmap.at(dr.place.base);
                    if (li.mir_type.is_valid() && type_needs_drop(li.mir_type)) {
                        std::string pe = emit_place_expr(fi, fn, dr.place, true, out, dr.span);
                        std::string dfn = ensure_type_helpers(li.mir_type);
                        out << std::format("        {}(&({}));\n", dfn, pe);
                    }
                }
            };
            int last_line = 0;
            for (std::size_t si = 0; si < trail_drop_start; ++si) {
                const auto& st = bb.stmts[si];
                if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                    if (asg->span.line > 0 && !asg->span.source_path.empty() && asg->span.line != last_line) {
                        out << std::format("#line {} {}\n", asg->span.line, c_escape_string(asg->span.source_path));
                        last_line = asg->span.line;
                    }
                    emit_assign_stmt(fi, fn, *asg, out);
                } else if (const auto* fl = std::get_if<ir::MirStmtFmtAppendLit>(&st)) {
                    if (!fl->text.empty()) {
                        std::string dec_fl = decode_cfire_str(fl->text, false);
                        if (!dec_fl.empty()) {
                            out << std::format("        cfire_c11_fmt_buf_append_bytes(&_fmt_{}, {}, {}u);\n",
                                fl->buf, c_escape_string(dec_fl), dec_fl.size());
                        }
                    }
                } else if (const auto* fv = std::get_if<ir::MirStmtFmtAppendVal>(&st)) {
                    emit_fmt_append_val(fi, fn, out, *fv);
                } else if (const auto* dr = std::get_if<ir::MirStmtDrop>(&st)) {
                    emit_drop(*dr);
                }
            }

            std::visit([&](const auto& tm) {
                using T = std::decay_t<decltype(tm)>;
                if constexpr (std::is_same_v<T, ir::MirTermGoto>) {
                    out << std::format("        goto bb{};\n", tm.target);
                } else if constexpr (std::is_same_v<T, ir::MirTermBranch>) {
                    std::string cs = emit_operand(fi, fn, tm.cond, out, fn.span);
                    out << std::format("        if ({}) goto bb{}; else goto bb{};\n", cs, tm.then_bb, tm.else_bb);
                } else if constexpr (std::is_same_v<T, ir::MirTermSwitchInt>) {
                    std::string ds = emit_operand(fi, fn, tm.discr, out, fn.span);
                    out << std::format("        switch ((int64_t)({})) {{\n", ds);
                    for (const auto& [v, bb_id] : tm.targets) {
                        out << std::format("            case {}LL: goto bb{};\n", v, bb_id);
                    }
                    out << std::format("            default: goto bb{};\n        }}\n", tm.otherwise);
                } else if constexpr (std::is_same_v<T, ir::MirTermCall>) {
                    emit_call_term(fi, fn, tm, out);
                } else if constexpr (std::is_same_v<T, ir::MirTermReturn>) {
                    if (tm.value && !fn.return_type.is_void()) {
                        frontend::TypeId vt = operand_mir_type(fn, lmap, *tm.value);
                        std::string vs = emit_operand(fi, fn, *tm.value, out, tm.span);
                        std::string coerced = coerce_value_to_type(vs, vt, fn.return_type);
                        if (trail_drop_start < bb.stmts.size() && c_type_name(fn.return_type) != "void") {
                            std::string rv = fresh_tmp("_rv");
                            out << std::format("        {} {} = {};\n", c_type_name(fn.return_type), rv, coerced);
                            for (std::size_t si = trail_drop_start; si < bb.stmts.size(); ++si) {
                                if (const auto* dr = std::get_if<ir::MirStmtDrop>(&bb.stmts[si])) emit_drop(*dr);
                            }
                            out << std::format("        return {};\n", rv);
                        } else {
                            for (std::size_t si = trail_drop_start; si < bb.stmts.size(); ++si) {
                                if (const auto* dr = std::get_if<ir::MirStmtDrop>(&bb.stmts[si])) emit_drop(*dr);
                            }
                            out << std::format("        return {};\n", coerced);
                        }
                    } else if (!fn.return_type.is_void()) {
                        if (tt_.get(fn.return_type).kind == frontend::TypeKind::Fallible) {
                            out << std::format("        {{ {} _zr = {{0}}; _zr.is_ok = 1; return _zr; }}\n", c_type_name(fn.return_type));
                        } else {
                            out << std::format("        {{ {} _zr = {{0}}; return _zr; }}\n", c_type_name(fn.return_type));
                        }
                    } else {
                        out << "        return;\n";
                    }
                } else if constexpr (std::is_same_v<T, ir::MirTermPanic>) {
                    frontend::TypeId mt = operand_mir_type(fn, lmap, tm.msg);
                    std::string ms = emit_operand(fi, fn, tm.msg, out, tm.span);
                    if (is_error_type(mt)) {
                        if (fn.is_main && fn.is_fallible) {
                            out << std::format("        {{ cfire_error _me = {}; cfire_c11_report_error(&_me); return (({}){{ .is_ok = 0, .data = {{ .err = {{0}} }} }}); }}\n",
                                ms, c_type_name(fn.return_type));
                        } else {
                            out << std::format("        {{ cfire_error _me = {}; cfire_c11_report_error(&_me); abort(); }}\n", ms);
                        }
                    } else {
                        out << std::format("        cfire_c11_panic_str({}, {}, {});\n",
                            ms, c_escape_string(tm.span.source_path), tm.span.line);
                    }
                } else if constexpr (std::is_same_v<T, ir::MirTermUnreachable>) {
                    out << "        cfire_c11_panic_at(\"unreachable control flow reached\", \"\", 0);\n";
                }
            }, bb.terminator);
        }

        out << "}\n\n";
    }

    void emit_c_entry_point(std::ostringstream& out) {
        out << "int main(int argc, char** argv) {\n";
        out << "    cfire_rt_init();\n";
        out << "    cfire_rt_install_crash_guards();\n";
        out << "    { const char* _sup = getenv(\"CFIRE_SUPERVISED\"); if (_sup && _sup[0] == '1') setvbuf(stdout, NULL, _IONBF, 0); }\n";
        {
            std::vector<std::string> extras;
            if (hir_.cf) {
                for (const auto& f : hir_.cf->ast.functions) if (!f.source_path.empty()) extras.push_back(f.source_path);
                for (const auto& s : hir_.cf->ast.structs) if (!s.source_path.empty()) extras.push_back(s.source_path);
                for (const auto& e : hir_.cf->ast.enums) if (!e.source_path.empty()) extras.push_back(e.source_path);
                auto anchors = frontend::build_display_path_anchors(hir_.cf->ast.path, extras);
                if (anchors.emit_runtime_prefixes) {
                    auto to_emit = anchors.prefixes;
                    if (!hir_.cf->ast.path.empty()) {
                        std::filesystem::path ep(hir_.cf->ast.path);
                        if (auto pd = ep.parent_path(); !pd.empty()) {
                            std::string raw_dir = frontend::display_path_detail::ensure_trailing_slash(pd.lexically_normal().generic_string());
                            frontend::display_path_detail::add_unique_prefix(to_emit, raw_dir, "");
                        }
                    }
                    const std::size_t np = std::min<std::size_t>(to_emit.size(), 16);
                    for (std::size_t pi = 0; pi < np; ++pi) {
                        const auto& pfx = to_emit[pi];
                        out << std::format(
                            "    cfire_rt_register_display_prefix((cfire_str_view){{ {}, {}u }}, (cfire_str_view){{ {}, {}u }});\n",
                            c_escape_string(pfx.normalized_prefix), pfx.normalized_prefix.size(),
                            c_escape_string(pfx.replacement), pfx.replacement.size());
                    }
                }
            }
        }
        out << std::format("    cfire_rt_set_test_mode({});\n", mir_.test_mode ? 1 : 0);
        out << std::format("    cfire_rt_set_release_build({});\n", build::is_dev_debug_profile() ? 0 : 1);
        out << "    if (argc > 0 && argv != NULL) {\n";
        out << "        cfire_str_view* _args = (cfire_str_view*)cfire_alloc((size_t)argc * sizeof(cfire_str_view), _Alignof(cfire_str_view));\n";
        out << "        for (int _i = 0; _i < argc; ++_i) {\n";
        out << "            _args[_i].ptr = argv[_i] ? argv[_i] : \"\";\n";
        out << "            _args[_i].len = argv[_i] ? strlen(argv[_i]) : 0u;\n";
        out << "        }\n";
        out << "        cfire_rt_set_process_args((int32_t)argc, _args);\n";
        out << "        cfire_free(_args, (size_t)argc * sizeof(cfire_str_view), _Alignof(cfire_str_view));\n";
        out << "    }\n";

        if (mir_.test_mode) {
            out << "    int _failed = 0;\n";
            for (const auto& td : mir_.tests) {
                if (auto it = fn_c_name_.find(td.fn_sym); it != fn_c_name_.end()) {
                    out << std::format("    {}();\n", it->second);
                }
            }
            out << "    return _failed;\n";
        } else {
            const ir::MirFn* main_fn = nullptr;
            for (const auto& fn : mir_.functions) {
                if (fn.is_main && !fn.is_generic_template) { main_fn = &fn; break; }
            }
            if (main_fn) {
                if (main_fn->is_fallible) {
                    std::string rc = c_type_name(main_fn->return_type);
                    out << std::format("    {} _mres = cfire_user_main();\n", rc);
                    out << "    if (!_mres.is_ok) {\n";
                    out << "        cfire_c11_report_error(&_mres.data.err);\n";
                    out << "        return 1;\n";
                    out << "    }\n";
                } else {
                    out << "    cfire_user_main();\n";
                }
            }
            out << "    return 0;\n";
        }
        out << "}\n";
    }
};

} // namespace c11_detail

[[nodiscard]] CFIRE_C11_INLINE auto check_c11_eligibility(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> C11Eligibility {
    c11_detail::EligibilityChecker checker(hir, mir, plan);
    return checker.check();
}

[[nodiscard]] CFIRE_C11_INLINE auto emit_c11(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<std::string, std::string> {
    if (auto elig = check_c11_eligibility(hir, mir, plan); !elig.eligible) {
        return std::unexpected(std::format("C11 PureBackend rejected module: {}", elig.reason));
    }
    c11_detail::C11Emitter emitter(hir, mir, plan);
    return emitter.emit();
}

} // namespace cfire::codegen
