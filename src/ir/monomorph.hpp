#pragma once
// src/ir/monomorph.hpp — Worklist-Driven MIR Stage 3C Monomorphization Engine

#include "mir.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cfire::ir {

namespace mono_detail {

inline constexpr std::size_t kMaxMonoDepth = 64;

[[nodiscard]] inline auto mangle_type_part(const frontend::TypeTable& tt, frontend::TypeId t) -> std::string {
    if (!t.is_valid() || t.is_unknown()) return "unk";
    std::string raw = tt.to_string(t);
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') {
            out.push_back(c);
        } else if (c == '[' || c == '(' || c == ',' || c == ' ' || c == '.' || c == ':') {
            if (out.empty() || out.back() != '_') out.push_back('_');
        } else if (c == ']' || c == ')') {
            // trim
        } else if (c == '?') {
            out += "_opt";
        } else if (c == '!') {
            out += "_err";
        } else if (c == '*') {
            out += "_ptr";
        } else if (c == '&') {
            out += "_ref";
        } else {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? std::format("t{}", t.index) : out;
}

[[nodiscard]] inline auto make_mono_sym_name(
    std::string_view origin,
    const frontend::TypeTable& tt,
    const std::vector<frontend::TypeId>& args
) -> std::string {
    std::string out(origin);
    out += "__mono";
    for (frontend::TypeId a : args) {
        out.push_back('_');
        out += mangle_type_part(tt, a);
    }
    return out;
}

inline void collect_type_params_in_type(
    const frontend::TypeTable& tt,
    frontend::TypeId tid,
    std::vector<std::string>& out,
    std::unordered_set<std::uint32_t>& seen
) {
    if (!tid.is_valid() || !seen.insert(tid.index).second) return;
    const auto& d = tt.get(tid);
    if (d.kind == frontend::TypeKind::TypeParam) {
        if (!d.name.empty() && std::find(out.begin(), out.end(), d.name) == out.end()) {
            out.push_back(d.name);
        }
        return;
    }
    collect_type_params_in_type(tt, d.elem_type, out, seen);
    collect_type_params_in_type(tt, d.key_type, out, seen);
    collect_type_params_in_type(tt, d.ret_type, out, seen);
    for (frontend::TypeId p : d.param_types) collect_type_params_in_type(tt, p, out, seen);
    for (frontend::TypeId a : d.type_args) collect_type_params_in_type(tt, a, out, seen);
}

inline void unify_type(
    const frontend::TypeTable& tt,
    frontend::TypeId pat,
    frontend::TypeId conc,
    std::unordered_map<std::string, frontend::TypeId>& env,
    std::unordered_set<std::uint64_t>& visited
) {
    if (!pat.is_valid() || !conc.is_valid()) return;
    std::uint64_t vk = (static_cast<std::uint64_t>(pat.index) << 32) | conc.index;
    if (!visited.insert(vk).second) return;

    const auto& pd = tt.get(pat);
    if (pd.kind == frontend::TypeKind::TypeParam) {
        if (!tt.contains_type_param(conc) && !env.contains(pd.name)) {
            env[pd.name] = conc;
        }
        return;
    }
    const auto& cd = tt.get(conc);
    if (pd.kind != cd.kind) {
        // Unwrap borrow/mut_borrow transparently against concrete base
        if ((pd.kind == frontend::TypeKind::Borrow || pd.kind == frontend::TypeKind::MutBorrow) &&
            pd.elem_type.is_valid()) {
            unify_type(tt, pd.elem_type, conc, env, visited);
        } else if ((cd.kind == frontend::TypeKind::Borrow || cd.kind == frontend::TypeKind::MutBorrow) &&
                   cd.elem_type.is_valid()) {
            unify_type(tt, pat, cd.elem_type, env, visited);
        }
        return;
    }
    unify_type(tt, pd.elem_type, cd.elem_type, env, visited);
    unify_type(tt, pd.key_type, cd.key_type, env, visited);
    unify_type(tt, pd.ret_type, cd.ret_type, env, visited);
    const std::size_t np = std::min(pd.param_types.size(), cd.param_types.size());
    for (std::size_t i = 0; i < np; ++i) {
        unify_type(tt, pd.param_types[i], cd.param_types[i], env, visited);
    }
    const std::size_t na = std::min(pd.type_args.size(), cd.type_args.size());
    for (std::size_t i = 0; i < na; ++i) {
        unify_type(tt, pd.type_args[i], cd.type_args[i], env, visited);
    }
}

class Monomorphizer {
public:
    explicit Monomorphizer(MirProgram& mir) : mir_(mir) {}

    void run() {
        if (!mir_.cf_types) return;
        const auto& tt = mir_.cf_types->type_table;

        for (std::size_t i = 0; i < mir_.structs.size(); ++i) {
            const auto& sm = mir_.structs[i];
            if (!sm.is_generic_template) continue;
            struct_tmpls_[sm.struct_sym] = i;
            if (!sm.name.empty()) struct_tmpl_by_name_[sm.name] = i;
            if (!sm.package_name.empty()) struct_tmpl_by_name_[sm.package_name + "." + sm.name] = i;
        }
        for (std::size_t i = 0; i < mir_.enums.size(); ++i) {
            const auto& em = mir_.enums[i];
            if (!em.is_generic_template) continue;
            enum_tmpls_[em.enum_sym] = i;
            if (!em.name.empty()) enum_tmpl_by_name_[em.name] = i;
            if (!em.package_name.empty()) enum_tmpl_by_name_[em.package_name + "." + em.name] = i;
        }
        for (std::size_t i = 0; i < mir_.functions.size(); ++i) {
            const auto& fn = mir_.functions[i];
            if (!fn.is_generic_template) continue;
            fn_tmpls_[fn.sym] = i;
            if (!fn.debug_name.empty() && !fn_tmpl_by_name_.contains(fn.debug_name)) {
                fn_tmpl_by_name_[fn.debug_name] = i;
            }
        }

        // Seed from concrete roots (globals, non-generic structs/enums, closure envs, concrete functions)
        for (const auto& gv : mir_.globals) {
            scan_type_for_generic_insts(gv.type, 0, gv.span);
        }
        const std::size_t init_structs = mir_.structs.size();
        for (std::size_t i = 0; i < init_structs; ++i) {
            if (mir_.structs[i].is_generic_template) continue;
            for (const auto& f : mir_.structs[i].fields) {
                scan_type_for_generic_insts(f.type, 0, IrSpan{});
            }
        }
        const std::size_t init_enums = mir_.enums.size();
        for (std::size_t i = 0; i < init_enums; ++i) {
            if (mir_.enums[i].is_generic_template) continue;
            for (const auto& v : mir_.enums[i].variants) {
                for (frontend::TypeId pt : v.payload_types) {
                    scan_type_for_generic_insts(pt, 0, IrSpan{});
                }
            }
        }
        for (const auto& ce : mir_.closure_envs) {
            for (const auto& f : ce.fields) {
                scan_type_for_generic_insts(f.type, 0, IrSpan{});
            }
        }
        const std::size_t init_fns = mir_.functions.size();
        for (std::size_t i = 0; i < init_fns; ++i) {
            if (mir_.functions[i].is_generic_template) continue;
            scan_fn(i, 0);
        }

        // Drain worklist until fixed point (each specialized struct/enum/fn may enqueue more)
        while (!work_.empty()) {
            WorkItem item = std::move(work_.front());
            work_.pop_front();
            if (item.depth > kMaxMonoDepth) {
                mir_.stage3c_errors.emplace_back(
                    item.span,
                    std::format("monomorphization recursion limit (depth {}) exceeded for '{}'",
                        kMaxMonoDepth, mir_.sym_name(item.origin_sym)));
                continue;
            }
            if (item.kind == WorkItem::Kind::Struct) {
                instantiate_struct(item, tt);
            } else if (item.kind == WorkItem::Kind::Enum) {
                instantiate_enum(item, tt);
            } else {
                instantiate_fn(item, tt);
            }
        }
    }

private:
    struct WorkItem {
        enum class Kind : std::uint8_t { Fn = 0, Struct, Enum };
        Kind kind = Kind::Fn;
        std::size_t tmpl_idx = 0;
        SymId origin_sym = kInvalidId;
        SymId instance_sym = kInvalidId;
        std::vector<frontend::TypeId> type_args{};
        std::size_t depth = 0;
        IrSpan span{};
    };

    MirProgram& mir_;
    std::unordered_map<SymId, std::size_t> struct_tmpls_{};
    std::unordered_map<std::string, std::size_t> struct_tmpl_by_name_{};
    std::unordered_map<SymId, std::size_t> enum_tmpls_{};
    std::unordered_map<std::string, std::size_t> enum_tmpl_by_name_{};
    std::unordered_map<SymId, std::size_t> fn_tmpls_{};
    std::unordered_map<std::string, std::size_t> fn_tmpl_by_name_{};
    std::unordered_map<std::string, SymId> emitted_instances_{};
    std::deque<WorkItem> work_{};

    [[nodiscard]] static auto instance_key(WorkItem::Kind k, SymId origin, const std::vector<frontend::TypeId>& args) -> std::string {
        std::string s = std::format("{}:{}", static_cast<int>(k), origin);
        for (frontend::TypeId a : args) {
            s.push_back(':');
            s += std::to_string(a.index);
        }
        return s;
    }

    [[nodiscard]] static auto all_concrete(const frontend::TypeTable& tt, const std::vector<frontend::TypeId>& args) -> bool {
        if (args.empty()) return false;
        for (frontend::TypeId a : args) {
            if (!a.is_valid() || a.is_unknown() || tt.contains_type_param(a)) return false;
        }
        return true;
    }

    [[nodiscard]] auto enqueue_struct(std::size_t tmpl_idx, const std::vector<frontend::TypeId>& args, std::size_t depth, const IrSpan& sp) -> SymId {
        if (!mir_.cf_types || tmpl_idx >= mir_.structs.size()) return kInvalidId;
        const auto& tt = mir_.cf_types->type_table;
        if (!all_concrete(tt, args)) return kInvalidId;
        const SymId origin = mir_.structs[tmpl_idx].struct_sym;
        std::string k = instance_key(WorkItem::Kind::Struct, origin, args);
        if (auto it = emitted_instances_.find(k); it != emitted_instances_.end()) return it->second;
        std::string mname = make_mono_sym_name(mir_.sym_name(origin), tt, args);
        SymId inst_sym = mir_.intern_sym(mname);
        emitted_instances_[k] = inst_sym;
        mir_.mono_instances.push_back(MirMonoInstance{inst_sym, origin, args, mname, false});
        work_.push_back(WorkItem{WorkItem::Kind::Struct, tmpl_idx, origin, inst_sym, args, depth, sp});
        return inst_sym;
    }

    [[nodiscard]] auto enqueue_enum(std::size_t tmpl_idx, const std::vector<frontend::TypeId>& args, std::size_t depth, const IrSpan& sp) -> SymId {
        if (!mir_.cf_types || tmpl_idx >= mir_.enums.size()) return kInvalidId;
        const auto& tt = mir_.cf_types->type_table;
        if (!all_concrete(tt, args)) return kInvalidId;
        const SymId origin = mir_.enums[tmpl_idx].enum_sym;
        std::string k = instance_key(WorkItem::Kind::Enum, origin, args);
        if (auto it = emitted_instances_.find(k); it != emitted_instances_.end()) return it->second;
        std::string mname = make_mono_sym_name(mir_.sym_name(origin), tt, args);
        SymId inst_sym = mir_.intern_sym(mname);
        emitted_instances_[k] = inst_sym;
        mir_.mono_instances.push_back(MirMonoInstance{inst_sym, origin, args, mname, false});
        work_.push_back(WorkItem{WorkItem::Kind::Enum, tmpl_idx, origin, inst_sym, args, depth, sp});
        return inst_sym;
    }

    [[nodiscard]] auto enqueue_fn(std::size_t tmpl_idx, const std::vector<frontend::TypeId>& args, std::size_t depth, const IrSpan& sp) -> SymId {
        if (!mir_.cf_types || tmpl_idx >= mir_.functions.size()) return kInvalidId;
        const auto& tt = mir_.cf_types->type_table;
        if (!all_concrete(tt, args)) return kInvalidId;
        const SymId origin = mir_.functions[tmpl_idx].sym;
        std::string k = instance_key(WorkItem::Kind::Fn, origin, args);
        if (auto it = emitted_instances_.find(k); it != emitted_instances_.end()) return it->second;
        std::string mname = make_mono_sym_name(mir_.sym_name(origin), tt, args);
        SymId inst_sym = mir_.intern_sym(mname);
        emitted_instances_[k] = inst_sym;
        mir_.mono_instances.push_back(MirMonoInstance{inst_sym, origin, args, mname, true});
        work_.push_back(WorkItem{WorkItem::Kind::Fn, tmpl_idx, origin, inst_sym, args, depth, sp});
        return inst_sym;
    }

    void scan_type_for_generic_insts(frontend::TypeId tid, std::size_t depth, const IrSpan& sp) {
        if (!mir_.cf_types || !tid.is_valid()) return;
        const auto& tt = mir_.cf_types->type_table;
        const auto& td = tt.get(tid);
        if (td.kind == frontend::TypeKind::GenericInst && !td.type_args.empty()) {
            std::string stripped = frontend::CheckedFile::strip_pkg_mangle(td.base_name);
            if (auto it = struct_tmpl_by_name_.find(td.base_name); it != struct_tmpl_by_name_.end()) {
                (void)enqueue_struct(it->second, td.type_args, depth, sp);
            } else if (auto it2 = struct_tmpl_by_name_.find(stripped); it2 != struct_tmpl_by_name_.end()) {
                (void)enqueue_struct(it2->second, td.type_args, depth, sp);
            } else if (auto ite = enum_tmpl_by_name_.find(td.base_name); ite != enum_tmpl_by_name_.end()) {
                (void)enqueue_enum(ite->second, td.type_args, depth, sp);
            } else if (auto ite2 = enum_tmpl_by_name_.find(stripped); ite2 != enum_tmpl_by_name_.end()) {
                (void)enqueue_enum(ite2->second, td.type_args, depth, sp);
            }
        }
        if (td.elem_type.is_valid()) scan_type_for_generic_insts(td.elem_type, depth, sp);
        if (td.key_type.is_valid()) scan_type_for_generic_insts(td.key_type, depth, sp);
        if (td.ret_type.is_valid()) scan_type_for_generic_insts(td.ret_type, depth, sp);
        for (frontend::TypeId p : td.param_types) scan_type_for_generic_insts(p, depth, sp);
        for (frontend::TypeId a : td.type_args) scan_type_for_generic_insts(a, depth, sp);
    }

    [[nodiscard]] static auto operand_type(const MirFn& fn, const MirOperand& op) -> frontend::TypeId {
        return std::visit([&](const auto& x) -> frontend::TypeId {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, MirConstInt>) return frontend::TypeId::Int64();
            if constexpr (std::is_same_v<T, MirConstFloat>) return frontend::TypeId::Float64();
            if constexpr (std::is_same_v<T, MirConstBool>) return frontend::TypeId::Bool();
            if constexpr (std::is_same_v<T, MirConstChar>) return frontend::TypeId::Char();
            if constexpr (std::is_same_v<T, MirConstByte>) return frontend::TypeId::Uint8();
            if constexpr (std::is_same_v<T, MirConstStr>) return frontend::TypeId::Str();
            if constexpr (std::is_same_v<T, MirOpCopy> || std::is_same_v<T, MirOpMove> ||
                          std::is_same_v<T, MirOpBorrow> || std::is_same_v<T, MirOpMutBorrow>) {
                return (x.local < fn.locals.size()) ? fn.locals[x.local].type : frontend::TypeId::Unknown();
            }
            if constexpr (std::is_same_v<T, MirOpPlaceRead>) {
                return (x.place.base < fn.locals.size()) ? fn.locals[x.place.base].type : frontend::TypeId::Unknown();
            }
            return frontend::TypeId::Unknown();
        }, op);
    }

    [[nodiscard]] auto effective_fn_type_params(const MirFn& tf, const frontend::TypeTable& tt) -> std::vector<std::string> {
        std::vector<std::string> tps = tf.type_params;
        std::unordered_set<std::uint32_t> seen;
        if (tf.receiver_local && *tf.receiver_local < tf.locals.size()) {
            collect_type_params_in_type(tt, tf.locals[*tf.receiver_local].type, tps, seen);
        }
        for (LocalId pl : tf.param_locals) {
            if (pl < tf.locals.size()) collect_type_params_in_type(tt, tf.locals[pl].type, tps, seen);
        }
        collect_type_params_in_type(tt, tf.return_type, tps, seen);
        return tps;
    }

    [[nodiscard]] auto deduce_fn_type_args(
        const MirFn& caller,
        const MirFn& tmpl,
        const std::vector<frontend::TypeId>& explicit_args,
        const std::optional<MirOperand>& recv,
        const std::vector<MirOperand>& args,
        frontend::TypeId ret_dest_type,
        const frontend::TypeTable& tt
    ) -> std::vector<frontend::TypeId> {
        auto tps = effective_fn_type_params(tmpl, tt);
        if (tps.empty()) return {};
        if (explicit_args.size() == tps.size() && all_concrete(tt, explicit_args)) {
            return explicit_args;
        }
        std::unordered_map<std::string, frontend::TypeId> env;
        for (std::size_t i = 0; i < std::min(explicit_args.size(), tps.size()); ++i) {
            if (explicit_args[i].is_valid() && !tt.contains_type_param(explicit_args[i])) {
                env[tps[i]] = explicit_args[i];
            }
        }
        std::unordered_set<std::uint64_t> vis;
        if (recv && tmpl.receiver_local && *tmpl.receiver_local < tmpl.locals.size()) {
            unify_type(tt, tmpl.locals[*tmpl.receiver_local].type, operand_type(caller, *recv), env, vis);
        }
        for (std::size_t i = 0; i < std::min(args.size(), tmpl.param_locals.size()); ++i) {
            LocalId pl = tmpl.param_locals[i];
            if (pl < tmpl.locals.size()) {
                unify_type(tt, tmpl.locals[pl].type, operand_type(caller, args[i]), env, vis);
            }
        }
        if (ret_dest_type.is_valid()) {
            unify_type(tt, tmpl.return_type, ret_dest_type, env, vis);
        }
        std::vector<frontend::TypeId> out;
        out.reserve(tps.size());
        for (const auto& tp : tps) {
            auto it = env.find(tp);
            if (it == env.end()) return {};
            out.push_back(it->second);
        }
        return out;
    }

    void scan_fn(std::size_t fn_idx, std::size_t depth) {
        const auto& tt = mir_.cf_types->type_table;
        // Caution: enqueue_* does not mutate mir_.functions directly; worklist runs afterward.
        MirFn& fn = mir_.functions[fn_idx];
        scan_type_for_generic_insts(fn.return_type, depth, fn.span);
        for (const auto& l : fn.locals) {
            scan_type_for_generic_insts(l.type, depth, l.span);
        }
        for (auto& bb : fn.blocks) {
            for (auto& st : bb.stmts) {
                if (auto* asg = std::get_if<MirStmtAssign>(&st)) {
                    frontend::TypeId dest_t = (asg->place.base < fn.locals.size())
                        ? fn.locals[asg->place.base].type
                        : frontend::TypeId::Unknown();
                    if (auto* ms = std::get_if<MirRvMakeStruct>(&asg->rvalue)) {
                        if (ms->struct_sym != kInvalidId) {
                            if (auto it = struct_tmpls_.find(ms->struct_sym); it != struct_tmpls_.end()) {
                                std::vector<frontend::TypeId> targs = ms->type_args;
                                if (targs.empty() && dest_t.is_valid()) {
                                    const auto& dd = tt.get(dest_t);
                                    if (dd.kind == frontend::TypeKind::GenericInst) targs = dd.type_args;
                                }
                                SymId isym = enqueue_struct(it->second, targs, depth + 1, asg->span);
                                if (isym != kInvalidId) {
                                    ms->struct_sym = isym;
                                    ms->type_args.clear();
                                }
                            }
                        }
                    } else if (auto* me = std::get_if<MirRvMakeEnum>(&asg->rvalue)) {
                        if (me->enum_sym != kInvalidId) {
                            if (auto it = enum_tmpls_.find(me->enum_sym); it != enum_tmpls_.end()) {
                                std::vector<frontend::TypeId> targs = me->type_args;
                                if (targs.empty() && dest_t.is_valid()) {
                                    const auto& dd = tt.get(dest_t);
                                    if (dd.kind == frontend::TypeKind::GenericInst) targs = dd.type_args;
                                }
                                SymId isym = enqueue_enum(it->second, targs, depth + 1, asg->span);
                                if (isym != kInvalidId) {
                                    me->enum_sym = isym;
                                    me->type_args.clear();
                                }
                            }
                        }
                    }
                }
            }
            if (auto* mc = std::get_if<MirTermCall>(&bb.terminator)) {
                frontend::TypeId dest_t = (mc->dest && mc->dest->base < fn.locals.size())
                    ? fn.locals[mc->dest->base].type
                    : frontend::TypeId::Unknown();
                if (auto* cd = std::get_if<MirCallDirect>(&mc->callee)) {
                    if (auto it = fn_tmpls_.find(cd->sym); it != fn_tmpls_.end()) {
                        auto deduced = deduce_fn_type_args(fn, mir_.functions[it->second], cd->type_args, std::nullopt, mc->args, dest_t, tt);
                        if (!deduced.empty()) {
                            SymId isym = enqueue_fn(it->second, deduced, depth + 1, mc->span);
                            if (isym != kInvalidId) {
                                cd->sym = isym;
                                cd->type_args.clear();
                            }
                        }
                    }
                } else if (auto* cm = std::get_if<MirCallMethod>(&mc->callee)) {
                    std::string owner_short;
                    std::vector<frontend::TypeId> owner_targs = cm->type_args;
                    if (cm->owner_type.is_valid()) {
                        const auto& od = tt.get(cm->owner_type);
                        std::string_view raw_owner = od.base_name.empty() ? std::string_view(od.name) : std::string_view(od.base_name);
                        owner_short = frontend::CheckedFile::strip_pkg_mangle(raw_owner);
                        if (auto dot = owner_short.rfind('.'); dot != std::string::npos) {
                            owner_short = owner_short.substr(dot + 1);
                        }
                        if (owner_targs.empty() && od.kind == frontend::TypeKind::GenericInst) {
                            owner_targs = od.type_args;
                        }
                    }
                    if (!owner_short.empty()) {
                        std::string cand_sym = "cfire_method_" + owner_short + "_" + cm->name;
                        SymId found_sym = mir_.find_sym(cand_sym);
                        if (found_sym == kInvalidId) found_sym = mir_.find_sym(owner_short + "." + cm->name);
                        if (found_sym != kInvalidId) {
                            if (auto it = fn_tmpls_.find(found_sym); it != fn_tmpls_.end()) {
                                auto deduced = deduce_fn_type_args(fn, mir_.functions[it->second], owner_targs, cm->receiver, mc->args, dest_t, tt);
                                if (!deduced.empty()) {
                                    SymId isym = enqueue_fn(it->second, deduced, depth + 1, mc->span);
                                    if (isym != kInvalidId) {
                                        cm->type_args = std::move(deduced);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    [[nodiscard]] static auto subst_type(
        const frontend::TypeTable& tt,
        frontend::TypeId t,
        const std::unordered_map<std::string, frontend::TypeId>& env
    ) -> frontend::TypeId {
        if (!t.is_valid() || env.empty()) return t;
        return tt.substitute(t, env);
    }

    void instantiate_struct(const WorkItem& item, const frontend::TypeTable& tt) {
        const auto& tmpl = mir_.structs[item.tmpl_idx];
        std::unordered_map<std::string, frontend::TypeId> env;
        for (std::size_t i = 0; i < std::min(tmpl.type_params.size(), item.type_args.size()); ++i) {
            env[tmpl.type_params[i]] = item.type_args[i];
        }
        MirStructMeta inst = tmpl;
        inst.struct_sym = item.instance_sym;
        inst.name = std::string(mir_.sym_name(item.instance_sym));
        inst.is_generic = false;
        inst.is_generic_template = false;
        inst.type_params.clear();
        for (auto& f : inst.fields) {
            f.type = subst_type(tt, f.type, env);
            scan_type_for_generic_insts(f.type, item.depth, item.span);
        }
        mir_.structs.push_back(std::move(inst));
    }

    void instantiate_enum(const WorkItem& item, const frontend::TypeTable& tt) {
        const auto& tmpl = mir_.enums[item.tmpl_idx];
        std::unordered_map<std::string, frontend::TypeId> env;
        for (std::size_t i = 0; i < std::min(tmpl.type_params.size(), item.type_args.size()); ++i) {
            env[tmpl.type_params[i]] = item.type_args[i];
        }
        MirEnumMeta inst = tmpl;
        inst.enum_sym = item.instance_sym;
        inst.name = std::string(mir_.sym_name(item.instance_sym));
        inst.is_generic = false;
        inst.is_generic_template = false;
        inst.type_params.clear();
        for (auto& v : inst.variants) {
            for (auto& pt : v.payload_types) {
                pt = subst_type(tt, pt, env);
                scan_type_for_generic_insts(pt, item.depth, item.span);
            }
        }
        mir_.enums.push_back(std::move(inst));
    }

    void instantiate_fn(const WorkItem& item, const frontend::TypeTable& tt) {
        MirFn inst = mir_.functions[item.tmpl_idx];
        auto tps = effective_fn_type_params(inst, tt);
        std::unordered_map<std::string, frontend::TypeId> env;
        for (std::size_t i = 0; i < std::min(tps.size(), item.type_args.size()); ++i) {
            env[tps[i]] = item.type_args[i];
        }

        inst.sym = item.instance_sym;
        inst.debug_name = std::string(mir_.sym_name(item.instance_sym));
        inst.is_generic_template = false;
        inst.type_params.clear();
        inst.return_type = subst_type(tt, inst.return_type, env);
        for (auto& l : inst.locals) {
            l.type = subst_type(tt, l.type, env);
        }
        for (auto& bb : inst.blocks) {
            for (auto& st : bb.stmts) {
                if (auto* asg = std::get_if<MirStmtAssign>(&st)) {
                    std::visit([&](auto& rv) {
                        using T = std::decay_t<decltype(rv)>;
                        if constexpr (std::is_same_v<T, MirRvCast>) {
                            rv.target_type = subst_type(tt, rv.target_type, env);
                        } else if constexpr (std::is_same_v<T, MirRvMakeArray>) {
                            rv.elem_type = subst_type(tt, rv.elem_type, env);
                        } else if constexpr (std::is_same_v<T, MirRvMakeContainer>) {
                            rv.target_type = subst_type(tt, rv.target_type, env);
                            rv.key_type = subst_type(tt, rv.key_type, env);
                        } else if constexpr (std::is_same_v<T, MirRvMakeStruct>) {
                            for (auto& ta : rv.type_args) ta = subst_type(tt, ta, env);
                        } else if constexpr (std::is_same_v<T, MirRvMakeEnum>) {
                            for (auto& ta : rv.type_args) ta = subst_type(tt, ta, env);
                        }
                    }, asg->rvalue);
                }
            }
            if (auto* mc = std::get_if<MirTermCall>(&bb.terminator)) {
                if (auto* cd = std::get_if<MirCallDirect>(&mc->callee)) {
                    for (auto& ta : cd->type_args) ta = subst_type(tt, ta, env);
                } else if (auto* cm = std::get_if<MirCallMethod>(&mc->callee)) {
                    cm->owner_type = subst_type(tt, cm->owner_type, env);
                    for (auto& ta : cm->type_args) ta = subst_type(tt, ta, env);
                } else if (auto* bc = std::get_if<MirCallBuiltin>(&mc->callee)) {
                    for (auto& ta : bc->type_args) ta = subst_type(tt, ta, env);
                }
            }
        }

        std::size_t new_idx = mir_.functions.size();
        mir_.functions.push_back(std::move(inst));
        scan_fn(new_idx, item.depth);
    }
};

} // namespace mono_detail

inline void monomorphize_mir(MirProgram& mir, const IrProgram& /*hir*/) {
    mono_detail::Monomorphizer m(mir);
    m.run();
}

} // namespace cfire::ir
