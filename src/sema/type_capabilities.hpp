#pragma once
// src/sema/type_capabilities.hpp — Single-Source Type-Capability Matrix for Sema, HIR & Codegen

#include "json_support.hpp"
#include <algorithm>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cfire::frontend {

struct TypeCapabilities {
    bool equatable = false;
    bool ordered = false;
    bool hashable = false;
    bool formattable = false;
    bool default_constructible = false;
    bool cloneable = false;
    bool trivially_copyable = false;
    bool has_custom_to_string = false;
    const FnDecl* to_string_fn = nullptr;
    std::string non_equatable_reason{};
    std::string non_ordered_reason{};
    std::string non_hashable_reason{};
    std::string non_formattable_reason{};
    std::string non_cloneable_reason{};
};

namespace detail {

[[nodiscard]] inline auto canonical_typeref_for_caps(
    const CheckedFile& cf,
    TypeRef tr,
    std::string_view owner_pkg
) -> TypeRef {
    for (auto p = tr.name.find("::"); p != std::string::npos; p = tr.name.find("::")) {
        tr.name.replace(p, 2, ".");
    }
    if (!tr.name.empty()) {
        if (auto dot = tr.name.find('.'); dot != std::string::npos) {
            std::string qual = tr.name.substr(0, dot);
            if (auto it = cf.core_aliases.find(qual); it != cf.core_aliases.end()) {
                tr.name = it->second + tr.name.substr(dot);
            }
        } else if (!owner_pkg.empty() && owner_pkg != "main") {
            if (cf.struct_defs.contains(std::string(owner_pkg) + "." + tr.name) ||
                cf.struct_defs.contains(std::format("cfire_pkg_{}__{}", owner_pkg, tr.name)) ||
                cf.enums.contains(std::format("cfire_pkg_{}__{}", owner_pkg, tr.name))) {
                tr.name = std::string(owner_pkg) + "." + tr.name;
            }
        }
    }
    if (tr.elem_type) tr.elem_type = std::make_shared<TypeRef>(canonical_typeref_for_caps(cf, *tr.elem_type, owner_pkg));
    if (tr.key_type) tr.key_type = std::make_shared<TypeRef>(canonical_typeref_for_caps(cf, *tr.key_type, owner_pkg));
    for (auto& a : tr.type_args) a = canonical_typeref_for_caps(cf, a, owner_pkg);
    for (auto& t : tr.tuple_types) t = canonical_typeref_for_caps(cf, t, owner_pkg);
    for (auto& p : tr.fn_params) p = canonical_typeref_for_caps(cf, p, owner_pkg);
    if (tr.fn_ret) tr.fn_ret = std::make_shared<TypeRef>(canonical_typeref_for_caps(cf, *tr.fn_ret, owner_pkg));
    return tr;
}

[[nodiscard]] inline auto resolve_decl_typeref_for_caps(
    const CheckedFile& cf,
    const TypeRef& tr,
    std::string_view owner_pkg,
    const std::unordered_map<std::string, TypeId>* env
) -> TypeId {
    return cf.type_table.from_typeref(canonical_typeref_for_caps(cf, tr, owner_pkg), env);
}

[[nodiscard]] inline auto find_type_to_string_method(
    const CheckedFile& cf,
    std::string_view type_name,
    std::string_view pkg
) -> const FnDecl* {
    std::string bare = std::string(json_support::strip_pkg_mangle(type_name));
    for (const auto& fn : cf.ast.functions) {
        if (fn.name != "to_string" || !fn.receiver) continue;
        if (fn.receiver->intent == "mut") continue;
        if (!fn.params.empty()) continue;
        if (fn.return_type.name != "str" || fn.return_type.is_optional || fn.return_type.is_fallible ||
            fn.return_type.is_slice || fn.return_type.is_array || fn.return_type.is_tuple ||
            fn.return_type.is_ptr || fn.return_type.is_mut_ptr) {
            continue;
        }
        std::string recv_bare = std::string(json_support::strip_pkg_mangle(fn.receiver->type.name));
        if (auto dot = recv_bare.rfind('.'); dot != std::string::npos) recv_bare = recv_bare.substr(dot + 1);
        if (recv_bare == bare && (fn.package_name == pkg || fn.package_name.empty() || pkg.empty())) {
            return &fn;
        }
    }
    return nullptr;
}

[[nodiscard]] inline auto find_struct_to_string_method(
    const CheckedFile& cf,
    const StructDecl& st
) -> const FnDecl* {
    return find_type_to_string_method(cf, st.name, st.package_name);
}

[[nodiscard]] inline auto canonical_stdlib_type_name(const CheckedFile& cf, std::string_view raw) -> std::string {
    std::string s = json_support::normalize_type_lookup_name(raw);
    if (auto dot = s.find('.'); dot != std::string::npos) {
        std::string alias = s.substr(0, dot);
        if (auto it = cf.core_aliases.find(alias); it != cf.core_aliases.end()) {
            s = it->second + s.substr(dot);
        }
    }
    return s;
}

[[nodiscard]] inline auto is_collection_container_name(std::string_view canon) -> bool {
    return canon == "collections.Set" || canon == "collections.SortedSet" ||
           canon == "collections.Map" || canon == "collections.SortedMap" ||
           canon == "collections.Deque" || canon == "collections.PriorityQueue" ||
           canon == "collections.MinQueue" ||
           canon == "Set" || canon == "SortedSet" || canon == "Map" ||
           canon == "SortedMap" || canon == "Deque" || canon == "PriorityQueue" ||
           canon == "MinQueue";
}

[[nodiscard]] inline auto is_stdlib_enum_name(std::string_view canon) -> bool {
    return canon == "fs.OpenMode" || canon == "fs.SeekWhence" ||
           canon == "audio.SessionMode" || canon == "audio.Waveform" || canon == "audio.SfxPreset" ||
           canon == "ai.Provider" || canon == "webui.StatusBarStyle" ||
           canon == "log.Level" || canon == "log.Format" ||
           canon == "surface.FrameMode" || canon == "surface.TouchKind" ||
           canon == "surface.Icon" || canon == "surface.Align" ||
           canon == "surface.FontRole" ||
           canon == "raster.Icon" || canon == "raster.Align" ||
           canon == "raster.FontRole" ||
           canon == "OpenMode" || canon == "SeekWhence" ||
           canon == "SessionMode" || canon == "Waveform" || canon == "SfxPreset" ||
           canon == "Provider" || canon == "StatusBarStyle" ||
           canon == "FrameMode" || canon == "TouchKind" ||
           canon == "Icon" || canon == "Align" || canon == "FontRole";
}

} // namespace detail

[[nodiscard]] inline auto compute_type_capabilities(
    const CheckedFile& cf,
    TypeId tid,
    std::unordered_set<uint32_t>& visiting
) -> TypeCapabilities;

[[nodiscard]] inline auto compute_type_capabilities(
    const CheckedFile& cf,
    TypeId tid
) -> TypeCapabilities {
    std::unordered_set<uint32_t> visiting;
    return compute_type_capabilities(cf, tid, visiting);
}

[[nodiscard]] inline auto compute_struct_capabilities(
    const CheckedFile& cf,
    const StructDecl& st,
    const std::vector<TypeId>* type_args,
    std::unordered_set<uint32_t>& visiting
) -> TypeCapabilities {
    TypeCapabilities caps;
    std::string disp = std::string(json_support::strip_pkg_mangle(st.name));
    caps.to_string_fn = detail::find_struct_to_string_method(cf, st);
    caps.has_custom_to_string = (caps.to_string_fn != nullptr);
    const bool is_move_only_st = st.has_drop || st.is_move_only || cf.move_only_structs.contains(st.name);
    caps.equatable = !is_move_only_st || st.has_custom_eq;
    caps.ordered = st.has_custom_cmp;
    if (!caps.ordered) {
        caps.non_ordered_reason = std::format(
            "struct '{}' has no implicit '<' ordering; pass 'by: |x| ...' or 'less: |a, b| ...'", disp);
    }
    caps.hashable = !is_move_only_st;
    if (is_move_only_st) {
        caps.non_equatable_reason = std::format("move-only struct '{}' does not support structural '=='", disp);
        caps.non_hashable_reason = std::format("move-only struct '{}' is not hashable", disp);
    }
    caps.formattable = true;
    caps.default_constructible = true;
    caps.cloneable = !is_move_only_st;
    caps.trivially_copyable = !is_move_only_st;
    if (is_move_only_st) {
        caps.non_cloneable_reason = std::format("move-only struct '{}' is not cloneable", disp);
    }

    std::unordered_map<std::string, TypeId> env;
    if (!st.type_params.empty()) {
        for (std::size_t i = 0; i < st.type_params.size(); ++i) {
            if (type_args && i < type_args->size()) {
                env[st.type_params[i].name] = (*type_args)[i];
            } else {
                env[st.type_params[i].name] = cf.type_table.make_type_param(
                    st.type_params[i].name, st.type_params[i].constraints);
            }
        }
    }

    for (const auto& fld : st.fields) {
        TypeId ft = detail::resolve_decl_typeref_for_caps(
            cf, fld.type, st.package_name, env.empty() ? nullptr : &env);
        TypeCapabilities fc = compute_type_capabilities(cf, ft, visiting);
        std::string ft_str = ft.is_valid() ? cf.type_table.to_string(ft) : fld.type.name;
        if (!fc.equatable && caps.equatable && !st.has_custom_eq) {
            caps.equatable = false;
            caps.non_equatable_reason = fc.non_equatable_reason.empty()
                ? std::format("struct '{}' is not equatable because field '{}' ({}) is not equatable; pass 'eq:' or 'unique_by:'", disp, fld.name, ft_str)
                : std::format("struct '{}' is not equatable because field '{}' ({}): {}; pass 'eq:' or 'unique_by:'", disp, fld.name, ft_str, fc.non_equatable_reason);
        }
        if (!fc.hashable && caps.hashable) {
            caps.hashable = false;
            caps.non_hashable_reason = fc.non_hashable_reason.empty()
                ? std::format("struct '{}' is not hashable because field '{}' ({}) is not hashable; pass 'unique_by:' or 'hash:' + 'eq:'", disp, fld.name, ft_str)
                : std::format("struct '{}' is not hashable because field '{}' ({}): {}; pass 'unique_by:' or 'hash:' + 'eq:'", disp, fld.name, ft_str, fc.non_hashable_reason);
        }
        if (!fc.default_constructible && !fld.default_val) {
            caps.default_constructible = false;
        }
        if (!caps.has_custom_to_string && !fc.formattable && caps.formattable) {
            caps.formattable = false;
            caps.non_formattable_reason = fc.non_formattable_reason.empty()
                ? std::format("struct '{}' cannot be formatted directly because field '{}' ({}) is not formattable; add 'fn (x: {}) to_string() -> str'", disp, fld.name, ft_str, disp)
                : std::format("struct '{}' cannot be formatted directly because field '{}' ({}): {}; add 'fn (x: {}) to_string() -> str'", disp, fld.name, ft_str, fc.non_formattable_reason, disp);
        }
        if (!fc.cloneable && caps.cloneable) {
            caps.cloneable = false;
            caps.non_cloneable_reason = fc.non_cloneable_reason.empty()
                ? std::format("struct '{}' is not cloneable because field '{}' ({}) is not cloneable", disp, fld.name, ft_str)
                : std::format("struct '{}' is not cloneable because field '{}' ({}): {}", disp, fld.name, ft_str, fc.non_cloneable_reason);
        }
        if (!fc.trivially_copyable) {
            caps.trivially_copyable = false;
        }
    }
    return caps;
}

[[nodiscard]] inline auto compute_enum_capabilities(
    const CheckedFile& cf,
    const EnumDecl& en,
    const std::vector<TypeId>* type_args,
    std::unordered_set<uint32_t>& visiting
) -> TypeCapabilities {
    TypeCapabilities caps;
    std::string disp = std::string(json_support::strip_pkg_mangle(en.name));
    caps.to_string_fn = detail::find_type_to_string_method(cf, en.name, en.package_name);
    caps.has_custom_to_string = (caps.to_string_fn != nullptr);
    caps.equatable = true;
    caps.ordered = true;
    caps.hashable = true;
    caps.formattable = true;
    caps.default_constructible = true;
    caps.cloneable = true;
    caps.trivially_copyable = true;

    std::unordered_map<std::string, TypeId> env;
    if (!en.type_params.empty()) {
        for (std::size_t i = 0; i < en.type_params.size(); ++i) {
            if (type_args && i < type_args->size()) {
                env[en.type_params[i].name] = (*type_args)[i];
            } else {
                env[en.type_params[i].name] = cf.type_table.make_type_param(
                    en.type_params[i].name, en.type_params[i].constraints);
            }
        }
    }

    for (std::size_t vi = 0; vi < en.variants.size(); ++vi) {
        const auto& v = en.variants[vi];
        for (const auto& pt : v.payload_types) {
            TypeId ft = detail::resolve_decl_typeref_for_caps(
                cf, pt, en.package_name, env.empty() ? nullptr : &env);
            TypeCapabilities pc = compute_type_capabilities(cf, ft, visiting);
            std::string ft_str = ft.is_valid() ? cf.type_table.to_string(ft) : pt.name;
            if (!pc.equatable && caps.equatable) {
                caps.equatable = false;
                caps.non_equatable_reason = std::format(
                    "enum '{}' variant '{}' payload ({}) is not equatable", disp, v.name, ft_str);
            }
            if (!pc.ordered && caps.ordered) {
                caps.ordered = false;
                caps.non_ordered_reason = !pc.non_ordered_reason.empty()
                    ? pc.non_ordered_reason
                    : std::format("enum '{}' variant '{}' payload ({}) is not ordered; pass 'by:' or 'less:'", disp, v.name, ft_str);
            }
            if (!pc.hashable && caps.hashable) {
                caps.hashable = false;
                caps.non_hashable_reason = std::format(
                    "enum '{}' variant '{}' payload ({}) is not hashable; pass 'unique_by:' or 'hash:' + 'eq:'", disp, v.name, ft_str);
            }
            if (vi == 0 && !pc.default_constructible) {
                caps.default_constructible = false;
            }
            if (!caps.has_custom_to_string && !pc.formattable && caps.formattable) {
                caps.formattable = false;
                caps.non_formattable_reason = pc.non_formattable_reason.empty()
                    ? std::format("enum '{}' variant '{}' payload ({}) is not formattable; add 'fn (e: {}) to_string() -> str'", disp, v.name, ft_str, disp)
                    : std::format("enum '{}' variant '{}' payload ({}): {}; add 'fn (e: {}) to_string() -> str'", disp, v.name, ft_str, pc.non_formattable_reason, disp);
            }
            if (!pc.cloneable && caps.cloneable) {
                caps.cloneable = false;
                caps.non_cloneable_reason = pc.non_cloneable_reason.empty()
                    ? std::format("enum '{}' variant '{}' payload ({}) is not cloneable", disp, v.name, ft_str)
                    : std::format("enum '{}' variant '{}' payload ({}): {}", disp, v.name, ft_str, pc.non_cloneable_reason);
            }
            if (!pc.trivially_copyable) {
                caps.trivially_copyable = false;
            }
        }
    }
    return caps;
}

[[nodiscard]] inline auto compute_type_capabilities(
    const CheckedFile& cf,
    TypeId tid,
    std::unordered_set<uint32_t>& visiting
) -> TypeCapabilities {
    TypeCapabilities caps;
    if (!tid.is_valid() || tid.is_unknown() || tid.is_never() || tid.is_foreign()) {
        caps.equatable = true;
        caps.ordered = true;
        caps.hashable = true;
        caps.formattable = true;
        caps.default_constructible = true;
        caps.cloneable = true;
        caps.trivially_copyable = true;
        return caps;
    }
    if (tid.is_void()) {
        caps.default_constructible = true;
        caps.non_equatable_reason = "'void' has no value";
        caps.non_ordered_reason = "'void' has no ordering";
        caps.non_hashable_reason = "'void' is not hashable";
        caps.non_formattable_reason = "'void' has no printable value";
        return caps;
    }
    if (tid.is_error()) {
        caps.equatable = true;
        caps.ordered = false;
        caps.hashable = false;
        caps.formattable = true;
        caps.default_constructible = true;
        caps.non_ordered_reason = "'Error' is not ordered";
        caps.non_hashable_reason = "'Error' is not hashable";
        return caps;
    }
    if (tid == TypeId::Bool()) {
        caps.equatable = true;
        caps.ordered = false;
        caps.hashable = true;
        caps.formattable = true;
        caps.default_constructible = true;
        caps.cloneable = true;
        caps.trivially_copyable = true;
        caps.non_ordered_reason = "'bool' has no ordering ('<' / '>')";
        return caps;
    }
    if (tid == TypeId::Str() || tid == TypeId::Char() || cf.type_table.is_numeric(tid)) {
        caps.equatable = true;
        caps.ordered = true;
        caps.hashable = true;
        caps.formattable = true;
        caps.default_constructible = true;
        caps.cloneable = true;
        caps.trivially_copyable = (tid != TypeId::Str());
        return caps;
    }

    if (!visiting.insert(tid.index).second) {
        caps.equatable = true;
        caps.ordered = false;
        caps.hashable = true;
        caps.formattable = true;
        caps.default_constructible = true;
        caps.cloneable = true;
        caps.trivially_copyable = false;
        return caps;
    }

    struct VisitGuard {
        std::unordered_set<uint32_t>& s;
        uint32_t id;
        ~VisitGuard() { s.erase(id); }
    } guard{visiting, tid.index};

    const TypeDesc& d = cf.type_table.get(tid);
    const std::string tstr = cf.type_table.to_string(tid);

    switch (d.kind) {
        case TypeKind::TypeParam: {
            const bool has_ord = cf.type_table.has_constraint(tid, "Ordered");
            const bool has_eq = has_ord || cf.type_table.has_constraint(tid, "Comparable") || cf.type_table.has_constraint(tid, "Equatable");
            caps.equatable = has_eq;
            caps.ordered = has_ord;
            caps.hashable = true;      // Validated on concrete call/instantiation sites
            caps.formattable = true;   // Validated on concrete call/instantiation sites
            caps.default_constructible = true;
            caps.cloneable = true;     // Validated on concrete call/instantiation sites
            caps.trivially_copyable = false;
            if (!has_eq) caps.non_equatable_reason = std::format("unconstrained type parameter '{}'", d.name);
            if (!has_ord) caps.non_ordered_reason = std::format("type parameter '{}' does not declare ': Ordered'", d.name);
            return caps;
        }
        case TypeKind::Own:
        case TypeKind::Shared:
        case TypeKind::RawPtr:
        case TypeKind::MutPtr:
            caps.equatable = false;
            caps.ordered = false;
            caps.hashable = false;
            caps.formattable = false;
            caps.default_constructible = true;
            caps.cloneable = (d.kind == TypeKind::Shared);
            caps.trivially_copyable = false;
            caps.non_equatable_reason = std::format("pointer/handle '{}' compares identities rather than values", tstr);
            caps.non_ordered_reason = std::format("pointer/handle '{}' cannot be ordered", tstr);
            caps.non_hashable_reason = std::format("pointer/handle '{}' is not hashable", tstr);
            caps.non_formattable_reason = std::format("pointer/handle '{}' cannot be formatted directly", tstr);
            if (!caps.cloneable) {
                caps.non_cloneable_reason = std::format("pointer/handle '{}' is not cloneable", tstr);
            }
            return caps;

        case TypeKind::Borrow:
        case TypeKind::MutBorrow: {
            TypeCapabilities ec = compute_type_capabilities(cf, d.elem_type, visiting);
            caps.equatable = ec.equatable;
            caps.ordered = (d.elem_type == TypeId::Str()) || ec.ordered;
            caps.hashable = ec.hashable;
            caps.formattable = ec.formattable;
            caps.default_constructible = ec.default_constructible;
            caps.cloneable = ec.cloneable;
            caps.trivially_copyable = ec.trivially_copyable;
            caps.non_equatable_reason = ec.non_equatable_reason;
            caps.non_ordered_reason = ec.non_ordered_reason;
            caps.non_hashable_reason = ec.non_hashable_reason;
            caps.non_formattable_reason = ec.non_formattable_reason;
            caps.non_cloneable_reason = ec.non_cloneable_reason;
            return caps;
        }

        case TypeKind::Optional: {
            TypeCapabilities ec = compute_type_capabilities(cf, d.elem_type, visiting);
            caps.equatable = ec.equatable;
            caps.ordered = false;
            caps.hashable = ec.hashable;
            caps.formattable = ec.formattable;
            caps.default_constructible = true;
            caps.cloneable = ec.cloneable;
            caps.trivially_copyable = ec.trivially_copyable;
            caps.non_equatable_reason = ec.non_equatable_reason;
            caps.non_ordered_reason = std::format("optional '{}' cannot be ordered directly without unwrapping ('x or default' or 'by:')", tstr);
            caps.non_hashable_reason = ec.non_hashable_reason;
            caps.non_formattable_reason = ec.non_formattable_reason;
            caps.non_cloneable_reason = ec.non_cloneable_reason;
            return caps;
        }

        case TypeKind::Fallible: {
            TypeCapabilities ec = compute_type_capabilities(cf, d.elem_type, visiting);
            caps.equatable = false;
            caps.ordered = false;
            caps.hashable = false;
            caps.formattable = ec.formattable;
            caps.default_constructible = false;
            caps.cloneable = false;
            caps.trivially_copyable = false;
            caps.non_cloneable_reason = std::format("fallible '{}' is not cloneable; unwrap first", tstr);
            caps.non_equatable_reason = std::format("fallible '{}' cannot be compared directly; handle with 'try' or 'or'", tstr);
            caps.non_ordered_reason = std::format("fallible '{}' cannot be ordered", tstr);
            caps.non_hashable_reason = std::format("fallible '{}' is not hashable", tstr);
            caps.non_formattable_reason = ec.non_formattable_reason;
            return caps;
        }

        case TypeKind::Slice:
        case TypeKind::SeqView:
        case TypeKind::Array: {
            TypeCapabilities ec = compute_type_capabilities(cf, d.elem_type, visiting);
            caps.equatable = ec.equatable;
            caps.ordered = ec.ordered;
            caps.hashable = ec.hashable;
            caps.formattable = ec.formattable;
            caps.default_constructible = (d.kind == TypeKind::Slice) ? true : ec.default_constructible;
            caps.cloneable = ec.cloneable;
            caps.trivially_copyable = (d.kind == TypeKind::Array) && ec.trivially_copyable;
            caps.non_equatable_reason = ec.non_equatable_reason;
            caps.non_ordered_reason = ec.non_ordered_reason;
            caps.non_hashable_reason = ec.non_hashable_reason;
            caps.non_formattable_reason = ec.non_formattable_reason;
            caps.non_cloneable_reason = ec.non_cloneable_reason;
            return caps;
        }

        case TypeKind::Map:
            caps.equatable = false;
            caps.ordered = false;
            caps.hashable = false;
            caps.formattable = true;
            caps.default_constructible = true;
            caps.cloneable = (!d.key_type.is_valid() || compute_type_capabilities(cf, d.key_type, visiting).cloneable) &&
                             (!d.elem_type.is_valid() || compute_type_capabilities(cf, d.elem_type, visiting).cloneable);
            caps.trivially_copyable = false;
            if (!caps.cloneable) {
                caps.non_cloneable_reason = std::format("container '{}' contains a non-cloneable key or value type", tstr);
            }
            caps.non_equatable_reason = std::format("container '{}' does not support structural '=='", tstr);
            caps.non_ordered_reason = std::format("container '{}' does not support '<'", tstr);
            caps.non_hashable_reason = std::format("container '{}' is not hashable", tstr);
            return caps;

        case TypeKind::Tuple: {
            caps.equatable = true;
            caps.ordered = true;
            caps.hashable = true;
            caps.formattable = true;
            caps.default_constructible = true;
            caps.cloneable = true;
            caps.trivially_copyable = true;
            for (std::size_t i = 0; i < d.param_types.size(); ++i) {
                TypeCapabilities ec = compute_type_capabilities(cf, d.param_types[i], visiting);
                if (!ec.equatable && caps.equatable) {
                    caps.equatable = false;
                    caps.non_equatable_reason = std::format("tuple element {} ({}): {}", i, cf.type_table.to_string(d.param_types[i]), ec.non_equatable_reason);
                }
                if (!ec.ordered && caps.ordered) {
                    caps.ordered = false;
                    caps.non_ordered_reason = std::format("tuple element {} ({}): {}", i, cf.type_table.to_string(d.param_types[i]), ec.non_ordered_reason);
                }
                if (!ec.hashable && caps.hashable) {
                    caps.hashable = false;
                    caps.non_hashable_reason = std::format("tuple element {} ({}): {}", i, cf.type_table.to_string(d.param_types[i]), ec.non_hashable_reason);
                }
                if (!ec.formattable && caps.formattable) {
                    caps.formattable = false;
                    caps.non_formattable_reason = ec.non_formattable_reason;
                }
                if (!ec.default_constructible) {
                    caps.default_constructible = false;
                }
                if (!ec.cloneable && caps.cloneable) {
                    caps.cloneable = false;
                    caps.non_cloneable_reason = std::format("tuple element {} ({}): {}", i, cf.type_table.to_string(d.param_types[i]), ec.non_cloneable_reason);
                }
                if (!ec.trivially_copyable) {
                    caps.trivially_copyable = false;
                }
            }
            return caps;
        }

        case TypeKind::Function:
            caps.equatable = false;
            caps.ordered = false;
            caps.hashable = false;
            caps.formattable = false;
            caps.default_constructible = true;
            caps.non_equatable_reason = std::format("function/closure '{}' cannot be compared with '=='", tstr);
            caps.non_ordered_reason = std::format("function/closure '{}' cannot be ordered", tstr);
            caps.non_hashable_reason = std::format("function/closure '{}' is not hashable", tstr);
            caps.non_formattable_reason = std::format("function/closure value '{}' cannot be formatted directly", tstr);
            return caps;

        case TypeKind::Interface:
            caps.equatable = false;
            caps.ordered = false;
            caps.hashable = false;
            caps.formattable = false;
            caps.default_constructible = false;
            caps.non_equatable_reason = std::format("interface '{}' has no concrete equality", tstr);
            caps.non_ordered_reason = std::format("interface '{}' has no ordering", tstr);
            caps.non_hashable_reason = std::format("interface '{}' is not hashable", tstr);
            caps.non_formattable_reason = std::format("interface '{}' is not formattable", tstr);
            return caps;

        case TypeKind::NominalEnum: {
            if (const EnumDecl* en = json_support::find_enum_decl(cf, d.name, d.package_name)) {
                return compute_enum_capabilities(cf, *en, nullptr, visiting);
            }
            caps.equatable = true;
            caps.ordered = true;
            caps.hashable = true;
            caps.formattable = true;
            caps.default_constructible = true;
            caps.cloneable = true;
            caps.trivially_copyable = true;
            return caps;
        }

        case TypeKind::NominalStruct: {
            if (d.name.starts_with("abi.") || d.name.starts_with("abi::")) {
                caps.equatable = false;
                caps.ordered = false;
                caps.hashable = false;
                caps.formattable = false;
                caps.default_constructible = true;
                caps.non_equatable_reason = std::format("internal ABI type '{}' does not support '=='", tstr);
                caps.non_ordered_reason = std::format("internal ABI type '{}' cannot be ordered", tstr);
                caps.non_hashable_reason = std::format("internal ABI type '{}' is not hashable", tstr);
                caps.non_formattable_reason = std::format("internal ABI type '{}' cannot be formatted directly", tstr);
                return caps;
            }
            if (d.name == "auto" || d.name == "unknown") {
                caps.equatable = true;
                caps.ordered = true;
                caps.hashable = true;
                caps.formattable = true;
                caps.default_constructible = true;
                caps.cloneable = true;
                caps.trivially_copyable = true;
                return caps;
            }
            if (cf.interface_defs.contains(d.name)) {
                caps.equatable = false;
                caps.ordered = false;
                caps.hashable = false;
                caps.formattable = false;
                caps.default_constructible = false;
                caps.non_equatable_reason = std::format("interface '{}' has no concrete equality", d.name);
                caps.non_ordered_reason = std::format("interface '{}' has no ordering", d.name);
                caps.non_hashable_reason = std::format("interface '{}' is not hashable", d.name);
                caps.non_formattable_reason = std::format("interface '{}' is not formattable", d.name);
                return caps;
            }
            if (d.name == "Error" || d.name == "cfire::Error") {
                caps.equatable = true;
                caps.ordered = false;
                caps.hashable = false;
                caps.formattable = true;
                caps.default_constructible = true;
                caps.non_ordered_reason = "'Error' is not ordered";
                caps.non_hashable_reason = "'Error' is not hashable";
                return caps;
            }
            if (const EnumDecl* en = json_support::find_enum_decl(cf, d.name, d.package_name)) {
                return compute_enum_capabilities(cf, *en, nullptr, visiting);
            }
            if (const StructDecl* st = json_support::find_struct_decl(cf, d.name, d.package_name)) {
                return compute_struct_capabilities(cf, *st, nullptr, visiting);
            }
            std::string canon = detail::canonical_stdlib_type_name(cf, d.name);
            if (canon == "time.Time" || canon == "time.Duration") {
                caps.equatable = true;
                caps.ordered = true;
                caps.hashable = false;
                caps.formattable = false;
                caps.default_constructible = true;
                caps.cloneable = true;
                caps.trivially_copyable = true;
                caps.non_hashable_reason = std::format("'{}' is not hashable", canon);
                caps.non_formattable_reason = std::format("'{}' cannot be formatted directly", canon);
                return caps;
            }
            if (canon == "fs.FileInfo" || canon == "ipc.PeerCred" || canon == "json.Value") {
                caps.equatable = true;
                caps.ordered = false;
                caps.hashable = false;
                caps.formattable = (canon == "json.Value");
                caps.default_constructible = true;
                caps.cloneable = true;
                caps.trivially_copyable = (canon == "ipc.PeerCred");
                caps.non_ordered_reason = std::format("'{}' is not ordered", canon);
                caps.non_hashable_reason = std::format("'{}' is not hashable", canon);
                if (!caps.formattable) {
                    caps.non_formattable_reason = std::format("'{}' cannot be formatted directly", canon);
                }
                return caps;
            }
            if (detail::is_stdlib_enum_name(canon)) {
                caps.equatable = true;
                caps.ordered = true;
                caps.hashable = false;
                caps.formattable = false;
                caps.default_constructible = true;
                caps.cloneable = true;
                caps.trivially_copyable = true;
                caps.non_hashable_reason = std::format("'{}' is not hashable", canon);
                caps.non_formattable_reason = std::format("'{}' cannot be formatted directly", canon);
                return caps;
            }
            if (detail::is_collection_container_name(canon)) {
                caps.equatable = false;
                caps.ordered = false;
                caps.hashable = false;
                caps.formattable = true;
                caps.default_constructible = true;
                caps.cloneable = true;
                caps.trivially_copyable = false;
                caps.non_equatable_reason = std::format("container '{}' does not support '=='", canon);
                caps.non_ordered_reason = std::format("container '{}' does not support '<'", canon);
                caps.non_hashable_reason = std::format("container '{}' is not hashable", canon);
                return caps;
            }
            // C++ / FFI or opaque handle stdlib struct: allow formatting only if not a handle; unknown fields stay conservative
            caps.equatable = false;
            caps.ordered = false;
            caps.hashable = false;
            caps.formattable = (canon == "json.Value");
            caps.default_constructible = true;
            caps.non_equatable_reason = std::format("type '{}' is not equatable", tstr);
            caps.non_ordered_reason = std::format("type '{}' is not ordered", tstr);
            caps.non_hashable_reason = std::format("type '{}' is not hashable", tstr);
            if (!caps.formattable) {
                caps.non_formattable_reason = std::format("type '{}' cannot be formatted directly", tstr);
            }
            return caps;
        }

        case TypeKind::GenericInst: {
            std::string canon = detail::canonical_stdlib_type_name(cf, d.base_name);
            if ((canon == "collections.MapEntry" || canon == "MapEntry") && d.type_args.size() == 2) {
                TypeCapabilities kc = compute_type_capabilities(cf, d.type_args[0], visiting);
                TypeCapabilities vc = compute_type_capabilities(cf, d.type_args[1], visiting);
                caps.equatable = kc.equatable && vc.equatable;
                caps.ordered = kc.ordered && vc.ordered;
                caps.hashable = kc.hashable && vc.hashable;
                caps.formattable = kc.formattable && vc.formattable;
                caps.default_constructible = kc.default_constructible && vc.default_constructible;
                caps.cloneable = kc.cloneable && vc.cloneable;
                caps.trivially_copyable = kc.trivially_copyable && vc.trivially_copyable;
                if (!caps.equatable) caps.non_equatable_reason = !kc.equatable ? kc.non_equatable_reason : vc.non_equatable_reason;
                if (!caps.ordered) caps.non_ordered_reason = !kc.ordered ? kc.non_ordered_reason : vc.non_ordered_reason;
                if (!caps.hashable) caps.non_hashable_reason = !kc.hashable ? kc.non_hashable_reason : vc.non_hashable_reason;
                if (!caps.formattable) caps.non_formattable_reason = !kc.formattable ? kc.non_formattable_reason : vc.non_formattable_reason;
                return caps;
            }
            if (detail::is_stdlib_enum_name(canon)) {
                caps.equatable = true;
                caps.ordered = true;
                caps.hashable = false;
                caps.formattable = false;
                caps.default_constructible = true;
                caps.non_hashable_reason = std::format("'{}' is not hashable", canon);
                caps.non_formattable_reason = std::format("'{}' cannot be formatted directly", canon);
                return caps;
            }
            if (detail::is_collection_container_name(canon)) {
                caps.equatable = false;
                caps.ordered = false;
                caps.hashable = false;
                caps.formattable = true;
                caps.default_constructible = true;
                caps.cloneable = true;
                caps.trivially_copyable = false;
                caps.non_equatable_reason = std::format("container '{}' does not support '==' directly", tstr);
                caps.non_ordered_reason = std::format("container '{}' does not support '<'", tstr);
                caps.non_hashable_reason = std::format("container '{}' is not hashable", tstr);
                return caps;
            }
            if (const EnumDecl* en = json_support::find_enum_decl(cf, d.base_name, d.package_name)) {
                return compute_enum_capabilities(cf, *en, &d.type_args, visiting);
            }
            if (const StructDecl* st = json_support::find_struct_decl(cf, d.base_name, d.package_name)) {
                return compute_struct_capabilities(cf, *st, &d.type_args, visiting);
            }
            caps.equatable = false;
            caps.ordered = false;
            caps.hashable = false;
            caps.formattable = false;
            caps.default_constructible = true;
            caps.non_equatable_reason = std::format("type '{}' is not equatable", tstr);
            caps.non_ordered_reason = std::format("type '{}' is not ordered", tstr);
            caps.non_hashable_reason = std::format("type '{}' is not hashable", tstr);
            caps.non_formattable_reason = std::format("type '{}' cannot be formatted directly", tstr);
            return caps;
        }

        default:
            return caps;
    }
}

} // namespace cfire::frontend
