// src/ir/mir_lower_3b.hpp — Stage 3B Lowering: Decision Trees, Closure Conversion, Async Scope & Reflection

#include <format>
#include <unordered_map>
#include <unordered_set>

namespace cfire::ir {

namespace mir3b_detail {

[[nodiscard]] inline auto is_borrow_str_or_slice(const frontend::CheckedFile* cf, frontend::TypeId tid) -> std::pair<bool, bool> {
    if (!cf || !tid.is_valid()) return {false, false};
    const auto& td = cf->type_table.get(tid);
    if (td.kind == frontend::TypeKind::Borrow && td.elem_type.is_valid()) {
        if (td.elem_type == frontend::TypeId::Str()) return {true, true};
        if (cf->type_table.get(td.elem_type).kind == frontend::TypeKind::Slice) return {true, false};
    }
    if (td.kind == frontend::TypeKind::Slice) return {true, false};
    return {false, false};
}

[[nodiscard]] inline auto non_moving_copy(const MirOperand& op) -> MirOperand {
    if (const auto* mv = std::get_if<MirOpMove>(&op)) return MirOpCopy{mv->local};
    if (const auto* pr = std::get_if<MirOpPlaceRead>(&op); pr && pr->is_move) {
        return MirOpPlaceRead{pr->place, false};
    }
    return op;
}

inline void rewrite_place_outer_refs(
    MirPlace& p,
    LocalId env_local,
    const std::unordered_map<LocalId, std::pair<std::uint32_t, std::string>>& cap_map
) {
    if (auto it = cap_map.find(p.base); it != cap_map.end()) {
        p.base = env_local;
        std::vector<MirProjection> prefixed;
        prefixed.reserve(p.projections.size() + 2);
        prefixed.push_back(MirProjDeref{});
        prefixed.push_back(MirProjField{it->second.first, it->second.second});
        for (auto& old_p : p.projections) prefixed.push_back(std::move(old_p));
        p.projections = std::move(prefixed);
    }
    for (auto& pr : p.projections) {
        if (auto* ix = std::get_if<MirProjIndex>(&pr)) {
            // index_local is always an inner closure temp
            (void)ix;
        }
    }
}

inline void rewrite_op_outer_refs(
    MirOperand& op,
    LocalId env_local,
    const std::unordered_map<LocalId, std::pair<std::uint32_t, std::string>>& cap_map
) {
    if (auto* cp = std::get_if<MirOpCopy>(&op)) {
        if (auto it = cap_map.find(cp->local); it != cap_map.end()) {
            MirPlace mp{env_local, {MirProjDeref{}, MirProjField{it->second.first, it->second.second}}};
            op = MirOpPlaceRead{std::move(mp), false};
        }
    } else if (auto* mv = std::get_if<MirOpMove>(&op)) {
        if (auto it = cap_map.find(mv->local); it != cap_map.end()) {
            MirPlace mp{env_local, {MirProjDeref{}, MirProjField{it->second.first, it->second.second}}};
            op = MirOpPlaceRead{std::move(mp), false};
        }
    } else if (auto* pr = std::get_if<MirOpPlaceRead>(&op)) {
        rewrite_place_outer_refs(pr->place, env_local, cap_map);
    }
}

inline void rewrite_rvalue_outer_refs(
    MirRValue& rv,
    LocalId env_local,
    const std::unordered_map<LocalId, std::pair<std::uint32_t, std::string>>& cap_map
) {
    std::visit([&](auto& r) {
        using T = std::decay_t<decltype(r)>;
        if constexpr (std::is_same_v<T, MirRvUse>) rewrite_op_outer_refs(r.operand, env_local, cap_map);
        else if constexpr (std::is_same_v<T, MirRvMaterializeOwned> || std::is_same_v<T, MirRvUnary> ||
                           std::is_same_v<T, MirRvCast>) {
            rewrite_op_outer_refs(r.operand, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvBinary>) {
            rewrite_op_outer_refs(r.left, env_local, cap_map);
            rewrite_op_outer_refs(r.right, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvMakeStruct>) {
            for (auto& [_, fv] : r.fields) rewrite_op_outer_refs(fv, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvMakeTuple> || std::is_same_v<T, MirRvMakeArray>) {
            for (auto& el : r.elems) rewrite_op_outer_refs(el, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvMakeEnum>) {
            for (auto& p : r.payload) rewrite_op_outer_refs(p, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvSliceRange>) {
            rewrite_op_outer_refs(r.object, env_local, cap_map);
            if (r.start) rewrite_op_outer_refs(*r.start, env_local, cap_map);
            if (r.end) rewrite_op_outer_refs(*r.end, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvLen>) {
            rewrite_op_outer_refs(r.object, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvIsSome> || std::is_same_v<T, MirRvUnwrapSome>) {
            rewrite_op_outer_refs(r.opt, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvIsOk> || std::is_same_v<T, MirRvUnwrapOk> ||
                             std::is_same_v<T, MirRvUnwrapErr>) {
            rewrite_op_outer_refs(r.res, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvEnumDiscriminant>) {
            rewrite_op_outer_refs(r.enum_val, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvErrorPushFrame>) {
            rewrite_op_outer_refs(r.err, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvCursorInit>) {
            rewrite_op_outer_refs(r.iterable, env_local, cap_map);
            if (r.range_end) rewrite_op_outer_refs(*r.range_end, env_local, cap_map);
        } else if constexpr (std::is_same_v<T, MirRvMakeContainer>) {
            for (auto& a : r.args) rewrite_op_outer_refs(a, env_local, cap_map);
        }
    }, rv);
}

inline void rewrite_closure_body_captures(
    MirFn& cfn,
    LocalId env_local,
    const std::unordered_map<LocalId, std::pair<std::uint32_t, std::string>>& cap_map
) {
    if (cap_map.empty()) return;
    for (auto& pm : cfn.pending_matches) {
        rewrite_op_outer_refs(pm.target, env_local, cap_map);
        for (auto& arm : pm.arms) {
            if (arm.guard_result) rewrite_op_outer_refs(*arm.guard_result, env_local, cap_map);
        }
    }
    for (auto& bb : cfn.blocks) {
        for (auto& st : bb.stmts) {
            std::visit([&](auto& s) {
                using T = std::decay_t<decltype(s)>;
                if constexpr (std::is_same_v<T, MirStmtAssign>) {
                    rewrite_place_outer_refs(s.place, env_local, cap_map);
                    rewrite_rvalue_outer_refs(s.rvalue, env_local, cap_map);
                } else if constexpr (std::is_same_v<T, MirStmtFmtAppendVal>) {
                    rewrite_op_outer_refs(s.value, env_local, cap_map);
                } else if constexpr (std::is_same_v<T, MirStmtAsyncScopeOp>) {
                    if (s.arg) rewrite_op_outer_refs(*s.arg, env_local, cap_map);
                    if (s.dest) rewrite_place_outer_refs(*s.dest, env_local, cap_map);
                }
            }, st);
        }
        std::visit([&](auto& t) {
            using T = std::decay_t<decltype(t)>;
            if constexpr (std::is_same_v<T, MirTermBranch>) {
                rewrite_op_outer_refs(t.cond, env_local, cap_map);
            } else if constexpr (std::is_same_v<T, MirTermSwitchInt>) {
                rewrite_op_outer_refs(t.discr, env_local, cap_map);
            } else if constexpr (std::is_same_v<T, MirTermCall>) {
                if (auto* mc = std::get_if<MirCallMethod>(&t.callee); mc && mc->receiver) {
                    rewrite_op_outer_refs(*mc->receiver, env_local, cap_map);
                } else if (auto* bc = std::get_if<MirCallBuiltin>(&t.callee); bc && bc->receiver) {
                    rewrite_op_outer_refs(*bc->receiver, env_local, cap_map);
                } else if (auto* cc = std::get_if<MirCallClosure>(&t.callee)) {
                    if (cc->callee_place) {
                        rewrite_place_outer_refs(*cc->callee_place, env_local, cap_map);
                    } else if (auto it = cap_map.find(cc->callee_local); it != cap_map.end()) {
                        cc->callee_place = MirPlace{env_local, {MirProjDeref{}, MirProjField{it->second.first, it->second.second}}};
                    }
                }
                for (auto& a : t.args) rewrite_op_outer_refs(a, env_local, cap_map);
                if (t.dest) rewrite_place_outer_refs(*t.dest, env_local, cap_map);
            } else if constexpr (std::is_same_v<T, MirTermReturn>) {
                if (t.value) rewrite_op_outer_refs(*t.value, env_local, cap_map);
            } else if constexpr (std::is_same_v<T, MirTermPanic>) {
                rewrite_op_outer_refs(t.msg, env_local, cap_map);
            }
        }, bb.terminator);
    }
    for (auto& sub_pc : cfn.pending_closures) {
        for (auto& sc : sub_pc.captures) {
            if (sc.outer_place) {
                rewrite_place_outer_refs(*sc.outer_place, env_local, cap_map);
            } else if (auto it = cap_map.find(sc.outer_local); it != cap_map.end()) {
                sc.outer_place = MirPlace{env_local, {MirProjDeref{}, MirProjField{it->second.first, it->second.second}}};
            }
        }
    }
}

class MirLowerer3B {
public:
    MirLowerer3B(MirProgram& mir, const IrProgram& hir) : mir_(mir), hir_(hir) {}

    void run() {
        for (std::size_t fi = 0; fi < mir_.functions.size(); ++fi) {
            lower_fn_3b(fi);
        }
        populate_metadata();
        mir_.stage = MirStage::Stage3B;
    }

private:
    MirProgram& mir_;
    const IrProgram& hir_;

    void lower_fn_3b(std::size_t fn_idx) {
        lower_pending_matches(mir_.functions[fn_idx]);
        lower_pending_async_scopes(mir_.functions[fn_idx]);
        lower_pending_closures(fn_idx);
        mir_.functions[fn_idx].pending_matches.clear();
        mir_.functions[fn_idx].pending_async_scopes.clear();
        mir_.functions[fn_idx].pending_closures.clear();
    }

    [[nodiscard]] auto add_fn_block(MirFn& fn, std::string label) -> BlockId {
        BlockId id = static_cast<BlockId>(fn.blocks.size());
        fn.blocks.push_back(MirBasicBlock{id, std::move(label), {}, MirTermUnreachable{}});
        return id;
    }

    [[nodiscard]] auto add_fn_temp(MirFn& fn, std::string name, frontend::TypeId t, const IrSpan& sp) -> LocalId {
        LocalId id = static_cast<LocalId>(fn.locals.size());
        fn.locals.push_back(MirLocalDecl{id, std::move(name), t, false, false, true, MirOwnershipKind::Owned, false, sp});
        return id;
    }

    [[nodiscard]] static auto pattern_to_lit_op(const std::string& lit) -> MirOperand {
        if (lit == "true") return MirConstBool{true};
        if (lit == "false") return MirConstBool{false};
        if (lit.size() >= 2 && lit.front() == '"' && lit.back() == '"') {
            return MirConstStr{lit.substr(1, lit.size() - 2), false};
        }
        if (lit.size() >= 4 && lit.starts_with("b'") && lit.back() == '\'') return MirConstByte{lit};
        if (lit.size() >= 3 && lit.front() == '\'' && lit.back() == '\'') return MirConstChar{lit};
        return MirConstInt{lit};
    }

    void lower_pending_matches(MirFn& fn) {
        if (fn.pending_matches.empty()) return;
        for (BlockId bb_id = 0; bb_id < fn.blocks.size(); ++bb_id) {
            std::size_t pm_pos = fn.blocks[bb_id].stmts.size();
            for (std::size_t si = 0; si < fn.blocks[bb_id].stmts.size(); ++si) {
                if (std::holds_alternative<MirStmtPendingMatch>(fn.blocks[bb_id].stmts[si])) {
                    pm_pos = si;
                    break;
                }
            }
            if (pm_pos == fn.blocks[bb_id].stmts.size()) continue;

            const auto pm_stmt = std::get<MirStmtPendingMatch>(fn.blocks[bb_id].stmts[pm_pos]);
            if (pm_stmt.pending_idx >= fn.pending_matches.size()) continue;
            const MirPendingMatchData pm = fn.pending_matches[pm_stmt.pending_idx];

            // Split off any trailing statements in bb_id after PendingMatch (normally none)
            BlockId join_bb = pm.after_bb;
            if (pm_pos + 1 < fn.blocks[bb_id].stmts.size()) {
                BlockId cont = add_fn_block(fn, "match_cont");
                fn.blocks[cont].stmts.assign(
                    std::make_move_iterator(fn.blocks[bb_id].stmts.begin() + static_cast<std::ptrdiff_t>(pm_pos + 1)),
                    std::make_move_iterator(fn.blocks[bb_id].stmts.end()));
                fn.blocks[cont].terminator = std::move(fn.blocks[bb_id].terminator);
                join_bb = cont;
            }
            fn.blocks[bb_id].stmts.resize(pm_pos);

            MirOperand target_copy = non_moving_copy(pm.target);
            LocalId target_local = kInvalidId;
            if (const auto* cp = std::get_if<MirOpCopy>(&target_copy)) target_local = cp->local;
            else if (const auto* pr = std::get_if<MirOpPlaceRead>(&target_copy); pr && pr->place.projections.empty()) {
                target_local = pr->place.base;
            } else {
                target_local = add_fn_temp(fn, "_match_target", pm.target_type, pm.span);
                fn.blocks[bb_id].stmts.push_back(MirStmtAssign{
                    MirPlace{target_local, {}}, MirRvUse{target_copy}, pm.span});
                target_copy = MirOpCopy{target_local};
            }

            BlockId no_match_bb = add_fn_block(fn, "match_unreachable");
            fn.blocks[no_match_bb].terminator = pm.is_expr
                ? MirTerminator{MirTermUnreachable{}}
                : MirTerminator{MirTermGoto{join_bb}};

            auto wire_arm_enter = [&](const MirPendingMatchArm& arm, BlockId fail_next) -> BlockId {
                if (arm.guard_entry_bb != kInvalidId && arm.guard_result.has_value()) {
                    fn.blocks[arm.guard_exit_bb].terminator = MirTermBranch{
                        *arm.guard_result, arm.body_entry_bb, fail_next};
                    return arm.guard_entry_bb;
                }
                return arm.body_entry_bb;
            };

            auto emit_pat_bindings = [&](BlockId bind_bb, const MirPendingMatchPattern& pat, const MirPendingMatchArm& arm) {
                auto& b_stmts = fn.blocks[bind_bb].stmts;
                if (pm.kind == IrMatchKind::Optional && !pat.binding_locals.empty() && pat.binding_locals[0] != kInvalidId) {
                    b_stmts.push_back(MirStmtAssign{
                        MirPlace{pat.binding_locals[0], {}}, MirRvUnwrapSome{target_copy}, arm.span});
                } else if (pm.kind == IrMatchKind::Fallible && !pat.binding_locals.empty() && pat.binding_locals[0] != kInvalidId) {
                    bool is_err = pat.is_err || pat.variant_name == "Err";
                    b_stmts.push_back(MirStmtAssign{
                        MirPlace{pat.binding_locals[0], {}},
                        is_err ? MirRValue{MirRvUnwrapErr{target_copy}} : MirRValue{MirRvUnwrapOk{target_copy}},
                        arm.span});
                } else if (pm.kind == IrMatchKind::Enum && !pat.binding_locals.empty()) {
                    for (std::size_t k = 0; k < pat.binding_locals.size(); ++k) {
                        LocalId bl = pat.binding_locals[k];
                        if (bl == kInvalidId) continue;
                        MirPlace src{target_local, {
                            MirProjDowncast{pat.variant_idx, pat.variant_name},
                            MirProjField{static_cast<std::uint32_t>(k), std::format("_{}", k)},
                        }};
                        b_stmts.push_back(MirStmtAssign{
                            MirPlace{bl, {}}, MirRvUse{MirOpPlaceRead{std::move(src), false}}, arm.span});
                    }
                } else if (pm.kind == IrMatchKind::Slice && pat.is_slice_pattern) {
                    for (std::size_t k = 0; k < pat.slice_head_locals.size(); ++k) {
                        LocalId hl = pat.slice_head_locals[k];
                        if (hl == kInvalidId) continue;
                        LocalId idx_l = add_fn_temp(fn, "_sh_idx", frontend::TypeId::Usize(), arm.span);
                        b_stmts.push_back(MirStmtAssign{MirPlace{idx_l, {}}, MirRvUse{MirConstInt{std::to_string(k)}}, arm.span});
                        b_stmts.push_back(MirStmtAssign{
                            MirPlace{hl, {}},
                            MirRvUse{MirOpPlaceRead{MirPlace{target_local, {MirProjIndex{idx_l}}}, false}},
                            arm.span});
                    }
                    if (pat.slice_has_rest && pat.slice_rest_local != kInvalidId) {
                        LocalId len_l = add_fn_temp(fn, "_slen", frontend::TypeId::Usize(), arm.span);
                        b_stmts.push_back(MirStmtAssign{MirPlace{len_l, {}}, MirRvLen{target_copy, false}, arm.span});
                        LocalId st_l = add_fn_temp(fn, "_rest_s", frontend::TypeId::Usize(), arm.span);
                        b_stmts.push_back(MirStmtAssign{
                            MirPlace{st_l, {}}, MirRvUse{MirConstInt{std::to_string(pat.slice_head_locals.size())}}, arm.span});
                        MirOperand end_op;
                        if (pat.slice_tail_locals.empty()) {
                            end_op = MirOpCopy{len_l};
                        } else {
                            LocalId tl = add_fn_temp(fn, "_rest_e", frontend::TypeId::Usize(), arm.span);
                            b_stmts.push_back(MirStmtAssign{
                                MirPlace{tl, {}},
                                MirRvBinary{"-", MirOpCopy{len_l}, MirConstInt{std::to_string(pat.slice_tail_locals.size())}, false, false},
                                arm.span});
                            end_op = MirOpCopy{tl};
                        }
                        b_stmts.push_back(MirStmtAssign{
                            MirPlace{pat.slice_rest_local, {}},
                            MirRvSliceRange{target_copy, MirOpCopy{st_l}, std::move(end_op)},
                            arm.span});
                    }
                    if (!pat.slice_tail_locals.empty()) {
                        LocalId len_l = add_fn_temp(fn, "_slen_t", frontend::TypeId::Usize(), arm.span);
                        b_stmts.push_back(MirStmtAssign{MirPlace{len_l, {}}, MirRvLen{target_copy, false}, arm.span});
                        for (std::size_t k = 0; k < pat.slice_tail_locals.size(); ++k) {
                            LocalId tl = pat.slice_tail_locals[k];
                            if (tl == kInvalidId) continue;
                            LocalId idx_l = add_fn_temp(fn, "_st_idx", frontend::TypeId::Usize(), arm.span);
                            std::size_t off = pat.slice_tail_locals.size() - k;
                            b_stmts.push_back(MirStmtAssign{
                                MirPlace{idx_l, {}},
                                MirRvBinary{"-", MirOpCopy{len_l}, MirConstInt{std::to_string(off)}, false, false},
                                arm.span});
                            b_stmts.push_back(MirStmtAssign{
                                MirPlace{tl, {}},
                                MirRvUse{MirOpPlaceRead{MirPlace{target_local, {MirProjIndex{idx_l}}}, false}},
                                arm.span});
                        }
                    }
                } else if (arm.is_catchall_binding && !pat.binding_locals.empty() && pat.binding_locals[0] != kInvalidId) {
                    b_stmts.push_back(MirStmtAssign{
                        MirPlace{pat.binding_locals[0], {}}, MirRvUse{target_copy}, arm.span});
                }
            };

            // Fast path: Decision-tree SwitchInt for unguarded single-pattern Enum matches
            bool can_switch_enum = (pm.kind == IrMatchKind::Enum && !pm.arms.empty());
            std::unordered_set<std::int64_t> seen_disc;
            for (const auto& arm : pm.arms) {
                if (arm.patterns.size() != 1 || arm.guard_entry_bb != kInvalidId) {
                    can_switch_enum = false;
                    break;
                }
                if (arm.patterns[0].variant_name != "_") {
                    std::int64_t dv = static_cast<std::int64_t>(arm.patterns[0].variant_idx);
                    if (!seen_disc.insert(dv).second) {
                        can_switch_enum = false;
                        break;
                    }
                }
            }
            if (can_switch_enum) {
                LocalId discr_l = add_fn_temp(fn, "_enum_tag", frontend::TypeId::Int32(), pm.span);
                fn.blocks[bb_id].stmts.push_back(MirStmtAssign{
                    MirPlace{discr_l, {}}, MirRvEnumDiscriminant{target_copy}, pm.span});
                std::vector<std::pair<std::int64_t, BlockId>> sw_targets;
                BlockId otherwise_bb = no_match_bb;
                for (const auto& arm : pm.arms) {
                    const auto& pat = arm.patterns[0];
                    if (pat.variant_name == "_") {
                        if (otherwise_bb == no_match_bb) otherwise_bb = arm.body_entry_bb;
                    } else {
                        BlockId bind_bb = add_fn_block(fn, std::format("match_bind_{}", pat.variant_name));
                        emit_pat_bindings(bind_bb, pat, arm);
                        fn.blocks[bind_bb].terminator = MirTermGoto{arm.body_entry_bb};
                        sw_targets.emplace_back(static_cast<std::int64_t>(pat.variant_idx), bind_bb);
                    }
                }
                fn.blocks[bb_id].terminator = MirTermSwitchInt{
                    MirOpCopy{discr_l}, std::move(sw_targets), otherwise_bb};
                continue;
            }

            // General decision-tree / branch chain
            std::vector<BlockId> arm_tests(pm.arms.size());
            for (std::size_t ai = 0; ai < pm.arms.size(); ++ai) {
                arm_tests[ai] = add_fn_block(fn, std::format("match_arm_test_{}", ai));
            }
            fn.blocks[bb_id].terminator = MirTermGoto{arm_tests.empty() ? no_match_bb : arm_tests[0]};

            for (std::size_t ai = 0; ai < pm.arms.size(); ++ai) {
                const auto& arm = pm.arms[ai];
                BlockId next_arm_bb = (ai + 1 < pm.arms.size()) ? arm_tests[ai + 1] : no_match_bb;
                BlockId cur_test = arm_tests[ai];

                if (arm.patterns.empty()) {
                    fn.blocks[cur_test].terminator = MirTermGoto{wire_arm_enter(arm, next_arm_bb)};
                    continue;
                }

                for (std::size_t pi = 0; pi < arm.patterns.size(); ++pi) {
                    const auto& pat = arm.patterns[pi];
                    BlockId next_pat_bb = (pi + 1 < arm.patterns.size())
                        ? add_fn_block(fn, std::format("match_pat_{}_{}", ai, pi + 1))
                        : next_arm_bb;

                    const bool is_wildcard = arm.is_catchall_binding ||
                        (pat.variant_name == "_" && pat.literal_val.empty() && !pat.is_range &&
                         !pat.is_slice_pattern && !pat.is_some && !pat.is_none && !pat.is_ok && !pat.is_err);

                    if (is_wildcard) {
                        BlockId bind_bb = add_fn_block(fn, std::format("match_wild_{}", ai));
                        emit_pat_bindings(bind_bb, pat, arm);
                        BlockId enter = wire_arm_enter(arm, next_pat_bb);
                        fn.blocks[bind_bb].terminator = MirTermGoto{enter};
                        fn.blocks[cur_test].terminator = MirTermGoto{bind_bb};
                        cur_test = next_pat_bb;
                        continue;
                    }

                    BlockId bind_bb = add_fn_block(fn, std::format("match_bind_{}_{}", ai, pi));
                    emit_pat_bindings(bind_bb, pat, arm);
                    BlockId enter = wire_arm_enter(arm, next_pat_bb);
                    fn.blocks[bind_bb].terminator = MirTermGoto{enter};

                    LocalId cond_l = add_fn_temp(fn, "_mcond", frontend::TypeId::Bool(), arm.span);
                    auto& t_stmts = fn.blocks[cur_test].stmts;

                    if (pm.kind == IrMatchKind::Optional) {
                        bool is_none = pat.is_none || pat.variant_name == "none";
                        LocalId some_l = add_fn_temp(fn, "_is_some", frontend::TypeId::Bool(), arm.span);
                        t_stmts.push_back(MirStmtAssign{MirPlace{some_l, {}}, MirRvIsSome{target_copy}, arm.span});
                        if (is_none) {
                            t_stmts.push_back(MirStmtAssign{
                                MirPlace{cond_l, {}}, MirRvUnary{"!", MirOpCopy{some_l}}, arm.span});
                        } else {
                            t_stmts.push_back(MirStmtAssign{MirPlace{cond_l, {}}, MirRvUse{MirOpCopy{some_l}}, arm.span});
                        }
                    } else if (pm.kind == IrMatchKind::Fallible) {
                        bool is_err = pat.is_err || pat.variant_name == "Err";
                        LocalId ok_l = add_fn_temp(fn, "_is_ok", frontend::TypeId::Bool(), arm.span);
                        t_stmts.push_back(MirStmtAssign{MirPlace{ok_l, {}}, MirRvIsOk{target_copy}, arm.span});
                        if (is_err) {
                            t_stmts.push_back(MirStmtAssign{
                                MirPlace{cond_l, {}}, MirRvUnary{"!", MirOpCopy{ok_l}}, arm.span});
                        } else {
                            t_stmts.push_back(MirStmtAssign{MirPlace{cond_l, {}}, MirRvUse{MirOpCopy{ok_l}}, arm.span});
                        }
                    } else if (pm.kind == IrMatchKind::Slice && pat.is_slice_pattern) {
                        LocalId len_l = add_fn_temp(fn, "_slen", frontend::TypeId::Usize(), arm.span);
                        t_stmts.push_back(MirStmtAssign{MirPlace{len_l, {}}, MirRvLen{target_copy, false}, arm.span});
                        std::size_t min_len = pat.slice_head_locals.size() + pat.slice_tail_locals.size();
                        t_stmts.push_back(MirStmtAssign{
                            MirPlace{cond_l, {}},
                            MirRvBinary{pat.slice_has_rest ? ">=" : "==", MirOpCopy{len_l}, MirConstInt{std::to_string(min_len)}, false, false},
                            arm.span});
                    } else if (pat.is_range) {
                        LocalId c1 = add_fn_temp(fn, "_rc1", frontend::TypeId::Bool(), arm.span);
                        LocalId c2 = add_fn_temp(fn, "_rc2", frontend::TypeId::Bool(), arm.span);
                        t_stmts.push_back(MirStmtAssign{
                            MirPlace{c1, {}},
                            MirRvBinary{">=", target_copy, pattern_to_lit_op(pat.range_start), false, false},
                            arm.span});
                        t_stmts.push_back(MirStmtAssign{
                            MirPlace{c2, {}},
                            MirRvBinary{pat.range_inclusive ? "<=" : "<", target_copy, pattern_to_lit_op(pat.range_end), false, false},
                            arm.span});
                        t_stmts.push_back(MirStmtAssign{
                            MirPlace{cond_l, {}},
                            MirRvBinary{"&&", MirOpCopy{c1}, MirOpCopy{c2}, false, false},
                            arm.span});
                    } else if (pm.kind == IrMatchKind::Enum) {
                        LocalId discr_l = add_fn_temp(fn, "_enum_tag", frontend::TypeId::Int32(), arm.span);
                        t_stmts.push_back(MirStmtAssign{
                            MirPlace{discr_l, {}}, MirRvEnumDiscriminant{target_copy}, arm.span});
                        t_stmts.push_back(MirStmtAssign{
                            MirPlace{cond_l, {}},
                            MirRvBinary{"==", MirOpCopy{discr_l}, MirConstInt{std::to_string(pat.variant_idx)}, false, false},
                            arm.span});
                    } else {
                        MirOperand rhs = !pat.literal_val.empty()
                            ? pattern_to_lit_op(pat.literal_val)
                            : pattern_to_lit_op(pat.variant_name);
                        t_stmts.push_back(MirStmtAssign{
                            MirPlace{cond_l, {}},
                            MirRvBinary{"==", target_copy, std::move(rhs), false, false},
                            arm.span});
                    }

                    fn.blocks[cur_test].terminator = MirTermBranch{MirOpCopy{cond_l}, bind_bb, next_pat_bb};
                    cur_test = next_pat_bb;
                }
            }
        }
    }

    void lower_pending_async_scopes(MirFn& fn) {
        if (fn.pending_async_scopes.empty()) return;
        (void)mir_.intern_sym("cfire_async_scope_create");
        (void)mir_.intern_sym("cfire_async_scope_post");
        (void)mir_.intern_sym("cfire_async_scope_defer");
        (void)mir_.intern_sym("cfire_async_scope_finish");
        (void)mir_.intern_sym("cfire_async_scope_release");

        for (auto& bb : fn.blocks) {
            for (std::size_t si = 0; si < bb.stmts.size(); ++si) {
                if (!std::holds_alternative<MirStmtPendingAsyncScope>(bb.stmts[si])) continue;
                const auto p_st = std::get<MirStmtPendingAsyncScope>(bb.stmts[si]);
                if (p_st.pending_idx >= fn.pending_async_scopes.size()) continue;
                const auto pas = fn.pending_async_scopes[p_st.pending_idx];

                bb.stmts[si] = MirStmtAsyncScopeOp{
                    MirStmtAsyncScopeOp::Kind::Create,
                    pas.scope_local,
                    pas.workers,
                    std::nullopt,
                    pas.span,
                    pas.result_elem_type,
                };

                if (pas.body_exit_bb < fn.blocks.size()) {
                    auto& ex_bb = fn.blocks[pas.body_exit_bb];
                    std::optional<MirPlace> dest;
                    if (pas.result_local.has_value()) dest = MirPlace{*pas.result_local, {}};
                    ex_bb.stmts.push_back(MirStmtAsyncScopeOp{
                        MirStmtAsyncScopeOp::Kind::Finish,
                        pas.scope_local,
                        std::nullopt,
                        std::move(dest),
                        pas.span,
                        pas.result_elem_type,
                    });
                    ex_bb.stmts.push_back(MirStmtAsyncScopeOp{
                        MirStmtAsyncScopeOp::Kind::Release,
                        pas.scope_local,
                        std::nullopt,
                        std::nullopt,
                        pas.span,
                        {},
                    });
                }
            }
        }
    }

    void lower_pending_closures(std::size_t fn_idx) {
        if (mir_.functions[fn_idx].pending_closures.empty()) return;
        for (std::size_t bi = 0; bi < mir_.functions[fn_idx].blocks.size(); ++bi) {
            for (std::size_t si = 0; si < mir_.functions[fn_idx].blocks[bi].stmts.size(); ++si) {
                auto* asg = std::get_if<MirStmtAssign>(&mir_.functions[fn_idx].blocks[bi].stmts[si]);
                if (!asg) continue;
                auto* mpc = std::get_if<MirRvMakePendingClosure>(&asg->rvalue);
                if (!mpc) continue;
                if (mpc->pending_idx >= mir_.functions[fn_idx].pending_closures.size()) continue;

                MirPendingClosureData pc = mir_.functions[fn_idx].pending_closures[mpc->pending_idx];
                if (!pc.body_fn) continue;

                ClosureId cid = static_cast<ClosureId>(mir_.closure_envs.size());
                SymId env_sym = mir_.intern_sym(std::format("__env_closure_{}", cid));
                SymId drop_sym = pc.captures.empty() ? kInvalidId : mir_.intern_sym(std::format("__drop_closure_{}", cid));
                MirClosureEnvDef env_def{
                    .id = cid,
                    .env_struct_sym = env_sym,
                    .fn_sym = pc.body_fn->sym,
                    .drop_sym = drop_sym,
                    .is_async = pc.is_async,
                    .is_escaping = pc.is_escaping,
                    .fields = {},
                };

                std::vector<MirStmt> pre_stmts;
                std::vector<MirOperand> cap_ops;
                std::unordered_map<LocalId, std::pair<std::uint32_t, std::string>> cap_map;

                auto is_refcounted_interior_handle = [&](frontend::TypeId ctid) -> bool {
                    if (!mir_.cf_types || !ctid.is_valid() || ctid.is_unknown()) return false;
                    const auto& ctd = mir_.cf_types->type_table.get(ctid);
                    std::string_view raw = !ctd.base_name.empty() ? std::string_view(ctd.base_name) : std::string_view(ctd.name);
                    if (auto bp = raw.find('['); bp != std::string_view::npos) raw = raw.substr(0, bp);
                    std::string_view ns;
                    std::string_view leaf;
                    if (auto dc = raw.rfind("::"); dc != std::string_view::npos) {
                        ns = raw.substr(0, dc);
                        leaf = raw.substr(dc + 2);
                    } else if (auto dot = raw.find('.'); dot != std::string_view::npos) {
                        ns = raw.substr(0, dot);
                        leaf = raw.substr(dot + 1);
                    } else {
                        return false;
                    }
                    std::string resolved_ns(ns);
                    if (ns == "cfire::webui" || ns == "webui") resolved_ns = "webui";
                    else if (ns == "cfire::http" || ns == "http") resolved_ns = "http";
                    else if (ns == "cfire::ai" || ns == "ai") resolved_ns = "ai";
                    else if (auto it = mir_.cf_types->core_aliases.find(std::string(ns));
                             it != mir_.cf_types->core_aliases.end()) {
                        resolved_ns = it->second;
                    }
                    return (resolved_ns == "webui" && leaf == "App") ||
                           (resolved_ns == "http" && leaf == "Router") ||
                           (resolved_ns == "ai" && (leaf == "Client" || leaf == "Agent" || leaf == "McpServer"));
                };

                for (std::uint32_t ci = 0; ci < pc.captures.size(); ++ci) {
                    const auto& cap = pc.captures[ci];
                    auto [is_view, is_text] = is_borrow_str_or_slice(mir_.cf_types, cap.type);
                    const bool handle_val_cap = is_refcounted_interior_handle(cap.type);
                    const bool materialize = !handle_val_cap && (pc.is_escaping || pc.is_async) && is_view && !cap.is_mut;
                    if (materialize) {
                        LocalId mat = add_fn_temp(mir_.functions[fn_idx], std::format("_cap_own_{}", ci), cap.type, pc.span);
                        MirOperand src_op = cap.outer_place
                            ? MirOperand{MirOpPlaceRead{*cap.outer_place, false}}
                            : MirOperand{MirOpCopy{cap.outer_local}};
                        pre_stmts.push_back(MirStmtAssign{
                            MirPlace{mat, {}},
                            MirRvMaterializeOwned{std::move(src_op), is_text},
                            pc.span,
                        });
                        cap_ops.push_back(MirOpMove{mat});
                    } else if (cap.outer_place) {
                        cap_ops.push_back(MirOperand{MirOpPlaceRead{*cap.outer_place, false}});
                    } else {
                        cap_ops.push_back((cap.is_mut && !handle_val_cap)
                            ? MirOperand{MirOpMutBorrow{cap.outer_local}}
                            : MirOperand{MirOpCopy{cap.outer_local}});
                    }
                    std::string fname = cap.debug_name.empty() ? std::format("_c{}", ci) : cap.debug_name;
                    cap_map[cap.inner_local] = {ci, fname};
                    env_def.fields.push_back(MirClosureEnvDef::Field{
                        std::move(fname), cap.type, cap.is_mut && !materialize && !handle_val_cap, materialize});
                }

                // Rewrite pc.body_fn to accept `_env` as param 0 and read/write captures via `_env.*`.
                MirFn cfn = std::move(*pc.body_fn);
                if (!cap_map.empty()) {
                    LocalId env_local = static_cast<LocalId>(cfn.locals.size());
                    cfn.locals.push_back(MirLocalDecl{
                        env_local, "_env", frontend::TypeId::Unknown(), false, true, false, MirOwnershipKind::Borrow, true, pc.span});
                    cfn.param_locals.insert(cfn.param_locals.begin(), env_local);
                    rewrite_closure_body_captures(cfn, env_local, cap_map);
                }
                cfn.is_lifted_closure = true;

                mir_.closure_envs.push_back(std::move(env_def));
                mir_.functions.push_back(std::move(cfn));

                // Update the MakePendingClosure assignment into MakeClosure
                asg->rvalue = MirRvMakeClosure{
                    .closure_id = cid,
                    .env_struct_sym = env_sym,
                    .fn_sym = mir_.closure_envs[cid].fn_sym,
                    .drop_sym = drop_sym,
                    .captures = std::move(cap_ops),
                };

                if (!pre_stmts.empty()) {
                    auto& stmts = mir_.functions[fn_idx].blocks[bi].stmts;
                    const std::size_t n_pre = pre_stmts.size();
                    stmts.insert(
                        stmts.begin() + static_cast<std::ptrdiff_t>(si),
                        std::make_move_iterator(pre_stmts.begin()),
                        std::make_move_iterator(pre_stmts.end()));
                    si += n_pre;
                }
            }
        }
    }

    void populate_metadata() {
        mir_.structs.reserve(hir_.structs.size());
        for (const auto& ir_st : hir_.structs) {
            std::string qn = ir_st.ast.package_name.empty()
                ? ir_st.ast.name
                : (ir_st.ast.package_name + "." + ir_st.ast.name);
            SymId sym = mir_.intern_sym(qn);

            MirStructMeta sm;
            sm.struct_sym = sym;
            sm.name = ir_st.ast.name;
            sm.package_name = ir_st.ast.package_name;
            sm.is_generic = !ir_st.ast.type_params.empty();
            sm.is_generic_template = sm.is_generic;
            sm.type_params.reserve(ir_st.ast.type_params.size());
            for (const auto& tp : ir_st.ast.type_params) sm.type_params.push_back(tp.name);
            sm.is_move_only = ir_st.ast.is_move_only;
            sm.has_drop = ir_st.ast.has_drop;
            sm.caps.equatable = ir_st.caps.equatable;
            sm.caps.ordered = ir_st.caps.ordered;
            sm.caps.hashable = ir_st.caps.hashable;
            sm.caps.formattable = ir_st.caps.formattable;
            sm.caps.has_custom_to_string = ir_st.caps.has_custom_to_string;
            for (const auto& fn : hir_.functions) {
                if (fn.ast.receiver && fn.ast.receiver->type.name == ir_st.ast.name) {
                    if (fn.ast.name == "eq") sm.caps.has_custom_eq = true;
                    else if (fn.ast.name == "less") sm.caps.has_custom_less = true;
                    else if (fn.ast.name == "hash") sm.caps.has_custom_hash = true;
                }
            }

            const std::vector<frontend::StructTagInfo>* tags_vec = nullptr;
            if (mir_.cf_types) {
                if (auto it = mir_.cf_types->struct_tags.find(ir_st.ast.name); it != mir_.cf_types->struct_tags.end()) {
                    tags_vec = &it->second;
                }
            }

            bool all_val_fields = !(ir_st.ast.has_drop || ir_st.ast.is_move_only);
            for (std::size_t fi = 0; fi < ir_st.ast.fields.size(); ++fi) {
                const auto& fld = ir_st.ast.fields[fi];
                MirFieldMeta fm;
                fm.name = fld.name;
                fm.type = fi < ir_st.field_types.size() ? ir_st.field_types[fi] : frontend::TypeId::Unknown();
                fm.raw_tag = fld.raw_tag;
                if (fld.type.is_ptr || fld.type.is_mut_ptr || fld.type.is_fn || !fld.type.smart_wrap.empty() ||
                    fld.type.name.starts_with("abi.") || fld.type.name.starts_with("abi::")) {
                    all_val_fields = false;
                }
                if (tags_vec && fi < tags_vec->size()) {
                    const auto& ti = (*tags_vec)[fi];
                    fm.json_key = ti.json_key;
                    fm.cli_long = ti.cli_long;
                    fm.cli_short = ti.cli_short;
                    fm.cli_help = ti.cli_help;
                    fm.db_column = ti.db_column;
                    if (auto dit = ti.custom_tags.find("default"); dit != ti.custom_tags.end()) {
                        fm.default_val = dit->second;
                    }
                    if (auto descit = ti.custom_tags.find("desc"); descit != ti.custom_tags.end()) {
                        fm.desc = descit->second;
                    }
                    if (!ti.cli_long.empty() || !ti.cli_short.empty()) sm.caps.emit_cli = true;
                    if (!ti.json_key.empty()) sm.caps.emit_json = true;
                    if (!ti.db_column.empty()) sm.caps.emit_sqlite = true;
                    fm.validation.has_rules = ti.validation.has_rules;
                    fm.validation.has_min = ti.validation.has_min;
                    fm.validation.min_raw = ti.validation.min_raw;
                    fm.validation.min_num = ti.validation.min_num;
                    fm.validation.has_max = ti.validation.has_max;
                    fm.validation.max_raw = ti.validation.max_raw;
                    fm.validation.max_num = ti.validation.max_num;
                    fm.validation.has_min_len = ti.validation.has_min_len;
                    fm.validation.min_len = ti.validation.min_len;
                    fm.validation.has_max_len = ti.validation.has_max_len;
                    fm.validation.max_len = ti.validation.max_len;
                    fm.validation.non_empty = ti.validation.non_empty;
                    fm.validation.oneof = ti.validation.oneof;
                }
                sm.fields.push_back(std::move(fm));
            }
            sm.caps.emit_arbitrary = !sm.is_generic && all_val_fields;
            mir_.structs.push_back(std::move(sm));
        }

        mir_.enums.reserve(hir_.enums.size());
        for (const auto& ir_en : hir_.enums) {
            std::string qn = ir_en.ast.package_name.empty()
                ? ir_en.ast.name
                : (ir_en.ast.package_name + "." + ir_en.ast.name);
            SymId sym = mir_.intern_sym(qn);

            MirEnumMeta em;
            em.enum_sym = sym;
            em.name = ir_en.ast.name;
            em.package_name = ir_en.ast.package_name;
            em.is_generic = !ir_en.ast.type_params.empty();
            em.is_generic_template = em.is_generic;
            em.type_params.reserve(ir_en.ast.type_params.size());
            for (const auto& tp : ir_en.ast.type_params) em.type_params.push_back(tp.name);
            em.caps.equatable = ir_en.caps.equatable;
            em.caps.ordered = ir_en.caps.ordered;
            em.caps.hashable = ir_en.caps.hashable;
            em.caps.formattable = ir_en.caps.formattable;
            em.caps.has_custom_to_string = ir_en.caps.has_custom_to_string;
            for (std::uint32_t vi = 0; vi < ir_en.ast.variants.size(); ++vi) {
                const auto& v = ir_en.ast.variants[vi];
                if (!v.payload_types.empty()) em.is_tagged_union = true;
                MirEnumVariantMeta vm;
                vm.discriminant = vi;
                vm.name = v.name;
                if (mir_.cf_types) {
                    for (const auto& pt : v.payload_types) {
                        vm.payload_types.push_back(
                            frontend::detail::resolve_decl_typeref_for_caps(*mir_.cf_types, pt, ir_en.ast.package_name, nullptr));
                    }
                }
                em.variants.push_back(std::move(vm));
            }
            mir_.enums.push_back(std::move(em));
        }

        bool has_cpp_or_surface_imp = false;
        if (mir_.cf_types) {
            for (const auto& imp : mir_.cf_types->ast.imports) {
                if (imp.is_foreign() || imp.path == "ext:gfx/surface") {
                    has_cpp_or_surface_imp = true;
                    break;
                }
            }
        }
        for (std::size_t ti = 0; ti < hir_.tests.size(); ++ti) {
            const auto& td = hir_.tests[ti];
            MirTestDescriptor md;
            md.sym = mir_.intern_sym(std::format("test_desc_{}_{}", ti, td.ast.name));
            md.fn_sym = mir_.intern_sym(std::format("test_fn_{}_{}", ti, td.ast.name));
            md.test_name = td.ast.name;
            md.is_fuzz = td.ast.is_fuzz;
            md.is_bench = td.ast.is_bench;
            md.check_fd_leak = !has_cpp_or_surface_imp && !td.ast.is_fuzz && !td.ast.is_bench;
            md.span = IrSpan{td.ast.source_path, td.ast.line, 1};
            mir_.tests.push_back(std::move(md));
        }
    }
};

} // namespace mir3b_detail

CFIRE_MIR_LOWER_INLINE void lower_mir_3b(MirProgram& mir, const IrProgram& hir) {
    mir3b_detail::MirLowerer3B lowerer(mir, hir);
    lowerer.run();
}

[[nodiscard]] CFIRE_MIR_LOWER_INLINE auto lower_to_mir(const IrProgram& hir) -> MirProgram {
    MirProgram mir = lower_mir_3a(hir);
    lower_mir_3b(mir, hir);
    return mir;
}

} // namespace cfire::ir
