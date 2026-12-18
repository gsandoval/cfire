// src/ir/mir_verify_impl.hpp — Structural & Ownership Invariant Verifiers for Stage 3A & 3B

#include <format>
#include <string>
#include <vector>

namespace cfire::ir {

namespace mir_verify_detail {

class MirVerifier {
public:
    MirVerifier(const MirProgram& mir, bool check_3b, bool check_3c = false)
        : mir_(mir), check_3b_(check_3b || check_3c), check_3c_(check_3c) {}

    [[nodiscard]] auto run() -> std::vector<cfire::diag::StructuredDiagnostic> {
        if (check_3c_) {
            if (mir_.stage != MirStage::Stage3C) {
                report(IrSpan{}, "MIR program has stage != Stage3C in verify_mir_3c");
            }
            for (const auto& [sp, err] : mir_.stage3c_errors) {
                report(sp, err);
            }
            for (const auto& lay : mir_.layouts) {
                if (lay.align == 0 || (lay.align & (lay.align - 1)) != 0) {
                    report(IrSpan{}, std::format("MirTypeLayout for #{} has non-power-of-2 align {}", lay.type.index, lay.align));
                } else if (lay.size > 0 && (lay.size % lay.align) != 0) {
                    report(IrSpan{}, std::format("MirTypeLayout for #{} size {} not multiple of align {}", lay.type.index, lay.size, lay.align));
                }
                if (lay.stride < lay.size) {
                    report(IrSpan{}, std::format("MirTypeLayout for #{} stride {} < size {}", lay.type.index, lay.stride, lay.size));
                }
            }
            for (const auto& inst : mir_.mono_instances) {
                check_sym(inst.instance_sym, IrSpan{}, "MirMonoInstance.instance_sym");
                check_sym(inst.origin_sym, IrSpan{}, "MirMonoInstance.origin_sym");
            }
            for (const auto& dg : mir_.drop_glues) {
                check_sym(dg.sym, IrSpan{}, "MirDropGlueFn.sym");
                if (dg.align == 0 || (dg.align & (dg.align - 1)) != 0 || dg.size == 0) {
                    report(IrSpan{}, std::format("MirDropGlueFn for #{} has invalid size/align ({}/{})", dg.type.index, dg.size, dg.align));
                }
            }
        } else if (check_3b_ && mir_.stage != MirStage::Stage3B) {
            report(IrSpan{}, "MIR program has stage != Stage3B in verify_mir_3b");
        }
        for (const auto& sm : mir_.structs) {
            check_sym(sm.struct_sym, IrSpan{}, "MirStructMeta.struct_sym");
        }
        for (const auto& em : mir_.enums) {
            check_sym(em.enum_sym, IrSpan{}, "MirEnumMeta.enum_sym");
        }
        for (const auto& ce : mir_.closure_envs) {
            check_sym(ce.env_struct_sym, IrSpan{}, "MirClosureEnvDef.env_struct_sym");
            check_sym(ce.fn_sym, IrSpan{}, "MirClosureEnvDef.fn_sym");
            if (ce.drop_sym != kInvalidId) {
                check_sym(ce.drop_sym, IrSpan{}, "MirClosureEnvDef.drop_sym");
            }
        }
        for (const auto& td : mir_.tests) {
            check_sym(td.sym, td.span, "MirTestDescriptor.sym");
            check_sym(td.fn_sym, td.span, "MirTestDescriptor.fn_sym");
            for (SymId as : td.auto_json_struct_syms) {
                check_sym(as, td.span, "MirTestDescriptor.auto_json_struct_syms");
            }
        }
        for (const auto& gv : mir_.globals) {
            check_sym(gv.sym, gv.span, "MirGlobal.sym");
        }
        for (const auto& fn : mir_.functions) {
            verify_fn(fn);
        }
        return std::move(diags_);
    }

private:
    const MirProgram& mir_;
    bool check_3b_ = false;
    bool check_3c_ = false;
    std::vector<cfire::diag::StructuredDiagnostic> diags_{};

    void report(const IrSpan& sp, std::string msg) {
        auto d = cfire::diag::diag(sp.source_path, sp.line, sp.col, "cfire/IR-VERIFIER-ERROR",
            std::format("MIR invariant violation ({}): {}", check_3b_ ? "3B" : "3A", msg));
        d.severity = "error";
        diags_.push_back(std::move(d));
    }

    void check_sym(SymId sym, const IrSpan& sp, std::string_view ctx) {
        if (sym >= mir_.sym_names.size()) {
            report(sp, std::format("invalid SymId {} in {}", sym, ctx));
        }
    }

    void check_local(const MirFn& fn, LocalId lid, const IrSpan& sp, std::string_view ctx) {
        if (lid >= fn.locals.size()) {
            report(sp, std::format("invalid LocalId {} (>= {}) in {} of '{}'",
                lid, fn.locals.size(), ctx, fn.debug_name));
        }
    }

    void check_block(const MirFn& fn, BlockId bid, const IrSpan& sp, std::string_view ctx) {
        if (bid >= fn.blocks.size()) {
            report(sp, std::format("invalid BlockId {} (>= {}) in {} of '{}'",
                bid, fn.blocks.size(), ctx, fn.debug_name));
        }
    }

    void check_place(const MirFn& fn, const MirPlace& p, const IrSpan& sp) {
        check_local(fn, p.base, sp, "MirPlace.base");
        for (const auto& pr : p.projections) {
            if (const auto* ix = std::get_if<MirProjIndex>(&pr)) {
                check_local(fn, ix->index_local, sp, "MirProjIndex.index_local");
            }
        }
    }

    void check_operand(const MirFn& fn, const MirOperand& op, const IrSpan& sp) {
        std::visit([&](const auto& x) {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, MirOpCopy> || std::is_same_v<T, MirOpMove> ||
                          std::is_same_v<T, MirOpBorrow> || std::is_same_v<T, MirOpMutBorrow>) {
                check_local(fn, x.local, sp, "MirOperand local");
            } else if constexpr (std::is_same_v<T, MirOpPlaceRead>) {
                check_place(fn, x.place, sp);
            } else if constexpr (std::is_same_v<T, MirOpFnSym> || std::is_same_v<T, MirOpGlobalSym>) {
                check_sym(x.sym, sp, "MirOperand sym");
            } else if constexpr (std::is_same_v<T, MirOpEnumTag>) {
                check_sym(x.enum_sym, sp, "MirOpEnumTag.enum_sym");
            }
        }, op);
    }

    [[nodiscard]] static auto is_non_persistent_rvalue_for_view(const MirRValue& rv) -> bool {
        return std::holds_alternative<MirRvMakeEnum>(rv) ||
               std::holds_alternative<MirRvFmtBufFinish>(rv) ||
               std::holds_alternative<MirRvMakeClosure>(rv) ||
               std::holds_alternative<MirRvMakePendingClosure>(rv);
    }

    void check_rvalue(const MirFn& fn, const MirPlace& lhs, const MirRValue& rv, const IrSpan& sp) {
        if (!mir_.has_cpp_interop && std::holds_alternative<MirRvOpaqueForeign>(rv)) {
            report(sp, std::format("MirRvOpaqueForeign leaked into pure-.cf MIR function '{}'", fn.debug_name));
        }
        if (lhs.projections.empty() && lhs.base < fn.locals.size()) {
            const auto& ldecl = fn.locals[lhs.base];
            if (ldecl.ownership == MirOwnershipKind::Borrow && ldecl.is_persistent_view &&
                is_non_persistent_rvalue_for_view(rv)) {
                report(sp, std::format("persistent view local '{}' assigned from non-persistent rvalue without MaterializeOwned",
                    ldecl.debug_name));
            }
        }
        std::visit([&](const auto& r) {
            using T = std::decay_t<decltype(r)>;
            if constexpr (std::is_same_v<T, MirRvUse>) check_operand(fn, r.operand, sp);
            else if constexpr (std::is_same_v<T, MirRvMaterializeOwned>) check_operand(fn, r.operand, sp);
            else if constexpr (std::is_same_v<T, MirRvUnary> || std::is_same_v<T, MirRvCast>) {
                check_operand(fn, r.operand, sp);
            } else if constexpr (std::is_same_v<T, MirRvBinary>) {
                check_operand(fn, r.left, sp);
                check_operand(fn, r.right, sp);
            } else if constexpr (std::is_same_v<T, MirRvMakeStruct>) {
                if (r.struct_sym != kInvalidId) check_sym(r.struct_sym, sp, "MirRvMakeStruct.struct_sym");
                for (const auto& [_, fv] : r.fields) check_operand(fn, fv, sp);
            } else if constexpr (std::is_same_v<T, MirRvMakeTuple> || std::is_same_v<T, MirRvMakeArray>) {
                for (const auto& el : r.elems) check_operand(fn, el, sp);
            } else if constexpr (std::is_same_v<T, MirRvMakeEnum>) {
                check_sym(r.enum_sym, sp, "MirRvMakeEnum.enum_sym");
                for (const auto& p : r.payload) check_operand(fn, p, sp);
            } else if constexpr (std::is_same_v<T, MirRvSliceRange>) {
                check_operand(fn, r.object, sp);
                if (r.start) check_operand(fn, *r.start, sp);
                if (r.end) check_operand(fn, *r.end, sp);
            } else if constexpr (std::is_same_v<T, MirRvLen>) check_operand(fn, r.object, sp);
            else if constexpr (std::is_same_v<T, MirRvIsSome> || std::is_same_v<T, MirRvUnwrapSome>) {
                check_operand(fn, r.opt, sp);
            } else if constexpr (std::is_same_v<T, MirRvIsOk> || std::is_same_v<T, MirRvUnwrapOk> ||
                                 std::is_same_v<T, MirRvUnwrapErr>) {
                check_operand(fn, r.res, sp);
            } else if constexpr (std::is_same_v<T, MirRvEnumDiscriminant>) {
                check_operand(fn, r.enum_val, sp);
            } else if constexpr (std::is_same_v<T, MirRvErrorPushFrame>) {
                check_operand(fn, r.err, sp);
            } else if constexpr (std::is_same_v<T, MirRvFmtBufFinish>) {
                check_local(fn, r.buf, sp, "MirRvFmtBufFinish.buf");
            } else if constexpr (std::is_same_v<T, MirRvCursorInit>) {
                check_operand(fn, r.iterable, sp);
                if (r.range_end) check_operand(fn, *r.range_end, sp);
            } else if constexpr (std::is_same_v<T, MirRvCursorNext>) {
                check_local(fn, r.cursor, sp, "MirRvCursorNext.cursor");
            } else if constexpr (std::is_same_v<T, MirRvMakeContainer>) {
                for (const auto& a : r.args) check_operand(fn, a, sp);
            } else if constexpr (std::is_same_v<T, MirRvMakeClosure>) {
                if (r.closure_id >= mir_.closure_envs.size()) {
                    report(sp, std::format("MirRvMakeClosure closure_id {} out of bounds ({})",
                        r.closure_id, mir_.closure_envs.size()));
                } else {
                    const auto& env = mir_.closure_envs[r.closure_id];
                    if (r.captures.size() != env.fields.size()) {
                        report(sp, std::format("MirRvMakeClosure capture count {} != env fields {}",
                            r.captures.size(), env.fields.size()));
                    }
                }
                check_sym(r.env_struct_sym, sp, "MirRvMakeClosure.env_struct_sym");
                check_sym(r.fn_sym, sp, "MirRvMakeClosure.fn_sym");
                if (r.drop_sym != kInvalidId) check_sym(r.drop_sym, sp, "MirRvMakeClosure.drop_sym");
                for (const auto& c : r.captures) check_operand(fn, c, sp);
            } else if constexpr (std::is_same_v<T, MirRvMakePendingClosure>) {
                if (check_3b_) {
                    report(sp, std::format("unlowered MakePendingClosure(#{}) survived into Stage 3B", r.pending_idx));
                } else if (r.pending_idx >= fn.pending_closures.size()) {
                    report(sp, std::format("MakePendingClosure index {} out of bounds", r.pending_idx));
                }
            }
        }, rv);
    }

    void verify_fn(const MirFn& fn) {
        check_sym(fn.sym, fn.span, "MirFn.sym");
        for (const auto& l : fn.locals) {
            if (l.debug_name == "_") {
                report(l.span, std::format("unlowered '_' local leaked into MIR function '{}'", fn.debug_name));
            }
        }
        if (fn.blocks.empty()) {
            report(fn.span, std::format("MIR function '{}' has 0 basic blocks", fn.debug_name));
            return;
        }
        if (check_3b_) {
            if (!fn.pending_matches.empty() || !fn.pending_closures.empty() || !fn.pending_async_scopes.empty()) {
                report(fn.span, std::format("MIR function '{}' still has pending Stage 3A metadata at Stage 3B", fn.debug_name));
            }
        }
        if (check_3c_ && !fn.is_generic_template && mir_.cf_types) {
            if (mir_.cf_types->type_table.contains_type_param(fn.return_type)) {
                report(fn.span, std::format("unresolved TypeParam in concrete MIR function '{}' return type", fn.debug_name));
            }
            for (const auto& l : fn.locals) {
                if (mir_.cf_types->type_table.contains_type_param(l.type)) {
                    report(l.span, std::format("unresolved TypeParam in local '{}' of concrete MIR function '{}'", l.debug_name, fn.debug_name));
                }
            }
        }

        for (const auto& pc : fn.pending_closures) {
            if (pc.body_fn) verify_fn(*pc.body_fn);
        }

        for (const auto& bb : fn.blocks) {
            for (const auto& s : bb.stmts) {
                std::visit([&](const auto& st) {
                    using T = std::decay_t<decltype(st)>;
                    if constexpr (std::is_same_v<T, MirStmtAssign>) {
                        check_place(fn, st.place, st.span);
                        check_rvalue(fn, st.place, st.rvalue, st.span);
                    } else if constexpr (std::is_same_v<T, MirStmtStorageLive> || std::is_same_v<T, MirStmtStorageDead>) {
                        check_local(fn, st.local, st.span, "StorageLive/Dead");
                    } else if constexpr (std::is_same_v<T, MirStmtDeferPush>) {
                        report(st.span, "unlowered MirStmtDeferPush survived defer elaboration");
                    } else if constexpr (std::is_same_v<T, MirStmtFmtAppendLit>) {
                        check_local(fn, st.buf, st.span, "FmtAppendLit.buf");
                    } else if constexpr (std::is_same_v<T, MirStmtFmtAppendVal>) {
                        check_local(fn, st.buf, st.span, "FmtAppendVal.buf");
                        check_operand(fn, st.value, st.span);
                    } else if constexpr (std::is_same_v<T, MirStmtAsyncScopeOp>) {
                        check_local(fn, st.scope_local, st.span, "AsyncScopeOp.scope_local");
                        if (st.arg) check_operand(fn, *st.arg, st.span);
                        if (st.dest) check_place(fn, *st.dest, st.span);
                    } else if constexpr (std::is_same_v<T, MirStmtPendingMatch>) {
                        if (check_3b_) {
                            report(st.span, std::format("unlowered PendingMatch(#{}) survived into Stage 3B", st.pending_idx));
                        } else if (st.pending_idx >= fn.pending_matches.size()) {
                            report(st.span, std::format("PendingMatch index {} out of bounds", st.pending_idx));
                        }
                    } else if constexpr (std::is_same_v<T, MirStmtPendingAsyncScope>) {
                        if (check_3b_) {
                            report(st.span, std::format("unlowered PendingAsyncScope(#{}) survived into Stage 3B", st.pending_idx));
                        } else if (st.pending_idx >= fn.pending_async_scopes.size()) {
                            report(st.span, std::format("PendingAsyncScope index {} out of bounds", st.pending_idx));
                        }
                    } else if constexpr (std::is_same_v<T, MirStmtForeignBlock>) {
                        if (!mir_.has_cpp_interop) {
                            report(st.span, std::format("ForeignBlock leaked into pure-.cf MIR function '{}'", fn.debug_name));
                        }
                    } else if constexpr (std::is_same_v<T, MirStmtDrop>) {
                        check_place(fn, st.place, st.span);
                        if (st.drop_fn_sym != kInvalidId) check_sym(st.drop_fn_sym, st.span, "MirStmtDrop.drop_fn_sym");
                        if (st.size == 0 || st.align == 0 || (st.align & (st.align - 1)) != 0) {
                            report(st.span, std::format("MirStmtDrop has invalid size/align ({}/{})", st.size, st.align));
                        }
                    }
                }, s);
            }

            std::visit([&](const auto& tm) {
                using T = std::decay_t<decltype(tm)>;
                if constexpr (std::is_same_v<T, MirTermNone>) {
                    report(fn.span, std::format("block bb{} in '{}' has MirTermNone terminator", bb.id, fn.debug_name));
                } else if constexpr (std::is_same_v<T, MirTermGoto>) {
                    check_block(fn, tm.target, fn.span, "MirTermGoto.target");
                } else if constexpr (std::is_same_v<T, MirTermBranch>) {
                    check_operand(fn, tm.cond, fn.span);
                    check_block(fn, tm.then_bb, fn.span, "MirTermBranch.then_bb");
                    check_block(fn, tm.else_bb, fn.span, "MirTermBranch.else_bb");
                } else if constexpr (std::is_same_v<T, MirTermSwitchInt>) {
                    check_operand(fn, tm.discr, fn.span);
                    for (const auto& [_, tb] : tm.targets) check_block(fn, tb, fn.span, "MirTermSwitchInt.target");
                    check_block(fn, tm.otherwise, fn.span, "MirTermSwitchInt.otherwise");
                } else if constexpr (std::is_same_v<T, MirTermCall>) {
                    std::visit([&](const auto& c) {
                        using C = std::decay_t<decltype(c)>;
                        if constexpr (std::is_same_v<C, MirCallDirect>) check_sym(c.sym, tm.span, "MirCallDirect.sym");
                        else if constexpr (std::is_same_v<C, MirCallMethod>) {
                            if (c.receiver) check_operand(fn, *c.receiver, tm.span);
                        } else if constexpr (std::is_same_v<C, MirCallBuiltin>) {
                            if (c.receiver) check_operand(fn, *c.receiver, tm.span);
                            if (c.closure_arg) check_local(fn, *c.closure_arg, tm.span, "MirCallBuiltin.closure_arg");
                        } else if constexpr (std::is_same_v<C, MirCallClosure>) {
                            check_local(fn, c.callee_local, tm.span, "MirCallClosure.callee_local");
                        }
                    }, tm.callee);
                    for (const auto& a : tm.args) check_operand(fn, a, tm.span);
                    if (tm.dest) check_place(fn, *tm.dest, tm.span);
                    check_block(fn, tm.next_bb, tm.span, "MirTermCall.next_bb");
                } else if constexpr (std::is_same_v<T, MirTermReturn>) {
                    if (tm.value) check_operand(fn, *tm.value, tm.span);
                } else if constexpr (std::is_same_v<T, MirTermPanic>) {
                    check_operand(fn, tm.msg, tm.span);
                }
            }, bb.terminator);
        }
    }
};

} // namespace mir_verify_detail

[[nodiscard]] CFIRE_MIR_VERIFY_INLINE auto verify_mir_3a(const MirProgram& mir)
    -> std::vector<cfire::diag::StructuredDiagnostic> {
    mir_verify_detail::MirVerifier v(mir, false);
    return v.run();
}

[[nodiscard]] CFIRE_MIR_VERIFY_INLINE auto verify_mir_3b(const MirProgram& mir)
    -> std::vector<cfire::diag::StructuredDiagnostic> {
    mir_verify_detail::MirVerifier v(mir, true, false);
    return v.run();
}

[[nodiscard]] CFIRE_MIR_VERIFY_INLINE auto verify_mir_3c(const MirProgram& mir)
    -> std::vector<cfire::diag::StructuredDiagnostic> {
    mir_verify_detail::MirVerifier v(mir, true, true);
    return v.run();
}

} // namespace cfire::ir
