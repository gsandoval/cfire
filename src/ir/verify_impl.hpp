// src/ir/verify_impl.hpp — Implementation of Typed HIR Invariant Verification Gate

#include <format>
#include <string>
#include <unordered_set>
#include <vector>

namespace cfire::ir {

namespace detail {

class IrVerifier {
public:
    explicit IrVerifier(const IrProgram& prog) : prog_(prog) {}

    [[nodiscard]] auto run() -> std::vector<cfire::diag::StructuredDiagnostic> {
        for (const auto& st : prog_.structs) {
            for (const auto& def_e : st.field_defaults) {
                verify_expr(def_e, false);
            }
        }
        for (const auto& gv : prog_.globals) {
            verify_expr(gv.value, false);
        }
        for (const auto& fn : prog_.functions) {
            scope_locals_.clear();
            scope_locals_.emplace_back();
            if (fn.ast.receiver) {
                check_binding(fn.cpp_receiver_name, fn.ast.receiver->line, fn.ast.receiver->col, fn.ast.source_path);
            }
            for (std::size_t i = 0; i < fn.cpp_param_names.size() && i < fn.ast.params.size(); ++i) {
                check_binding(fn.cpp_param_names[i], fn.ast.params[i].line, fn.ast.params[i].col, fn.ast.source_path);
            }
            verify_stmt_list(fn.body);
        }
        for (const auto& td : prog_.tests) {
            scope_locals_.clear();
            scope_locals_.emplace_back();
            for (std::size_t i = 0; i < td.cpp_param_names.size() && i < td.ast.params.size(); ++i) {
                check_binding(td.cpp_param_names[i], td.ast.params[i].line, td.ast.params[i].col, td.ast.source_path);
            }
            verify_stmt_list(td.body);
        }
        return std::move(diags_);
    }

private:
    const IrProgram& prog_;
    std::vector<cfire::diag::StructuredDiagnostic> diags_{};
    std::vector<std::unordered_set<std::string>> scope_locals_{};

    void report(const IrSpan& sp, std::string msg) {
        auto d = cfire::diag::diag(sp.source_path, sp.line, sp.col, "cfire/IR-VERIFIER-ERROR",
            std::format("HIR invariant violation: {}", msg));
        d.severity = "error";
        diags_.push_back(std::move(d));
    }

    void check_binding(const std::string& cpp_name, int line, int col, const std::string& path) {
        if (cpp_name == "_") {
            report(IrSpan{path, line, col}, "unlowered '_' wildcard binding reached IR");
            return;
        }
        if (scope_locals_.empty()) return;
        if (!cpp_name.empty() && !cpp_name.starts_with("_cf_discard_")) {
            if (!scope_locals_.back().insert(cpp_name).second) {
                report(IrSpan{path, line, col}, std::format("duplicate local binding '{}' in same HIR scope", cpp_name));
            }
        }
    }

    void verify_stmt_list(const std::vector<IrStmtPtr>& stmts) {
        for (const auto& s : stmts) verify_stmt(s);
    }

    void verify_stmt(const IrStmtPtr& s) {
        if (!s) return;
        std::visit([&](const auto& st) {
            using T = std::decay_t<decltype(st)>;
            if constexpr (std::is_same_v<T, IrVarDecl>) {
                verify_expr(st.init, false);
                check_binding(st.cpp_name, s->span.line, s->span.col, s->span.source_path);
                if (!prog_.has_cpp_interop && prog_.cf && st.type.is_unknown() &&
                    (!st.init || !std::holds_alternative<IrClosureExpr>(st.init->node))) {
                    report(s->span, std::format("variable '{}' has Unknown type in pure .cf HIR", st.name));
                }
                if (st.force_str_view && (st.is_mut || st.force_owned_text ||
                                          !is_provably_persistent_view_init(st.init, /*is_str_view=*/true))) {
                    report(s->span, std::format("str view binding '{}' initialized from non-persistent expression", st.name));
                }
                if (st.force_slice_view && (st.is_mut || st.force_owned_slice ||
                                            !is_provably_persistent_view_init(st.init, /*is_str_view=*/false))) {
                    report(s->span, std::format("slice view binding '{}' initialized from non-persistent expression", st.name));
                }
            } else if constexpr (std::is_same_v<T, IrDestructureDecl>) {
                verify_expr(st.init, false);
                for (const auto& b : st.bindings) {
                    check_binding(b.cpp_name, s->span.line, s->span.col, s->span.source_path);
                }
            } else if constexpr (std::is_same_v<T, IrDestructureAssign>) {
                for (const auto& t : st.targets) verify_expr(t.expr, true);
                verify_expr(st.value, false);
            } else if constexpr (std::is_same_v<T, IrAssign>) {
                verify_expr(st.target, true);
                verify_expr(st.value, false);
            } else if constexpr (std::is_same_v<T, IrExprStmt>) {
                verify_expr(st.expr, false);
            } else if constexpr (std::is_same_v<T, IrReturn>) {
                verify_expr(st.value, false);
            } else if constexpr (std::is_same_v<T, IrDefer>) {
                verify_expr(st.call, false);
                scope_locals_.emplace_back();
                verify_stmt_list(st.body);
                scope_locals_.pop_back();
            } else if constexpr (std::is_same_v<T, IrIf>) {
                verify_expr(st.unwrap_init, false);
                scope_locals_.emplace_back();
                if (!st.unwrap_var.empty()) {
                    check_binding(st.unwrap_cpp_var, s->span.line, s->span.col, s->span.source_path);
                }
                verify_expr(st.cond, false);
                verify_stmt_list(st.then_body);
                scope_locals_.pop_back();
                if (!st.else_body.empty()) {
                    scope_locals_.emplace_back();
                    verify_stmt_list(st.else_body);
                    scope_locals_.pop_back();
                }
            } else if constexpr (std::is_same_v<T, IrFor>) {
                verify_expr(st.iter_expr, false);
                verify_expr(st.range_end, false);
                scope_locals_.emplace_back();
                if (!st.index_var.empty()) check_binding(st.index_cpp_var, s->span.line, s->span.col, s->span.source_path);
                if (!st.item_var.empty()) check_binding(st.item_cpp_var, s->span.line, s->span.col, s->span.source_path);
                verify_stmt_list(st.body);
                scope_locals_.pop_back();
            } else if constexpr (std::is_same_v<T, IrMatch>) {
                verify_expr(st.target, false);
                for (const auto& arm : st.arms) verify_match_arm(arm, s->span);
            } else if constexpr (std::is_same_v<T, IrAsyncScope>) {
                verify_expr(st.workers, false);
                if (!st.result_var.empty()) {
                    check_binding(st.result_cpp_var, s->span.line, s->span.col, s->span.source_path);
                }
                scope_locals_.emplace_back();
                verify_stmt_list(st.body);
                scope_locals_.pop_back();
            } else if constexpr (std::is_same_v<T, IrForeignBlock>) {
                // Opaque C++ interop block — exempt from pure-.cf typing checks.
            }
        }, s->node);
    }

    void verify_match_arm(const IrMatchArm& arm, const IrSpan& parent_span) {
        scope_locals_.emplace_back();
        for (const auto& pat : arm.patterns) {
            for (const auto& b : pat.cpp_bindings) check_binding(b, pat.line, 1, parent_span.source_path);
            for (const auto& b : pat.cpp_slice_head) check_binding(b, pat.line, 1, parent_span.source_path);
            if (!pat.cpp_slice_rest.empty()) check_binding(pat.cpp_slice_rest, pat.line, 1, parent_span.source_path);
            for (const auto& b : pat.cpp_slice_tail) check_binding(b, pat.line, 1, parent_span.source_path);
        }
        verify_expr(arm.guard, false);
        verify_stmt_list(arm.body);
        scope_locals_.pop_back();
    }

    void verify_closure(const IrClosureExpr& cl, const IrSpan& sp) {
        scope_locals_.emplace_back();
        for (const auto& cp : cl.cpp_params) check_binding(cp, sp.line, sp.col, sp.source_path);
        for (const auto& sc : cl.slot_captures) verify_expr(sc.second, false);
        verify_stmt_list(cl.body);
        scope_locals_.pop_back();
    }

    [[nodiscard]] static auto expr_kind_name(const IrExprVariant& v) -> const char* {
        return std::visit([](const auto& ex) -> const char* {
            using T = std::decay_t<decltype(ex)>;
            if constexpr (std::is_same_v<T, IrLiteral>) return "IrLiteral";
            if constexpr (std::is_same_v<T, IrFormatString>) return "IrFormatString";
            if constexpr (std::is_same_v<T, IrLocalRef>) return "IrLocalRef";
            if constexpr (std::is_same_v<T, IrGlobalRef>) return "IrGlobalRef";
            if constexpr (std::is_same_v<T, IrFnRef>) return "IrFnRef";
            if constexpr (std::is_same_v<T, IrDiscardRef>) return "IrDiscardRef";
            if constexpr (std::is_same_v<T, IrEnumVariantRef>) return "IrEnumVariantRef";
            if constexpr (std::is_same_v<T, IrStructLit>) return "IrStructLit";
            if constexpr (std::is_same_v<T, IrTupleLit>) return "IrTupleLit";
            if constexpr (std::is_same_v<T, IrArrayLit>) return "IrArrayLit";
            if constexpr (std::is_same_v<T, IrFieldAccess>) return "IrFieldAccess";
            if constexpr (std::is_same_v<T, IrIndex>) return "IrIndex";
            if constexpr (std::is_same_v<T, IrSliceRange>) return "IrSliceRange";
            if constexpr (std::is_same_v<T, IrBuiltinCall>) return "IrBuiltinCall";
            if constexpr (std::is_same_v<T, IrMake>) return "IrMake";
            if constexpr (std::is_same_v<T, IrFnCall>) return "IrFnCall";
            if constexpr (std::is_same_v<T, IrMethodCall>) return "IrMethodCall";
            if constexpr (std::is_same_v<T, IrEnumVariantCtor>) return "IrEnumVariantCtor";
            if constexpr (std::is_same_v<T, IrClosureCall>) return "IrClosureCall";
            if constexpr (std::is_same_v<T, IrForeignCall>) return "IrForeignCall";
            if constexpr (std::is_same_v<T, IrOwnCopy>) return "IrOwnCopy";
            if constexpr (std::is_same_v<T, IrDeref>) return "IrDeref";
            if constexpr (std::is_same_v<T, IrSeqCollect>) return "IrSeqCollect";
            if constexpr (std::is_same_v<T, IrMove>) return "IrMove";
            if constexpr (std::is_same_v<T, IrUnary>) return "IrUnary";
            if constexpr (std::is_same_v<T, IrBinary>) return "IrBinary";
            if constexpr (std::is_same_v<T, IrTry>) return "IrTry";
            if constexpr (std::is_same_v<T, IrOr>) return "IrOr";
            if constexpr (std::is_same_v<T, IrMatchExpr>) return "IrMatchExpr";
            if constexpr (std::is_same_v<T, IrClosureExpr>) return "IrClosureExpr";
            if constexpr (std::is_same_v<T, IrForeignExpr>) return "IrForeignExpr";
            return "UnknownNode";
        }, v);
    }

    void verify_expr(const IrExprPtr& e, bool expect_place) {
        (void)expect_place;
        if (!e) return;
        const bool is_foreign_node =
            std::holds_alternative<IrForeignExpr>(e->node) ||
            std::holds_alternative<IrForeignCall>(e->node);

        if (!prog_.has_cpp_interop && !is_foreign_node && e->type.is_unknown() &&
            !std::holds_alternative<IrDiscardRef>(e->node) &&
            !std::holds_alternative<IrClosureExpr>(e->node) &&
            !std::holds_alternative<IrArrayLit>(e->node) &&
            !std::holds_alternative<IrGlobalRef>(e->node) &&
            !std::holds_alternative<IrFnRef>(e->node)) {
            report(e->span, std::format("pure .cf HIR {} expression has TypeKind::Unknown", expr_kind_name(e->node)));
        }

        std::visit([&](const auto& ex) {
            using T = std::decay_t<decltype(ex)>;
            if constexpr (std::is_same_v<T, IrFormatString>) {
                for (const auto& sn : ex.snippets) {
                    verify_expr(sn.expr, false);
                    check_formattable_expr(sn.expr);
                }
                for (const auto& pt : ex.parts) {
                    if (!pt.is_lit && pt.snippet_idx >= ex.snippets.size()) {
                        report(e->span, "IrFormatString part snippet_idx out of bounds");
                    }
                }
            } else if constexpr (std::is_same_v<T, IrStructLit>) {
                for (const auto& f : ex.fields) verify_expr(f.value, false);
            } else if constexpr (std::is_same_v<T, IrTupleLit>) {
                for (const auto& el : ex.elements) verify_expr(el, false);
            } else if constexpr (std::is_same_v<T, IrArrayLit>) {
                for (const auto& el : ex.elements) verify_expr(el, false);
            } else if constexpr (std::is_same_v<T, IrFieldAccess>) {
                verify_expr(ex.object, false);
            } else if constexpr (std::is_same_v<T, IrIndex>) {
                verify_expr(ex.object, false);
                verify_expr(ex.index, false);
            } else if constexpr (std::is_same_v<T, IrSliceRange>) {
                verify_expr(ex.object, false);
                verify_expr(ex.start, false);
                verify_expr(ex.end, false);
            } else if constexpr (std::is_same_v<T, IrBuiltinCall>) {
                verify_expr(ex.receiver, false);
                const bool is_print =
                    ex.op == IrBuiltinOp::Println || ex.op == IrBuiltinOp::Print ||
                    ex.op == IrBuiltinOp::Eprintln || ex.op == IrBuiltinOp::Eprint ||
                    ex.op == IrBuiltinOp::Format;
                for (std::size_t i = 0; i < ex.args.size(); ++i) {
                    verify_expr(ex.args[i], false);
                    if (is_print && (ex.args.size() == 1 || i > 0)) {
                        check_formattable_expr(ex.args[i]);
                    }
                }
                if (ex.block_arg) verify_closure(*ex.block_arg, e->span);
            } else if constexpr (std::is_same_v<T, IrMake>) {
                for (const auto& a : ex.args) verify_expr(a.value, false);
                verify_make_capabilities(ex, e->span);
            } else if constexpr (std::is_same_v<T, IrFnCall>) {
                if (ex.cpp_symbol.empty()) {
                    report(e->span, std::format("IrFnCall '{}' missing resolved cpp_symbol", ex.callee_name));
                }
                for (const auto& a : ex.args) verify_expr(a.value, false);
                if (ex.block_arg) verify_closure(*ex.block_arg, e->span);
            } else if constexpr (std::is_same_v<T, IrMethodCall>) {
                if (ex.method_name.empty()) {
                    report(e->span, "IrMethodCall missing method_name");
                }
                verify_expr(ex.receiver, ex.mut_receiver);
                for (const auto& a : ex.args) verify_expr(a.value, false);
                if (ex.block_arg) verify_closure(*ex.block_arg, e->span);
            } else if constexpr (std::is_same_v<T, IrEnumVariantCtor>) {
                if (ex.enum_name.empty() || ex.variant_name.empty()) {
                    report(e->span, "IrEnumVariantCtor missing enum/variant identity");
                }
                for (const auto& a : ex.args) verify_expr(a, false);
            } else if constexpr (std::is_same_v<T, IrClosureCall>) {
                verify_expr(ex.callee, false);
                for (const auto& a : ex.args) verify_expr(a.value, false);
                if (ex.block_arg) verify_closure(*ex.block_arg, e->span);
            } else if constexpr (std::is_same_v<T, IrForeignCall>) {
                for (const auto& a : ex.args) verify_expr(a.value, false);
                if (ex.block_arg) verify_closure(*ex.block_arg, e->span);
            } else if constexpr (std::is_same_v<T, IrOwnCopy>) {
                if (ex.inner && std::holds_alternative<IrArrayLit>(ex.inner->node)) {
                    report(e->span, "IrOwnCopy must never wrap an IrArrayLit braced initializer");
                }
                verify_expr(ex.inner, false);
            } else if constexpr (std::is_same_v<T, IrDeref> || std::is_same_v<T, IrSeqCollect> ||
                                 std::is_same_v<T, IrMove>) {
                verify_expr(ex.inner, false);
            } else if constexpr (std::is_same_v<T, IrUnary>) {
                verify_expr(ex.operand, false);
            } else if constexpr (std::is_same_v<T, IrBinary>) {
                verify_expr(ex.left, false);
                verify_expr(ex.right, false);
            } else if constexpr (std::is_same_v<T, IrTry>) {
                verify_expr(ex.inner, false);
            } else if constexpr (std::is_same_v<T, IrOr>) {
                verify_expr(ex.inner, false);
                verify_expr(ex.fallback_val, false);
                if (!ex.handler_body.empty()) {
                    scope_locals_.emplace_back();
                    if (!ex.err_var.empty()) check_binding(ex.err_cpp_var, e->span.line, e->span.col, e->span.source_path);
                    verify_stmt_list(ex.handler_body);
                    scope_locals_.pop_back();
                }
            } else if constexpr (std::is_same_v<T, IrMatchExpr>) {
                verify_expr(ex.target, false);
                for (const auto& arm : ex.arms) verify_match_arm(arm, e->span);
            } else if constexpr (std::is_same_v<T, IrClosureExpr>) {
                verify_closure(ex, e->span);
            }
        }, e->node);
    }

    void check_formattable_expr(const IrExprPtr& e) {
        if (!e || !prog_.cf) return;
        const frontend::TypeId t = e->type;
        if (!t.is_valid() || t.is_unknown() || t.is_error() || t.is_never() || t.is_foreign() ||
            prog_.cf->type_table.contains_foreign(t) || prog_.cf->type_table.contains_type_param(t) ||
            prog_.cf->type_table.contains_unknown(t) || prog_.cf->type_table.is_optional(t) ||
            prog_.cf->type_table.is_fallible(t)) {
            return;
        }
        auto caps = frontend::compute_type_capabilities(*prog_.cf, t);
        if (!caps.formattable) {
            report(e->span, std::format("unformattable type '{}' reached HIR print/format",
                prog_.cf->type_table.to_string(t)));
        }
    }

    void verify_make_capabilities(const IrMake& mk, const IrSpan& sp) {
        if (!prog_.cf || !mk.key_type.is_valid() || mk.key_type.is_unknown() ||
            mk.key_type.is_error() || mk.key_type.is_foreign() ||
            prog_.cf->type_table.contains_foreign(mk.key_type) ||
            prog_.cf->type_table.contains_unknown(mk.key_type) ||
            prog_.cf->type_table.contains_type_param(mk.key_type)) {
            return;
        }
        auto caps = frontend::compute_type_capabilities(*prog_.cf, mk.key_type);
        if (mk.kind == IrMakeKind::Set || mk.kind == IrMakeKind::Map) {
            if (!mk.has_unique_by && !mk.has_hash && !caps.hashable) {
                report(sp, std::format("Set/Map with unhashable key '{}' leaked into HIR",
                    prog_.cf->type_table.to_string(mk.key_type)));
            }
            if (!mk.has_unique_by && !mk.has_eq && !caps.equatable) {
                report(sp, std::format("Set/Map with non-equatable key '{}' leaked into HIR",
                    prog_.cf->type_table.to_string(mk.key_type)));
            }
        } else if (mk.kind == IrMakeKind::SortedSet || mk.kind == IrMakeKind::SortedMap ||
                   mk.kind == IrMakeKind::PriorityQueue || mk.kind == IrMakeKind::MinQueue) {
            if (!mk.has_less && !mk.has_by && !caps.ordered) {
                report(sp, std::format("Sorted/Heap container with unordered key '{}' leaked into HIR",
                    prog_.cf->type_table.to_string(mk.key_type)));
            }
        }
    }
};

} // namespace detail

[[nodiscard]] CFIRE_IR_VERIFY_INLINE auto verify_ir(const IrProgram& prog)
    -> std::vector<cfire::diag::StructuredDiagnostic> {
    detail::IrVerifier v(prog);
    return v.run();
}

} // namespace cfire::ir
