#pragma once
// src/ir/layout.hpp — Target ABI Layout Calculator (SysV, Win64, DarwinArm64, Wasm32) & cfire_abi.h Cross-Check

#include "mir.hpp"
#include "../../runtime/cfire_abi.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cfire::ir {

[[nodiscard]] inline auto resolve_alias_target_name(
    const frontend::CheckedFile* cf,
    std::string_view name
) -> std::string {
    std::string cur(name);
    if (!cf) return cur;
    std::unordered_set<std::string> visited;
    for (int depth = 0; depth < 16; ++depth) {
        if (!visited.insert(cur).second) break;
        const frontend::TypeAliasDecl* found = nullptr;
        if (auto it = cf->type_aliases.find(cur); it != cf->type_aliases.end()) {
            found = &it->second;
        } else {
            std::string stripped = frontend::CheckedFile::strip_pkg_mangle(cur);
            if (auto it2 = cf->type_aliases.find(stripped); it2 != cf->type_aliases.end()) {
                found = &it2->second;
            } else {
                std::string pkg = frontend::CheckedFile::extract_mangled_pkg(cur);
                if (!pkg.empty()) {
                    if (auto pos = pkg.rfind('_'); pos != std::string::npos) {
                        std::string leaf_pkg = pkg.substr(pos + 1);
                        if (auto it3 = cf->type_aliases.find(leaf_pkg + "." + stripped); it3 != cf->type_aliases.end()) {
                            found = &it3->second;
                        }
                    }
                }
            }
        }
        if (!found || found->target.name.empty()) break;
        cur = found->target.name;
    }
    return cur;
}

namespace layout_detail {

struct AbiMetrics {
    std::size_t ptr_size = 8;
    std::size_t ptr_align = 8;
    std::size_t i64_align = 8;
    std::size_t f64_align = 8;
    std::size_t max_align = 16;
};

[[nodiscard]] constexpr auto abi_metrics(MirTargetAbi abi) noexcept -> AbiMetrics {
    switch (abi) {
        case MirTargetAbi::SysV:
            return AbiMetrics{8, 8, 8, 8, 16};
        case MirTargetAbi::Win64:
            return AbiMetrics{8, 8, 8, 8, 8};
        case MirTargetAbi::DarwinArm64:
            return AbiMetrics{8, 8, 8, 8, 8};
        case MirTargetAbi::Wasm32:
            return AbiMetrics{4, 4, 8, 8, 8};
    }
    return AbiMetrics{8, 8, 8, 8, 16};
}

[[nodiscard]] constexpr auto align_up(std::size_t val, std::size_t align) noexcept -> std::size_t {
    if (align <= 1) return val;
    return ((val + align - 1) / align) * align;
}

struct FieldSpec {
    std::size_t size = 0;
    std::size_t align = 1;
};

template <std::size_t N>
struct CStructLayoutResult {
    std::size_t size = 0;
    std::size_t align = 1;
    std::array<std::size_t, N> offsets{};
};

template <std::size_t N>
[[nodiscard]] constexpr auto compute_c_struct_layout(const std::array<FieldSpec, N>& fields) noexcept
    -> CStructLayoutResult<N> {
    CStructLayoutResult<N> res{};
    if constexpr (N == 0) {
        res.size = 1;
        res.align = 1;
        return res;
    }
    std::size_t off = 0;
    std::size_t max_a = 1;
    for (std::size_t i = 0; i < N; ++i) {
        std::size_t fa = fields[i].align == 0 ? 1 : fields[i].align;
        off = align_up(off, fa);
        res.offsets[i] = off;
        off += fields[i].size;
        if (fa > max_a) max_a = fa;
    }
    res.align = max_a;
    res.size = align_up(off == 0 ? 1 : off, max_a);
    return res;
}

// Compile-time cross-check between the constexpr C struct layout model and actual `runtime/cfire_abi.h` PODs
// on the host compiler ABI.
constexpr AbiMetrics kHostAbi = abi_metrics(
#if defined(__EMSCRIPTEN__) || defined(__wasm32__)
    MirTargetAbi::Wasm32
#elif defined(_WIN32)
    MirTargetAbi::Win64
#elif defined(__APPLE__) && (defined(__arm64__) || defined(__aarch64__))
    MirTargetAbi::DarwinArm64
#else
    MirTargetAbi::SysV
#endif
);

constexpr auto kStrViewLayout = compute_c_struct_layout<2>({{{kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}}});
static_assert(kStrViewLayout.size == sizeof(cfire_str_view), "MIR layout mismatch vs sizeof(cfire_str_view)");
static_assert(kStrViewLayout.align == alignof(cfire_str_view), "MIR align mismatch vs alignof(cfire_str_view)");
static_assert(kStrViewLayout.offsets[0] == offsetof(cfire_str_view, ptr));
static_assert(kStrViewLayout.offsets[1] == offsetof(cfire_str_view, len));

constexpr auto kOwnedStrLayout = compute_c_struct_layout<3>({{{kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}}});
static_assert(kOwnedStrLayout.size == sizeof(cfire_owned_str), "MIR layout mismatch vs sizeof(cfire_owned_str)");
static_assert(kOwnedStrLayout.align == alignof(cfire_owned_str), "MIR align mismatch vs alignof(cfire_owned_str)");
static_assert(kOwnedStrLayout.offsets[2] == offsetof(cfire_owned_str, cap));

constexpr auto kBytesViewLayout = compute_c_struct_layout<2>({{{kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}}});
static_assert(kBytesViewLayout.size == sizeof(cfire_bytes_view));
static_assert(kBytesViewLayout.align == alignof(cfire_bytes_view));

constexpr auto kOwnedBytesLayout = compute_c_struct_layout<3>({{{kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}}});
static_assert(kOwnedBytesLayout.size == sizeof(cfire_owned_bytes));
static_assert(kOwnedBytesLayout.align == alignof(cfire_owned_bytes));

constexpr auto kSliceLayout = compute_c_struct_layout<2>({{{kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}}});
static_assert(kSliceLayout.size == sizeof(cfire_slice));
static_assert(kSliceLayout.align == alignof(cfire_slice));

constexpr auto kOwnedVecLayout = compute_c_struct_layout<3>({{{kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}, {kHostAbi.ptr_size, kHostAbi.ptr_align}}});
static_assert(kOwnedVecLayout.size == sizeof(cfire_owned_vec));
static_assert(kOwnedVecLayout.align == alignof(cfire_owned_vec));

constexpr auto kKvViewLayout = compute_c_struct_layout<2>({{{kStrViewLayout.size, kStrViewLayout.align}, {kStrViewLayout.size, kStrViewLayout.align}}});
static_assert(kKvViewLayout.size == sizeof(cfire_kv_view));
static_assert(kKvViewLayout.align == alignof(cfire_kv_view));

constexpr auto kKvOwnedLayout = compute_c_struct_layout<2>({{{kOwnedStrLayout.size, kOwnedStrLayout.align}, {kOwnedStrLayout.size, kOwnedStrLayout.align}}});
static_assert(kKvOwnedLayout.size == sizeof(cfire_kv_owned));
static_assert(kKvOwnedLayout.align == alignof(cfire_kv_owned));

constexpr auto kHandleLayout = FieldSpec{kHostAbi.ptr_size, kHostAbi.ptr_align};
static_assert(kHandleLayout.size == sizeof(cfire_handle_t));
static_assert(kHandleLayout.align == alignof(cfire_handle_t));

constexpr auto kErrorLayout = compute_c_struct_layout<4>({{
    {4, 4},
    {4, 4},
    {kOwnedStrLayout.size, kOwnedStrLayout.align},
    {kHostAbi.ptr_size, kHostAbi.ptr_align},
}});
static_assert(kErrorLayout.size == sizeof(cfire_error), "MIR layout mismatch vs sizeof(cfire_error)");
static_assert(kErrorLayout.align == alignof(cfire_error), "MIR align mismatch vs alignof(cfire_error)");
static_assert(kErrorLayout.offsets[2] == offsetof(cfire_error, message));
static_assert(kErrorLayout.offsets[3] == offsetof(cfire_error, trace));

constexpr auto kClosureLayout = compute_c_struct_layout<3>({{
    {kHostAbi.ptr_size, kHostAbi.ptr_align},
    {kHostAbi.ptr_size, kHostAbi.ptr_align},
    {kHostAbi.ptr_size, kHostAbi.ptr_align},
}});
static_assert(kClosureLayout.size == sizeof(cfire_closure_void));
static_assert(kClosureLayout.align == alignof(cfire_closure_void));

constexpr auto kFmtSpecLayout = compute_c_struct_layout<9>({{
    {1, 1}, {1, 1}, {1, 1}, {1, 1},
    {1, 1}, {1, 1}, {2, 2},
    {4, 4}, {4, 4},
}});
static_assert(kFmtSpecLayout.size == sizeof(cfire_fmt_spec));
static_assert(kFmtSpecLayout.align == alignof(cfire_fmt_spec));
static_assert(kFmtSpecLayout.offsets[7] == offsetof(cfire_fmt_spec, width));
static_assert(kFmtSpecLayout.offsets[8] == offsetof(cfire_fmt_spec, prec));

class LayoutComputer {
public:
    LayoutComputer(MirProgram& mir, MirTargetAbi abi) : mir_(mir), abi_(abi), m_(abi_metrics(abi)) {}

    void run() {
        mir_.target_abi = abi_;
        mir_.layouts.clear();
        by_type_id_.clear();

        if (!mir_.cf_types) return;

        // Index structs & enums by symbol & short/qualified name
        for (std::size_t i = 0; i < mir_.structs.size(); ++i) {
            const auto& sm = mir_.structs[i];
            if (sm.is_generic_template) continue;
            std::string sym_s(mir_.sym_name(sm.struct_sym));
            struct_by_name_[sym_s] = i;
            if (!sm.name.empty() && !struct_by_name_.contains(sm.name)) {
                struct_by_name_[sm.name] = i;
            }
            if (!sm.package_name.empty()) {
                struct_by_name_[sm.package_name + "." + sm.name] = i;
            }
        }
        for (std::size_t i = 0; i < mir_.enums.size(); ++i) {
            const auto& em = mir_.enums[i];
            if (em.is_generic_template) continue;
            std::string sym_s(mir_.sym_name(em.enum_sym));
            enum_by_name_[sym_s] = i;
            if (!em.name.empty() && !enum_by_name_.contains(em.name)) {
                enum_by_name_[em.name] = i;
            }
            if (!em.package_name.empty()) {
                enum_by_name_[em.package_name + "." + em.name] = i;
            }
        }
        for (const auto& inst : mir_.mono_instances) {
            if (!inst.is_fn) {
                std::string orig_s(mir_.sym_name(inst.origin_sym));
                std::string key = make_mono_key(orig_s, inst.type_args);
                if (auto it = struct_by_name_.find(std::string(mir_.sym_name(inst.instance_sym))); it != struct_by_name_.end()) {
                    mono_struct_by_key_[key] = it->second;
                }
                if (auto it = enum_by_name_.find(std::string(mir_.sym_name(inst.instance_sym))); it != enum_by_name_.end()) {
                    mono_enum_by_key_[key] = it->second;
                }
            }
        }

        // Core primitive & ABI types are always computed first
        (void)ensure_layout(frontend::TypeId::Void());
        (void)ensure_layout(frontend::TypeId::Bool());
        (void)ensure_layout(frontend::TypeId::Int8());
        (void)ensure_layout(frontend::TypeId::Int16());
        (void)ensure_layout(frontend::TypeId::Int32());
        (void)ensure_layout(frontend::TypeId::Int64());
        (void)ensure_layout(frontend::TypeId::Uint8());
        (void)ensure_layout(frontend::TypeId::Uint16());
        (void)ensure_layout(frontend::TypeId::Uint32());
        (void)ensure_layout(frontend::TypeId::Uint64());
        (void)ensure_layout(frontend::TypeId::Isize());
        (void)ensure_layout(frontend::TypeId::Usize());
        (void)ensure_layout(frontend::TypeId::Float32());
        (void)ensure_layout(frontend::TypeId::Float64());
        (void)ensure_layout(frontend::TypeId::Str());
        (void)ensure_layout(frontend::TypeId::Char());
        (void)ensure_layout(frontend::TypeId::Error());

        for (const auto& gv : mir_.globals) {
            (void)ensure_layout(gv.type);
        }
        for (const auto& sm : mir_.structs) {
            if (sm.is_generic_template) continue;
            for (const auto& f : sm.fields) (void)ensure_layout(f.type);
        }
        for (const auto& em : mir_.enums) {
            if (em.is_generic_template) continue;
            for (const auto& v : em.variants) {
                for (frontend::TypeId pt : v.payload_types) (void)ensure_layout(pt);
            }
        }
        for (const auto& ce : mir_.closure_envs) {
            for (const auto& f : ce.fields) (void)ensure_layout(f.type);
        }
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template) continue;
            (void)ensure_layout(fn.return_type);
            for (const auto& l : fn.locals) {
                (void)ensure_layout(l.type);
            }
        }
    }

    [[nodiscard]] auto ensure_layout(frontend::TypeId tid) -> MirTypeLayout {
        if (!tid.is_valid() || tid.is_unknown() || !mir_.cf_types) {
            return MirTypeLayout{tid, 0, 1, 0, {}, false, false};
        }
        if (auto it = by_type_id_.find(tid.index); it != by_type_id_.end()) {
            return mir_.layouts[it->second];
        }
        if (!active_stack_.insert(tid.index).second) {
            // Recursive type cycle guard (only valid through indirection, treat fallback as pointer-sized)
            return MirTypeLayout{tid, m_.ptr_size, m_.ptr_align, m_.ptr_size, {}, false, false};
        }

        MirTypeLayout out = compute_for_type(tid);
        active_stack_.erase(tid.index);

        if (auto it = by_type_id_.find(tid.index); it != by_type_id_.end()) {
            return mir_.layouts[it->second];
        }
        std::size_t idx = mir_.layouts.size();
        by_type_id_[tid.index] = idx;
        mir_.layouts.push_back(out);
        return out;
    }

private:
    MirProgram& mir_;
    MirTargetAbi abi_;
    AbiMetrics m_;
    std::unordered_map<std::uint32_t, std::size_t> by_type_id_{};
    std::unordered_set<std::uint32_t> active_stack_{};
    std::unordered_map<std::string, std::size_t> struct_by_name_{};
    std::unordered_map<std::string, std::size_t> enum_by_name_{};
    std::unordered_map<std::string, std::size_t> mono_struct_by_key_{};
    std::unordered_map<std::string, std::size_t> mono_enum_by_key_{};

    [[nodiscard]] static auto make_mono_key(std::string_view base, const std::vector<frontend::TypeId>& args) -> std::string {
        std::string k(base);
        for (frontend::TypeId a : args) {
            k.push_back('#');
            k += std::to_string(a.index);
        }
        return k;
    }

    [[nodiscard]] auto compute_c_fields(const std::vector<frontend::TypeId>& field_types, MirTypeLayout& out) -> bool {
        if (field_types.empty()) {
            out.size = 1;
            out.align = 1;
            out.stride = 1;
            return false;
        }
        std::size_t off = 0;
        std::size_t max_a = 1;
        bool any_drop = false;
        out.field_offsets.reserve(field_types.size());
        for (frontend::TypeId ft : field_types) {
            MirTypeLayout fl = ensure_layout(ft);
            std::size_t fa = std::max<std::size_t>(1, fl.align);
            std::size_t fs = std::max<std::size_t>(1, fl.size);
            off = align_up(off, fa);
            out.field_offsets.push_back(off);
            off += fs;
            if (fa > max_a) max_a = fa;
            if (fl.needs_drop) any_drop = true;
        }
        out.align = max_a;
        out.size = align_up(off == 0 ? 1 : off, max_a);
        out.stride = out.size;
        return any_drop;
    }

    [[nodiscard]] auto compute_abi_named_layout(std::string_view name, MirTypeLayout& out) -> bool {
        std::string_view s = name;
        if (s.starts_with("abi.")) s.remove_prefix(4);
        else if (s.starts_with("abi::")) s.remove_prefix(5);
        else return false;

        out.is_abi_type = true;
        if (s == "StrView" || s == "BytesView" || s == "Slice") {
            out.size = 2 * m_.ptr_size;
            out.align = m_.ptr_align;
            out.stride = out.size;
            out.field_offsets = {0, m_.ptr_size};
            return true;
        }
        if (s == "OwnedStr" || s == "OwnedBytes" || s == "OwnedVec" || s == "StrViews") {
            out.size = 3 * m_.ptr_size;
            out.align = m_.ptr_align;
            out.stride = out.size;
            out.field_offsets = {0, m_.ptr_size, 2 * m_.ptr_size};
            out.needs_drop = true;
            return true;
        }
        if (s == "KvView") {
            out.size = 4 * m_.ptr_size;
            out.align = m_.ptr_align;
            out.stride = out.size;
            out.field_offsets = {0, 2 * m_.ptr_size};
            return true;
        }
        if (s == "KvOwned") {
            out.size = 6 * m_.ptr_size;
            out.align = m_.ptr_align;
            out.stride = out.size;
            out.field_offsets = {0, 3 * m_.ptr_size};
            out.needs_drop = true;
            return true;
        }
        if (s == "Error") {
            std::size_t off2 = 8;
            std::size_t off3 = 8 + 3 * m_.ptr_size;
            out.size = 8 + 4 * m_.ptr_size;
            out.align = m_.ptr_align;
            out.stride = out.size;
            out.field_offsets = {0, 4, off2, off3};
            out.needs_drop = true;
            return true;
        }
        if (s == "Status" || s == "StatusT") {
            out.size = 4;
            out.align = 4;
            out.stride = 4;
            return true;
        }
        if (s == "FmtSpec") {
            out.size = 16;
            out.align = 4;
            out.stride = 16;
            return true;
        }
        // Opaque abi.Handle and typed handles (TcpConn, SqliteDb, ...) / ptrs
        out.size = m_.ptr_size;
        out.align = m_.ptr_align;
        out.stride = m_.ptr_size;
        return true;
    }

    [[nodiscard]] auto find_struct_meta(std::string_view n, const std::vector<frontend::TypeId>& args) const -> const MirStructMeta* {
        if (!args.empty()) {
            std::string key = make_mono_key(n, args);
            if (auto it = mono_struct_by_key_.find(key); it != mono_struct_by_key_.end()) {
                return &mir_.structs[it->second];
            }
            if (auto dot = n.rfind('.'); dot != std::string_view::npos) {
                key = make_mono_key(n.substr(dot + 1), args);
                if (auto it2 = mono_struct_by_key_.find(key); it2 != mono_struct_by_key_.end()) {
                    return &mir_.structs[it2->second];
                }
            }
        }
        if (auto it = struct_by_name_.find(std::string(n)); it != struct_by_name_.end()) {
            return &mir_.structs[it->second];
        }
        if (!n.starts_with("cfire_pkg_") && n.find('.') == std::string_view::npos) {
            std::string stripped = frontend::CheckedFile::strip_pkg_mangle(n);
            if (auto it = struct_by_name_.find(stripped); it != struct_by_name_.end()) {
                return &mir_.structs[it->second];
            }
        }
        std::string resolved = resolve_alias_target_name(mir_.cf_types, n);
        if (resolved != n) {
            if (auto it = struct_by_name_.find(resolved); it != struct_by_name_.end()) {
                return &mir_.structs[it->second];
            }
            if (!resolved.starts_with("cfire_pkg_") && resolved.find('.') == std::string_view::npos) {
                std::string rstrip = frontend::CheckedFile::strip_pkg_mangle(resolved);
                if (auto it = struct_by_name_.find(rstrip); it != struct_by_name_.end()) {
                    return &mir_.structs[it->second];
                }
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto find_enum_meta(std::string_view n, const std::vector<frontend::TypeId>& args) const -> const MirEnumMeta* {
        if (!args.empty()) {
            std::string key = make_mono_key(n, args);
            if (auto it = mono_enum_by_key_.find(key); it != mono_enum_by_key_.end()) {
                return &mir_.enums[it->second];
            }
            if (auto dot = n.rfind('.'); dot != std::string_view::npos) {
                key = make_mono_key(n.substr(dot + 1), args);
                if (auto it2 = mono_enum_by_key_.find(key); it2 != mono_enum_by_key_.end()) {
                    return &mir_.enums[it2->second];
                }
            }
        }
        if (auto it = enum_by_name_.find(std::string(n)); it != enum_by_name_.end()) {
            return &mir_.enums[it->second];
        }
        if (!n.starts_with("cfire_pkg_") && n.find('.') == std::string_view::npos) {
            std::string stripped = frontend::CheckedFile::strip_pkg_mangle(n);
            if (auto it = enum_by_name_.find(stripped); it != enum_by_name_.end()) {
                return &mir_.enums[it->second];
            }
        }
        std::string resolved = resolve_alias_target_name(mir_.cf_types, n);
        if (resolved != n) {
            if (auto it = enum_by_name_.find(resolved); it != enum_by_name_.end()) {
                return &mir_.enums[it->second];
            }
            if (!resolved.starts_with("cfire_pkg_") && resolved.find('.') == std::string_view::npos) {
                std::string rstrip = frontend::CheckedFile::strip_pkg_mangle(resolved);
                if (auto it = enum_by_name_.find(rstrip); it != enum_by_name_.end()) {
                    return &mir_.enums[it->second];
                }
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto compute_enum_layout(const MirEnumMeta& em, MirTypeLayout& out) -> bool {
        if (!em.is_tagged_union) {
            out.size = 4;
            out.align = 4;
            out.stride = 4;
            out.field_offsets = {0};
            return false;
        }
        std::size_t union_size = 1;
        std::size_t union_align = 1;
        bool any_drop = false;
        for (const auto& v : em.variants) {
            if (v.payload_types.empty()) continue;
            MirTypeLayout vlay;
            if (compute_c_fields(v.payload_types, vlay)) any_drop = true;
            if (vlay.size > union_size) union_size = vlay.size;
            if (vlay.align > union_align) union_align = vlay.align;
        }
        // struct { int32_t tag; union { ... } payload; };
        std::size_t pay_off = align_up(4, union_align);
        std::size_t total_align = std::max<std::size_t>(4, union_align);
        out.align = total_align;
        out.size = align_up(pay_off + union_size, total_align);
        out.stride = out.size;
        out.field_offsets = {0, pay_off};
        return any_drop;
    }

    [[nodiscard]] auto compute_for_type(frontend::TypeId tid) -> MirTypeLayout {
        const auto& td = mir_.cf_types->type_table.get(tid);
        MirTypeLayout out;
        out.type = tid;
        switch (td.kind) {
            case frontend::TypeKind::Void:
            case frontend::TypeKind::Never:
            case frontend::TypeKind::Unknown:
                out.size = 0;
                out.align = 1;
                out.stride = 0;
                return out;
            case frontend::TypeKind::Bool:
            case frontend::TypeKind::Int8:
            case frontend::TypeKind::Uint8:
            case frontend::TypeKind::Byte:
                out.size = 1;
                out.align = 1;
                out.stride = 1;
                return out;
            case frontend::TypeKind::Int16:
            case frontend::TypeKind::Uint16:
                out.size = 2;
                out.align = 2;
                out.stride = 2;
                return out;
            case frontend::TypeKind::Int32:
            case frontend::TypeKind::Uint32:
            case frontend::TypeKind::Float32:
            case frontend::TypeKind::Char:
                out.size = 4;
                out.align = 4;
                out.stride = 4;
                return out;
            case frontend::TypeKind::Int64:
            case frontend::TypeKind::Uint64:
                out.size = 8;
                out.align = m_.i64_align;
                out.stride = 8;
                return out;
            case frontend::TypeKind::Float64:
                out.size = 8;
                out.align = m_.f64_align;
                out.stride = 8;
                return out;
            case frontend::TypeKind::Isize:
            case frontend::TypeKind::Usize:
            case frontend::TypeKind::RawPtr:
            case frontend::TypeKind::MutPtr:
            case frontend::TypeKind::MutBorrow:
                out.size = m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = m_.ptr_size;
                return out;
            case frontend::TypeKind::Borrow: {
                if (td.elem_type == frontend::TypeId::Str()) {
                    out.size = 2 * m_.ptr_size;
                    out.align = m_.ptr_align;
                    out.stride = out.size;
                    out.field_offsets = {0, m_.ptr_size};
                    return out;
                }
                if (td.elem_type.is_valid() && mir_.cf_types->type_table.get(td.elem_type).kind == frontend::TypeKind::Slice) {
                    out.size = 3 * m_.ptr_size;
                    out.align = m_.ptr_align;
                    out.stride = out.size;
                    out.field_offsets = {0, m_.ptr_size, 2 * m_.ptr_size};
                    return out;
                }
                out.size = m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = m_.ptr_size;
                return out;
            }
            case frontend::TypeKind::Str: {
                // Represented uniformly as cfire_owned_str (cap == 0 => non-owning/static view sentinel)
                out.size = 3 * m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = out.size;
                out.field_offsets = {0, m_.ptr_size, 2 * m_.ptr_size};
                out.needs_drop = true;
                out.is_abi_type = true;
                return out;
            }
            case frontend::TypeKind::SeqView: {
                if (td.elem_type.is_valid()) (void)ensure_layout(td.elem_type);
                out.size = 3 * m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = out.size;
                out.field_offsets = {0, m_.ptr_size, 2 * m_.ptr_size};
                out.needs_drop = true;
                out.is_abi_type = true;
                return out;
            }
            case frontend::TypeKind::Slice: {
                if (td.elem_type.is_valid()) (void)ensure_layout(td.elem_type);
                out.size = 3 * m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = out.size;
                out.field_offsets = {0, m_.ptr_size, 2 * m_.ptr_size};
                out.needs_drop = true;
                out.is_abi_type = true;
                return out;
            }
            case frontend::TypeKind::Array: {
                MirTypeLayout el = ensure_layout(td.elem_type);
                std::size_t es = std::max<std::size_t>(1, el.stride);
                out.align = std::max<std::size_t>(1, el.align);
                out.size = std::max<std::size_t>(1, td.array_len * es);
                out.stride = align_up(out.size, out.align);
                out.size = out.stride;
                out.needs_drop = (td.array_len > 0) && el.needs_drop;
                return out;
            }
            case frontend::TypeKind::Tuple: {
                out.needs_drop = compute_c_fields(td.param_types, out);
                return out;
            }
            case frontend::TypeKind::Optional: {
                // struct { uint8_t has_val; T value; };
                MirTypeLayout inner = ensure_layout(td.elem_type);
                std::size_t ia = std::max<std::size_t>(1, inner.align);
                std::size_t is = std::max<std::size_t>(1, inner.size);
                std::size_t val_off = align_up(1, ia);
                out.align = ia;
                out.size = align_up(val_off + is, ia);
                out.stride = out.size;
                out.field_offsets = {0, val_off};
                out.needs_drop = inner.needs_drop;
                return out;
            }
            case frontend::TypeKind::Fallible: {
                // struct { uint8_t is_ok; union { T ok; cfire_error err; } data; };
                MirTypeLayout err_l = ensure_layout(frontend::TypeId::Error());
                MirTypeLayout ok_l = (td.elem_type.is_valid() && !td.elem_type.is_void())
                    ? ensure_layout(td.elem_type)
                    : MirTypeLayout{frontend::TypeId::Void(), 1, 1, 1, {}, false, false};
                std::size_t u_align = std::max<std::size_t>(err_l.align, std::max<std::size_t>(1, ok_l.align));
                std::size_t u_size = std::max<std::size_t>(err_l.size, std::max<std::size_t>(1, ok_l.size));
                std::size_t data_off = align_up(1, u_align);
                out.align = u_align;
                out.size = align_up(data_off + u_size, u_align);
                out.stride = out.size;
                out.field_offsets = {0, data_off};
                out.needs_drop = true; // err payload or ok payload may need drop
                return out;
            }
            case frontend::TypeKind::Error: {
                out.size = 8 + 4 * m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = out.size;
                out.field_offsets = {0, 4, 8, 8 + 3 * m_.ptr_size};
                out.needs_drop = true;
                out.is_abi_type = true;
                return out;
            }
            case frontend::TypeKind::Function: {
                // struct cfire_closure_void { void* fn; void* ctx; void (*drop)(void*); }
                out.size = 3 * m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = out.size;
                out.field_offsets = {0, m_.ptr_size, 2 * m_.ptr_size};
                out.needs_drop = true;
                out.is_abi_type = true;
                return out;
            }
            case frontend::TypeKind::Own:
            case frontend::TypeKind::Shared: {
                if (td.elem_type.is_valid()) (void)ensure_layout(td.elem_type);
                out.size = m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = m_.ptr_size;
                out.needs_drop = true;
                return out;
            }
            case frontend::TypeKind::Map: {
                if (td.key_type.is_valid()) (void)ensure_layout(td.key_type);
                if (td.elem_type.is_valid()) (void)ensure_layout(td.elem_type);
                out.size = m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = m_.ptr_size;
                out.needs_drop = true;
                return out;
            }
            case frontend::TypeKind::NominalStruct:
            case frontend::TypeKind::NominalEnum:
            case frontend::TypeKind::GenericInst: {
                std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (td.name == "Error") {
                    out.size = 8 + 4 * m_.ptr_size;
                    out.align = m_.ptr_align;
                    out.stride = out.size;
                    out.field_offsets = {0, 4, 8, 8 + 3 * m_.ptr_size};
                    out.needs_drop = true;
                    out.is_abi_type = true;
                    return out;
                }
                if (td.name == "sqlite.Conn" || td.name == "sqlite::Conn" || td.name == "cfire::sqlite::Conn" ||
                    td.name == "json.Value" || td.name == "json::Value" || td.name == "cfire::json::Value") {
                    out.size = m_.ptr_size;
                    out.align = m_.ptr_align;
                    out.stride = m_.ptr_size;
                    out.needs_drop = true;
                    out.is_abi_type = true;
                    return out;
                }
                {
                    auto is_sync_or_task = [](std::string_view s) {
                        return s == "sync.Channel" || s == "sync::Channel" || s == "cfire::sync::Channel" ||
                               s == "sync.Mutex" || s == "sync::Mutex" || s == "cfire::sync::Mutex" || s == "sync.MutexT" ||
                               s == "sync.MutexGuard" || s == "sync::MutexGuard" || s == "cfire::sync::MutexGuard" ||
                               s == "sync.Atomic" || s == "sync::Atomic" || s == "cfire::sync::Atomic" ||
                               s == "async.Task" || s == "async::Task" || s == "cfire::async::Task";
                    };
                    auto bpos = std::string_view(td.name).find('[');
                    std::string_view fn_head = bpos != std::string_view::npos ? std::string_view(td.name).substr(0, bpos) : std::string_view(td.name);
                    if (is_sync_or_task(qname) || is_sync_or_task(fn_head)) {
                        for (frontend::TypeId ta : td.type_args) {
                            if (ta.is_valid() && !ta.is_void() && !ta.is_unknown() &&
                                !mir_.cf_types->type_table.contains_type_param(ta)) {
                                (void)ensure_layout(ta);
                            }
                        }
                        out.size = m_.ptr_size;
                        out.align = m_.ptr_align;
                        out.stride = m_.ptr_size;
                        out.needs_drop = true;
                        out.is_abi_type = true;
                        return out;
                    }
                    auto is_collections_alias_ns = [&](std::string_view ns) -> bool {
                        if (ns == "collections" || ns == "cfire::collections") return true;
                        if (mir_.cf_types) {
                            if (auto it = mir_.cf_types->core_aliases.find(std::string(ns));
                                it != mir_.cf_types->core_aliases.end() && it->second == "collections") {
                                return true;
                            }
                        }
                        return false;
                    };
                    auto canonical_col_leaf = [&](std::string_view s) -> std::string_view {
                        if (auto bp = s.find('['); bp != std::string_view::npos) s = s.substr(0, bp);
                        if (auto dc = s.rfind("::"); dc != std::string_view::npos) {
                            return is_collections_alias_ns(s.substr(0, dc)) ? s.substr(dc + 2) : std::string_view{};
                        }
                        if (auto dot = s.find('.'); dot != std::string_view::npos) {
                            return is_collections_alias_ns(s.substr(0, dot)) ? s.substr(dot + 1) : std::string_view{};
                        }
                        return {};
                    };
                    auto is_col_container = [&](std::string_view s) {
                        std::string_view lf = canonical_col_leaf(s);
                        return lf == "Set" || lf == "Map" || lf == "SortedSet" || lf == "SortedMap" ||
                               lf == "PriorityQueue" || lf == "MinQueue" || lf == "Deque";
                    };
                    if (td.name == "any" || qname == "any" ||
                        qname == "sync.Context" || qname == "sync::Context" ||
                        qname == "context.Context" || qname == "context::Context") {
                        out.size = m_.ptr_size;
                        out.align = m_.ptr_align;
                        out.stride = m_.ptr_size;
                        out.needs_drop = false;
                        out.is_abi_type = true;
                        return out;
                    }
                    if (td.name == "path" || qname == "path" || qname == "fs.Path" || qname == "fs::Path") {
                        out.size = 3 * m_.ptr_size;
                        out.align = m_.ptr_align;
                        out.stride = out.size;
                        out.field_offsets = {0, m_.ptr_size, 2 * m_.ptr_size};
                        out.needs_drop = true;
                        out.is_abi_type = true;
                        return out;
                    }
                    if (is_col_container(qname) || is_col_container(fn_head)) {
                        for (frontend::TypeId ta : td.type_args) {
                            if (ta.is_valid() && !ta.is_void() && !ta.is_unknown() &&
                                !mir_.cf_types->type_table.contains_type_param(ta)) {
                                (void)ensure_layout(ta);
                            }
                        }
                        out.size = m_.ptr_size;
                        out.align = m_.ptr_align;
                        out.stride = m_.ptr_size;
                        out.needs_drop = true;
                        out.is_abi_type = true;
                        return out;
                    }
                    std::string_view lf_q = canonical_col_leaf(qname);
                    std::string_view lf_h = canonical_col_leaf(fn_head);
                    if ((qname == "MapEntry" || lf_q == "MapEntry" || fn_head == "MapEntry" || lf_h == "MapEntry") &&
                        td.type_args.size() >= 2) {
                        out.needs_drop = compute_c_fields({td.type_args[0], td.type_args[1]}, out);
                        return out;
                    }

                    auto canonical_http_ws = [&](std::string_view raw, std::string& ns_out, std::string_view& leaf_out) -> bool {
                        if (auto bp = raw.find('['); bp != std::string_view::npos) raw = raw.substr(0, bp);
                        std::string_view ns;
                        if (auto dc = raw.rfind("::"); dc != std::string_view::npos) {
                            ns = raw.substr(0, dc);
                            leaf_out = raw.substr(dc + 2);
                        } else if (auto dot = raw.find('.'); dot != std::string_view::npos) {
                            ns = raw.substr(0, dot);
                            leaf_out = raw.substr(dot + 1);
                        } else {
                            return false;
                        }
                        if (ns == "http" || ns == "cfire::http") { ns_out = "http"; return true; }
                        if (ns == "websocket" || ns == "cfire::websocket") { ns_out = "websocket"; return true; }
                        if (ns == "webui" || ns == "cfire::webui") { ns_out = "webui"; return true; }
                        if (ns == "ai" || ns == "cfire::ai") { ns_out = "ai"; return true; }
                        if (ns == "tako" || ns == "cfire::tako" || ns == "cfire::core::tako") { ns_out = "tako"; return true; }
                        if (mir_.cf_types) {
                            if (auto it = mir_.cf_types->core_aliases.find(std::string(ns));
                                it != mir_.cf_types->core_aliases.end() &&
                                (it->second == "http" || it->second == "websocket" || it->second == "webui" || it->second == "ai" || it->second == "tako")) {
                                ns_out = it->second;
                                return true;
                            }
                        }
                        return false;
                    };
                    std::string hns;
                    std::string_view hleaf;
                    if (canonical_http_ws(qname, hns, hleaf) || canonical_http_ws(fn_head, hns, hleaf)) {
                        using frontend::TypeId;
                        if ((hns == "http" && (hleaf == "Router" || hleaf == "HttpServer" || hleaf == "Server")) ||
                            (hns == "websocket" && (hleaf == "Conn" || hleaf == "WebSocket" || hleaf == "Server")) ||
                            (hns == "webui" && hleaf == "App") ||
                            (hns == "ai" && (hleaf == "Client" || hleaf == "Agent" || hleaf == "McpServer"))) {
                            out.size = m_.ptr_size;
                            out.align = m_.ptr_align;
                            out.stride = m_.ptr_size;
                            out.needs_drop = true;
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "Provider") {
                            out.size = 4;
                            out.align = 4;
                            out.stride = 4;
                            out.needs_drop = false;
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "Attachment") {
                            TypeId sb = mir_.cf_types->type_table.make_slice(TypeId::Byte());
                            out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str(), sb}, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "ToolCall") {
                            out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str()}, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "DocumentSection") {
                            out.needs_drop = compute_c_fields({TypeId::Int32(), TypeId::Str(), TypeId::Str()}, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "Message") {
                            TypeId sb = mir_.cf_types->type_table.make_slice(TypeId::Byte());
                            out.needs_drop = compute_c_fields({
                                TypeId::Str(), TypeId::Str(), sb, sb, TypeId::Str(), TypeId::Str(), TypeId::Bool()
                            }, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "Tool") {
                            out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Str()}, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "ChatResponse") {
                            TypeId sb = mir_.cf_types->type_table.make_slice(TypeId::Byte());
                            out.needs_drop = compute_c_fields({
                                TypeId::Str(), TypeId::Str(), sb, TypeId::Int64(), TypeId::Int64()
                            }, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "Document") {
                            TypeId sb = mir_.cf_types->type_table.make_slice(TypeId::Byte());
                            out.needs_drop = compute_c_fields({
                                TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Str(), sb
                            }, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "ai" && hleaf == "ZipEntry") {
                            out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str()}, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "tako") {
                            TypeId sb = mir_.cf_types->type_table.make_slice(TypeId::Byte());
                            if (hleaf == "TestApp" || hleaf == "S3Service" || hleaf == "SQSService") {
                                out.size = m_.ptr_size;
                                out.align = m_.ptr_align;
                                out.stride = m_.ptr_size;
                                out.needs_drop = true;
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "Entity" || hleaf == "Bucket" || hleaf == "Queue" || hleaf == "Topic" ||
                                hleaf == "Job" || hleaf == "Cache" || hleaf == "Lock" || hleaf == "Secret" ||
                                hleaf == "Counter" || hleaf == "Histogram" || hleaf == "HTML") {
                                out.needs_drop = compute_c_fields({TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "Tx") {
                                out.needs_drop = compute_c_fields({TypeId::Uint64(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "Query") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Int32(), TypeId::Str(), sb}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "DiskOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Bool(), TypeId::Bool(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "Disk") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Bool(), TypeId::Bool(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "Empty") {
                                out.size = 1;
                                out.align = 1;
                                out.stride = 1;
                                out.needs_drop = false;
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "User") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Str(), sb}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "BucketEvent") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Int64(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "HttpReq") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Uint64()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "HttpRes") {
                                out.needs_drop = compute_c_fields({TypeId::Int32(), TypeId::Str(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "Blob" || hleaf == "S3Object") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "SQSMessage") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "WebhookReq") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Uint64()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "Ctx") {
                                out.needs_drop = compute_c_fields({TypeId::Uint64(), TypeId::Bool(), TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Str(), sb, TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "ServiceOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), sb}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "RouteOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Bool(), TypeId::Str(), TypeId::Bool(), TypeId::Int32(), TypeId::Bool(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "AuthOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Bool(), TypeId::Bool(), TypeId::Bool()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "CronOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Bool()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "QueueOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Int32(), TypeId::Int32()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "SiteOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Bool()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "MountOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Bool(), TypeId::Str(), TypeId::Int32()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "ServeOpts") {
                                out.needs_drop = compute_c_fields({TypeId::Bool(), TypeId::Str(), TypeId::Bool(), TypeId::Bool(), TypeId::Str()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                            if (hleaf == "Site") {
                                out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Bool()}, out);
                                out.is_abi_type = true;
                                return out;
                            }
                        }
                        if (hns == "http" && hleaf == "Request") {
                            TypeId ms = mir_.cf_types->type_table.make_map(TypeId::Str(), TypeId::Str());
                            out.needs_drop = compute_c_fields({
                                TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Str(),
                                ms, ms, ms, TypeId::Str()
                            }, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "http" && hleaf == "Response") {
                            TypeId ms = mir_.cf_types->type_table.make_map(TypeId::Str(), TypeId::Str());
                            out.needs_drop = compute_c_fields({
                                TypeId::Int32(), TypeId::Int32(), TypeId::Str(), ms, TypeId::Str()
                            }, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "http" && hleaf == "SseEvent") {
                            out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str()}, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "http" && hleaf == "ServerLimits") {
                            out.needs_drop = compute_c_fields({
                                TypeId::Int32(), TypeId::Int32(), TypeId::Usize(), TypeId::Usize(), TypeId::Usize(),
                                TypeId::Int32(), TypeId::Usize(), TypeId::Usize(), TypeId::Usize()
                            }, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if ((hns == "http" || hns == "websocket") && hleaf == "TlsConfig") {
                            out.needs_drop = compute_c_fields({TypeId::Str(), TypeId::Str(), TypeId::Str(), TypeId::Str()}, out);
                            out.is_abi_type = true;
                            return out;
                        }
                        if (hns == "websocket" && hleaf == "ServerLimits") {
                            out.needs_drop = compute_c_fields({TypeId::Usize(), TypeId::Int32(), TypeId::Usize()}, out);
                            out.is_abi_type = true;
                            return out;
                        }
                    }
                }
                if (compute_abi_named_layout(td.name, out)) {
                    return out;
                }
                if (const auto* sm = find_struct_meta(qname, td.type_args)) {
                    std::vector<frontend::TypeId> fts;
                    fts.reserve(sm->fields.size());
                    for (const auto& f : sm->fields) fts.push_back(f.type);
                    bool fld_drop = compute_c_fields(fts, out);
                    out.needs_drop = fld_drop || sm->has_drop || sm->is_move_only;
                    return out;
                }
                if (const auto* em = find_enum_meta(qname, td.type_args)) {
                    out.needs_drop = compute_enum_layout(*em, out);
                    return out;
                }
                // Foreign or header-backed container handle fallback
                out.size = m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = m_.ptr_size;
                out.needs_drop = false;
                return out;
            }
            case frontend::TypeKind::Interface: {
                // Fat vtable pair { void* data; void* vtable; }
                out.size = 2 * m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = out.size;
                out.field_offsets = {0, m_.ptr_size};
                return out;
            }
            case frontend::TypeKind::Foreign:
            case frontend::TypeKind::TypeParam:
                out.size = m_.ptr_size;
                out.align = m_.ptr_align;
                out.stride = m_.ptr_size;
                return out;
        }
        return out;
    }
};

} // namespace layout_detail

inline void compute_mir_layouts(MirProgram& mir, MirTargetAbi abi) {
    layout_detail::LayoutComputer lc(mir, abi);
    lc.run();
}

[[nodiscard]] inline auto find_mir_type_layout(const MirProgram& mir, frontend::TypeId t) -> const MirTypeLayout* {
    if (!t.is_valid()) return nullptr;
    for (const auto& l : mir.layouts) {
        if (l.type == t) return &l;
    }
    return nullptr;
}

} // namespace cfire::ir
