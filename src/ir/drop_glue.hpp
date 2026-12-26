#pragma once
// src/ir/drop_glue.hpp — MIR Stage 3C Drop Glue Synthesis & Drop Elaboration

#include "layout.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cfire::ir {

namespace drop_detail {

inline void collect_moves_in_op(const MirOperand& op, std::unordered_set<LocalId>& moved) {
    if (const auto* mv = std::get_if<MirOpMove>(&op)) {
        moved.insert(mv->local);
    } else if (const auto* pr = std::get_if<MirOpPlaceRead>(&op)) {
        if (pr->is_move && pr->place.global_sym == kInvalidId && pr->place.projections.empty()) {
            moved.insert(pr->place.base);
        }
    }
}

inline void collect_moves_in_rvalue(const MirRValue& rv, std::unordered_set<LocalId>& moved) {
    std::visit([&](const auto& r) {
        using T = std::decay_t<decltype(r)>;
        if constexpr (std::is_same_v<T, MirRvUse> ||
                      std::is_same_v<T, MirRvMaterializeOwned>) {
            collect_moves_in_op(r.operand, moved);
        } else if constexpr (std::is_same_v<T, MirRvMakeStruct>) {
            for (const auto& [_, fv] : r.fields) collect_moves_in_op(fv, moved);
        } else if constexpr (std::is_same_v<T, MirRvMakeTuple> || std::is_same_v<T, MirRvMakeArray>) {
            for (const auto& el : r.elems) collect_moves_in_op(el, moved);
        } else if constexpr (std::is_same_v<T, MirRvMakeEnum>) {
            for (const auto& p : r.payload) collect_moves_in_op(p, moved);
        } else if constexpr (std::is_same_v<T, MirRvUnwrapSome>) {
            collect_moves_in_op(r.opt, moved);
        } else if constexpr (std::is_same_v<T, MirRvUnwrapOk> ||
                             std::is_same_v<T, MirRvUnwrapErr>) {
            collect_moves_in_op(r.res, moved);
        } else if constexpr (std::is_same_v<T, MirRvErrorPushFrame>) {
            collect_moves_in_op(r.err, moved);
        } else if constexpr (std::is_same_v<T, MirRvMakeContainer>) {
            for (const auto& a : r.args) collect_moves_in_op(a, moved);
        } else if constexpr (std::is_same_v<T, MirRvMakeClosure>) {
            for (const auto& c : r.captures) collect_moves_in_op(c, moved);
        }
    }, rv);
}

inline void collect_reads_in_op(const MirOperand& op, std::unordered_set<LocalId>& reads) {
    if (const auto* cp = std::get_if<MirOpCopy>(&op)) {
        reads.insert(cp->local);
    } else if (const auto* mv = std::get_if<MirOpMove>(&op)) {
        reads.insert(mv->local);
    } else if (const auto* br = std::get_if<MirOpBorrow>(&op)) {
        reads.insert(br->local);
    } else if (const auto* mb = std::get_if<MirOpMutBorrow>(&op)) {
        reads.insert(mb->local);
    } else if (const auto* pr = std::get_if<MirOpPlaceRead>(&op)) {
        if (pr->place.global_sym == kInvalidId) reads.insert(pr->place.base);
        for (const auto& pj : pr->place.projections) {
            if (const auto* pi = std::get_if<MirProjIndex>(&pj); pi && pi->index_local != kInvalidId) {
                reads.insert(pi->index_local);
            }
        }
    }
}

inline void collect_reads_in_rvalue(const MirRValue& rv, std::unordered_set<LocalId>& reads) {
    std::visit([&](const auto& r) {
        using T = std::decay_t<decltype(r)>;
        if constexpr (std::is_same_v<T, MirRvUse> ||
                      std::is_same_v<T, MirRvMaterializeOwned> ||
                      std::is_same_v<T, MirRvUnary> ||
                      std::is_same_v<T, MirRvCast>) {
            collect_reads_in_op(r.operand, reads);
        } else if constexpr (std::is_same_v<T, MirRvBinary>) {
            collect_reads_in_op(r.left, reads);
            collect_reads_in_op(r.right, reads);
        } else if constexpr (std::is_same_v<T, MirRvMakeStruct>) {
            for (const auto& [_, fv] : r.fields) collect_reads_in_op(fv, reads);
        } else if constexpr (std::is_same_v<T, MirRvMakeTuple> || std::is_same_v<T, MirRvMakeArray>) {
            for (const auto& el : r.elems) collect_reads_in_op(el, reads);
        } else if constexpr (std::is_same_v<T, MirRvMakeEnum>) {
            for (const auto& p : r.payload) collect_reads_in_op(p, reads);
        } else if constexpr (std::is_same_v<T, MirRvSliceRange>) {
            collect_reads_in_op(r.object, reads);
            if (r.start) collect_reads_in_op(*r.start, reads);
            if (r.end) collect_reads_in_op(*r.end, reads);
        } else if constexpr (std::is_same_v<T, MirRvLen>) {
            collect_reads_in_op(r.object, reads);
        } else if constexpr (std::is_same_v<T, MirRvIsSome> || std::is_same_v<T, MirRvUnwrapSome>) {
            collect_reads_in_op(r.opt, reads);
        } else if constexpr (std::is_same_v<T, MirRvIsOk> || std::is_same_v<T, MirRvUnwrapOk> ||
                             std::is_same_v<T, MirRvUnwrapErr>) {
            collect_reads_in_op(r.res, reads);
        } else if constexpr (std::is_same_v<T, MirRvEnumDiscriminant>) {
            collect_reads_in_op(r.enum_val, reads);
        } else if constexpr (std::is_same_v<T, MirRvErrorPushFrame>) {
            collect_reads_in_op(r.err, reads);
        } else if constexpr (std::is_same_v<T, MirRvCursorInit>) {
            collect_reads_in_op(r.iterable, reads);
            if (r.range_end) collect_reads_in_op(*r.range_end, reads);
        } else if constexpr (std::is_same_v<T, MirRvMakeContainer>) {
            for (const auto& a : r.args) collect_reads_in_op(a, reads);
        } else if constexpr (std::is_same_v<T, MirRvMakeClosure>) {
            for (const auto& c : r.captures) collect_reads_in_op(c, reads);
        }
    }, rv);
}

[[nodiscard]] inline auto operand_local(const MirOperand& op) -> LocalId {
    if (const auto* cp = std::get_if<MirOpCopy>(&op)) return cp->local;
    if (const auto* mv = std::get_if<MirOpMove>(&op)) return mv->local;
    if (const auto* pr = std::get_if<MirOpPlaceRead>(&op)) {
        if (pr->place.projections.empty()) return pr->place.base;
    }
    return kInvalidId;
}

class DropElaborator {
public:
    explicit DropElaborator(MirProgram& mir) : mir_(mir) {}

    void run() {
        mir_.drop_glues.clear();
        drop_fn_by_type_.clear();

        if (!mir_.cf_types) return;

        // 1. Synthesize MirDropGlueFn for every droppable concrete type in mir_.layouts
        for (const auto& lay : mir_.layouts) {
            if (!lay.needs_drop || !lay.type.is_valid()) continue;
            if (mir_.cf_types->type_table.contains_type_param(lay.type)) continue;

            std::string gname = std::format("__cfire_drop_t{}", lay.type.index);
            SymId gsym = mir_.intern_sym(gname);

            MirDropGlueFn dg;
            dg.type = lay.type;
            dg.sym = gsym;
            dg.size = std::max<std::size_t>(1, lay.size);
            dg.align = std::max<std::size_t>(1, lay.align);

            const auto& td = mir_.cf_types->type_table.get(lay.type);
            if (td.kind == frontend::TypeKind::Tuple) {
                for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                    const auto* fl = find_mir_type_layout(mir_, td.param_types[i]);
                    if (fl && fl->needs_drop) {
                        dg.field_drops.emplace_back(std::format("_{}", i), td.param_types[i]);
                    }
                }
            } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
                std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (const auto* sm = find_struct_meta_for(qname, td.type_args)) {
                    for (const auto& f : sm->fields) {
                        const auto* fl = find_mir_type_layout(mir_, f.type);
                        if (fl && fl->needs_drop) {
                            dg.field_drops.emplace_back(f.name, f.type);
                        }
                    }
                }
            } else if (td.kind == frontend::TypeKind::Optional && td.elem_type.is_valid()) {
                const auto* fl = find_mir_type_layout(mir_, td.elem_type);
                if (fl && fl->needs_drop) {
                    dg.field_drops.emplace_back("value", td.elem_type);
                }
            }

            drop_fn_by_type_[lay.type.index] = dg.sym;
            mir_.drop_glues.push_back(std::move(dg));
        }

        // 2. Elaborate MirStmtDrop inside each concrete non-template, non-extern function
        for (auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.is_extern_c) continue;
            elaborate_fn(fn);
        }
    }

private:
    MirProgram& mir_;
    std::unordered_map<std::uint32_t, SymId> drop_fn_by_type_{};

    [[nodiscard]] auto find_struct_meta_for(std::string_view name, const std::vector<frontend::TypeId>& args) const -> const MirStructMeta* {
        if (!args.empty() && mir_.cf_types) {
            for (const auto& inst : mir_.mono_instances) {
                if (inst.is_fn || inst.type_args != args) continue;
                std::string_view orig = mir_.sym_name(inst.origin_sym);
                std::string stripped = frontend::CheckedFile::strip_pkg_mangle(orig);
                if (orig == name || stripped == name) {
                    for (const auto& sm : mir_.structs) {
                        if (sm.struct_sym == inst.instance_sym) return &sm;
                    }
                }
            }
        }
        std::string stripped = frontend::CheckedFile::strip_pkg_mangle(name);
        for (const auto& sm : mir_.structs) {
            if (sm.is_generic_template) continue;
            if (sm.name == name || sm.name == stripped || mir_.sym_name(sm.struct_sym) == name) {
                return &sm;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto find_enum_meta_for(std::string_view name, const std::vector<frontend::TypeId>& args) const -> const MirEnumMeta* {
        if (!args.empty() && mir_.cf_types) {
            for (const auto& inst : mir_.mono_instances) {
                if (inst.is_fn || inst.type_args != args) continue;
                std::string_view orig = mir_.sym_name(inst.origin_sym);
                std::string stripped = frontend::CheckedFile::strip_pkg_mangle(orig);
                if (orig == name || stripped == name) {
                    for (const auto& em : mir_.enums) {
                        if (em.enum_sym == inst.instance_sym) return &em;
                    }
                }
            }
        }
        std::string stripped = frontend::CheckedFile::strip_pkg_mangle(name);
        for (const auto& em : mir_.enums) {
            if (em.is_generic_template) continue;
            if (em.name == name || em.name == stripped || mir_.sym_name(em.enum_sym) == name) {
                return &em;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto find_fn_by_sym(SymId sym) const -> const MirFn* {
        if (sym == kInvalidId) return nullptr;
        for (const auto& fn : mir_.functions) {
            if (!fn.is_generic_template && fn.sym == sym) return &fn;
        }
        return nullptr;
    }

    [[nodiscard]] auto find_method_fn(const MirCallMethod& cm) const -> const MirFn* {
        if (!mir_.cf_types || !cm.owner_type.is_valid()) return nullptr;
        const auto& tt = mir_.cf_types->type_table;
        const auto& od = tt.get(cm.owner_type);
        std::string_view raw_owner = od.base_name.empty() ? std::string_view(od.name) : std::string_view(od.base_name);
        std::string owner_short = frontend::CheckedFile::strip_pkg_mangle(raw_owner);
        if (auto dot = owner_short.rfind('.'); dot != std::string::npos) owner_short = owner_short.substr(dot + 1);
        std::vector<frontend::TypeId> targs = cm.type_args;
        if (targs.empty() && od.kind == frontend::TypeKind::GenericInst) targs = od.type_args;
        if (!targs.empty()) {
            std::string cs = "cfire_method_" + owner_short + "_" + cm.name;
            for (const auto& inst : mir_.mono_instances) {
                if (!inst.is_fn || inst.type_args != targs) continue;
                std::string_view orig = mir_.sym_name(inst.origin_sym);
                if (orig == cs || orig == (owner_short + "." + cm.name)) {
                    if (const auto* mf = find_fn_by_sym(inst.instance_sym)) return mf;
                }
            }
        }
        for (const auto& f : mir_.functions) {
            if (f.is_generic_template || f.debug_name != cm.name || !f.receiver_local) continue;
            if (*f.receiver_local < f.locals.size()) {
                const auto& rd = tt.get(f.locals[*f.receiver_local].type);
                std::string_view rn = rd.base_name.empty() ? std::string_view(rd.name) : std::string_view(rd.base_name);
                std::string rs = frontend::CheckedFile::strip_pkg_mangle(rn);
                if (rs == owner_short || rn == raw_owner) return &f;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto resolve_local_type(
        const MirFn& fn,
        const std::unordered_map<LocalId, frontend::TypeId>& inferred,
        LocalId lid
    ) const -> frontend::TypeId {
        if (auto it = inferred.find(lid); it != inferred.end()) return it->second;
        if (lid < fn.locals.size() && fn.locals[lid].type.is_valid() && !fn.locals[lid].type.is_unknown()) {
            return fn.locals[lid].type;
        }
        return lid < fn.locals.size() ? fn.locals[lid].type : frontend::TypeId{};
    }

    [[nodiscard]] auto resolve_place_type(
        const MirFn& fn,
        const std::unordered_map<LocalId, frontend::TypeId>& inferred,
        const MirPlace& p
    ) const -> frontend::TypeId {
        frontend::TypeId cur = frontend::TypeId::Unknown();
        if (p.global_sym != kInvalidId) {
            for (const auto& gv : mir_.globals) {
                if (gv.sym == p.global_sym) { cur = gv.type; break; }
            }
        } else {
            cur = resolve_local_type(fn, inferred, p.base);
        }
        if (!mir_.cf_types) return cur;
        const auto& tt = mir_.cf_types->type_table;
        std::size_t start_i = 0;
        if (p.global_sym == kInvalidId && p.base < fn.locals.size() && fn.locals[p.base].debug_name == "_env" &&
            p.projections.size() >= 2 && std::holds_alternative<MirProjDeref>(p.projections[0])) {
            if (const auto* fld = std::get_if<MirProjField>(&p.projections[1])) {
                for (const auto& ce : mir_.closure_envs) {
                    if (ce.fn_sym == fn.sym && fld->idx < ce.fields.size()) {
                        cur = ce.fields[fld->idx].type;
                        start_i = 2;
                        break;
                    }
                }
            }
        }
        for (std::size_t i = start_i; i < p.projections.size(); ++i) {
            if (!cur.is_valid() || cur.is_unknown()) break;
            const auto& pr = p.projections[i];
            if (const auto* dc = std::get_if<MirProjDowncast>(&pr)) {
                if (i + 1 < p.projections.size()) {
                    if (const auto* fld = std::get_if<MirProjField>(&p.projections[i + 1])) {
                        const auto& td = tt.get(cur);
                        std::string_view en = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                        if (const auto* em = find_enum_meta_for(en, td.type_args)) {
                            if (dc->variant_idx < em->variants.size() &&
                                fld->idx < em->variants[dc->variant_idx].payload_types.size()) {
                                cur = em->variants[dc->variant_idx].payload_types[fld->idx];
                                ++i;
                                continue;
                            }
                        }
                    }
                }
            } else if (const auto* fld = std::get_if<MirProjField>(&pr)) {
                while (cur.is_valid() && !cur.is_unknown()) {
                    const auto& td = tt.get(cur);
                    if (td.kind == frontend::TypeKind::Own || td.kind == frontend::TypeKind::Shared ||
                        td.kind == frontend::TypeKind::Borrow || td.kind == frontend::TypeKind::MutBorrow) {
                        cur = td.elem_type;
                        continue;
                    }
                    break;
                }
                if (cur.is_valid() && !cur.is_unknown()) {
                    const auto& td = tt.get(cur);
                    std::string_view sn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                    std::string_view shead = sn;
                    if (auto bp = shead.find('['); bp != std::string_view::npos) shead = shead.substr(0, bp);
                    if ((shead == "sync.MutexGuard" || shead == "sync::MutexGuard" ||
                         shead == "cfire::sync::MutexGuard" || shead == "MutexGuard") &&
                        fld->name == "value") {
                        if (!td.type_args.empty() && td.type_args[0].is_valid()) {
                            cur = td.type_args[0];
                        } else if (td.elem_type.is_valid() && !td.elem_type.is_unknown()) {
                            cur = td.elem_type;
                        } else {
                            cur = frontend::TypeId::Unknown();
                        }
                        continue;
                    }
                    auto is_collections_ns = [&](std::string_view s) -> std::string_view {
                        if (auto bp = s.find('['); bp != std::string_view::npos) s = s.substr(0, bp);
                        if (auto dc = s.rfind("::"); dc != std::string_view::npos) {
                            std::string_view ns = s.substr(0, dc);
                            return (ns == "collections" || ns == "cfire::collections") ? s.substr(dc + 2) : std::string_view{};
                        }
                        if (auto dot = s.find('.'); dot != std::string_view::npos) {
                            std::string_view ns = s.substr(0, dot);
                            if (ns == "collections") return s.substr(dot + 1);
                            if (mir_.cf_types) {
                                if (auto it = mir_.cf_types->core_aliases.find(std::string(ns));
                                    it != mir_.cf_types->core_aliases.end() && it->second == "collections") {
                                    return s.substr(dot + 1);
                                }
                            }
                        }
                        return {};
                    };
                    if ((shead == "MapEntry" || is_collections_ns(shead) == "MapEntry") &&
                        td.type_args.size() >= 2) {
                        if (fld->name == "key") cur = td.type_args[0];
                        else if (fld->name == "value") cur = td.type_args[1];
                        else cur = frontend::TypeId::Unknown();
                        continue;
                    }
                    {
                        std::string hns;
                        std::string_view hleaf;
                        auto resolve_http_ws = [&](std::string_view raw) -> bool {
                            std::string_view ns;
                            if (auto dc = raw.rfind("::"); dc != std::string_view::npos) {
                                ns = raw.substr(0, dc); hleaf = raw.substr(dc + 2);
                            } else if (auto dot = raw.find('.'); dot != std::string_view::npos) {
                                ns = raw.substr(0, dot); hleaf = raw.substr(dot + 1);
                            } else { return false; }
                            if (ns == "http" || ns == "cfire::http") { hns = "http"; return true; }
                            if (ns == "websocket" || ns == "cfire::websocket") { hns = "websocket"; return true; }
                            if (mir_.cf_types) {
                                if (auto it = mir_.cf_types->core_aliases.find(std::string(ns));
                                    it != mir_.cf_types->core_aliases.end() &&
                                    (it->second == "http" || it->second == "websocket")) {
                                    hns = it->second; return true;
                                }
                            }
                            return false;
                        };
                        if (resolve_http_ws(shead)) {
                            using frontend::TypeId;
                            if (hns == "http" && hleaf == "Request") {
                                if (fld->name == "remote_addr" || fld->name == "method" || fld->name == "path" ||
                                    fld->name == "raw_query" || fld->name == "body") { cur = TypeId::Str(); continue; }
                                if (fld->name == "query_params" || fld->name == "headers" || fld->name == "params") {
                                    cur = tt.make_map(TypeId::Str(), TypeId::Str()); continue;
                                }
                            } else if (hns == "http" && hleaf == "Response") {
                                if (fld->name == "status" || fld->name == "status_code") { cur = TypeId::Int32(); continue; }
                                if (fld->name == "status_text" || fld->name == "body") { cur = TypeId::Str(); continue; }
                                if (fld->name == "headers") { cur = tt.make_map(TypeId::Str(), TypeId::Str()); continue; }
                            } else if (hns == "http" && hleaf == "SseEvent") {
                                if (fld->name == "event" || fld->name == "data" || fld->name == "id") { cur = TypeId::Str(); continue; }
                            } else if (hns == "http" && hleaf == "ServerLimits") {
                                if (fld->name == "header_timeout_ms" || fld->name == "body_timeout_ms" ||
                                    fld->name == "keepalive_timeout_ms") { cur = TypeId::Int32(); continue; }
                                if (fld->name == "max_body_bytes" || fld->name == "workers" || fld->name == "max_pending" ||
                                    fld->name == "max_requests_per_conn" || fld->name == "max_websockets" ||
                                    fld->name == "max_connections") { cur = TypeId::Usize(); continue; }
                            } else if ((hns == "http" || hns == "websocket") && hleaf == "TlsConfig") {
                                if (fld->name == "cert_file" || fld->name == "key_file" ||
                                    fld->name == "cert_pem" || fld->name == "key_pem") { cur = TypeId::Str(); continue; }
                            } else if (hns == "websocket" && hleaf == "ServerLimits") {
                                if (fld->name == "header_timeout_ms") { cur = TypeId::Int32(); continue; }
                                if (fld->name == "max_websockets" || fld->name == "max_frame_size") { cur = TypeId::Usize(); continue; }
                            }
                        }
                    }
                    if (const auto* sm = find_struct_meta_for(sn, td.type_args)) {
                        for (const auto& f : sm->fields) {
                            if (f.name == fld->name) { cur = f.type; break; }
                        }
                    }
                }
            } else if (const auto* te = std::get_if<MirProjTupleElem>(&pr)) {
                const auto& td = tt.get(cur);
                if (td.kind == frontend::TypeKind::Tuple && te->idx < td.param_types.size()) {
                    cur = td.param_types[te->idx];
                }
            } else if (std::holds_alternative<MirProjIndex>(pr)) {
                const auto& td = tt.get(cur);
                std::string_view sn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (auto bp = sn.find('['); bp != std::string_view::npos) sn = sn.substr(0, bp);
                auto is_map_col = [&](std::string_view raw) -> bool {
                    if (auto dc = raw.rfind("::"); dc != std::string_view::npos) {
                        std::string_view ns = raw.substr(0, dc);
                        std::string_view lf = raw.substr(dc + 2);
                        return (ns == "collections" || ns == "cfire::collections") && (lf == "Map" || lf == "SortedMap");
                    }
                    if (auto dot = raw.find('.'); dot != std::string_view::npos) {
                        std::string_view ns = raw.substr(0, dot);
                        std::string_view lf = raw.substr(dot + 1);
                        if (lf != "Map" && lf != "SortedMap") return false;
                        if (ns == "collections") return true;
                        if (mir_.cf_types) {
                            if (auto it = mir_.cf_types->core_aliases.find(std::string(ns));
                                it != mir_.cf_types->core_aliases.end() && it->second == "collections") {
                                return true;
                            }
                        }
                    }
                    return false;
                };
                if (td.kind == frontend::TypeKind::Map) {
                    cur = td.elem_type;
                } else if (is_map_col(sn) && td.type_args.size() >= 2) {
                    cur = td.type_args[1];
                } else {
                    cur = td.elem_type;
                }
            } else if (std::holds_alternative<MirProjDeref>(pr)) {
                const auto& td = tt.get(cur);
                cur = td.elem_type;
            }
        }
        return cur;
    }

    [[nodiscard]] auto is_droppable_local(
        const MirLocalDecl& l,
        frontend::TypeId eff_type,
        const MirTypeLayout*& lay_out
    ) const -> bool {
        if (l.ownership == MirOwnershipKind::Borrow || l.ownership == MirOwnershipKind::MutBorrow) {
            return false;
        }
        if (l.is_param && l.ownership != MirOwnershipKind::MoveOnly) {
            return false;
        }
        if (!eff_type.is_valid() || eff_type.is_unknown()) return false;
        lay_out = find_mir_type_layout(mir_, eff_type);
        if (!lay_out || !lay_out->needs_drop) return false;
        return drop_fn_by_type_.contains(eff_type.index);
    }

    void elaborate_fn(MirFn& fn) const {
        if (fn.blocks.empty()) return;

        // Infer concrete types for locals whose declared MIR type is Unknown (e.g. match arm bindings)
        // without mutating fn.locals so canonical MIR snapshots keep identical local headers.
        std::unordered_map<LocalId, frontend::TypeId> inferred_types;
        if (mir_.cf_types) {
            const auto& tt = mir_.cf_types->type_table;
            auto operand_type = [&](const MirOperand& op) -> frontend::TypeId {
                if (const auto* cp = std::get_if<MirOpCopy>(&op)) return resolve_local_type(fn, inferred_types, cp->local);
                if (const auto* mv = std::get_if<MirOpMove>(&op)) return resolve_local_type(fn, inferred_types, mv->local);
                if (const auto* pr = std::get_if<MirOpPlaceRead>(&op)) return resolve_place_type(fn, inferred_types, pr->place);
                return {};
            };
            for (int pass = 0; pass < 2; ++pass) {
                for (const auto& bb : fn.blocks) {
                    for (const auto& st : bb.stmts) {
                        const auto* asg = std::get_if<MirStmtAssign>(&st);
                        if (!asg || !asg->place.projections.empty() || asg->place.base >= fn.locals.size()) continue;
                        if (const auto* mo = std::get_if<MirRvMaterializeOwned>(&asg->rvalue)) {
                            if (mo->is_text) {
                                frontend::TypeId cur = resolve_local_type(fn, inferred_types, asg->place.base);
                                if (cur.is_valid() && tt.get(cur).kind == frontend::TypeKind::Borrow &&
                                    tt.get(cur).elem_type == frontend::TypeId::Str()) {
                                    inferred_types[asg->place.base] = frontend::TypeId::Str();
                                }
                            }
                            continue;
                        }
                        if (resolve_local_type(fn, inferred_types, asg->place.base).is_valid() &&
                            !resolve_local_type(fn, inferred_types, asg->place.base).is_unknown()) {
                            continue;
                        }
                        if (const auto* us = std::get_if<MirRvUnwrapSome>(&asg->rvalue)) {
                            frontend::TypeId ot = operand_type(us->opt);
                            if (ot.is_valid() && !ot.is_unknown()) {
                                frontend::TypeId it = tt.unwrap_optional(ot);
                                if (it.is_valid() && !it.is_unknown()) inferred_types[asg->place.base] = it;
                            }
                        } else if (const auto* uo = std::get_if<MirRvUnwrapOk>(&asg->rvalue)) {
                            frontend::TypeId rt = operand_type(uo->res);
                            if (rt.is_valid() && !rt.is_unknown()) {
                                frontend::TypeId it = tt.unwrap_fallible(rt);
                                if (it.is_valid() && !it.is_unknown()) inferred_types[asg->place.base] = it;
                            }
                        } else if (std::holds_alternative<MirRvUnwrapErr>(asg->rvalue)) {
                            inferred_types[asg->place.base] = frontend::TypeId::Error();
                        } else if (const auto* uv = std::get_if<MirRvUse>(&asg->rvalue)) {
                            frontend::TypeId vt = operand_type(uv->operand);
                            if (vt.is_valid() && !vt.is_unknown()) inferred_types[asg->place.base] = vt;
                        }
                    }
                }
            }
        }

        // Forward may-be-initialized bitset dataflow over the CFG so exit blocks only drop locals
        // that can actually be initialized (and not already moved/dead) along a path reaching that block,
        // instead of dropping every `initialized_somewhere` local at every return/panic block.
        const std::size_t num_blocks = fn.blocks.size();
        const std::size_t num_locals = fn.locals.size();
        const std::size_t words = (num_locals + 63u) / 64u;
        std::unordered_map<BlockId, std::size_t> bb_idx;
        bb_idx.reserve(num_blocks);
        for (std::size_t bi = 0; bi < num_blocks; ++bi) bb_idx[fn.blocks[bi].id] = bi;

        auto set_bit = [&](std::vector<std::uint64_t>& bs, LocalId lid) {
            if (lid < num_locals) bs[lid >> 6] |= (std::uint64_t{1} << (lid & 63u));
        };
        auto clr_bit = [&](std::vector<std::uint64_t>& bs, LocalId lid) {
            if (lid < num_locals) bs[lid >> 6] &= ~(std::uint64_t{1} << (lid & 63u));
        };
        auto test_bit = [&](const std::vector<std::uint64_t>& bs, LocalId lid) -> bool {
            return lid < num_locals && ((bs[lid >> 6] >> (lid & 63u)) & std::uint64_t{1}) != 0;
        };
        auto apply_term_moves = [&](const MirTerminator& term, auto&& on_move) {
            if (const auto* mc = std::get_if<MirTermCall>(&term)) {
                if (const auto* cd = std::get_if<MirCallDirect>(&mc->callee)) {
                    if (const MirFn* tf = find_fn_by_sym(cd->sym)) {
                        for (std::size_t ai = 0; ai < mc->args.size(); ++ai) {
                            if (ai < tf->param_locals.size() &&
                                tf->locals[tf->param_locals[ai]].ownership == MirOwnershipKind::MoveOnly) {
                                on_move(mc->args[ai]);
                            }
                        }
                    } else {
                        // Cross-shard, stdlib, and extern C-ABI callees borrow arguments and never
                        // free caller-owned temporaries; keep them in `may_init_in` to drop at exit.
                    }
                } else if (const auto* cm = std::get_if<MirCallMethod>(&mc->callee)) {
                    if (const MirFn* mf = find_method_fn(*cm)) {
                        if (cm->receiver && mf->receiver_local &&
                            mf->locals[*mf->receiver_local].ownership == MirOwnershipKind::MoveOnly) {
                            on_move(*cm->receiver);
                        }
                        for (std::size_t ai = 0; ai < mc->args.size(); ++ai) {
                            if (ai < mf->param_locals.size() &&
                                mf->locals[mf->param_locals[ai]].ownership == MirOwnershipKind::MoveOnly) {
                                on_move(mc->args[ai]);
                            }
                        }
                    } else {
                        const bool consumes_args = (cm->name == "push" || cm->name == "push_front" ||
                                                    cm->name == "push_back" || cm->name == "insert" ||
                                                    cm->name == "set" || cm->name == "unwrap_or");
                        if (consumes_args) {
                            for (const auto& a : mc->args) on_move(a);
                        }
                    }
                } else if (std::holds_alternative<MirCallClosure>(mc->callee) ||
                           std::holds_alternative<MirCallBuiltin>(mc->callee)) {
                    // Builtins and closures borrow arguments (`consume_move = false`).
                }
            } else if (const auto* br = std::get_if<MirTermBranch>(&term)) {
                on_move(br->cond);
            } else if (const auto* sw = std::get_if<MirTermSwitchInt>(&term)) {
                on_move(sw->discr);
            } else if (const auto* pan = std::get_if<MirTermPanic>(&term)) {
                on_move(pan->msg);
            }
        };

        std::vector<std::vector<std::uint64_t>> may_init_in(num_blocks, std::vector<std::uint64_t>(words, 0));
        if (words > 0 && num_blocks > 0) {
            for (const auto& l : fn.locals) {
                if (l.is_param && l.ownership == MirOwnershipKind::MoveOnly) {
                    set_bit(may_init_in[0], l.id);
                }
            }
            std::vector<std::size_t> worklist;
            std::vector<std::uint8_t> in_wl(num_blocks, 0);
            std::vector<std::uint8_t> visited(num_blocks, 0);
            worklist.push_back(0);
            in_wl[0] = 1;
            visited[0] = 1;
            std::vector<std::uint64_t> cur(words, 0);
            while (!worklist.empty()) {
                std::size_t bi = worklist.back();
                worklist.pop_back();
                in_wl[bi] = 0;
                cur = may_init_in[bi];
                const auto& bb = fn.blocks[bi];
                for (const auto& st : bb.stmts) {
                    if (const auto* asg = std::get_if<MirStmtAssign>(&st)) {
                        const bool is_whole_local =
                            (asg->place.global_sym == kInvalidId && asg->place.projections.empty() && asg->place.base < num_locals);
                        bool dst_is_borrow = false;
                        if (is_whole_local) {
                            const frontend::TypeId dst_eff = resolve_local_type(fn, inferred_types, asg->place.base);
                            dst_is_borrow =
                                (fn.locals[asg->place.base].ownership == MirOwnershipKind::Borrow ||
                                 fn.locals[asg->place.base].ownership == MirOwnershipKind::MutBorrow) ||
                                (dst_eff.is_valid() && mir_.cf_types &&
                                 mir_.cf_types->type_table.get(dst_eff).kind == frontend::TypeKind::Borrow);
                        }
                        if (!dst_is_borrow) {
                            std::unordered_set<LocalId> rhs_moves;
                            collect_moves_in_rvalue(asg->rvalue, rhs_moves);
                            for (LocalId ml : rhs_moves) clr_bit(cur, ml);
                        }
                        if (is_whole_local) {
                            set_bit(cur, asg->place.base);
                        }
                    } else if (const auto* sd = std::get_if<MirStmtStorageDead>(&st)) {
                        clr_bit(cur, sd->local);
                    } else if (const auto* ao = std::get_if<MirStmtAsyncScopeOp>(&st)) {
                        if (ao->arg) {
                            std::unordered_set<LocalId> am;
                            collect_moves_in_op(*ao->arg, am);
                            for (LocalId ml : am) clr_bit(cur, ml);
                        }
                        if (ao->dest && ao->dest->global_sym == kInvalidId && ao->dest->projections.empty() && ao->dest->base < num_locals) {
                            set_bit(cur, ao->dest->base);
                        }
                    }
                }
                apply_term_moves(bb.terminator, [&](const MirOperand& op) {
                    std::unordered_set<LocalId> tm;
                    collect_moves_in_op(op, tm);
                    for (LocalId ml : tm) clr_bit(cur, ml);
                });
                if (const auto* mc = std::get_if<MirTermCall>(&bb.terminator)) {
                    if (mc->dest && mc->dest->global_sym == kInvalidId && mc->dest->projections.empty() && mc->dest->base < num_locals) {
                        set_bit(cur, mc->dest->base);
                    }
                }
                auto propagate = [&](BlockId succ_id) {
                    auto it = bb_idx.find(succ_id);
                    if (it == bb_idx.end()) return;
                    std::size_t si = it->second;
                    bool changed = !visited[si];
                    visited[si] = 1;
                    for (std::size_t w = 0; w < words; ++w) {
                        std::uint64_t next = may_init_in[si][w] | cur[w];
                        if (next != may_init_in[si][w]) {
                            may_init_in[si][w] = next;
                            changed = true;
                        }
                    }
                    if (changed && !in_wl[si]) {
                        in_wl[si] = 1;
                        worklist.push_back(si);
                    }
                };
                if (const auto* gt = std::get_if<MirTermGoto>(&bb.terminator)) {
                    propagate(gt->target);
                } else if (const auto* br = std::get_if<MirTermBranch>(&bb.terminator)) {
                    propagate(br->then_bb);
                    propagate(br->else_bb);
                } else if (const auto* sw = std::get_if<MirTermSwitchInt>(&bb.terminator)) {
                    for (const auto& [_, tid] : sw->targets) propagate(tid);
                    propagate(sw->otherwise);
                } else if (const auto* mc = std::get_if<MirTermCall>(&bb.terminator)) {
                    propagate(mc->next_bb);
                }
            }
        }

        // Remove any stale drops if re-run
        for (auto& bb : fn.blocks) {
            std::erase_if(bb.stmts, [](const MirStmt& s) { return std::holds_alternative<MirStmtDrop>(s); });
        }

        for (std::size_t bi = 0; bi < num_blocks; ++bi) {
            auto& bb = fn.blocks[bi];
            std::unordered_set<LocalId> live_in_bb;
            std::unordered_set<LocalId> moved_in_bb;
            std::unordered_map<LocalId, std::unordered_set<LocalId>> borrows_of;
            for (const auto& l : fn.locals) {
                if (l.is_param && l.ownership == MirOwnershipKind::MoveOnly) live_in_bb.insert(l.id);
                else if (words > 0 && test_bit(may_init_in[bi], l.id)) live_in_bb.insert(l.id);
            }

            std::vector<MirStmt> new_stmts;
            new_stmts.reserve(bb.stmts.size());
            for (auto& st : bb.stmts) {
                if (const auto* asg = std::get_if<MirStmtAssign>(&st)) {
                    if (asg->place.global_sym == kInvalidId && asg->place.projections.empty() && asg->place.base < fn.locals.size()) {
                        const LocalId dst = asg->place.base;
                        const MirTypeLayout* lay = nullptr;
                        // Check if rvalue reads the same local (or any view/borrow of it) before overwriting it
                        bool self_read = false;
                        std::unordered_set<LocalId> rhs_reads;
                        collect_reads_in_rvalue(asg->rvalue, rhs_reads);
                        for (LocalId rl : rhs_reads) {
                            if (rl == dst) { self_read = true; break; }
                            if (auto bit = borrows_of.find(rl); bit != borrows_of.end() && bit->second.contains(dst)) {
                                self_read = true;
                                break;
                            }
                        }
                        const frontend::TypeId dst_eff = resolve_local_type(fn, inferred_types, dst);
                        const bool dst_is_borrow =
                            (fn.locals[dst].ownership == MirOwnershipKind::Borrow ||
                             fn.locals[dst].ownership == MirOwnershipKind::MutBorrow) ||
                            (dst_eff.is_valid() && mir_.cf_types &&
                             mir_.cf_types->type_table.get(dst_eff).kind == frontend::TypeKind::Borrow);
                        std::unordered_set<LocalId> rhs_moves;
                        collect_moves_in_rvalue(asg->rvalue, rhs_moves);
                        for (LocalId ml : rhs_moves) {
                            if (ml == dst) self_read = true;
                            if (!dst_is_borrow) {
                                moved_in_bb.insert(ml);
                                live_in_bb.erase(ml);
                            }
                        }
                        if (!self_read && live_in_bb.contains(dst) && !moved_in_bb.contains(dst) &&
                            is_droppable_local(fn.locals[dst], dst_eff, lay)) {
                            // Ensure RHS doesn't borrow dst either
                            new_stmts.push_back(MirStmtDrop{
                                MirPlace{dst, {}},
                                dst_eff,
                                std::max<std::size_t>(1, lay->size),
                                std::max<std::size_t>(1, lay->align),
                                drop_fn_by_type_.at(dst_eff.index),
                                asg->span,
                            });
                        }
                        // Track borrow provenance when dst holds a Borrow(Str)/slice view of another local
                        borrows_of.erase(dst);
                        if (std::holds_alternative<MirRvSliceRange>(asg->rvalue)) {
                            const auto& sr = std::get<MirRvSliceRange>(asg->rvalue);
                            if (LocalId ol = operand_local(sr.object); ol != kInvalidId) {
                                borrows_of[dst].insert(ol);
                                if (auto bit = borrows_of.find(ol); bit != borrows_of.end()) {
                                    borrows_of[dst].insert(bit->second.begin(), bit->second.end());
                                }
                            }
                        } else if (const auto* uv = std::get_if<MirRvUse>(&asg->rvalue)) {
                            const frontend::TypeId de = resolve_local_type(fn, inferred_types, dst);
                            const bool dst_is_borrow = de.is_valid() && mir_.cf_types &&
                                mir_.cf_types->type_table.get(de).kind == frontend::TypeKind::Borrow;
                            LocalId ol = kInvalidId;
                            if (const auto* br = std::get_if<MirOpBorrow>(&uv->operand)) ol = br->local;
                            else if (const auto* mb = std::get_if<MirOpMutBorrow>(&uv->operand)) ol = mb->local;
                            else if (dst_is_borrow) ol = operand_local(uv->operand);
                            if (ol != kInvalidId) {
                                borrows_of[dst].insert(ol);
                                if (auto bit = borrows_of.find(ol); bit != borrows_of.end()) {
                                    borrows_of[dst].insert(bit->second.begin(), bit->second.end());
                                }
                            }
                        }
                        live_in_bb.insert(dst);
                        moved_in_bb.erase(dst);
                    } else {
                        collect_moves_in_rvalue(asg->rvalue, moved_in_bb);
                        std::unordered_set<LocalId> rhs_moves;
                        collect_moves_in_rvalue(asg->rvalue, rhs_moves);
                        for (LocalId ml : rhs_moves) live_in_bb.erase(ml);
                    }
                    new_stmts.push_back(std::move(st));
                } else if (const auto* sd = std::get_if<MirStmtStorageDead>(&st)) {
                    if (sd->local < fn.locals.size() && !moved_in_bb.contains(sd->local)) {
                        const MirTypeLayout* lay = nullptr;
                        const frontend::TypeId sd_eff = resolve_local_type(fn, inferred_types, sd->local);
                        if (is_droppable_local(fn.locals[sd->local], sd_eff, lay) &&
                            live_in_bb.contains(sd->local)) {
                            new_stmts.push_back(MirStmtDrop{
                                MirPlace{sd->local, {}},
                                sd_eff,
                                std::max<std::size_t>(1, lay->size),
                                std::max<std::size_t>(1, lay->align),
                                drop_fn_by_type_.at(sd_eff.index),
                                sd->span,
                            });
                            live_in_bb.erase(sd->local);
                            moved_in_bb.insert(sd->local);
                        }
                    }
                    new_stmts.push_back(std::move(st));
                } else {
                    if (const auto* ao = std::get_if<MirStmtAsyncScopeOp>(&st)) {
                        if (ao->arg) {
                            std::unordered_set<LocalId> am;
                            collect_moves_in_op(*ao->arg, am);
                            for (LocalId ml : am) { moved_in_bb.insert(ml); live_in_bb.erase(ml); }
                        }
                        if (ao->dest && ao->dest->global_sym == kInvalidId && ao->dest->projections.empty() && ao->dest->base < fn.locals.size()) {
                            live_in_bb.insert(ao->dest->base);
                            moved_in_bb.erase(ao->dest->base);
                        }
                    }
                    new_stmts.push_back(std::move(st));
                }
            }

            apply_term_moves(bb.terminator, [&](const MirOperand& op) {
                std::unordered_set<LocalId> tm;
                collect_moves_in_op(op, tm);
                for (LocalId ml : tm) { moved_in_bb.insert(ml); live_in_bb.erase(ml); }
            });
            if (const auto* mc = std::get_if<MirTermCall>(&bb.terminator)) {
                if (mc->dest && mc->dest->global_sym == kInvalidId && mc->dest->base < fn.locals.size()) {
                    moved_in_bb.erase(mc->dest->base);
                }
            }

            const bool is_exit_block = std::holds_alternative<MirTermReturn>(bb.terminator) ||
                                       std::holds_alternative<MirTermPanic>(bb.terminator);
            if (is_exit_block) {
                LocalId ret_local = kInvalidId;
                if (const auto* ret = std::get_if<MirTermReturn>(&bb.terminator); ret && ret->value) {
                    ret_local = operand_local(*ret->value);
                } else if (const auto* pan = std::get_if<MirTermPanic>(&bb.terminator)) {
                    ret_local = operand_local(pan->msg);
                }
                IrSpan exit_sp = fn.span;
                if (const auto* ret = std::get_if<MirTermReturn>(&bb.terminator)) exit_sp = ret->span;
                else if (const auto* pan = std::get_if<MirTermPanic>(&bb.terminator)) exit_sp = pan->span;

                // Drop in reverse declaration order before returning/panicking (only locals that may be live here!)
                for (std::size_t li = fn.locals.size(); li > 0; --li) {
                    LocalId lid = static_cast<LocalId>(li - 1);
                    if (lid == ret_local || moved_in_bb.contains(lid)) continue;
                    if (!live_in_bb.contains(lid)) continue;
                    const MirTypeLayout* lay = nullptr;
                    const frontend::TypeId leff = resolve_local_type(fn, inferred_types, lid);
                    if (is_droppable_local(fn.locals[lid], leff, lay)) {
                        new_stmts.push_back(MirStmtDrop{
                            MirPlace{lid, {}},
                            leff,
                            std::max<std::size_t>(1, lay->size),
                            std::max<std::size_t>(1, lay->align),
                            drop_fn_by_type_.at(leff.index),
                            exit_sp,
                        });
                    }
                }
            }

            bb.stmts = std::move(new_stmts);
        }
    }
};

} // namespace drop_detail

inline void elaborate_mir_drops(MirProgram& mir) {
    drop_detail::DropElaborator de(mir);
    de.run();
}

} // namespace cfire::ir
