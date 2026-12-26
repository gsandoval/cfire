// src/ir/mir_lower_3a.hpp — Stage 3A Lowering: Typed HIR -> CFG MIR + Explicit Defers/Ownership/Format/Loops

#include <algorithm>
#include <cctype>
#include <format>
#include <unordered_map>
#include <unordered_set>

namespace cfire::ir {

namespace mir3a_detail {

[[nodiscard]] inline auto parse_mir_fmt_spec(std::string_view spec) -> MirFmtSpec {
    MirFmtSpec s{};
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
    if (pos < spec.size() && (spec[pos] == '+' || spec[pos] == '-' || spec[pos] == ' ')) {
        s.sign = spec[pos++];
    }
    if (pos < spec.size() && spec[pos] == '#') {
        s.alt = true;
        ++pos;
    }
    if (pos < spec.size() && spec[pos] == '0') {
        s.zero = true;
        ++pos;
    }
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
    if (pos < spec.size()) {
        s.type = spec[pos];
    }
    return s;
}

class MirLowerer3A {
public:
    MirLowerer3A(const IrProgram& hir) : hir_(hir) {}

    [[nodiscard]] auto run() -> MirProgram {
        prog_.stage = MirStage::Stage3A;
        prog_.test_mode = hir_.test_mode;
        prog_.has_cpp_interop = hir_.has_cpp_interop;
        prog_.cf_types = hir_.cf;

        for (const auto& st : hir_.structs) {
            std::string qn = st.ast.package_name.empty() ? st.ast.name : (st.ast.package_name + "." + st.ast.name);
            SymId sym = prog_.intern_sym(qn);
            struct_syms_[st.ast.name] = sym;
            struct_syms_[qn] = sym;
        }
        for (const auto& en : hir_.enums) {
            std::string qn = en.ast.package_name.empty() ? en.ast.name : (en.ast.package_name + "." + en.ast.name);
            SymId sym = prog_.intern_sym(qn);
            enum_syms_[en.ast.name] = sym;
            enum_syms_[qn] = sym;
        }
        for (const auto& gv : hir_.globals) {
            SymId sym = prog_.intern_sym(gv.cpp_symbol.empty() ? gv.ast.name : gv.cpp_symbol);
            global_syms_[gv.ast.name] = sym;
            if (!gv.cpp_symbol.empty()) global_syms_[gv.cpp_symbol] = sym;
        }
        for (const auto& fn : hir_.functions) {
            std::string key = fn.cpp_symbol.empty() ? fn.ast.name : fn.cpp_symbol;
            SymId sym = prog_.intern_sym(key);
            fn_syms_[key] = sym;
            if (!fn.ast.package_name.empty()) {
                fn_syms_[fn.ast.package_name + "." + fn.ast.name] = sym;
            }
            if (!fn_syms_.contains(fn.ast.name)) fn_syms_[fn.ast.name] = sym;
        }

        struct RuntimeGlobalInit {
            SymId sym = kInvalidId;
            const IrGlobalVarDecl* gv = nullptr;
        };
        std::vector<RuntimeGlobalInit> runtime_globals;
        for (const auto& gv : hir_.globals) {
            MirGlobal mg;
            mg.sym = prog_.intern_sym(gv.cpp_symbol.empty() ? gv.ast.name : gv.cpp_symbol);
            mg.debug_name = gv.ast.name;
            mg.package_name = gv.ast.package_name;
            mg.type = gv.type;
            mg.is_mut = gv.ast.is_mut;
            mg.is_stdlib = gv.ast.is_stdlib;
            mg.span = IrSpan{gv.ast.source_path, gv.ast.line, 1};
            bool has_const_lit = false;
            if (gv.value) {
                if (const auto* lit = std::get_if<IrLiteral>(&gv.value->node)) {
                    if (lit->kind == frontend::TokenKind::Int) { mg.init = MirRvUse{MirConstInt{lit->value}}; has_const_lit = true; }
                    else if (lit->kind == frontend::TokenKind::Float) { mg.init = MirRvUse{MirConstFloat{lit->value}}; has_const_lit = true; }
                    else if (lit->kind == frontend::TokenKind::KwTrue || lit->kind == frontend::TokenKind::KwFalse) {
                        mg.init = MirRvUse{MirConstBool{lit->kind == frontend::TokenKind::KwTrue}};
                        has_const_lit = true;
                    }
                    else if (lit->kind == frontend::TokenKind::String || lit->kind == frontend::TokenKind::RawString) {
                        mg.init = MirRvUse{MirConstStr{lit->value, lit->kind == frontend::TokenKind::RawString}};
                        has_const_lit = true;
                    }
                }
            }
            if (gv.value && !has_const_lit) {
                runtime_globals.push_back(RuntimeGlobalInit{mg.sym, &gv});
            }
            prog_.globals.push_back(std::move(mg));
        }

        if (!runtime_globals.empty()) {
            MirFn gf;
            gf.sym = prog_.intern_sym("__cfire_init_globals");
            gf.debug_name = "__cfire_init_globals";
            gf.is_global_init = true;
            gf.return_type = frontend::TypeId::Void();
            const IrGlobalVarDecl* first_gv = runtime_globals.front().gv;
            gf.span = IrSpan{first_gv->ast.source_path, first_gv->ast.line, 1};

            FnBuilder gb(*this, gf, false, nullptr);
            BlockId entry = gb.new_block("entry");
            gb.cur_bb_ = entry;
            for (const auto& rg : runtime_globals) {
                IrSpan gsp{rg.gv->ast.source_path, rg.gv->ast.line, 1};
                LocalId tmp = gb.new_local(rg.gv->ast.name + "_init", rg.gv->type, false, false, true, MirOwnershipKind::Owned, false, gsp);
                MirRValue rv = gb.lower_expr_rvalue(rg.gv->value, tmp);
                if (!gb.rv_already_assigned_) {
                    gb.push_stmt(MirStmtAssign{MirPlace{tmp, {}}, std::move(rv), gsp});
                }
                gb.rv_already_assigned_ = false;
                gb.push_stmt(MirStmtAssign{MirPlace{kInvalidId, {}, rg.sym}, MirRvUse{MirOpMove{tmp}}, gsp});
            }
            gb.finalize_cfg(gf.span, false);
            prog_.functions.push_back(std::move(gf));
        }

        for (const auto& ir_fn : hir_.functions) {
            prog_.functions.push_back(lower_fn(ir_fn));
        }

        for (std::size_t ti = 0; ti < hir_.tests.size(); ++ti) {
            prog_.functions.push_back(lower_test_fn(hir_.tests[ti], ti));
        }

        return std::move(prog_);
    }

    [[nodiscard]] auto intern_struct(std::string_view name) -> SymId {
        if (auto it = struct_syms_.find(std::string(name)); it != struct_syms_.end()) return it->second;
        SymId s = prog_.intern_sym(name);
        struct_syms_[std::string(name)] = s;
        return s;
    }

    [[nodiscard]] auto intern_enum(std::string_view name) -> SymId {
        if (auto it = enum_syms_.find(std::string(name)); it != enum_syms_.end()) return it->second;
        SymId s = prog_.intern_sym(name);
        enum_syms_[std::string(name)] = s;
        return s;
    }

    [[nodiscard]] auto try_enum_variant_idx(std::string_view enum_name, std::string_view var_name) const -> std::optional<std::uint32_t> {
        if (!hir_.cf) return std::nullopt;
        std::string ename(enum_name);
        auto it = hir_.cf->enums.find(ename);
        std::string resolved = ename;
        if (it == hir_.cf->enums.end()) {
            resolved = ir::resolve_alias_target_name(hir_.cf, ename);
            if (resolved != ename) {
                it = hir_.cf->enums.find(resolved);
            }
        }
        if (it != hir_.cf->enums.end()) {
            for (std::uint32_t i = 0; i < it->second.variants.size(); ++i) {
                if (it->second.variants[i].name == var_name) return i;
            }
        }
        for (const auto& en : hir_.enums) {
            if (en.ast.name == ename || (en.ast.package_name + "." + en.ast.name) == ename || en.ast.name == resolved) {
                for (std::uint32_t i = 0; i < en.ast.variants.size(); ++i) {
                    if (en.ast.variants[i].name == var_name) return i;
                }
            }
        }
        std::string estrip = frontend::CheckedFile::strip_pkg_mangle(ename);
        std::string rstrip = frontend::CheckedFile::strip_pkg_mangle(resolved);
        for (const auto& en : hir_.enums) {
            std::string nstrip = frontend::CheckedFile::strip_pkg_mangle(en.ast.name);
            if (nstrip == estrip || nstrip == rstrip) {
                for (std::uint32_t i = 0; i < en.ast.variants.size(); ++i) {
                    if (en.ast.variants[i].name == var_name) return i;
                }
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] auto enum_variant_idx(std::string_view enum_name, std::string_view var_name) const -> std::uint32_t {
        return try_enum_variant_idx(enum_name, var_name).value_or(0);
    }

    [[nodiscard]] auto intern_fn(std::string_view sym_name) -> SymId {
        std::string k(sym_name);
        if (auto it = fn_syms_.find(k); it != fn_syms_.end()) return it->second;
        SymId s = prog_.intern_sym(k);
        fn_syms_[k] = s;
        return s;
    }

    [[nodiscard]] auto intern_global(std::string_view sym_name) -> SymId {
        std::string k(sym_name);
        if (auto it = global_syms_.find(k); it != global_syms_.end()) return it->second;
        SymId s = prog_.intern_sym(k);
        global_syms_[k] = s;
        return s;
    }

    [[nodiscard]] auto resolve_type_args(
        const std::vector<frontend::TypeRef>& refs,
        const std::unordered_map<std::string, frontend::TypeId>* tp_env = nullptr
    ) const -> std::vector<frontend::TypeId> {
        std::vector<frontend::TypeId> out;
        if (!hir_.cf || refs.empty()) return out;
        out.reserve(refs.size());
        for (const auto& tr : refs) {
            out.push_back(hir_.cf->type_table.from_typeref(tr, tp_env));
        }
        return out;
    }

    const IrProgram& hir_;
    MirProgram prog_{};
    std::unordered_map<std::string, SymId> struct_syms_{};
    std::unordered_map<std::string, SymId> enum_syms_{};
    std::unordered_map<std::string, SymId> fn_syms_{};
    std::unordered_map<std::string, SymId> global_syms_{};

private:
    class FnBuilder {
    public:
        FnBuilder(MirLowerer3A& owner, MirFn& fn, bool is_test_ctx, FnBuilder* enclosing = nullptr)
            : owner_(owner), fn_(fn), is_test_ctx_(is_test_ctx), enclosing_(enclosing) {
            if (enclosing_) fn_type_params_ = enclosing_->fn_type_params_;
            if (owner_.hir_.cf) {
                for (const auto& tp : fn_.type_params) {
                    if (!tp.empty()) fn_type_params_[tp] = owner_.hir_.cf->type_table.make_type_param(tp);
                }
            }
            push_scope();
        }

        void push_scope() {
            scopes_.emplace_back();
            scope_locals_.emplace_back();
            defer_frames_.push_back(DeferFrame{loop_stack_.size(), {}});
        }

        void emit_scope_storage_dead(std::size_t frame_idx, const IrSpan& span) {
            if (is_terminated() || frame_idx == 0 || frame_idx >= scope_locals_.size()) return;
            const auto& locs = scope_locals_[frame_idx];
            for (auto it = locs.rbegin(); it != locs.rend(); ++it) {
                push_stmt(MirStmtStorageDead{*it, span});
            }
        }

        void pop_scope(const IrSpan& span) {
            if (!defer_frames_.empty()) {
                if (!is_terminated()) {
                    emit_frame_defers(defer_frames_.back(), span);
                }
                defer_frames_.pop_back();
            }
            if (scope_locals_.size() > 1) {
                emit_scope_storage_dead(scope_locals_.size() - 1, span);
            }
            if (!scope_locals_.empty()) scope_locals_.pop_back();
            if (!scopes_.empty()) scopes_.pop_back();
        }

        [[nodiscard]] auto new_local(
            std::string debug_name,
            frontend::TypeId type,
            bool is_mut,
            bool is_param,
            bool is_temp,
            MirOwnershipKind own,
            bool persistent_view,
            const IrSpan& sp
        ) -> LocalId {
            LocalId id = static_cast<LocalId>(fn_.locals.size());
            if (debug_name.empty() || debug_name == "_") {
                debug_name = is_temp ? std::format("_t{}", id) : std::format("_discard_{}", id);
            }
            fn_.locals.push_back(MirLocalDecl{
                .id = id,
                .debug_name = std::move(debug_name),
                .type = type,
                .is_mut = is_mut,
                .is_param = is_param,
                .is_temp = is_temp,
                .ownership = own,
                .is_persistent_view = persistent_view,
                .span = sp,
            });
            return id;
        }

        void bind_local(const std::string& name, LocalId id) {
            if (!name.empty() && name != "_" && !scopes_.empty()) {
                scopes_.back()[name] = id;
            }
            if (!scope_locals_.empty() && id < fn_.locals.size() && !fn_.locals[id].is_param) {
                auto& frame = scope_locals_.back();
                if (std::find(frame.begin(), frame.end(), id) == frame.end()) {
                    frame.push_back(id);
                }
            }
        }

        [[nodiscard]] auto lookup_local(std::string_view name) -> LocalId {
            std::string k(name);
            for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
                if (auto found = it->find(k); found != it->end()) return found->second;
            }
            if (enclosing_ != nullptr && active_pending_closure_ != nullptr) {
                LocalId outer_id = enclosing_->lookup_local(name);
                if (outer_id != kInvalidId) {
                    for (const auto& c : active_pending_closure_->captures) {
                        if (c.outer_local == outer_id) return c.inner_local;
                    }
                    const auto& od = enclosing_->fn_.locals[outer_id];
                    LocalId proxy = new_local(od.debug_name, od.type, od.is_mut, false, false, od.ownership, od.is_persistent_view, od.span);
                    active_pending_closure_->captures.push_back(MirClosureCaptureRef{
                        .inner_local = proxy,
                        .outer_local = outer_id,
                        .debug_name = od.debug_name,
                        .type = od.type,
                        .is_mut = od.is_mut,
                    });
                    if (!scopes_.empty()) scopes_.front()[k] = proxy;
                    return proxy;
                }
            }
            return kInvalidId;
        }

        [[nodiscard]] auto new_block(std::string label) -> BlockId {
            BlockId id = static_cast<BlockId>(fn_.blocks.size());
            fn_.blocks.push_back(MirBasicBlock{id, std::move(label), {}, MirTermNone{}});
            return id;
        }

        [[nodiscard]] auto is_terminated() const -> bool {
            return !std::holds_alternative<MirTermNone>(fn_.blocks[cur_bb_].terminator);
        }

        void push_stmt(MirStmt st) {
            if (is_terminated()) {
                cur_bb_ = new_block("dead");
            }
            fn_.blocks[cur_bb_].stmts.push_back(std::move(st));
        }

        void set_term(MirTerminator tm) {
            if (is_terminated()) return;
            fn_.blocks[cur_bb_].terminator = std::move(tm);
        }

        void terminate_goto(BlockId target) {
            if (!is_terminated()) set_term(MirTermGoto{target});
        }

        void finalize_cfg(const IrSpan& end_span, bool default_zero_int) {
            if (!is_terminated()) {
                unwind_defers_from(0, end_span);
                if (default_zero_int) {
                    set_term(MirTermReturn{MirConstInt{"0"}, end_span});
                } else {
                    set_term(MirTermReturn{std::nullopt, end_span});
                }
            }
            for (auto& bb : fn_.blocks) {
                if (std::holds_alternative<MirTermNone>(bb.terminator)) {
                    bb.terminator = MirTermUnreachable{};
                }
            }
        }

        void lower_stmt_list(const std::vector<IrStmtPtr>& stmts) {
            for (const auto& s : stmts) {
                lower_stmt(s);
            }
        }

        void lower_stmt(const IrStmtPtr& s) {
            if (!s) return;
            const IrSpan& sp = s->span;
            std::visit([&](const auto& st) {
                using T = std::decay_t<decltype(st)>;
                if constexpr (std::is_same_v<T, IrVarDecl>) {
                    const IrExprPtr* eff_init = &st.init;
                    bool own_copy = false;
                    bool own_text = st.force_owned_text;
                    if (st.init) {
                        if (const auto* oc = std::get_if<IrOwnCopy>(&st.init->node)) {
                            own_copy = true;
                            own_text = own_text || oc->is_text;
                            eff_init = &oc->inner;
                        }
                    }
                    bool is_str_borrow = false;
                    bool is_slice_borrow = false;
                    if (owner_.hir_.cf && st.type.is_valid()) {
                        const auto& td = owner_.hir_.cf->type_table.get(st.type);
                        is_str_borrow = (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str()) ||
                                        st.force_str_view;
                        is_slice_borrow = (td.kind == frontend::TypeKind::Slice && st.force_slice_view) ||
                                          (td.kind == frontend::TypeKind::Borrow && td.elem_type.is_valid() &&
                                           owner_.hir_.cf->type_table.get(td.elem_type).kind == frontend::TypeKind::Slice);
                    }
                    bool persistent_view = false;
                    if (!st.is_mut && !own_text && !st.force_owned_slice && *eff_init) {
                        if (is_str_borrow) {
                            persistent_view = st.force_str_view || is_provably_persistent_view_init(*eff_init, true);
                        } else if (is_slice_borrow) {
                            persistent_view = st.force_slice_view || is_provably_persistent_view_init(*eff_init, false);
                        }
                    }
                    MirOwnershipKind own = persistent_view ? MirOwnershipKind::Borrow : MirOwnershipKind::Owned;
                    LocalId lid = new_local(st.name, st.type, st.is_mut, false, false, own, persistent_view, sp);
                    bind_local(st.name, lid);
                    push_stmt(MirStmtStorageLive{lid, sp});

                    if (*eff_init) {
                        const bool needs_materialize = own_copy ||
                            ((is_str_borrow || is_slice_borrow) && !persistent_view);
                        if (needs_materialize) {
                            MirOperand init_op = lower_expr_to_op(*eff_init);
                            push_stmt(MirStmtAssign{
                                MirPlace{lid, {}},
                                MirRvMaterializeOwned{std::move(init_op), is_str_borrow || own_text},
                                sp,
                            });
                        } else {
                            MirRValue rv = lower_expr_rvalue(*eff_init, lid);
                            if (!rv_already_assigned_) {
                                push_stmt(MirStmtAssign{MirPlace{lid, {}}, std::move(rv), sp});
                            }
                            rv_already_assigned_ = false;
                        }
                    }
                } else if constexpr (std::is_same_v<T, IrDestructureDecl>) {
                    MirOperand init_op = lower_expr_to_op(st.init);
                    for (std::size_t i = 0; i < st.bindings.size(); ++i) {
                        const auto& b = st.bindings[i];
                        LocalId bl = new_local(b.name, b.type, b.is_mut, false, false, MirOwnershipKind::Owned, false, sp);
                        bind_local(b.name, bl);
                        push_stmt(MirStmtStorageLive{bl, sp});
                        MirPlace tup_place = op_to_place(init_op, b.type, sp);
                        tup_place.projections.push_back(MirProjTupleElem{static_cast<std::uint32_t>(i)});
                        push_stmt(MirStmtAssign{
                            MirPlace{bl, {}},
                            MirRvUse{MirOpPlaceRead{std::move(tup_place), false}},
                            sp,
                        });
                    }
                } else if constexpr (std::is_same_v<T, IrDestructureAssign>) {
                    MirOperand rhs = lower_expr_to_op(st.value);
                    for (std::size_t i = 0; i < st.targets.size(); ++i) {
                        if (st.targets[i].is_discard || !st.targets[i].expr) continue;
                        MirPlace dst = lower_place(st.targets[i].expr, true);
                        MirPlace src = op_to_place(rhs, st.targets[i].expr->type, sp);
                        src.projections.push_back(MirProjTupleElem{static_cast<std::uint32_t>(i)});
                        assign_compound(std::move(dst), st.op, MirOpPlaceRead{std::move(src), false}, sp);
                    }
                } else if constexpr (std::is_same_v<T, IrAssign>) {
                    if (st.target && std::holds_alternative<IrDiscardRef>(st.target->node)) {
                        (void)lower_expr_to_op(st.value);
                        return;
                    }
                    MirPlace dst = lower_place(st.target, true);
                    MirOperand rhs = lower_expr_to_op(st.value);
                    assign_compound(std::move(dst), st.op, std::move(rhs), sp);
                } else if constexpr (std::is_same_v<T, IrExprStmt>) {
                    if (st.expr) {
                        if (const auto* id = std::get_if<IrLocalRef>(&st.expr->node)) {
                            if (id->name == "break") { emit_break(sp); return; }
                            if (id->name == "continue") { emit_continue(sp); return; }
                        }
                        (void)lower_expr_to_op(st.expr);
                    }
                } else if constexpr (std::is_same_v<T, IrReturn>) {
                    std::optional<MirOperand> ret_op;
                    if (st.value) {
                        MirOperand val_op = lower_expr_to_op(st.value);
                        LocalId rtmp = new_local("_ret", st.value->type, false, false, true, MirOwnershipKind::Owned, false, sp);
                        push_stmt(MirStmtAssign{MirPlace{rtmp, {}}, MirRvUse{std::move(val_op)}, sp});
                        ret_op = MirOpMove{rtmp};
                    }
                    unwind_defers_from(0, sp);
                    set_term(MirTermReturn{std::move(ret_op), sp});
                } else if constexpr (std::is_same_v<T, IrDefer>) {
                    if (active_async_scope_ != kInvalidId) {
                        MirPendingClosureData pc;
                        pc.idx = static_cast<std::uint32_t>(fn_.pending_closures.size());
                        pc.is_async = false;
                        pc.is_escaping = false;
                        pc.return_type = frontend::TypeId::Void();
                        pc.span = sp;
                        auto cfn = std::make_shared<MirFn>();
                        cfn->sym = owner_.intern_fn(std::format("{}$async_defer_{}", owner_.prog_.sym_name(fn_.sym), pc.idx));
                        cfn->debug_name = std::string(owner_.prog_.sym_name(cfn->sym));
                        cfn->package_name = fn_.package_name;
                        cfn->is_stdlib = fn_.is_stdlib;
                        cfn->return_type = frontend::TypeId::Void();
                        cfn->is_lifted_closure = true;
                        cfn->span = sp;
                        {
                            FnBuilder cb(owner_, *cfn, is_test_ctx_, this);
                            cb.active_pending_closure_ = &pc;
                            BlockId entry = cb.new_block("entry");
                            cb.cur_bb_ = entry;
                            if (!st.body.empty()) cb.lower_stmt_list(st.body);
                            else if (st.call) (void)cb.lower_expr_to_op(st.call);
                            cb.finalize_cfg(sp, false);
                        }
                        pc.body_fn = std::move(cfn);
                        fn_.pending_closures.push_back(std::move(pc));
                        std::uint32_t pidx = static_cast<std::uint32_t>(fn_.pending_closures.size() - 1);
                        LocalId cl_tmp = new_local("_defer_cl", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
                        push_stmt(MirStmtAssign{MirPlace{cl_tmp, {}}, MirRvMakePendingClosure{pidx}, sp});
                        push_stmt(MirStmtAsyncScopeOp{
                            MirStmtAsyncScopeOp::Kind::Defer,
                            active_async_scope_,
                            MirOpMove{cl_tmp},
                            std::nullopt,
                            sp,
                        });
                    } else if (!defer_frames_.empty()) {
                        defer_frames_.back().defers.push_back(&st);
                    }
                } else if constexpr (std::is_same_v<T, IrBreak>) {
                    emit_break(sp);
                } else if constexpr (std::is_same_v<T, IrContinue>) {
                    emit_continue(sp);
                } else if constexpr (std::is_same_v<T, IrIf>) {
                    lower_if_stmt(st, sp);
                } else if constexpr (std::is_same_v<T, IrFor>) {
                    lower_for_stmt(st, sp);
                } else if constexpr (std::is_same_v<T, IrMatch>) {
                    lower_match_common(st.target, st.target_type, st.kind, st.enum_name, st.is_move, st.arms, false, std::nullopt, sp);
                } else if constexpr (std::is_same_v<T, IrAsyncScope>) {
                    lower_async_scope(st, sp);
                }
            }, s->node);
        }

        MirLowerer3A& owner_;
        MirFn& fn_;
        bool is_test_ctx_ = false;
        FnBuilder* enclosing_ = nullptr;
        std::unordered_map<std::string, frontend::TypeId> fn_type_params_{};
        MirPendingClosureData* active_pending_closure_ = nullptr;
        LocalId active_async_scope_ = kInvalidId;
        frontend::TypeId active_async_result_elem_type_{};
        BlockId cur_bb_ = 0;
        bool rv_already_assigned_ = false;

        struct DeferFrame {
            std::size_t loop_depth = 0;
            std::vector<const IrDefer*> defers{};
        };
        struct LoopTargets {
            BlockId continue_bb = kInvalidId;
            BlockId exit_bb = kInvalidId;
            std::size_t defer_frame_base = 0;
        };

        std::vector<std::unordered_map<std::string, LocalId>> scopes_{};
        std::vector<std::vector<LocalId>> scope_locals_{};
        std::vector<DeferFrame> defer_frames_{};
        std::vector<LoopTargets> loop_stack_{};

        void emit_frame_defers(const DeferFrame& frame, const IrSpan& sp) {
            auto defers = frame.defers;
            for (auto it = defers.rbegin(); it != defers.rend(); ++it) {
                const IrDefer* df = *it;
                if (!df) continue;
                push_scope();
                if (!df->body.empty()) {
                    lower_stmt_list(df->body);
                } else if (df->call) {
                    (void)lower_expr_to_op(df->call);
                }
                if (scope_locals_.size() > 1) {
                    emit_scope_storage_dead(scope_locals_.size() - 1, sp);
                }
                if (!scope_locals_.empty()) scope_locals_.pop_back();
                if (!scopes_.empty()) scopes_.pop_back();
                if (!defer_frames_.empty()) defer_frames_.pop_back();
                (void)sp;
            }
        }

        void unwind_defers_from(std::size_t min_frame, const IrSpan& sp) {
            if (is_terminated()) return;
            for (std::size_t i = defer_frames_.size(); i > min_frame; --i) {
                emit_frame_defers(defer_frames_[i - 1], sp);
                if (min_frame > 0) {
                    emit_scope_storage_dead(i - 1, sp);
                }
                if (is_terminated()) break;
            }
        }

        void emit_break(const IrSpan& sp) {
            if (loop_stack_.empty()) {
                set_term(MirTermUnreachable{});
                return;
            }
            const auto target = loop_stack_.back();
            unwind_defers_from(target.defer_frame_base, sp);
            terminate_goto(target.exit_bb);
        }

        void emit_continue(const IrSpan& sp) {
            if (loop_stack_.empty()) {
                set_term(MirTermUnreachable{});
                return;
            }
            const auto target = loop_stack_.back();
            unwind_defers_from(target.defer_frame_base, sp);
            terminate_goto(target.continue_bb);
        }

        void assign_compound(MirPlace dst, const std::string& op, MirOperand rhs, const IrSpan& sp) {
            if (op == "=") {
                push_stmt(MirStmtAssign{std::move(dst), MirRvUse{std::move(rhs)}, sp});
                return;
            }
            std::string bin = (op.size() >= 2 && op.back() == '=') ? op.substr(0, op.size() - 1) : op;
            LocalId lhs_copy = new_local("_cmp_lhs", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
            push_stmt(MirStmtAssign{MirPlace{lhs_copy, {}}, MirRvUse{MirOpPlaceRead{dst, false}}, sp});
            push_stmt(MirStmtAssign{
                std::move(dst),
                MirRvBinary{std::move(bin), MirOpCopy{lhs_copy}, std::move(rhs), false, false},
                sp,
            });
        }

        [[nodiscard]] auto op_to_place(const MirOperand& op, frontend::TypeId fallback_t, const IrSpan& sp) -> MirPlace {
            if (const auto* cp = std::get_if<MirOpCopy>(&op)) return MirPlace{cp->local, {}};
            if (const auto* mv = std::get_if<MirOpMove>(&op)) return MirPlace{mv->local, {}};
            if (const auto* pr = std::get_if<MirOpPlaceRead>(&op)) return pr->place;
            LocalId tmp = new_local("_p", fallback_t, false, false, true, MirOwnershipKind::Owned, false, sp);
            push_stmt(MirStmtAssign{MirPlace{tmp, {}}, MirRvUse{op}, sp});
            return MirPlace{tmp, {}};
        }

        void lower_if_stmt(const IrIf& st, const IrSpan& sp) {
            if (st.unwrap_init) {
                MirOperand u_op = lower_expr_to_op(st.unwrap_init);
                LocalId is_ok_l = new_local("_unwrap_ok", frontend::TypeId::Bool(), false, false, true, MirOwnershipKind::Owned, false, sp);
                const bool is_fallible = st.unwrap_init->type.is_valid() && owner_.hir_.cf &&
                    owner_.hir_.cf->type_table.get(st.unwrap_init->type).kind == frontend::TypeKind::Fallible;
                push_stmt(MirStmtAssign{
                    MirPlace{is_ok_l, {}},
                    is_fallible ? MirRValue{MirRvIsOk{u_op}} : MirRValue{MirRvIsSome{u_op}},
                    sp,
                });
                BlockId unwrap_bb = new_block("if_unwrap");
                BlockId else_bb = new_block("if_else");
                BlockId join_bb = new_block("if_join");
                set_term(MirTermBranch{MirOpCopy{is_ok_l}, unwrap_bb, else_bb});

                cur_bb_ = unwrap_bb;
                push_scope();
                if (!st.unwrap_var.empty() && st.unwrap_var != "_") {
                    LocalId ul = new_local(st.unwrap_var, st.unwrap_type, st.unwrap_mut, false, false, MirOwnershipKind::Owned, false, sp);
                    bind_local(st.unwrap_var, ul);
                    push_stmt(MirStmtStorageLive{ul, sp});
                    push_stmt(MirStmtAssign{
                        MirPlace{ul, {}},
                        is_fallible ? MirRValue{MirRvUnwrapOk{u_op}} : MirRValue{MirRvUnwrapSome{u_op}},
                        sp,
                    });
                }
                if (st.cond) {
                    MirOperand c_op = lower_expr_to_op(st.cond);
                    BlockId guard_then = new_block("if_unwrap_then");
                    set_term(MirTermBranch{std::move(c_op), guard_then, else_bb});
                    cur_bb_ = guard_then;
                }
                lower_stmt_list(st.then_body);
                pop_scope(sp);
                terminate_goto(join_bb);

                cur_bb_ = else_bb;
                if (!st.else_body.empty()) {
                    push_scope();
                    lower_stmt_list(st.else_body);
                    pop_scope(sp);
                }
                terminate_goto(join_bb);
                cur_bb_ = join_bb;
                return;
            }

            MirOperand c_op = lower_expr_to_op(st.cond);
            BlockId then_bb = new_block("if_then");
            BlockId else_bb = new_block("if_else");
            BlockId join_bb = new_block("if_join");
            set_term(MirTermBranch{std::move(c_op), then_bb, st.else_body.empty() ? join_bb : else_bb});

            cur_bb_ = then_bb;
            push_scope();
            lower_stmt_list(st.then_body);
            pop_scope(sp);
            terminate_goto(join_bb);

            if (!st.else_body.empty()) {
                cur_bb_ = else_bb;
                push_scope();
                lower_stmt_list(st.else_body);
                pop_scope(sp);
                terminate_goto(join_bb);
            }
            cur_bb_ = join_bb;
        }

        void lower_for_stmt(const IrFor& st, const IrSpan& sp) {
            if (st.kind == IrForKind::WhileCond) {
                BlockId hdr_bb = new_block("while_hdr");
                BlockId body_bb = new_block("while_body");
                BlockId exit_bb = new_block("while_exit");
                terminate_goto(hdr_bb);

                cur_bb_ = hdr_bb;
                MirOperand c_op = lower_expr_to_op(st.iter_expr);
                set_term(MirTermBranch{std::move(c_op), body_bb, exit_bb});

                cur_bb_ = body_bb;
                loop_stack_.push_back(LoopTargets{hdr_bb, exit_bb, defer_frames_.size()});
                push_scope();
                lower_stmt_list(st.body);
                pop_scope(sp);
                loop_stack_.pop_back();
                terminate_goto(hdr_bb);
                cur_bb_ = exit_bb;
                return;
            }

            if (st.kind == IrForKind::UnwrapOptOrChan) {
                BlockId hdr_bb = new_block("while_unwrap_hdr");
                BlockId body_bb = new_block("while_unwrap_body");
                BlockId exit_bb = new_block("while_unwrap_exit");
                terminate_goto(hdr_bb);

                cur_bb_ = hdr_bb;
                MirOperand u_op = lower_expr_to_op(st.iter_expr);
                LocalId ok_l = new_local("_loop_ok", frontend::TypeId::Bool(), false, false, true, MirOwnershipKind::Owned, false, sp);
                push_stmt(MirStmtAssign{MirPlace{ok_l, {}}, MirRvIsSome{u_op}, sp});
                set_term(MirTermBranch{MirOpCopy{ok_l}, body_bb, exit_bb});

                cur_bb_ = body_bb;
                loop_stack_.push_back(LoopTargets{hdr_bb, exit_bb, defer_frames_.size()});
                push_scope();
                if (!st.item_var.empty() && st.item_var != "_") {
                    LocalId il = new_local(st.item_var, st.unwrap_type, st.unwrap_mut, false, false, MirOwnershipKind::Owned, false, sp);
                    bind_local(st.item_var, il);
                    push_stmt(MirStmtStorageLive{il, sp});
                    push_stmt(MirStmtAssign{MirPlace{il, {}}, MirRvUnwrapSome{u_op}, sp});
                }
                lower_stmt_list(st.body);
                pop_scope(sp);
                loop_stack_.pop_back();
                terminate_goto(hdr_bb);
                cur_bb_ = exit_bb;
                return;
            }

            MirOperand iter_op = lower_expr_to_op(st.iter_expr);
            std::optional<MirOperand> end_op;
            if (st.range_end) end_op = lower_expr_to_op(st.range_end);
            LocalId cursor = new_local("_cursor", frontend::TypeId::Unknown(), true, false, true, MirOwnershipKind::Owned, false, sp);
            push_stmt(MirStmtAssign{
                MirPlace{cursor, {}},
                MirRvCursorInit{st.kind, std::move(iter_op), std::move(end_op), st.range_inclusive},
                sp,
            });

            BlockId hdr_bb = new_block("for_cursor_hdr");
            BlockId body_bb = new_block("for_cursor_body");
            BlockId exit_bb = new_block("for_cursor_exit");
            terminate_goto(hdr_bb);

            cur_bb_ = hdr_bb;
            LocalId step = new_local("_step", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
            push_stmt(MirStmtAssign{MirPlace{step, {}}, MirRvCursorNext{cursor, st.kind}, sp});
            LocalId has_next = new_local("_has_next", frontend::TypeId::Bool(), false, false, true, MirOwnershipKind::Owned, false, sp);
            push_stmt(MirStmtAssign{MirPlace{has_next, {}}, MirRvIsSome{MirOpCopy{step}}, sp});
            set_term(MirTermBranch{MirOpCopy{has_next}, body_bb, exit_bb});

            cur_bb_ = body_bb;
            loop_stack_.push_back(LoopTargets{hdr_bb, exit_bb, defer_frames_.size()});
            push_scope();
            LocalId payload = new_local("_iter_val", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
            push_stmt(MirStmtAssign{MirPlace{payload, {}}, MirRvUnwrapSome{MirOpMove{step}}, sp});
            if (!st.index_var.empty()) {
                LocalId idx_l = new_local(st.index_var, st.index_type, false, false, false, MirOwnershipKind::Owned, false, sp);
                bind_local(st.index_var, idx_l);
                push_stmt(MirStmtStorageLive{idx_l, sp});
                push_stmt(MirStmtAssign{
                    MirPlace{idx_l, {}},
                    MirRvUse{MirOpPlaceRead{MirPlace{payload, {MirProjTupleElem{0}}}, false}},
                    sp,
                });
            }
            if (!st.item_var.empty()) {
                LocalId it_l = new_local(st.item_var, st.item_type, false, false, false, MirOwnershipKind::Owned, false, sp);
                bind_local(st.item_var, it_l);
                push_stmt(MirStmtStorageLive{it_l, sp});
                MirPlace src = st.index_var.empty()
                    ? MirPlace{payload, {}}
                    : MirPlace{payload, {MirProjTupleElem{1}}};
                push_stmt(MirStmtAssign{
                    MirPlace{it_l, {}},
                    MirRvUse{MirOpPlaceRead{std::move(src), false}},
                    sp,
                });
            }
            lower_stmt_list(st.body);
            pop_scope(sp);
            loop_stack_.pop_back();
            terminate_goto(hdr_bb);
            cur_bb_ = exit_bb;
        }

        void lower_async_scope(const IrAsyncScope& st, const IrSpan& sp) {
            MirOperand workers_op = lower_expr_to_op(st.workers);
            LocalId scope_l = new_local(st.scope_var, frontend::TypeId::Unknown(), true, false, false, MirOwnershipKind::Owned, false, sp);
            bind_local(st.scope_var, scope_l);
            push_stmt(MirStmtStorageLive{scope_l, sp});

            std::optional<LocalId> res_l;
            frontend::TypeId result_slice_type = st.result_elem_type;
            if (st.result_elem_type.is_valid() && !st.result_elem_type.is_void() && !st.result_elem_type.is_unknown() && owner_.hir_.cf) {
                result_slice_type = owner_.hir_.cf->type_table.make_slice(st.result_elem_type);
            }
            if (!st.result_var.empty() && st.result_var != "_") {
                LocalId existing = lookup_local(st.result_var);
                if (existing == kInvalidId) {
                    existing = new_local(st.result_var, result_slice_type, st.result_mut, false, false, MirOwnershipKind::Owned, false, sp);
                    bind_local(st.result_var, existing);
                    push_stmt(MirStmtStorageLive{existing, sp});
                }
                res_l = existing;
            } else if (st.result_return && result_slice_type.is_valid() && !result_slice_type.is_void() && !result_slice_type.is_unknown()) {
                LocalId ret_tmp = new_local("_async_res", result_slice_type, true, false, true, MirOwnershipKind::Owned, false, sp);
                push_stmt(MirStmtStorageLive{ret_tmp, sp});
                res_l = ret_tmp;
            }

            MirPendingAsyncScopeData pas;
            pas.scope_local = scope_l;
            pas.workers = std::move(workers_op);
            pas.result_local = res_l;
            pas.result_elem_type = st.result_elem_type;
            pas.result_return = st.result_return;
            pas.span = sp;

            BlockId pre_bb = cur_bb_;
            BlockId body_entry = new_block("async_body_entry");
            BlockId after_bb = new_block("async_after");
            pas.body_entry_bb = body_entry;
            pas.after_bb = after_bb;

            cur_bb_ = body_entry;
            LocalId prev_scope = active_async_scope_;
            frontend::TypeId prev_res_elem = active_async_result_elem_type_;
            active_async_scope_ = scope_l;
            active_async_result_elem_type_ = st.result_elem_type;
            push_scope();
            lower_stmt_list(st.body);
            pop_scope(sp);
            active_async_scope_ = prev_scope;
            active_async_result_elem_type_ = prev_res_elem;
            pas.body_exit_bb = cur_bb_;
            terminate_goto(after_bb);

            std::uint32_t pidx = static_cast<std::uint32_t>(fn_.pending_async_scopes.size());
            fn_.pending_async_scopes.push_back(std::move(pas));

            fn_.blocks[pre_bb].stmts.push_back(MirStmtPendingAsyncScope{pidx, sp});
            fn_.blocks[pre_bb].terminator = MirTermGoto{body_entry};
            cur_bb_ = after_bb;
            if (st.result_return && res_l.has_value()) {
                unwind_defers_from(0, sp);
                set_term(MirTermReturn{MirOpMove{*res_l}, sp});
            }
        }

        void lower_match_common(
            const IrExprPtr& target,
            frontend::TypeId target_type,
            IrMatchKind kind,
            const std::string& enum_name,
            bool is_move,
            const std::vector<IrMatchArm>& arms,
            bool is_expr,
            std::optional<LocalId> result_local,
            const IrSpan& sp
        ) {
            MirOperand target_op = lower_expr_to_op(target);
            BlockId pre_bb = cur_bb_;
            BlockId after_bb = new_block("match_after");

            MirPendingMatchData pmd;
            pmd.kind = kind;
            pmd.target = std::move(target_op);
            pmd.target_type = target_type;
            pmd.enum_sym = enum_name.empty() ? kInvalidId : owner_.intern_enum(enum_name);
            pmd.is_move = is_move;
            pmd.is_expr = is_expr;
            pmd.result_local = result_local;
            pmd.after_bb = after_bb;
            pmd.span = sp;

            for (const auto& arm : arms) {
                MirPendingMatchArm pa;
                pa.is_catchall_binding = arm.is_catchall_binding;
                pa.span = IrSpan{sp.source_path, arm.line, 1};
                push_scope();

                if (arm.is_catchall_binding && !arm.patterns.empty() && !arm.patterns[0].variant_name.empty()) {
                    const std::string& cname = arm.patterns[0].variant_name;
                    MirPendingMatchPattern mp;
                    mp.variant_name = cname;
                    mp.span = IrSpan{sp.source_path, arm.line, 1};
                    if (cname != "_") {
                        LocalId cl = new_local(cname, target_type, false, false, false, MirOwnershipKind::Owned, false, mp.span);
                        bind_local(cname, cl);
                        mp.binding_locals.push_back(cl);
                    }
                    pa.patterns.push_back(std::move(mp));
                } else {
                    for (std::size_t pi = 0; pi < arm.patterns.size(); ++pi) {
                        const auto& pat = arm.patterns[pi];
                        MirPendingMatchPattern mp;
                        mp.enum_sym = pmd.enum_sym;
                        if (!pat.enum_prefix.empty()) {
                            mp.enum_sym = owner_.intern_enum(pat.enum_prefix);
                            if (auto idx = owner_.try_enum_variant_idx(pat.enum_prefix, pat.variant_name)) {
                                mp.variant_idx = *idx;
                            } else if (!enum_name.empty()) {
                                mp.variant_idx = owner_.enum_variant_idx(enum_name, pat.variant_name);
                            }
                        } else if (!enum_name.empty()) {
                            mp.variant_idx = owner_.enum_variant_idx(enum_name, pat.variant_name);
                        }
                        mp.variant_name = pat.variant_name;
                        mp.literal_val = pat.literal_val;
                        mp.is_slice_pattern = pat.is_slice_pattern;
                        mp.slice_has_rest = pat.slice_has_rest;
                        mp.is_range = pat.is_range;
                        mp.range_inclusive = pat.range_inclusive;
                        mp.range_start = pat.range_start;
                        mp.range_end = pat.range_end;
                        mp.is_some = pat.is_some;
                        mp.is_none = pat.is_none;
                        mp.is_ok = pat.is_ok;
                        mp.is_err = pat.is_err;
                        mp.span = IrSpan{sp.source_path, pat.line, 1};

                        auto bind_pat_vec = [&](const std::vector<std::string>& raw_names, std::vector<LocalId>& out_ids) {
                            for (const auto& bname : raw_names) {
                                if (bname == "_" || bname.empty()) {
                                    out_ids.push_back(kInvalidId);
                                } else {
                                    LocalId existing = (pi == 0) ? kInvalidId : lookup_local(bname);
                                    if (existing != kInvalidId) {
                                        out_ids.push_back(existing);
                                    } else {
                                        LocalId nl = new_local(bname, frontend::TypeId::Unknown(), false, false, false, MirOwnershipKind::Owned, false, mp.span);
                                        bind_local(bname, nl);
                                        out_ids.push_back(nl);
                                    }
                                }
                            }
                        };
                        bind_pat_vec(pat.bindings, mp.binding_locals);
                        bind_pat_vec(pat.slice_head, mp.slice_head_locals);
                        if (pat.slice_has_rest && !pat.slice_rest.empty() && pat.slice_rest != "_") {
                            LocalId rl = new_local(pat.slice_rest, target_type, false, false, false, MirOwnershipKind::Borrow, true, mp.span);
                            bind_local(pat.slice_rest, rl);
                            mp.slice_rest_local = rl;
                        }
                        bind_pat_vec(pat.slice_tail, mp.slice_tail_locals);
                        pa.patterns.push_back(std::move(mp));
                    }
                }

                BlockId be = new_block("match_arm");
                if (arm.guard) {
                    BlockId ge = new_block("match_guard");
                    cur_bb_ = ge;
                    pa.guard_entry_bb = ge;
                    pa.guard_result = lower_expr_to_op(arm.guard);
                    pa.guard_exit_bb = cur_bb_;
                    terminate_goto(be);
                }

                cur_bb_ = be;
                pa.body_entry_bb = be;
                if (is_expr && result_local && !arm.body.empty()) {
                    for (std::size_t bi = 0; bi + 1 < arm.body.size(); ++bi) {
                        lower_stmt(arm.body[bi]);
                    }
                    const auto& last_s = arm.body.back();
                    if (!is_terminated() && last_s && std::holds_alternative<IrExprStmt>(last_s->node)) {
                        const auto& es = std::get<IrExprStmt>(last_s->node);
                        if (es.expr) {
                            MirOperand tail_v = lower_expr_to_op(es.expr);
                            push_stmt(MirStmtAssign{MirPlace{*result_local, {}}, MirRvUse{std::move(tail_v)}, last_s->span});
                        }
                    } else {
                        lower_stmt(last_s);
                    }
                } else {
                    lower_stmt_list(arm.body);
                }
                pop_scope(pa.span);
                pa.body_exit_bb = cur_bb_;
                pa.body_falls_through = !is_terminated();
                terminate_goto(after_bb);
                pmd.arms.push_back(std::move(pa));
            }

            std::uint32_t pidx = static_cast<std::uint32_t>(fn_.pending_matches.size());
            fn_.pending_matches.push_back(std::move(pmd));

            fn_.blocks[pre_bb].stmts.push_back(MirStmtPendingMatch{pidx, sp});
            fn_.blocks[pre_bb].terminator = MirTermGoto{after_bb};
            cur_bb_ = after_bb;
        }

        [[nodiscard]] auto lower_place(const IrExprPtr& e, bool for_mut = false) -> MirPlace {
            if (!e) return MirPlace{0, {}};
            return std::visit([&](const auto& ex) -> MirPlace {
                using T = std::decay_t<decltype(ex)>;
                if constexpr (std::is_same_v<T, IrLocalRef>) {
                    LocalId id = lookup_local(ex.name);
                    if (id == kInvalidId) {
                        id = new_local(ex.name, e->type, false, false, false, MirOwnershipKind::Owned, false, e->span);
                        bind_local(ex.name, id);
                    }
                    return MirPlace{id, {}};
                } else if constexpr (std::is_same_v<T, IrGlobalRef>) {
                    SymId gs = owner_.intern_global(ex.cpp_symbol.empty() ? ex.name : ex.cpp_symbol);
                    return MirPlace{kInvalidId, {}, gs};
                } else if constexpr (std::is_same_v<T, IrFieldAccess>) {
                    if (!ex.object) return op_to_place(lower_expr_to_op(e), e->type, e->span);
                    MirPlace p = lower_place(ex.object, for_mut);
                    for (std::uint8_t d = 0; d < ex.deref_depth; ++d) {
                        p.projections.push_back(MirProjDeref{});
                    }
                    p.projections.push_back(MirProjField{0, ex.field});
                    return p;
                } else if constexpr (std::is_same_v<T, IrIndex>) {
                    MirPlace p = lower_place(ex.object, for_mut);
                    MirOperand ix_op = lower_expr_to_op(ex.index);
                    LocalId ix_l = kInvalidId;
                    if (const auto* cp = std::get_if<MirOpCopy>(&ix_op)) ix_l = cp->local;
                    else if (const auto* mv = std::get_if<MirOpMove>(&ix_op)) ix_l = mv->local;
                    bool is_captured_ix = false;
                    if (ix_l != kInvalidId && active_pending_closure_ != nullptr) {
                        for (const auto& c : active_pending_closure_->captures) {
                            if (c.inner_local == ix_l) { is_captured_ix = true; break; }
                        }
                    }
                    if (ix_l == kInvalidId || is_captured_ix) {
                        frontend::TypeId it_t = (ix_l != kInvalidId && ix_l < fn_.locals.size() && fn_.locals[ix_l].type.is_valid())
                            ? fn_.locals[ix_l].type
                            : (ex.index ? ex.index->type : frontend::TypeId::Int64());
                        ix_l = new_local("_idx", it_t, false, false, true, MirOwnershipKind::Owned, false, e->span);
                        push_stmt(MirStmtAssign{MirPlace{ix_l, {}}, MirRvUse{std::move(ix_op)}, e->span});
                    }
                    p.projections.push_back(MirProjIndex{ix_l, for_mut});
                    return p;
                } else if constexpr (std::is_same_v<T, IrDeref>) {
                    MirPlace p = lower_place(ex.inner, for_mut);
                    for (std::uint8_t d = 0; d < ex.depth; ++d) p.projections.push_back(MirProjDeref{});
                    return p;
                } else {
                    MirOperand op = lower_expr_to_op(e);
                    return op_to_place(op, e->type, e->span);
                }
            }, e->node);
        }

        [[nodiscard]] auto lower_expr_to_op(const IrExprPtr& e) -> MirOperand {
            if (!e) return MirConstNone{};
            auto lower_via_tmp = [&]() -> MirOperand {
                LocalId tmp = new_local("_e", e->type, false, false, true, MirOwnershipKind::Owned, false, e->span);
                MirRValue rv = lower_expr_rvalue(e, tmp);
                if (!rv_already_assigned_) {
                    push_stmt(MirStmtAssign{MirPlace{tmp, {}}, std::move(rv), e->span});
                }
                rv_already_assigned_ = false;
                return MirOpMove{tmp};
            };
            return std::visit([&](const auto& node) -> MirOperand {
                using T = std::decay_t<decltype(node)>;
                if constexpr (std::is_same_v<T, IrDiscardRef>) {
                    return MirConstNone{};
                } else if constexpr (std::is_same_v<T, IrLiteral>) {
                    if (node.kind == frontend::TokenKind::Int) return MirConstInt{node.value};
                    if (node.kind == frontend::TokenKind::Float) return MirConstFloat{node.value};
                    if (node.kind == frontend::TokenKind::KwTrue || node.kind == frontend::TokenKind::KwFalse) {
                        return MirConstBool{node.kind == frontend::TokenKind::KwTrue};
                    }
                    if (node.kind == frontend::TokenKind::Char) return MirConstChar{node.value};
                    if (node.kind == frontend::TokenKind::Byte) return MirConstByte{node.value};
                    if (node.kind == frontend::TokenKind::String || node.kind == frontend::TokenKind::RawString) {
                        return MirConstStr{node.value, node.kind == frontend::TokenKind::RawString};
                    }
                    return MirConstNone{};
                } else if constexpr (std::is_same_v<T, IrLocalRef>) {
                    if (node.name == "none") return MirConstNone{};
                    if (node.name == "true") return MirConstBool{true};
                    if (node.name == "false") return MirConstBool{false};
                    LocalId id = lookup_local(node.name);
                    if (id != kInvalidId) {
                        return node.is_move ? MirOperand{MirOpMove{id}} : MirOperand{MirOpCopy{id}};
                    }
                    return MirConstNone{};
                } else if constexpr (std::is_same_v<T, IrGlobalRef>) {
                    SymId gs = owner_.intern_global(node.cpp_symbol.empty() ? node.name : node.cpp_symbol);
                    return MirOpGlobalSym{gs};
                } else if constexpr (std::is_same_v<T, IrFnRef>) {
                    SymId fs = owner_.intern_fn(node.cpp_symbol.empty() ? node.name : node.cpp_symbol);
                    return MirOpFnSym{fs};
                } else if constexpr (std::is_same_v<T, IrEnumVariantRef>) {
                    if (!node.has_payload) {
                        SymId es = owner_.intern_enum(node.enum_name);
                        return MirOpEnumTag{es, owner_.enum_variant_idx(node.enum_name, node.variant_name), node.variant_name};
                    }
                    return MirConstNone{};
                } else if constexpr (std::is_same_v<T, IrArrayLit>) {
                    frontend::TypeId lt = e->type;
                    if (node.elem_type.is_valid() && !node.elem_type.is_unknown() &&
                        lt.is_valid() && owner_.hir_.cf &&
                        owner_.hir_.cf->type_table.get(lt).kind == frontend::TypeKind::Slice) {
                        lt = owner_.hir_.cf->type_table.make_slice(node.elem_type);
                    }
                    LocalId tmp = new_local("_e", lt, false, false, true, MirOwnershipKind::Owned, false, e->span);
                    MirRValue rv = lower_expr_rvalue(e, tmp);
                    if (!rv_already_assigned_) {
                        push_stmt(MirStmtAssign{MirPlace{tmp, {}}, std::move(rv), e->span});
                    }
                    rv_already_assigned_ = false;
                    return MirOpMove{tmp};
                } else {
                    return lower_via_tmp();
                }
            }, e->node);
        }

        [[nodiscard]] static auto is_mutating_builtin_method(std::string_view m) -> bool {
            static const std::unordered_set<std::string_view> kMut = {
                "push", "pop", "clear", "insert", "upsert", "remove", "swap_remove", "extend", "replace_range",
                "append", "sort", "sort_by", "sort_by_key", "reverse", "reserve", "truncate", "swap",
                "push_back", "push_front", "pop_back", "pop_front", "release"
            };
            return kMut.contains(m);
        }

        [[nodiscard]] static auto is_mut_place_expr(const IrExprPtr& pe) noexcept -> bool {
            if (!pe) return false;
            if (const auto* fa = std::get_if<IrFieldAccess>(&pe->node)) return !fa->is_assoc_const;
            return std::holds_alternative<IrIndex>(pe->node) || std::holds_alternative<IrDeref>(pe->node);
        }

        [[nodiscard]] static auto is_read_place_expr(const IrExprPtr& pe) noexcept -> bool {
            if (!pe) return false;
            if (const auto* fa = std::get_if<IrFieldAccess>(&pe->node)) {
                return fa->object && !fa->is_assoc_const && !fa->is_namespace &&
                       !fa->is_str_or_slice_len && !fa->is_guard_value;
            }
            return std::holds_alternative<IrIndex>(pe->node) || std::holds_alternative<IrDeref>(pe->node);
        }

        [[nodiscard]] static auto expr_is_call_free(const IrExprPtr& pe) noexcept -> bool {
            if (!pe) return true;
            return std::visit([](const auto& ex) -> bool {
                using T = std::decay_t<decltype(ex)>;
                if constexpr (std::is_same_v<T, IrLiteral> || std::is_same_v<T, IrLocalRef> ||
                              std::is_same_v<T, IrGlobalRef> || std::is_same_v<T, IrFnRef> ||
                              std::is_same_v<T, IrDiscardRef> || std::is_same_v<T, IrEnumVariantRef>) {
                    return true;
                } else if constexpr (std::is_same_v<T, IrFieldAccess>) {
                    return !ex.is_assoc_const && !ex.is_namespace && expr_is_call_free(ex.object);
                } else if constexpr (std::is_same_v<T, IrDeref>) {
                    return expr_is_call_free(ex.inner);
                } else if constexpr (std::is_same_v<T, IrIndex>) {
                    return expr_is_call_free(ex.object) && expr_is_call_free(ex.index);
                } else if constexpr (std::is_same_v<T, IrUnary>) {
                    return ex.op != "&mut" && expr_is_call_free(ex.operand);
                } else if constexpr (std::is_same_v<T, IrBinary>) {
                    return ex.op != "&&" && ex.op != "||" && !ex.str_concat &&
                           expr_is_call_free(ex.left) && expr_is_call_free(ex.right);
                } else {
                    return false;
                }
            }, pe->node);
        }

        [[nodiscard]] auto lower_read_place_op(const IrExprPtr& pe) -> MirOperand {
            return is_read_place_expr(pe)
                ? MirOperand{MirOpPlaceRead{lower_place(pe, false), false}}
                : lower_expr_to_op(pe);
        }

        [[nodiscard]] auto lower_mut_place_op(const IrExprPtr& pe) -> MirOperand {
            return is_mut_place_expr(pe)
                ? MirOperand{MirOpPlaceRead{lower_place(pe, true), false}}
                : lower_expr_to_op(pe);
        }

        [[nodiscard]] auto emit_call_to(
            MirCallTarget target,
            std::vector<MirOperand> args,
            LocalId dest_local,
            frontend::TypeId ret_type,
            const IrSpan& sp,
            std::vector<std::string> arg_labels = {}
        ) -> MirRValue {
            std::optional<MirPlace> dest;
            if (!ret_type.is_void() && !ret_type.is_never() && dest_local != kInvalidId) {
                dest = MirPlace{dest_local, {}};
            }
            BlockId next_bb = new_block("post_call");
            set_term(MirTermCall{std::move(target), std::move(args), std::move(arg_labels), std::move(dest), next_bb, sp});
            cur_bb_ = next_bb;
            rv_already_assigned_ = true;
            return dest ? MirRvUse{MirOpCopy{dest_local}} : MirRvUse{MirConstNone{}};
        }

        [[nodiscard]] auto lower_closure_node(
            const IrClosureExpr& cl,
            frontend::TypeId fn_type,
            LocalId dest_local,
            const IrSpan& sp,
            std::optional<frontend::TypeId> p0_type_override = std::nullopt,
            bool force_p0_mut = false,
            std::optional<frontend::TypeId> ret_override = std::nullopt
        ) -> MirRValue {
            MirPendingClosureData pc;
            pc.idx = static_cast<std::uint32_t>(fn_.pending_closures.size());
            pc.dest_local = dest_local;
            pc.is_async = cl.is_async;
            pc.is_escaping = cl.is_escaping;
            pc.is_expr_body = cl.is_expr_body;
            pc.fn_type = fn_type;
            pc.return_type = ret_override.value_or(cl.return_type);
            pc.span = sp;

            auto cfn = std::make_shared<MirFn>();
            cfn->sym = owner_.intern_fn(std::format("{}$closure_{}", owner_.prog_.sym_name(fn_.sym), pc.idx));
            cfn->debug_name = std::string(owner_.prog_.sym_name(cfn->sym));
            cfn->package_name = fn_.package_name;
            cfn->is_stdlib = fn_.is_stdlib;
            cfn->is_lifted_closure = true;
            cfn->return_type = ret_override.value_or(cl.return_type);
            cfn->span = sp;

            std::vector<std::pair<std::string, LocalId>> seeded_slots;
            for (const auto& sc : cl.slot_captures) {
                LocalId ol = lookup_local(sc.first);
                if (ol != kInvalidId) seeded_slots.emplace_back(sc.first, ol);
            }

            {
                FnBuilder cb(owner_, *cfn, is_test_ctx_, this);
                cb.active_pending_closure_ = &pc;
                BlockId entry = cb.new_block("entry");
                cb.cur_bb_ = entry;

                for (const auto& [sname, outer_id] : seeded_slots) {
                    const auto& od = fn_.locals[outer_id];
                    LocalId proxy = cb.new_local(sname, od.type, true, false, false, od.ownership, od.is_persistent_view, sp);
                    pc.captures.push_back(MirClosureCaptureRef{proxy, outer_id, sname, od.type, true});
                    cb.bind_local(sname, proxy);
                }
                for (std::size_t i = 0; i < cl.params.size(); ++i) {
                    frontend::TypeId pt = i < cl.param_types.size() ? cl.param_types[i] : frontend::TypeId::Unknown();
                    if (i == 0 && pt.is_unknown() && p0_type_override) pt = *p0_type_override;
                    bool is_mut = (i < cl.param_intents.size() && cl.param_intents[i] == "mut") ||
                                  (i == 0 && force_p0_mut);
                    MirOwnershipKind ok = (i < cl.param_intents.size() && cl.param_intents[i] == "move")
                        ? MirOwnershipKind::MoveOnly
                        : MirOwnershipKind::Owned;
                    LocalId pid = cb.new_local(cl.params[i], pt, is_mut, true, false, ok, false, sp);
                    cb.bind_local(cl.params[i], pid);
                    cfn->param_locals.push_back(pid);
                }
                if (!cl.body.empty()) {
                    for (std::size_t bi = 0; bi + 1 < cl.body.size(); ++bi) {
                        cb.lower_stmt(cl.body[bi]);
                    }
                    const auto& last_s = cl.body.back();
                    if ((cl.is_expr_body || !cl.return_type.is_void()) && !cb.is_terminated() &&
                        last_s && std::holds_alternative<IrExprStmt>(last_s->node)) {
                        const auto& es = std::get<IrExprStmt>(last_s->node);
                        if (es.expr) {
                            MirOperand rv = cb.lower_expr_to_op(es.expr);
                            cb.unwind_defers_from(0, last_s->span);
                            cb.set_term(MirTermReturn{std::move(rv), last_s->span});
                        }
                    } else {
                        cb.lower_stmt(last_s);
                    }
                }
                cb.finalize_cfg(sp, false);
            }

            auto is_err_tid = [&](frontend::TypeId tid) -> bool {
                if (!tid.is_valid() || tid.is_unknown()) return false;
                if (tid == frontend::TypeId::Error()) return true;
                if (owner_.hir_.cf) {
                    const auto& td = owner_.hir_.cf->type_table.get(tid);
                    return td.kind == frontend::TypeKind::Error || td.name == "Error" || td.base_name == "Error";
                }
                return false;
            };
            bool has_err_ret = false;
            for (const auto& cbb : cfn->blocks) {
                const auto* rt = std::get_if<MirTermReturn>(&cbb.terminator);
                if (!rt || !rt->value) continue;
                LocalId rlid = kInvalidId;
                if (const auto* mv = std::get_if<MirOpMove>(&*rt->value)) rlid = mv->local;
                else if (const auto* cp = std::get_if<MirOpCopy>(&*rt->value)) rlid = cp->local;
                else if (const auto* pr = std::get_if<MirOpPlaceRead>(&*rt->value); pr && pr->place.projections.empty()) rlid = pr->place.base;
                if (rlid != kInvalidId && rlid < cfn->locals.size() && is_err_tid(cfn->locals[rlid].type)) {
                    has_err_ret = true;
                    break;
                }
            }
            if (has_err_ret && owner_.hir_.cf) {
                auto& tt = owner_.hir_.cf->type_table;
                if (!cfn->return_type.is_valid() || cfn->return_type.is_unknown() ||
                    is_err_tid(cfn->return_type)) {
                    cfn->return_type = tt.make_fallible(frontend::TypeId::Void());
                } else if (tt.get(cfn->return_type).kind != frontend::TypeKind::Fallible) {
                    cfn->return_type = tt.make_fallible(cfn->return_type);
                }
                pc.return_type = cfn->return_type;
                if (pc.fn_type.is_valid() && !pc.fn_type.is_unknown() &&
                    tt.get(pc.fn_type).kind == frontend::TypeKind::Function) {
                    frontend::TypeId new_fn_t = tt.make_function(tt.get(pc.fn_type).param_types, cfn->return_type);
                    if (dest_local < fn_.locals.size() && fn_.locals[dest_local].type == pc.fn_type) {
                        fn_.locals[dest_local].type = new_fn_t;
                    }
                    pc.fn_type = new_fn_t;
                }
            }
            if (cfn->return_type.is_valid() && !cfn->return_type.is_unknown() && owner_.hir_.cf &&
                owner_.hir_.cf->type_table.get(cfn->return_type).kind == frontend::TypeKind::Fallible) {
                cfn->is_fallible = true;
                cfn->is_fallible_void = owner_.hir_.cf->type_table.unwrap_fallible(cfn->return_type).is_void();
            }

            pc.body_fn = std::move(cfn);
            fn_.pending_closures.push_back(std::move(pc));
            return MirRvMakePendingClosure{static_cast<std::uint32_t>(fn_.pending_closures.size() - 1)};
        }

        [[nodiscard]] auto lower_expr_rvalue(const IrExprPtr& e, LocalId dest_local) -> MirRValue {
            rv_already_assigned_ = false;
            if (!e) return MirRvUse{MirConstNone{}};
            const IrSpan& sp = e->span;
            return std::visit([&](const auto& ex) -> MirRValue {
                using T = std::decay_t<decltype(ex)>;
                if constexpr (std::is_same_v<T, IrLiteral>) {
                    return MirRvUse{lower_expr_to_op(e)};
                } else if constexpr (std::is_same_v<T, IrFormatString>) {
                    LocalId buf = new_local("_fmt_buf", frontend::TypeId::Str(), true, false, true, MirOwnershipKind::Owned, false, sp);
                    push_stmt(MirStmtAssign{MirPlace{buf, {}}, MirRvFmtBufInit{}, sp});
                    for (const auto& pt : ex.parts) {
                        if (pt.is_lit) {
                            push_stmt(MirStmtFmtAppendLit{buf, pt.lit_raw, sp});
                        } else if (pt.snippet_idx < ex.snippets.size()) {
                            MirOperand sn_op = lower_expr_to_op(ex.snippets[pt.snippet_idx].expr);
                            push_stmt(MirStmtFmtAppendVal{buf, std::move(sn_op), parse_mir_fmt_spec(pt.fmt_spec), sp});
                        }
                    }
                    return MirRvFmtBufFinish{buf};
                } else if constexpr (std::is_same_v<T, IrLocalRef>) {
                    return MirRvUse{lower_expr_to_op(e)};
                } else if constexpr (std::is_same_v<T, IrDiscardRef>) {
                    return MirRvUse{MirConstNone{}};
                } else if constexpr (std::is_same_v<T, IrGlobalRef> ||
                                     std::is_same_v<T, IrFnRef> ||
                                     std::is_same_v<T, IrEnumVariantRef>) {
                    return MirRvUse{lower_expr_to_op(e)};
                } else if constexpr (std::is_same_v<T, IrStructLit>) {
                    if (ex.type_name.empty()) {
                        return MirRvMakeStruct{kInvalidId, {}, {}};
                    }
                    SymId ssym = owner_.intern_struct(ex.type_name);
                    std::vector<frontend::TypeId> targs = owner_.resolve_type_args(
                        ex.type_args, fn_type_params_.empty() ? nullptr : &fn_type_params_);
                    if (targs.empty() && owner_.hir_.cf && e->type.is_valid()) {
                        const auto& td = owner_.hir_.cf->type_table.get(e->type);
                        if (td.kind == frontend::TypeKind::GenericInst) targs = td.type_args;
                    }
                    std::vector<std::pair<std::string, MirOperand>> flds;
                    flds.reserve(ex.fields.size());
                    const IrStructDecl* sdecl = nullptr;
                    for (const auto& sd : owner_.hir_.structs) {
                        if (sd.ast.name == ex.type_name) { sdecl = &sd; break; }
                    }
                    if (!sdecl) {
                        std::string_view short_name = ex.type_name;
                        if (auto sep = short_name.rfind("::"); sep != std::string_view::npos) short_name = short_name.substr(sep + 2);
                        else if (auto dot = short_name.rfind('.'); dot != std::string_view::npos) short_name = short_name.substr(dot + 1);
                        for (const auto& sd : owner_.hir_.structs) {
                            if (sd.ast.name == short_name) { sdecl = &sd; break; }
                        }
                    }
                    auto lower_struct_field_val = [&](auto& self, frontend::TypeId sf_type, const IrExprPtr& fval) -> MirOperand {
                        if (sf_type.is_valid() && owner_.hir_.cf && fval &&
                            std::holds_alternative<IrArrayLit>(fval->node)) {
                            const auto skind = owner_.hir_.cf->type_table.get(sf_type).kind;
                            if (skind == frontend::TypeKind::Slice || skind == frontend::TypeKind::Array) {
                                const auto& al = std::get<IrArrayLit>(fval->node);
                                frontend::TypeId selem = owner_.hir_.cf->type_table.get(sf_type).elem_type;
                                std::vector<MirOperand> els;
                                els.reserve(al.elements.size());
                                for (const auto& el : al.elements) els.push_back(self(self, selem, el));
                                LocalId tmp = new_local("_e", sf_type, false, false, true, MirOwnershipKind::Owned, false, fval->span);
                                push_stmt(MirStmtAssign{MirPlace{tmp, {}}, MirRvMakeArray{std::move(els), selem, skind == frontend::TypeKind::Slice}, fval->span});
                                return MirOpMove{tmp};
                            }
                        }
                        return lower_expr_to_op(fval);
                    };
                    std::unordered_set<std::string_view> provided_fields;
                    for (const auto& f : ex.fields) {
                        provided_fields.insert(f.name);
                        frontend::TypeId sf_type = frontend::TypeId::Unknown();
                        if (sdecl) {
                            for (std::size_t si = 0; si < sdecl->ast.fields.size() && si < sdecl->field_types.size(); ++si) {
                                if (sdecl->ast.fields[si].name == f.name) {
                                    sf_type = sdecl->field_types[si];
                                    break;
                                }
                            }
                        }
                        flds.emplace_back(f.name, lower_struct_field_val(lower_struct_field_val, sf_type, f.value));
                    }
                    if (sdecl) {
                        for (std::size_t si = 0; si < sdecl->ast.fields.size() && si < sdecl->field_defaults.size(); ++si) {
                            const auto& fname = sdecl->ast.fields[si].name;
                            if (!provided_fields.contains(fname) && sdecl->field_defaults[si]) {
                                frontend::TypeId sf_type = (si < sdecl->field_types.size()) ? sdecl->field_types[si] : frontend::TypeId::Unknown();
                                flds.emplace_back(fname, lower_struct_field_val(lower_struct_field_val, sf_type, sdecl->field_defaults[si]));
                            }
                        }
                    }
                    return MirRvMakeStruct{ssym, std::move(targs), std::move(flds)};
                } else if constexpr (std::is_same_v<T, IrTupleLit>) {
                    std::vector<MirOperand> els;
                    els.reserve(ex.elements.size());
                    for (const auto& el : ex.elements) els.push_back(lower_expr_to_op(el));
                    return MirRvMakeTuple{std::move(els)};
                } else if constexpr (std::is_same_v<T, IrArrayLit>) {
                    std::vector<MirOperand> els;
                    els.reserve(ex.elements.size());
                    for (const auto& el : ex.elements) els.push_back(lower_expr_to_op(el));
                    return MirRvMakeArray{std::move(els), ex.elem_type, ex.coerce_vec};
                } else if constexpr (std::is_same_v<T, IrGlobalRef>) {
                    SymId gs = owner_.intern_global(ex.cpp_symbol.empty() ? ex.name : ex.cpp_symbol);
                    return MirRvUse{MirOpGlobalSym{gs}};
                } else if constexpr (std::is_same_v<T, IrFieldAccess>) {
                    if (ex.is_assoc_const) {
                        auto dot = ex.assoc_cpp_expr.find('.');
                        std::string_view p = (dot != std::string_view::npos) ? std::string_view(ex.assoc_cpp_expr).substr(0, dot) : std::string_view{};
                        std::string_view k = ex.field;
                        if (k == "BITS") {
                            if (p == "i8" || p == "u8") return MirRvUse{MirConstInt{"8"}};
                            if (p == "i16" || p == "u16") return MirRvUse{MirConstInt{"16"}};
                            if (p == "i32" || p == "u32") return MirRvUse{MirConstInt{"32"}};
                            if (p == "i64" || p == "u64" || p == "isize" || p == "usize") return MirRvUse{MirConstInt{"64"}};
                        } else if (k == "MIN") {
                            if (p == "i8") return MirRvUse{MirConstInt{"-128"}};
                            if (p == "i16") return MirRvUse{MirConstInt{"-32768"}};
                            if (p == "i32") return MirRvUse{MirConstInt{"-2147483648"}};
                            if (p == "i64" || p == "isize") return MirRvUse{MirConstInt{"-9223372036854775807LL - 1"}};
                            if (p == "u8" || p == "u16" || p == "u32" || p == "u64" || p == "usize") return MirRvUse{MirConstInt{"0"}};
                            if (p == "f32") return MirRvUse{MirConstFloat{"-3.4028234663852886e+38"}};
                            if (p == "f64") return MirRvUse{MirConstFloat{"-1.7976931348623157e+308"}};
                        } else if (k == "MAX") {
                            if (p == "i8") return MirRvUse{MirConstInt{"127"}};
                            if (p == "i16") return MirRvUse{MirConstInt{"32767"}};
                            if (p == "i32") return MirRvUse{MirConstInt{"2147483647"}};
                            if (p == "i64" || p == "isize") return MirRvUse{MirConstInt{"9223372036854775807"}};
                            if (p == "u8") return MirRvUse{MirConstInt{"255"}};
                            if (p == "u16") return MirRvUse{MirConstInt{"65535"}};
                            if (p == "u32") return MirRvUse{MirConstInt{"4294967295"}};
                            if (p == "u64" || p == "usize") return MirRvUse{MirConstInt{"18446744073709551615ULL"}};
                            if (p == "f32") return MirRvUse{MirConstFloat{"3.4028234663852886e+38"}};
                            if (p == "f64") return MirRvUse{MirConstFloat{"1.7976931348623157e+308"}};
                        } else if (k == "INF") {
                            if (p == "f32") return MirRvUse{MirConstFloat{"((float)INFINITY)"}};
                            if (p == "f64") return MirRvUse{MirConstFloat{"INFINITY"}};
                        } else if (k == "NEG_INF") {
                            if (p == "f32") return MirRvUse{MirConstFloat{"((float)(-INFINITY))"}};
                            if (p == "f64") return MirRvUse{MirConstFloat{"(-INFINITY)"}};
                        } else if (k == "NAN") {
                            if (p == "f32") return MirRvUse{MirConstFloat{"((float)NAN)"}};
                            if (p == "f64") return MirRvUse{MirConstFloat{"NAN"}};
                        } else if (k == "EPSILON") {
                            if (p == "f32") return MirRvUse{MirConstFloat{"FLT_EPSILON"}};
                            if (p == "f64") return MirRvUse{MirConstFloat{"DBL_EPSILON"}};
                        }
                        return MirRvUse{MirConstInt{ex.field}};
                    }
                    if (ex.is_str_or_slice_len) {
                        MirOperand obj = lower_read_place_op(ex.object);
                        return MirRvLen{std::move(obj), ex.is_str_len};
                    }
                    return MirRvUse{MirOpPlaceRead{lower_place(e), false}};
                } else if constexpr (std::is_same_v<T, IrIndex> || std::is_same_v<T, IrDeref>) {
                    return MirRvUse{MirOpPlaceRead{lower_place(e), false}};
                } else if constexpr (std::is_same_v<T, IrSliceRange>) {
                    MirOperand obj = lower_expr_to_op(ex.object);
                    std::optional<MirOperand> st = ex.start ? std::optional<MirOperand>(lower_expr_to_op(ex.start)) : std::nullopt;
                    std::optional<MirOperand> en = ex.end ? std::optional<MirOperand>(lower_expr_to_op(ex.end)) : std::nullopt;
                    return MirRvSliceRange{std::move(obj), std::move(st), std::move(en)};
                } else if constexpr (std::is_same_v<T, IrOwnCopy>) {
                    return MirRvMaterializeOwned{lower_expr_to_op(ex.inner), ex.is_text};
                } else if constexpr (std::is_same_v<T, IrSeqCollect>) {
                    return MirRvMaterializeOwned{lower_expr_to_op(ex.inner), false};
                } else if constexpr (std::is_same_v<T, IrMove>) {
                    if (ex.inner) {
                        if (const auto* lr = std::get_if<IrLocalRef>(&ex.inner->node)) {
                            LocalId lid = lookup_local(lr->name);
                            if (lid != kInvalidId) return MirRvUse{MirOpMove{lid}};
                        }
                    }
                    return MirRvUse{MirOpPlaceRead{lower_place(ex.inner), true}};
                } else if constexpr (std::is_same_v<T, IrUnary>) {
                    if (ex.op == "&" || ex.op == "&mut") {
                        MirPlace p = lower_place(ex.operand, ex.op == "&mut");
                        return MirRvUse{ex.op == "&mut" ? MirOperand{MirOpMutBorrow{p.base}} : MirOperand{MirOpBorrow{p.base}}};
                    }
                    return MirRvUnary{ex.op, lower_expr_to_op(ex.operand)};
                } else if constexpr (std::is_same_v<T, IrBinary>) {
                    if (ex.op == "&&" || ex.op == "||") {
                        MirOperand lhs = lower_expr_to_op(ex.left);
                        BlockId rhs_bb = new_block("sc_rhs");
                        BlockId short_bb = new_block("sc_short");
                        BlockId join_bb = new_block("sc_join");
                        const bool is_and = (ex.op == "&&");
                        set_term(MirTermBranch{std::move(lhs), is_and ? rhs_bb : short_bb, is_and ? short_bb : rhs_bb});

                        cur_bb_ = short_bb;
                        push_stmt(MirStmtAssign{MirPlace{dest_local, {}}, MirRvUse{MirConstBool{!is_and}}, sp});
                        terminate_goto(join_bb);

                        cur_bb_ = rhs_bb;
                        MirOperand rhs = lower_expr_to_op(ex.right);
                        push_stmt(MirStmtAssign{MirPlace{dest_local, {}}, MirRvUse{std::move(rhs)}, sp});
                        terminate_goto(join_bb);

                        cur_bb_ = join_bb;
                        rv_already_assigned_ = true;
                        return MirRvUse{MirOpCopy{dest_local}};
                    }
                    MirOperand l = lower_expr_to_op(ex.left);
                    MirOperand r = lower_expr_to_op(ex.right);
                    return MirRvBinary{ex.op, std::move(l), std::move(r), ex.uses_checked_cmp, ex.str_concat};
                } else if constexpr (std::is_same_v<T, IrTry>) {
                    MirOperand in_op = lower_expr_to_op(ex.inner);
                    LocalId ok_l = new_local("_try_ok", frontend::TypeId::Bool(), false, false, true, MirOwnershipKind::Owned, false, sp);
                    push_stmt(MirStmtAssign{MirPlace{ok_l, {}}, MirRvIsOk{in_op}, sp});
                    BlockId ok_bb = new_block("try_ok");
                    BlockId err_bb = new_block("try_err");
                    set_term(MirTermBranch{MirOpCopy{ok_l}, ok_bb, err_bb});

                    cur_bb_ = err_bb;
                    LocalId err_raw = new_local("_err_raw", frontend::TypeId::Error(), false, false, true, MirOwnershipKind::Owned, false, sp);
                    push_stmt(MirStmtAssign{MirPlace{err_raw, {}}, MirRvUnwrapErr{in_op}, sp});
                    LocalId err_traced = new_local("_err_traced", frontend::TypeId::Error(), false, false, true, MirOwnershipKind::Owned, false, sp);
                    push_stmt(MirStmtAssign{
                        MirPlace{err_traced, {}},
                        MirRvErrorPushFrame{MirOpMove{err_raw}, sp.source_path, sp.line, fn_.debug_name},
                        sp,
                    });
                    unwind_defers_from(0, sp);
                    if (fn_.is_main || is_test_ctx_) {
                        set_term(MirTermPanic{MirOpMove{err_traced}, sp});
                    } else {
                        set_term(MirTermReturn{MirOpMove{err_traced}, sp});
                    }

                    cur_bb_ = ok_bb;
                    if (!ex.unwrapped_type.is_void() && !ex.unwrapped_type.is_never()) {
                        return MirRvUnwrapOk{std::move(in_op)};
                    }
                    return MirRvUse{MirConstNone{}};
                } else if constexpr (std::is_same_v<T, IrOr>) {
                    MirOperand in_op = lower_expr_to_op(ex.inner);
                    const bool is_fallible = ex.inner && ex.inner->type.is_valid() && owner_.hir_.cf &&
                        owner_.hir_.cf->type_table.get(ex.inner->type).kind == frontend::TypeKind::Fallible;
                    LocalId ok_l = new_local("_or_ok", frontend::TypeId::Bool(), false, false, true, MirOwnershipKind::Owned, false, sp);
                    push_stmt(MirStmtAssign{
                        MirPlace{ok_l, {}},
                        is_fallible ? MirRValue{MirRvIsOk{in_op}} : MirRValue{MirRvIsSome{in_op}},
                        sp,
                    });
                    BlockId ok_bb = new_block("or_ok");
                    BlockId fail_bb = new_block("or_fail");
                    BlockId join_bb = new_block("or_join");
                    set_term(MirTermBranch{MirOpCopy{ok_l}, ok_bb, fail_bb});

                    cur_bb_ = ok_bb;
                    if (!e->type.is_void() && !e->type.is_never()) {
                        push_stmt(MirStmtAssign{
                            MirPlace{dest_local, {}},
                            is_fallible ? MirRValue{MirRvUnwrapOk{in_op}} : MirRValue{MirRvUnwrapSome{in_op}},
                            sp,
                        });
                    }
                    terminate_goto(join_bb);

                    cur_bb_ = fail_bb;
                    if (ex.fallback_val) {
                        if (ex.fallback_val->type.is_void() || ex.fallback_val->type.is_never()) {
                            (void)lower_expr_to_op(ex.fallback_val);
                            set_term(MirTermUnreachable{});
                        } else {
                            MirOperand fb = lower_expr_to_op(ex.fallback_val);
                            push_stmt(MirStmtAssign{MirPlace{dest_local, {}}, MirRvUse{std::move(fb)}, sp});
                            terminate_goto(join_bb);
                        }
                    } else if (!ex.handler_body.empty()) {
                        push_scope();
                        if (!ex.err_var.empty() && ex.err_var != "_") {
                            LocalId el = new_local(ex.err_var, frontend::TypeId::Error(), false, false, false, MirOwnershipKind::Owned, false, sp);
                            bind_local(ex.err_var, el);
                            push_stmt(MirStmtStorageLive{el, sp});
                            if (is_fallible) {
                                push_stmt(MirStmtAssign{MirPlace{el, {}}, MirRvUnwrapErr{in_op}, sp});
                            }
                        }
                        lower_stmt_list(ex.handler_body);
                        pop_scope(sp);
                        terminate_goto(join_bb);
                    } else {
                        terminate_goto(join_bb);
                    }

                    cur_bb_ = join_bb;
                    rv_already_assigned_ = true;
                    return MirRvUse{MirOpCopy{dest_local}};
                } else if constexpr (std::is_same_v<T, IrMatchExpr>) {
                    lower_match_common(ex.target, ex.target_type, ex.kind, ex.enum_name, ex.is_move, ex.arms, true, dest_local, sp);
                    rv_already_assigned_ = true;
                    return MirRvUse{MirOpCopy{dest_local}};
                } else if constexpr (std::is_same_v<T, IrClosureExpr>) {
                    return lower_closure_node(ex, e->type, dest_local, sp);
                } else if constexpr (std::is_same_v<T, IrMake>) {
                    std::vector<MirOperand> args;
                    std::vector<std::string> arg_labels;
                    args.reserve(ex.args.size());
                    arg_labels.reserve(ex.args.size());
                    for (const auto& a : ex.args) {
                        args.push_back(lower_expr_to_op(a.value));
                        arg_labels.push_back(a.label);
                    }
                    if (ex.kind == IrMakeKind::UserCtor && !ex.cpp_ctor_symbol.empty()) {
                        return emit_call_to(MirCallDirect{owner_.intern_fn(ex.cpp_ctor_symbol)}, std::move(args), dest_local, e->type, sp, std::move(arg_labels));
                    }
                    if ((ex.kind == IrMakeKind::Own || ex.kind == IrMakeKind::Shared) && !ex.cpp_ctor_symbol.empty() && owner_.hir_.cf && e->type.is_valid()) {
                        const auto& td = owner_.hir_.cf->type_table.get(e->type);
                        if (td.elem_type.is_valid() && !td.elem_type.is_unknown() &&
                            !(ex.args.size() == 1 && ex.args[0].value && ex.args[0].value->type == td.elem_type)) {
                            LocalId tmp_inner = new_local("_mk_in", td.elem_type, false, false, true, MirOwnershipKind::Owned, false, sp);
                            (void)emit_call_to(MirCallDirect{owner_.intern_fn(ex.cpp_ctor_symbol)}, std::move(args), tmp_inner, td.elem_type, sp, std::move(arg_labels));
                            push_stmt(MirStmtAssign{
                                MirPlace{dest_local, {}},
                                MirRvMakeContainer{ex.kind, e->type, ex.key_type, {MirOpMove{tmp_inner}}, {}},
                                sp
                            });
                            rv_already_assigned_ = true;
                            return MirRvUse{MirOpCopy{dest_local}};
                        }
                    }
                    return MirRvMakeContainer{ex.kind, e->type, ex.key_type, std::move(args), std::move(arg_labels)};
                } else if constexpr (std::is_same_v<T, IrFnCall>) {
                    SymId fs = owner_.intern_fn(ex.cpp_symbol.empty() ? ex.callee_name : ex.cpp_symbol);
                    std::vector<MirOperand> args;
                    std::vector<std::string> arg_labels;
                    args.reserve(ex.args.size());
                    arg_labels.reserve(ex.args.size());
                    auto args_safe_from = [&](std::size_t start_idx) -> bool {
                        if (ex.block_arg) return false;
                        for (std::size_t j = start_idx; j < ex.args.size(); ++j) {
                            if (ex.args[j].intent == "mut" || ex.args[j].intent == "move" ||
                                !expr_is_call_free(ex.args[j].value)) {
                                return false;
                            }
                        }
                        return true;
                    };
                    for (std::size_t ai = 0; ai < ex.args.size(); ++ai) {
                        const auto& a = ex.args[ai];
                        if (a.intent == "mut") {
                            args.push_back(lower_mut_place_op(a.value));
                        } else if (a.intent != "move" && args_safe_from(ai + 1)) {
                            args.push_back(lower_read_place_op(a.value));
                        } else {
                            MirOperand op = lower_expr_to_op(a.value);
                            if (a.intent == "move") {
                                if (const auto* cp = std::get_if<MirOpCopy>(&op)) op = MirOpMove{cp->local};
                                else if (auto* pr = std::get_if<MirOpPlaceRead>(&op)) pr->is_move = true;
                            }
                            args.push_back(std::move(op));
                        }
                        arg_labels.push_back(a.label);
                    }
                    if (ex.block_arg) {
                        LocalId bcl = new_local("_block_cl", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
                        MirRValue cl_rv = lower_closure_node(*ex.block_arg, frontend::TypeId::Unknown(), bcl, sp);
                        push_stmt(MirStmtAssign{MirPlace{bcl, {}}, std::move(cl_rv), sp});
                        args.push_back(MirOpMove{bcl});
                        arg_labels.push_back("");
                    }
                    return emit_call_to(MirCallDirect{fs, owner_.resolve_type_args(ex.type_args, fn_type_params_.empty() ? nullptr : &fn_type_params_)}, std::move(args), dest_local, e->type, sp, std::move(arg_labels));
                } else if constexpr (std::is_same_v<T, IrMethodCall>) {
                    const bool mut_r = ex.mut_receiver || is_mutating_builtin_method(ex.method_name);
                    auto args_safe_from = [&](std::size_t start_idx) -> bool {
                        if (ex.block_arg) return false;
                        for (std::size_t j = start_idx; j < ex.args.size(); ++j) {
                            if (ex.args[j].intent == "mut" || ex.args[j].intent == "move" ||
                                !expr_is_call_free(ex.args[j].value)) {
                                return false;
                            }
                        }
                        return true;
                    };
                    MirOperand recv = mut_r
                        ? lower_mut_place_op(ex.receiver)
                        : (args_safe_from(0) ? lower_read_place_op(ex.receiver) : lower_expr_to_op(ex.receiver));
                    std::vector<MirOperand> args;
                    std::vector<std::string> arg_labels;
                    args.reserve(ex.args.size());
                    arg_labels.reserve(ex.args.size());
                    for (std::size_t ai = 0; ai < ex.args.size(); ++ai) {
                        const auto& a = ex.args[ai];
                        if (a.intent == "mut") {
                            args.push_back(lower_mut_place_op(a.value));
                        } else if (a.intent != "move" && args_safe_from(ai + 1)) {
                            args.push_back(lower_read_place_op(a.value));
                        } else {
                            MirOperand op = lower_expr_to_op(a.value);
                            if (a.intent == "move") {
                                if (const auto* cp = std::get_if<MirOpCopy>(&op)) op = MirOpMove{cp->local};
                                else if (auto* pr = std::get_if<MirOpPlaceRead>(&op)) pr->is_move = true;
                            }
                            args.push_back(std::move(op));
                        }
                        arg_labels.push_back(a.label);
                    }
                    if (ex.block_arg) {
                        LocalId bcl = new_local("_block_cl", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
                        MirRValue cl_rv = lower_closure_node(*ex.block_arg, frontend::TypeId::Unknown(), bcl, sp);
                        push_stmt(MirStmtAssign{MirPlace{bcl, {}}, std::move(cl_rv), sp});
                        args.push_back(MirOpMove{bcl});
                        arg_labels.push_back("");
                    }
                    frontend::TypeId ot = ex.receiver ? ex.receiver->type : frontend::TypeId::Unknown();
                    return emit_call_to(MirCallMethod{ex.method_name, std::move(recv), ot, owner_.resolve_type_args(ex.type_args, fn_type_params_.empty() ? nullptr : &fn_type_params_)}, std::move(args), dest_local, e->type, sp, std::move(arg_labels));
                } else if constexpr (std::is_same_v<T, IrBuiltinCall>) {
                    if (ex.op == IrBuiltinOp::ScopeSpawn && active_async_scope_ != kInvalidId && ex.block_arg) {
                        LocalId tcl = new_local("_spawn_cl", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
                        std::optional<frontend::TypeId> ret_ovr;
                        if (active_async_result_elem_type_.is_valid() && !active_async_result_elem_type_.is_void() && !active_async_result_elem_type_.is_unknown() &&
                            (ex.block_arg->return_type.is_unknown() || ex.block_arg->return_type.is_void())) {
                            ret_ovr = active_async_result_elem_type_;
                        }
                        MirRValue cl_rv = lower_closure_node(*ex.block_arg, frontend::TypeId::Unknown(), tcl, sp, std::nullopt, false, ret_ovr);
                        push_stmt(MirStmtAssign{MirPlace{tcl, {}}, std::move(cl_rv), sp});
                        MirStmtAsyncScopeOp post_op{
                            MirStmtAsyncScopeOp::Kind::Post,
                            active_async_scope_,
                            MirOpMove{tcl},
                            dest_local == kInvalidId ? std::nullopt : std::optional<MirPlace>(MirPlace{dest_local, {}}),
                            sp,
                            active_async_result_elem_type_,
                        };
                        push_stmt(std::move(post_op));
                        rv_already_assigned_ = true;
                        return MirRvUse{MirOpCopy{dest_local}};
                    }
                    if (ex.op == IrBuiltinOp::OrError && ex.receiver) {
                        MirOperand recv_op = lower_expr_to_op(ex.receiver);
                        LocalId ok_l = new_local("_or_err_ok", frontend::TypeId::Bool(), false, false, true, MirOwnershipKind::Owned, false, sp);
                        push_stmt(MirStmtAssign{MirPlace{ok_l, {}}, MirRvIsSome{recv_op}, sp});
                        BlockId ok_bb = new_block("or_err_ok");
                        BlockId err_bb = new_block("or_err_fail");
                        BlockId join_bb = new_block("or_err_join");
                        set_term(MirTermBranch{MirOpCopy{ok_l}, ok_bb, err_bb});

                        cur_bb_ = ok_bb;
                        push_stmt(MirStmtAssign{MirPlace{dest_local, {}}, MirRvUnwrapSome{recv_op}, sp});
                        terminate_goto(join_bb);

                        cur_bb_ = err_bb;
                        std::vector<MirOperand> err_args;
                        err_args.reserve(ex.args.size());
                        for (const auto& a : ex.args) err_args.push_back(lower_expr_to_op(a));
                        LocalId err_l = new_local("_or_err_val", frontend::TypeId::Error(), false, false, true, MirOwnershipKind::Owned, false, sp);
                        (void)emit_call_to(MirCallBuiltin{IrBuiltinOp::MakeError, "or_error_make", {}, {}, std::nullopt},
                                           std::move(err_args), err_l, frontend::TypeId::Error(), sp);
                        push_stmt(MirStmtAssign{MirPlace{dest_local, {}}, MirRvUse{MirOpMove{err_l}}, sp});
                        terminate_goto(join_bb);

                        cur_bb_ = join_bb;
                        rv_already_assigned_ = true;
                        return MirRvUse{MirOpCopy{dest_local}};
                    }
                    if (ex.op == IrBuiltinOp::WrappingAs || ex.op == IrBuiltinOp::SaturatingAs || ex.op == IrBuiltinOp::TryAs ||
                        ex.op == IrBuiltinOp::BoolCast || ex.op == IrBuiltinOp::ByteCast || ex.op == IrBuiltinOp::CharCast ||
                        ex.op == IrBuiltinOp::StrCast) {
                        MirOperand arg0 = ex.receiver ? lower_expr_to_op(ex.receiver)
                            : (!ex.args.empty() ? lower_expr_to_op(ex.args[0]) : MirConstNone{});
                        return MirRvCast{ex.op_name, std::move(arg0), e->type};
                    }
                    std::optional<MirOperand> recv;
                    if (ex.receiver) {
                        if ((ex.op == IrBuiltinOp::BuiltinMethod && is_mutating_builtin_method(ex.op_name)) ||
                            ex.op == IrBuiltinOp::SqliteTx) {
                            recv = lower_mut_place_op(ex.receiver);
                        } else {
                            recv = lower_expr_to_op(ex.receiver);
                        }
                    }
                    std::vector<MirOperand> args;
                    args.reserve(ex.args.size());
                    for (const auto& a : ex.args) args.push_back(lower_expr_to_op(a));
                    std::optional<LocalId> block_l;
                    if (ex.block_arg) {
                        LocalId bcl = new_local("_bcl", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
                        std::optional<frontend::TypeId> p0_ovr;
                        bool force_mut0 = false;
                        std::optional<frontend::TypeId> ret_ovr;
                        if (ex.op == IrBuiltinOp::SqliteTx) {
                            if (owner_.hir_.cf && (ex.block_arg->return_type.is_unknown() || ex.block_arg->return_type.is_void())) {
                                ret_ovr = owner_.hir_.cf->type_table.make_fallible(frontend::TypeId::Void());
                            }
                            if (ex.receiver && ex.receiver->type.is_valid()) {
                                p0_ovr = ex.receiver->type;
                            }
                            force_mut0 = true;
                        }
                        MirRValue cl_rv = lower_closure_node(*ex.block_arg, frontend::TypeId::Unknown(), bcl, sp, p0_ovr, force_mut0, ret_ovr);
                        push_stmt(MirStmtAssign{MirPlace{bcl, {}}, std::move(cl_rv), sp});
                        block_l = bcl;
                    }
                    auto resolved_targs = owner_.resolve_type_args(ex.type_args, fn_type_params_.empty() ? nullptr : &fn_type_params_);
                    MirCallBuiltin mcb{ex.op, ex.op_name, std::move(recv), std::move(resolved_targs), block_l, {}};
                    if (ex.op == IrBuiltinOp::Assert && !ex.args.empty() && ex.args[0]) {
                        auto fmt_short = [](auto&& self, const IrExprPtr& node) -> std::string {
                            if (!node) return "";
                            return std::visit([&](const auto& x) -> std::string {
                                using NT = std::decay_t<decltype(x)>;
                                if constexpr (std::is_same_v<NT, IrLocalRef>) return x.name;
                                else if constexpr (std::is_same_v<NT, IrLiteral>) return x.value;
                                else if constexpr (std::is_same_v<NT, IrBinary>) {
                                    std::string l = self(self, x.left);
                                    std::string r = self(self, x.right);
                                    if (l.empty() || r.empty()) return "";
                                    return std::format("({} {} {})", l, x.op, r);
                                } else if constexpr (std::is_same_v<NT, IrUnary>) {
                                    std::string o = self(self, x.operand);
                                    return o.empty() ? "" : std::format("({}{})", x.op, o);
                                } else if constexpr (std::is_same_v<NT, IrFieldAccess>) {
                                    std::string o = self(self, x.object);
                                    return o.empty() ? "" : std::format("{}.{}", o, x.field);
                                }
                                return "";
                            }, node->node);
                        };
                        mcb.assert_expr = fmt_short(fmt_short, ex.args[0]);
                    }
                    return emit_call_to(std::move(mcb), std::move(args), dest_local, e->type, sp);
                } else if constexpr (std::is_same_v<T, IrEnumVariantCtor>) {
                    SymId es = owner_.intern_enum(ex.enum_name);
                    std::vector<MirOperand> pay;
                    pay.reserve(ex.args.size());
                    for (const auto& a : ex.args) pay.push_back(lower_expr_to_op(a));
                    std::vector<frontend::TypeId> targs;
                    if (owner_.hir_.cf && e->type.is_valid()) {
                        const auto& td = owner_.hir_.cf->type_table.get(e->type);
                        if (td.kind == frontend::TypeKind::GenericInst) targs = td.type_args;
                    }
                    return MirRvMakeEnum{es, owner_.enum_variant_idx(ex.enum_name, ex.variant_name), ex.variant_name, std::move(targs), std::move(pay)};
                } else if constexpr (std::is_same_v<T, IrClosureCall>) {
                    MirOperand callee = lower_expr_to_op(ex.callee);
                    LocalId cl_l = op_to_place(callee, ex.callee ? ex.callee->type : frontend::TypeId::Unknown(), sp).base;
                    std::vector<MirOperand> args;
                    args.reserve(ex.args.size());
                    for (const auto& a : ex.args) args.push_back(lower_expr_to_op(a.value));
                    if (ex.block_arg) {
                        LocalId bcl = new_local("_bcl", frontend::TypeId::Unknown(), false, false, true, MirOwnershipKind::Owned, false, sp);
                        MirRValue cl_rv = lower_closure_node(*ex.block_arg, frontend::TypeId::Unknown(), bcl, sp);
                        push_stmt(MirStmtAssign{MirPlace{bcl, {}}, std::move(cl_rv), sp});
                        args.push_back(MirOpMove{bcl});
                    }
                    return emit_call_to(MirCallClosure{cl_l}, std::move(args), dest_local, e->type, sp);
                } else if constexpr (std::is_same_v<T, IrForeignCall>) {
                    std::vector<MirOperand> args;
                    args.reserve(ex.args.size());
                    for (const auto& a : ex.args) {
                        if (a.intent == "mut") {
                            args.push_back(lower_mut_place_op(a.value));
                        } else {
                            args.push_back(lower_expr_to_op(a.value));
                        }
                    }
                    std::string sym = ex.raw_callee_cpp;
                    if (ex.is_c_import) {
                        if (auto p = sym.rfind("::"); p != std::string::npos) sym = sym.substr(p + 2);
                        else if (auto d = sym.rfind('.'); d != std::string::npos) sym = sym.substr(d + 1);
                    }
                    return emit_call_to(MirCallForeign{std::move(sym), ex.is_c_import, ex.cpp_param_types, ex.c_return_type}, std::move(args), dest_local, e->type, sp);
                } else if constexpr (std::is_same_v<T, IrForeignExpr>) {
                    std::string sym = ex.raw_cpp;
                    if (ex.is_c_import) {
                        if (auto p = sym.rfind("::"); p != std::string::npos) sym = sym.substr(p + 2);
                        else if (auto d = sym.rfind('.'); d != std::string::npos) sym = sym.substr(d + 1);
                    }
                    return MirRvOpaqueForeign{std::move(sym), ex.is_c_import};
                } else {
                    static_assert([]<class>() { return false; }.template operator()<T>(),
                                  "unhandled IrExpr variant in MirLowerer3A::lower_expr_rvalue");
                }
            }, e->node);
        }
    };

    [[nodiscard]] auto lower_fn(const IrFnDecl& fn) -> MirFn {
        MirFn mf;
        std::string key = fn.cpp_symbol.empty() ? fn.ast.name : fn.cpp_symbol;
        mf.sym = intern_fn(key);
        mf.debug_name = fn.ast.name;
        mf.package_name = fn.ast.package_name;
        mf.is_main = fn.is_main;
        mf.is_extern_c = fn.ast.is_extern_c;
        mf.is_stdlib = fn.ast.is_stdlib;
        mf.is_fallible = fn.is_fallible;
        mf.is_fallible_void = fn.is_fallible_void;
        mf.is_ptr_return = fn.is_ptr_return;
        mf.return_type = fn.return_type;
        mf.type_params.reserve(fn.ast.type_params.size());
        for (const auto& tp : fn.ast.type_params) mf.type_params.push_back(tp.name);
        mf.is_generic_template = !mf.type_params.empty() || !fn.ast.owner_type_params.empty();
        if (!mf.is_generic_template && hir_.cf) {
            if (hir_.cf->type_table.contains_type_param(fn.return_type) ||
                (fn.ast.receiver && hir_.cf->type_table.contains_type_param(fn.receiver_type))) {
                mf.is_generic_template = true;
            } else {
                for (frontend::TypeId pt : fn.param_types) {
                    if (hir_.cf->type_table.contains_type_param(pt)) {
                        mf.is_generic_template = true;
                        break;
                    }
                }
            }
        }
        mf.span = IrSpan{fn.ast.source_path, fn.ast.line, 1};

        FnBuilder b(*this, mf, false, nullptr);
        BlockId entry = b.new_block("entry");
        b.cur_bb_ = entry;

        if (fn.ast.receiver) {
            bool is_mut = fn.ast.receiver->intent == "mut";
            LocalId rl = b.new_local(fn.ast.receiver->name, fn.receiver_type, is_mut, true, false, MirOwnershipKind::Owned, false, mf.span);
            b.bind_local(fn.ast.receiver->name, rl);
            mf.receiver_local = rl;
        }
        for (std::size_t i = 0; i < fn.ast.params.size(); ++i) {
            const auto& p = fn.ast.params[i];
            frontend::TypeId pt = i < fn.param_types.size() ? fn.param_types[i] : frontend::TypeId::Unknown();
            bool is_mut = p.intent == "mut";
            MirOwnershipKind own = (p.intent == "move") ? MirOwnershipKind::MoveOnly : MirOwnershipKind::Owned;
            LocalId pl = b.new_local(p.name, pt, is_mut, true, false, own, false, IrSpan{fn.ast.source_path, p.line, p.col});
            b.bind_local(p.name, pl);
            mf.param_locals.push_back(pl);
        }

        if (!fn.ast.is_extern_c && !fn.ast.body_stripped) {
            b.lower_stmt_list(fn.body);
            b.finalize_cfg(mf.span, fn.is_main);
        } else {
            b.set_term(MirTermReturn{std::nullopt, mf.span});
        }
        return mf;
    }

    [[nodiscard]] auto lower_test_fn(const IrTestDecl& td, std::size_t idx) -> MirFn {
        MirFn mf;
        mf.sym = prog_.intern_sym(std::format("test_fn_{}_{}", idx, td.ast.name));
        mf.debug_name = "test:" + td.ast.name;
        mf.package_name = td.ast.package_name;
        mf.return_type = frontend::TypeId::Void();
        mf.span = IrSpan{td.ast.source_path, td.ast.line, 1};

        FnBuilder b(*this, mf, true, nullptr);
        BlockId entry = b.new_block("entry");
        b.cur_bb_ = entry;

        for (std::size_t i = 0; i < td.ast.params.size(); ++i) {
            const auto& p = td.ast.params[i];
            frontend::TypeId pt = i < td.param_types.size() ? td.param_types[i] : frontend::TypeId::Unknown();
            LocalId pl = b.new_local(p.name, pt, false, true, false, MirOwnershipKind::Owned, false, IrSpan{td.ast.source_path, p.line, p.col});
            b.bind_local(p.name, pl);
            mf.param_locals.push_back(pl);
        }
        for (const auto& bv : td.bench_variations) {
            if (!bv.ast.name.empty() && bv.ast.name != "_") {
                LocalId vl = b.new_local(bv.ast.name, bv.elem_type, false, true, false, MirOwnershipKind::Owned, false, mf.span);
                b.bind_local(bv.ast.name, vl);
                mf.param_locals.push_back(vl);
            }
        }
        b.lower_stmt_list(td.body);
        b.finalize_cfg(mf.span, false);
        return mf;
    }
};

} // namespace mir3a_detail

[[nodiscard]] CFIRE_MIR_LOWER_INLINE auto lower_mir_3a(const IrProgram& hir) -> MirProgram {
    mir3a_detail::MirLowerer3A lowerer(hir);
    return lowerer.run();
}

} // namespace cfire::ir
