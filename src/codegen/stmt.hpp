#pragma once
// src/codegen/stmt.hpp — Typed HIR Statement & Pattern-Matching Emitter

namespace cfire::frontend {

CFIRE_CG_INLINE auto Emitter::lower_ir_var_decl_cpp_type(const cfire::ir::IrVarDecl& st) const -> std::string {
    if (st.ast_type) return lower_return_type(*st.ast_type);
    if (st.force_owned_text) return "std::string";
    if (st.force_int64) return "std::int64_t";
    if (st.init && std::holds_alternative<cfire::ir::IrClosureExpr>(st.init->node)) return "auto";
    if (st.init) {
        if (const auto* un = std::get_if<cfire::ir::IrUnary>(&st.init->node); un && (un->op == "&" || un->op == "&mut")) {
            return "auto";
        }
        if (st.force_str_view && !st.is_mut && !st.force_owned_text) {
            return "cfire::str_ref";
        }
        if (st.force_slice_view && !st.is_mut && !st.force_owned_slice && st.type.is_valid()) {
            const TypeDesc& vd = cf_.type_table.get(st.type);
            if (vd.kind == TypeKind::Slice) {
                if (auto elem = lower_type_id(vd.elem_type, LowerContext::Return); elem && *elem != "bool") {
                    return std::format("cfire::slice_ref<{}>", *elem);
                }
            }
        }
    }
    if (auto t = lower_type_id(st.type, LowerContext::Value)) {
        return *t;
    }
    if (st.init) {
        if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&st.init->node);
            lit && (lit->kind == TokenKind::String || lit->kind == TokenKind::RawString)) {
            return "std::string";
        }
        if (std::holds_alternative<cfire::ir::IrFormatString>(st.init->node)) {
            return "std::string";
        }
        if (is_int_const_ir_expr(st.init)) {
            return "std::int64_t";
        }
        if (const auto* arr_lit = std::get_if<cfire::ir::IrArrayLit>(&st.init->node); arr_lit && !arr_lit->elements.empty()) {
            std::string inferred = infer_array_lit_cpp_type(*arr_lit);
            if (!inferred.empty()) return inferred;
        }
    }
    return "auto";
}

CFIRE_CG_INLINE void Emitter::emit_or_handler_body(const cfire::ir::IrOr& or_ex, std::string_view tmp, bool in_main) {
    if (!or_ex.err_var.empty() && or_ex.err_var != "_") {
        writeln(std::format("const cfire::Error& {} = cfire::extract_or_error({});", or_ex.err_cpp_var, tmp));
    }
    for (const auto& hs : or_ex.handler_body) emit_stmt(hs, in_main);
    last_source_line_ = -1;
}

CFIRE_CG_INLINE void Emitter::emit_stmt(const cfire::ir::IrStmtPtr& s, bool in_main) {
    if (!s) return;
    if (s->span.line > 0) emit_line_directive(s->span.line);
    const int stmt_line = s->span.line;

    auto is_raw_ptr_type = [&](TypeId tid) -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        for (int g = 0; g < 4 && tid.is_valid(); ++g) {
            const auto& d = cf_.type_table.get(tid);
            if (d.kind == TypeKind::Borrow || d.kind == TypeKind::MutBorrow) {
                tid = d.elem_type;
                continue;
            }
            return d.kind == TypeKind::RawPtr || d.kind == TypeKind::MutPtr;
        }
        return false;
    };

    std::visit([&](const auto& st) {
        using T = std::decay_t<decltype(st)>;
        if constexpr (std::is_same_v<T, cfire::ir::IrVarDecl>) {
            const cfire::ir::IrExprPtr* eff_init = &st.init;
            bool had_own_copy = false;
            bool own_copy_text = false;
            if (st.init) {
                if (const auto* oc = std::get_if<cfire::ir::IrOwnCopy>(&st.init->node)) {
                    if (oc->inner && (std::holds_alternative<cfire::ir::IrTry>(oc->inner->node) ||
                                      (std::holds_alternative<cfire::ir::IrOr>(oc->inner->node) &&
                                       !std::get<cfire::ir::IrOr>(oc->inner->node).handler_body.empty()))) {
                        had_own_copy = true;
                        own_copy_text = oc->is_text;
                        eff_init = &oc->inner;
                    }
                }
            }
            if (*eff_init) {
                bool top_handled = std::holds_alternative<cfire::ir::IrTry>((*eff_init)->node) ||
                    (std::holds_alternative<cfire::ir::IrOr>((*eff_init)->node) &&
                     !std::get<cfire::ir::IrOr>((*eff_init)->node).handler_body.empty());
                std::size_t pre_hoist = hoisted_tries_.size();
                hoist_subexpr_tries(*eff_init, in_main, stmt_line, top_handled);
                if (hoisted_tries_.size() > pre_hoist && stmt_line > 0) {
                    emit_line_directive(stmt_line);
                }
            }
            const bool is_discard = (st.name == "_");
            std::string vname = st.cpp_name.empty() ? sanitize_cpp_ident(st.name) : st.cpp_name;
            if (*eff_init) {
                if (const auto* try_ex = std::get_if<cfire::ir::IrTry>(&(*eff_init)->node)) {
                    int id = ++try_count_;
                    std::string tmp = std::format("_try_{}", id);
                    std::string tmp_t = lower_type_id(try_ex->inner ? try_ex->inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(try_ex->inner)));
                    if (in_main || in_test_) {
                        emit_try_unwrap_check(tmp, stmt_line, in_main);
                    } else {
                        writeln(std::format("if (!{}.has_value()) {{", tmp));
                        ++indent_;
                        writeln(std::format("return cfire::detail::push_error_frame_unexp(std::unexpected(std::move({}.error())), \"{}\", {}, \"{}\");",
                            tmp, escape_line_path(display_source_path()), stmt_line, escape_line_path(cur_fn_display_name_)));
                        --indent_;
                        writeln("}");
                    }
                    if (!is_discard) {
                        std::string cpp_type = lower_ir_var_decl_cpp_type(st);
                        std::string unwrapped = std::format("std::move(*{})", tmp);
                        if (had_own_copy && !own_copy_text) unwrapped = std::format("cfire::own_copy({})", unwrapped);
                        else if (had_own_copy && own_copy_text) unwrapped = std::format("std::string({})", unwrapped);
                        writeln(std::format("{} {} = {};", cpp_type, vname, unwrapped));
                    }
                    return;
                }
                if (const auto* or_ex = std::get_if<cfire::ir::IrOr>(&(*eff_init)->node); or_ex && !or_ex->handler_body.empty()) {
                    int id = ++try_count_;
                    std::string tmp = std::format("_res_{}", id);
                    std::string tmp_t = lower_type_id(or_ex->inner ? or_ex->inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(or_ex->inner)));
                    writeln(std::format("if (!{}.has_value()) {{", tmp));
                    ++indent_;
                    emit_or_handler_body(*or_ex, tmp, in_main);
                    --indent_;
                    writeln("}");
                    if (!is_discard) {
                        std::string cpp_type = lower_ir_var_decl_cpp_type(st);
                        std::string unwrapped = std::format("std::move(*{})", tmp);
                        if (had_own_copy && !own_copy_text) unwrapped = std::format("cfire::own_copy({})", unwrapped);
                        else if (had_own_copy && own_copy_text) unwrapped = std::format("std::string({})", unwrapped);
                        writeln(std::format("{} {} = {};", cpp_type, vname, unwrapped));
                    }
                    return;
                }
            }
            std::string cpp_type = lower_ir_var_decl_cpp_type(st);
            auto tuple_has_array_lit = [](const cfire::ir::IrTupleLit& tup) -> bool {
                for (const auto& el : tup.elements) {
                    if (el && std::holds_alternative<cfire::ir::IrArrayLit>(el->node)) return true;
                }
                return false;
            };
            if (st.init) {
                std::string init_val;
                if (const auto* tup = std::get_if<cfire::ir::IrTupleLit>(&st.init->node);
                    tup && st.ast_type && st.ast_type->is_tuple && tuple_has_array_lit(*tup)) {
                    init_val = emit_typed_tuple(*tup, *st.ast_type);
                } else {
                    init_val = emit_expr(st.init);
                }
                if (is_seq_view_expr(st.init) &&
                    ((st.ast_type && type_ref_unwrapped_is_slice(&*st.ast_type)) || st.force_owned_slice)) {
                    init_val = std::format("cfire::bm::collect({})", init_val);
                }
                if (st.ast_type && (st.ast_type->is_ptr || st.ast_type->is_mut_ptr) &&
                    (init_val == "std::nullopt" || init_val == "cfire::none")) {
                    init_val = "nullptr";
                }
                if (is_discard) {
                    writeln(std::format("(void)({});", init_val));
                } else {
                    writeln(std::format("{} {} = {};", cpp_type, vname, init_val));
                }
            } else {
                writeln(std::format("{} {}{{}};", cpp_type, vname));
            }
        } else if constexpr (std::is_same_v<T, cfire::ir::IrAssign>) {
            hoist_subexpr_tries(st.target, in_main, stmt_line, false);
            bool top_try = st.value && std::holds_alternative<cfire::ir::IrTry>(st.value->node);
            bool top_or_block = st.value && std::holds_alternative<cfire::ir::IrOr>(st.value->node) &&
                                !std::get<cfire::ir::IrOr>(st.value->node).handler_body.empty();
            hoist_subexpr_tries(st.value, in_main, stmt_line, top_try || top_or_block);
            const cfire::ir::IrIndex* str_idx_target = nullptr;
            if (st.op == "=" && st.target) {
                if (const auto* idx = std::get_if<cfire::ir::IrIndex>(&st.target->node);
                    idx && idx->kind == cfire::ir::IrIndex::TargetKind::Str) {
                    str_idx_target = idx;
                }
            }
            const bool is_discard_lhs = st.target && std::holds_alternative<cfire::ir::IrDiscardRef>(st.target->node);
            std::string lhs = (str_idx_target || is_discard_lhs) ? std::string{} : emit_in_mut_place(st.target, true);
            const bool prev_mut_place = in_mut_place_;
            in_mut_place_ = false;
            auto mut_place_reset = cfire::scope_exit([&] { in_mut_place_ = prev_mut_place; });
            if (is_discard_lhs || (!str_idx_target && lhs == "_")) {
                if (st.value) {
                    if (const auto* try_ex = std::get_if<cfire::ir::IrTry>(&st.value->node)) {
                        if (in_main || in_test_) {
                            hoist_subexpr_tries(st.value, in_main, stmt_line, false);
                            return;
                        }
                        int id = ++try_count_;
                        std::string tmp = std::format("_try_v_{}", id);
                        std::string tmp_t = lower_type_id(try_ex->inner ? try_ex->inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                        writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(try_ex->inner)));
                        emit_try_unwrap_check(tmp, stmt_line, in_main);
                        return;
                    }
                    if (const auto* or_ex = std::get_if<cfire::ir::IrOr>(&st.value->node); or_ex && !or_ex->handler_body.empty()) {
                        hoist_subexpr_tries(st.value, in_main, stmt_line, false);
                        return;
                    }
                }
                writeln(std::format("(void){};", emit_expr(st.value)));
                return;
            }
            if (st.value) {
                if (const auto* or_ex = std::get_if<cfire::ir::IrOr>(&st.value->node); or_ex && !or_ex->handler_body.empty()) {
                    int id = ++try_count_;
                    std::string tmp = std::format("_res_{}", id);
                    std::string tmp_t = lower_type_id(or_ex->inner ? or_ex->inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(or_ex->inner)));
                    writeln(std::format("if (!{}.has_value()) {{", tmp));
                    ++indent_;
                    emit_or_handler_body(*or_ex, tmp, in_main);
                    --indent_;
                    writeln("} else {");
                    ++indent_;
                    if (str_idx_target) {
                        writeln(std::format("cfire::str_set_at({}, {}, std::move(*{}), \"{}\", {});",
                            emit_expr(str_idx_target->object), emit_expr(str_idx_target->index), tmp,
                            escape_line_path(display_source_path()), stmt_line));
                    } else {
                        writeln(std::format("{} {} std::move(*{});", lhs, st.op, tmp));
                    }
                    --indent_;
                    writeln("}");
                    return;
                }
            }
            if (top_try) {
                hoist_subexpr_tries(st.value, in_main, stmt_line, false);
            }
            std::string rhs = emit_expr(st.value);
            if (!str_idx_target && st.target && st.target->type.is_valid()) {
                rhs = maybe_collect_seq_view(st.value, st.target->type, std::move(rhs));
            }
            if (str_idx_target) {
                writeln(std::format("cfire::str_set_at({}, {}, {}, \"{}\", {});",
                    emit_expr(str_idx_target->object), emit_expr(str_idx_target->index), rhs,
                    escape_line_path(display_source_path()), stmt_line));
                return;
            }
            if ((rhs == "std::nullopt" || rhs == "cfire::none") && st.target && is_raw_ptr_type(st.target->type)) {
                rhs = "nullptr";
            }
            if (st.op == "/=") {
                writeln(std::format("{} = cfire::div({}, {});", lhs, lhs, rhs));
            } else if (st.op == "%=") {
                writeln(std::format("{} = cfire::mod({}, {});", lhs, lhs, rhs));
            } else if (st.op == "<<=" || st.op == ">>=") {
                writeln(std::format("{} = cfire::{}({}, {});", lhs, st.op == "<<=" ? "shl" : "shr", lhs, rhs));
            } else {
                writeln(std::format("{} {} {};", lhs, st.op, rhs));
            }
        } else if constexpr (std::is_same_v<T, cfire::ir::IrDefer>) {
            if (!st.body.empty()) {
                if (!active_async_scopes_.empty()) {
                    writeln(std::format("{}.defer([&]() {{", active_async_scopes_.back()));
                    ++indent_;
                    for (const auto& b : st.body) emit_stmt(b, false);
                    --indent_;
                    writeln("});");
                } else {
                    ++defer_count_;
                    writeln(std::format("auto _defer_{} = cfire::scope_exit([&]() {{", defer_count_));
                    ++indent_;
                    for (const auto& b : st.body) emit_stmt(b, false);
                    --indent_;
                    writeln("});");
                }
            } else if (!active_async_scopes_.empty()) {
                writeln(std::format("{}.defer([&] {{ (void)({}); }});", active_async_scopes_.back(), emit_expr(st.call)));
            } else {
                ++defer_count_;
                writeln(std::format("auto _defer_{} = cfire::scope_exit([&] {{ (void)({}); }});", defer_count_, emit_expr(st.call)));
            }
        } else if constexpr (std::is_same_v<T, cfire::ir::IrReturn>) {
            hoist_subexpr_tries(st.value, in_main, stmt_line, false);
            if (!st.value) {
                writeln(in_main ? "return 0;" : (in_fallible_void_ ? "return {};" : "return;"));
            } else {
                std::string rval;
                auto tuple_has_array_lit = [](const cfire::ir::IrTupleLit& tup) -> bool {
                    for (const auto& el : tup.elements) {
                        if (el && std::holds_alternative<cfire::ir::IrArrayLit>(el->node)) return true;
                    }
                    return false;
                };
                if (const auto* tup = std::get_if<cfire::ir::IrTupleLit>(&st.value->node);
                    tup && has_cur_fn_return_typeref_ && cur_fn_return_typeref_.is_tuple && tuple_has_array_lit(*tup)) {
                    rval = emit_typed_tuple(*tup, cur_fn_return_typeref_);
                } else {
                    rval = emit_expr(st.value);
                }
                if (has_cur_fn_return_typeref_ && type_ref_unwrapped_is_slice(&cur_fn_return_typeref_) &&
                    is_seq_view_expr(st.value)) {
                    rval = std::format("cfire::bm::collect({})", rval);
                }
                if (in_ptr_return_ && (rval == "std::nullopt" || rval == "cfire::none")) {
                    rval = "nullptr";
                } else if (std::holds_alternative<cfire::ir::IrArrayLit>(st.value->node) && !cur_fn_raw_return_type_.empty()) {
                    rval = std::format("{}{}", cur_fn_raw_return_type_, rval);
                } else if (std::holds_alternative<cfire::ir::IrArrayLit>(st.value->node) &&
                           has_cur_fn_return_typeref_ && (cur_fn_return_typeref_.is_slice || cur_fn_return_typeref_.is_array)) {
                    rval = std::format("{}{}", lower_raw_owning_type(cur_fn_return_typeref_), rval);
                }
                const bool is_make_error_call = [&]() {
                    if (const auto* bc = std::get_if<cfire::ir::IrBuiltinCall>(&st.value->node)) {
                        return bc->op == cfire::ir::IrBuiltinOp::MakeError;
                    }
                    return false;
                }();
                TypeId stripped_ret_val = st.value ? st.value->type : TypeId::Unknown();
                for (int g = 0; g < 4 && stripped_ret_val.is_valid(); ++g) {
                    const auto& d = cf_.type_table.get(stripped_ret_val);
                    if (d.kind == TypeKind::Borrow || d.kind == TypeKind::MutBorrow) {
                        stripped_ret_val = d.elem_type;
                        continue;
                    }
                    break;
                }
                const bool is_err_type = (stripped_ret_val == TypeId::Error()) ||
                    (stripped_ret_val.is_valid() && !stripped_ret_val.is_unknown() &&
                     (cf_.type_table.get(stripped_ret_val).kind == TypeKind::Error ||
                      cf_.type_table.get(stripped_ret_val).name == "Error"));
                if (cur_fn_is_fallible_ && is_err_type && !is_make_error_call &&
                    !rval.starts_with("cfire::detail::make_error_at(")) {
                    rval = std::format("cfire::detail::make_error_at({}, \"{}\", {}, \"{}\")",
                        rval, escape_line_path(display_source_path()), stmt_line, escape_line_path(cur_fn_display_name_));
                }
                const bool is_err_ret = rval.starts_with("cfire::detail::make_error_at(") || rval.starts_with("cfire::make_error(");
                if (in_main && is_err_ret) {
                    writeln(std::format("cfire::detail::report_error({}.error());", rval));
                    writeln("return 1;");
                } else if (in_test_ && is_err_ret) {
                    writeln(std::format("cfire::fail_from_error({}.error(), \"{}\", {}, \"return error\");",
                        rval, escape_line_path(display_source_path()), stmt_line));
                    writeln("return;");
                } else {
                    writeln(std::format("return {};", rval));
                }
            }
        } else if constexpr (std::is_same_v<T, cfire::ir::IrIf>) {
            if (st.unwrap_init) {
                hoist_subexpr_tries(st.unwrap_init, in_main, stmt_line, false);
                std::string init_s = emit_expr(st.unwrap_init);
                std::string opt_cpp = lower_type_id(st.unwrap_init->type, LowerContext::Value).value_or("auto");
                auto unwrap_cpp = lower_type_id(st.unwrap_type, LowerContext::Value);
                std::string bind_t = unwrap_cpp
                    ? (st.unwrap_mut ? *unwrap_cpp : ("const " + *unwrap_cpp))
                    : (st.unwrap_mut ? std::string("auto") : std::string("const auto"));
                std::string u_cpp_var = st.unwrap_cpp_var.empty() ? sanitize_cpp_ident(st.unwrap_var) : st.unwrap_cpp_var;
                if (st.cond) {
                    writeln("{");
                    ++indent_;
                    writeln(std::format("{} _opt = {};", opt_cpp, init_s));
                    writeln("bool _taken = false;");
                    writeln("if (_opt.has_value()) {");
                    ++indent_;
                    if (st.unwrap_var != "_") {
                        writeln(std::format("{}& {} = *_opt;", bind_t, u_cpp_var));
                    }
                    hoist_subexpr_tries(st.cond, in_main, stmt_line, false);
                    std::string cond_s = emit_expr(st.cond);
                    writeln(std::format("if ({}) {{", cond_s));
                    ++indent_;
                    writeln("_taken = true;");
                    for (const auto& b : st.then_body) emit_stmt(b, in_main);
                    --indent_;
                    writeln("}");
                    --indent_;
                    writeln("}");
                    if (!st.else_body.empty()) {
                        writeln("if (!_taken) {");
                        ++indent_;
                        for (const auto& b : st.else_body) emit_stmt(b, in_main);
                        --indent_;
                        writeln("}");
                    }
                    --indent_;
                    writeln("}");
                } else {
                    writeln(std::format("if ({} _opt = {}; _opt.has_value()) {{", opt_cpp, init_s));
                    ++indent_;
                    if (st.unwrap_var != "_") {
                        writeln(std::format("{}& {} = *_opt;", bind_t, u_cpp_var));
                    }
                    for (const auto& b : st.then_body) emit_stmt(b, in_main);
                    --indent_;
                    if (!st.else_body.empty()) {
                        writeln("} else {");
                        ++indent_;
                        for (const auto& b : st.else_body) emit_stmt(b, in_main);
                        --indent_;
                    }
                    writeln("}");
                }
            } else {
                hoist_subexpr_tries(st.cond, in_main, stmt_line, false);
                std::string cond = emit_expr(st.cond);
                if (cond.starts_with('(') && cond.ends_with(')')) {
                    writeln(std::format("if {} {{", cond));
                } else {
                    writeln(std::format("if ({}) {{", cond));
                }
                ++indent_;
                for (const auto& b : st.then_body) emit_stmt(b, in_main);
                --indent_;
                if (!st.else_body.empty()) {
                    writeln("} else {");
                    ++indent_;
                    for (const auto& b : st.else_body) emit_stmt(b, in_main);
                    --indent_;
                }
                writeln("}");
            }
        } else if constexpr (std::is_same_v<T, cfire::ir::IrFor>) {
            if (st.kind == cfire::ir::IrForKind::UnwrapOptOrChan) {
                hoist_subexpr_tries(st.iter_expr, in_main, stmt_line, false);
                std::string iter_s = emit_expr(st.iter_expr);
                std::string opt_cpp = lower_type_id(st.iter_expr ? st.iter_expr->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                auto unwrap_cpp = lower_type_id(st.unwrap_type, LowerContext::Value);
                std::string bind_t = unwrap_cpp
                    ? (st.unwrap_mut ? *unwrap_cpp : ("const " + *unwrap_cpp))
                    : (st.unwrap_mut ? std::string("auto") : std::string("const auto"));
                writeln("while (true) {");
                ++indent_;
                writeln(std::format("{} _opt = {};", opt_cpp, iter_s));
                writeln("if (!_opt.has_value()) break;");
                if (st.item_var != "_") {
                    writeln(std::format("{}& {} = *_opt;", bind_t, st.item_cpp_var));
                }
                for (const auto& b : st.body) emit_stmt(b, in_main);
                --indent_;
                writeln("}");
            } else if (st.kind == cfire::ir::IrForKind::WhileCond) {
                if (expr_contains_try_or_block_or(st.iter_expr)) {
                    writeln("while (true) {");
                    ++indent_;
                    auto saved_hoisted = hoisted_tries_;
                    hoist_subexpr_tries(st.iter_expr, in_main, stmt_line, false);
                    std::string cond = emit_expr(st.iter_expr);
                    hoisted_tries_ = std::move(saved_hoisted);
                    writeln(std::format("if (!({})) break;", cond));
                    for (const auto& b : st.body) emit_stmt(b, in_main);
                    --indent_;
                    writeln("}");
                } else {
                    std::string cond = emit_expr(st.iter_expr);
                    if (cond.starts_with('(') && cond.ends_with(')')) {
                        writeln(std::format("while {} {{", cond));
                    } else {
                        writeln(std::format("while ({}) {{", cond));
                    }
                    ++indent_;
                    for (const auto& b : st.body) emit_stmt(b, in_main);
                    --indent_;
                    writeln("}");
                }
            } else if (st.kind == cfire::ir::IrForKind::Range) {
                hoist_subexpr_tries(st.iter_expr, in_main, stmt_line, false);
                if (st.range_end) hoist_subexpr_tries(st.range_end, in_main, stmt_line, false);
                std::string item_cpp_var = st.item_cpp_var;
                std::string start_s = emit_expr(st.iter_expr);
                std::string end_s = emit_expr(st.range_end);
                std::string cmp_op = st.range_inclusive ? "<=" : "<";
                std::string idx_t = lower_type_id(st.index_type, LowerContext::RangeIndex).value_or("std::int64_t");
                writeln(std::format(
                    "for ({4} {0} = static_cast<{4}>({1}), _range_end_{0} = static_cast<{4}>({2}); {0} {3} _range_end_{0}; ++{0}) {{",
                    item_cpp_var, start_s, end_s, cmp_op, idx_t));
                ++indent_;
                for (const auto& b : st.body) emit_stmt(b, in_main);
                --indent_;
                writeln("}");
            } else if (!st.index_var.empty()) {
                hoist_subexpr_tries(st.iter_expr, in_main, stmt_line, false);
                std::string idx_cpp_var = st.index_cpp_var;
                std::string item_cpp_var = st.item_cpp_var;
                std::string col = emit_expr(st.iter_expr);
                writeln("{");
                ++indent_;
                writeln(std::format("auto&& _col_{0} = {1};", idx_cpp_var, col));
                writeln(std::format("for (auto&& [{0}, {1}] : cfire::detail::iter_pairs(_col_{0})) {{", idx_cpp_var, item_cpp_var));
                ++indent_;
                for (const auto& b : st.body) emit_stmt(b, in_main);
                --indent_;
                writeln("}");
                --indent_;
                writeln("}");
            } else {
                hoist_subexpr_tries(st.iter_expr, in_main, stmt_line, false);
                std::string item_cpp_var = st.item_cpp_var;
                const bool braced = st.iter_expr && std::holds_alternative<cfire::ir::IrArrayLit>(st.iter_expr->node);
                const std::string range = emit_expr(st.iter_expr);
                std::optional<std::string> item_cpp;
                if (st.iter_expr && st.iter_expr->type.is_valid()) {
                    const TypeDesc& ctd = cf_.type_table.get(st.iter_expr->type);
                    if (ctd.kind == TypeKind::Map) {
                        auto k = lower_type_id(ctd.key_type, LowerContext::Return);
                        auto v = lower_type_id(ctd.elem_type, LowerContext::Return);
                        if (k && v) item_cpp = std::format("std::pair<const {}, {}>", *k, *v);
                    } else if (ctd.kind == TypeKind::GenericInst && is_collections_map_type_name(ctd.base_name) && ctd.type_args.size() >= 2) {
                        auto k = lower_type_id(ctd.type_args[0], LowerContext::Return);
                        auto v = lower_type_id(ctd.type_args[1], LowerContext::Return);
                        if (k && v) item_cpp = std::format("std::pair<const {}, {}>", *k, *v);
                    }
                }
                if (!item_cpp) {
                    item_cpp = lower_type_id(st.item_type, LowerContext::Value);
                }
                std::string item_bind = item_cpp ? std::format("const {}&", *item_cpp) : std::string("const auto&");
                if (braced) {
                    if (item_cpp) {
                        writeln(std::format("for ({} {} : std::initializer_list<{}>{}) {{", item_bind, item_cpp_var, *item_cpp, range));
                    } else {
                        writeln(std::format("for (const auto& {} : {}) {{", item_cpp_var, range));
                    }
                } else {
                    writeln(std::format("for ({} {} : cfire::detail::iter_items({})) {{", item_bind, item_cpp_var, range));
                }
                ++indent_;
                for (const auto& b : st.body) emit_stmt(b, in_main);
                --indent_;
                writeln("}");
            }
        } else if constexpr (std::is_same_v<T, cfire::ir::IrMatch>) {
            hoist_subexpr_tries(st.target, in_main, stmt_line, false);
            emit_match_stmt(st, in_main);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrAsyncScope>) {
            const bool yields = (st.result_elem_type.is_valid() && !st.result_elem_type.is_unknown()) &&
                                (!st.result_var.empty() || st.result_return);
            std::string elem_cpp;
            std::string res_var_cpp = st.result_cpp_var.empty() ? sanitize_cpp_ident(st.result_var) : st.result_cpp_var;
            if (yields) {
                elem_cpp = lower_type_id(st.result_elem_type, LowerContext::Value).value_or("auto");
                if (!st.result_var.empty() && st.result_var != "_") {
                    writeln(std::format("std::vector<{}> {};", elem_cpp, res_var_cpp));
                }
            }
            writeln("{");
            ++indent_;
            std::string scope_var_cpp = sanitize_cpp_ident(st.scope_var);
            writeln(std::format("cfire::async::Scope {}({});", scope_var_cpp, emit_expr(st.workers)));
            const std::string results = "cf_results_" + scope_var_cpp;
            if (yields) {
                writeln(std::format("cfire::async::Results<{}> {};", elem_cpp, results));
                value_scope_results_[st.scope_var] = {results, elem_cpp};
            }
            active_async_scopes_.push_back(scope_var_cpp);
            for (const auto& b : st.body) emit_stmt(b, in_main);
            active_async_scopes_.pop_back();
            writeln(std::format("{}.join_all();", scope_var_cpp));
            if (yields) {
                value_scope_results_.erase(st.scope_var);
                if (st.result_return) writeln(std::format("return {}.take();", results));
                else writeln(std::format("{} = {}.take();", res_var_cpp, results));
            }
            --indent_;
            writeln("}");
        } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignBlock>) {
            writeln("{");
            ++indent_;
            std::istringstream iss(trim_str(st.raw_code));
            std::string line;
            while (std::getline(iss, line)) {
                writeln(trim_str(line));
            }
            --indent_;
            writeln("}");
        } else if constexpr (std::is_same_v<T, cfire::ir::IrBreak>) {
            writeln("break;");
        } else if constexpr (std::is_same_v<T, cfire::ir::IrContinue>) {
            writeln("continue;");
        } else if constexpr (std::is_same_v<T, cfire::ir::IrExprStmt>) {
            if (st.expr) {
                if (const auto* id = std::get_if<cfire::ir::IrLocalRef>(&st.expr->node)) {
                    if (id->name == "break") { writeln("break;"); return; }
                    if (id->name == "continue") { writeln("continue;"); return; }
                }
            }
            bool top_handled = st.expr && (std::holds_alternative<cfire::ir::IrTry>(st.expr->node) ||
                (std::holds_alternative<cfire::ir::IrOr>(st.expr->node) &&
                 !std::get<cfire::ir::IrOr>(st.expr->node).handler_body.empty()));
            std::size_t pre_hoist = hoisted_tries_.size();
            hoist_subexpr_tries(st.expr, in_main, stmt_line, top_handled);
            if (hoisted_tries_.size() > pre_hoist && stmt_line > 0) {
                emit_line_directive(stmt_line);
            }
            if (st.expr) {
                if (const auto* try_ex = std::get_if<cfire::ir::IrTry>(&st.expr->node)) {
                    int id = ++try_count_;
                    std::string tmp = std::format("_try_v_{}", id);
                    std::string tmp_t = lower_type_id(try_ex->inner ? try_ex->inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(try_ex->inner)));
                    emit_try_unwrap_check(tmp, stmt_line, in_main);
                    return;
                }
                if (const auto* or_ex = std::get_if<cfire::ir::IrOr>(&st.expr->node); or_ex && !or_ex->handler_body.empty()) {
                    int id = ++try_count_;
                    std::string tmp = std::format("_res_v_{}", id);
                    std::string tmp_t = lower_type_id(or_ex->inner ? or_ex->inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(or_ex->inner)));
                    writeln(std::format("if (!{}.has_value()) {{", tmp));
                    ++indent_;
                    emit_or_handler_body(*or_ex, tmp, in_main);
                    --indent_;
                    writeln("}");
                    return;
                }
            }
            writeln(std::format("(void)({});", emit_expr(st.expr)));
        } else if constexpr (std::is_same_v<T, cfire::ir::IrDestructureDecl>) {
            bool top_handled = st.init && (std::holds_alternative<cfire::ir::IrTry>(st.init->node) ||
                (std::holds_alternative<cfire::ir::IrOr>(st.init->node) &&
                 !std::get<cfire::ir::IrOr>(st.init->node).handler_body.empty()));
            std::size_t pre_hoist = hoisted_tries_.size();
            hoist_subexpr_tries(st.init, in_main, stmt_line, top_handled);
            if (hoisted_tries_.size() > pre_hoist && stmt_line > 0) {
                emit_line_directive(stmt_line);
            }
            std::string names;
            for (std::size_t i = 0; i < st.bindings.size(); ++i) {
                if (i > 0) names += ", ";
                names += st.bindings[i].cpp_name;
            }
            if (st.init) {
                if (const auto* try_ex = std::get_if<cfire::ir::IrTry>(&st.init->node)) {
                    int id = ++try_count_;
                    std::string tmp = std::format("_try_{}", id);
                    std::string tmp_t = lower_type_id(try_ex->inner ? try_ex->inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(try_ex->inner)));
                    emit_try_unwrap_check(tmp, stmt_line, in_main);
                    writeln(std::format("auto [{}] = std::move(*{});", names, tmp));
                    return;
                }
                if (const auto* or_ex = std::get_if<cfire::ir::IrOr>(&st.init->node); or_ex && !or_ex->handler_body.empty()) {
                    int id = ++try_count_;
                    std::string tmp = std::format("_res_{}", id);
                    std::string tmp_t = lower_type_id(or_ex->inner ? or_ex->inner->type : TypeId::Unknown(), LowerContext::Value).value_or("auto");
                    writeln(std::format("{} {} = {};", tmp_t, tmp, emit_expr(or_ex->inner)));
                    writeln(std::format("if (!{}.has_value()) {{", tmp));
                    ++indent_;
                    emit_or_handler_body(*or_ex, tmp, in_main);
                    --indent_;
                    writeln("}");
                    writeln(std::format("auto [{}] = std::move(*{});", names, tmp));
                    return;
                }
            }
            writeln(std::format("auto [{}] = {};", names, emit_expr(st.init)));
        } else if constexpr (std::is_same_v<T, cfire::ir::IrDestructureAssign>) {
            std::size_t pre_hoist = hoisted_tries_.size();
            for (const auto& t : st.targets) {
                hoist_subexpr_tries(t.expr, in_main, stmt_line, false);
            }
            hoist_subexpr_tries(st.value, in_main, stmt_line, false);
            if (hoisted_tries_.size() > pre_hoist && stmt_line > 0) {
                emit_line_directive(stmt_line);
            }
            std::string targs;
            for (std::size_t i = 0; i < st.targets.size(); ++i) {
                if (i > 0) targs += ", ";
                if (st.targets[i].is_discard) {
                    targs += "std::ignore";
                } else {
                    targs += emit_expr(st.targets[i].expr);
                }
            }
            writeln(std::format("std::tie({}) = {};", targs, emit_expr(st.value)));
        }
    }, s->node);
}

CFIRE_CG_INLINE auto Emitter::match_lambda_header() const -> std::string {
    if (auto ret = lower_type_id(match_expr_result_tid_, LowerContext::Return)) {
        return std::format("([&]() -> {} {{", *ret);
    }
    return "([&]() -> auto {";
}

CFIRE_CG_INLINE void Emitter::emit_match_common(
    const cfire::ir::IrExprPtr& target,
    TypeId target_type,
    cfire::ir::IrMatchKind kind,
    const std::string& enum_hint,
    bool is_move,
    const std::vector<cfire::ir::IrMatchArm>& arms,
    bool is_expr,
    bool in_main,
    std::ostringstream& sb
) {
    struct MatchDepthGuard {
        int& depth;
        explicit MatchDepthGuard(int& d) : depth(d) { ++depth; }
        ~MatchDepthGuard() { --depth; }
    };
    const int mdepth = match_depth_;
    MatchDepthGuard mdepth_guard(match_depth_);
    const std::string tvar = (mdepth == 0) ? std::string("_target") : std::format("_target_{}", mdepth);
    const std::string mvar = (mdepth == 0) ? std::string("_matched") : std::format("_matched_{}", mdepth);
    const std::string pvar = (mdepth == 0) ? std::string("_p") : std::format("_p_{}", mdepth);

    auto write_ln = [&](std::string_view line) {
        if (is_expr) {
            for (int i = 0; i < indent_; ++i) sb << "    ";
            sb << line << "\n";
        } else {
            writeln(line);
        }
    };
    auto write_tail = [&](std::string_view line) {
        if (is_expr) {
            for (int i = 0; i < indent_; ++i) sb << "    ";
            sb << line;
        } else {
            writeln(std::format("{};", line));
        }
    };
    auto emit_arm = [&](const std::vector<cfire::ir::IrStmtPtr>& body) {
        if (is_expr || !hoisted_match_dest_.empty()) {
            std::ostringstream arm_sb;
            emit_match_arm_body(arm_sb, body, true, in_main);
            if (is_expr) {
                sb << arm_sb.str();
            } else {
                buf_ << arm_sb.str();
            }
        } else {
            for (const auto& b : body) emit_stmt(b, in_main);
        }
    };
    auto emit_guarded_arm = [&](const cfire::ir::IrMatchArm& arm) {
        if (arm.guard) {
            std::string g_expr;
            if (!is_expr && expr_contains_try_or_block_or(arm.guard)) {
                std::string saved_dest = std::exchange(hoisted_match_dest_, "");
                hoist_subexpr_tries(arm.guard, in_main, arm.line, false);
                g_expr = emit_expr(arm.guard);
                hoisted_match_dest_ = std::move(saved_dest);
            } else {
                g_expr = emit_expr(arm.guard);
            }
            write_ln(std::format("if ({}) {{", g_expr));
            ++indent_;
            write_ln(std::format("{} = true;", mvar));
            emit_arm(arm.body);
            --indent_;
            write_ln("}");
        } else {
            write_ln(std::format("{} = true;", mvar));
            emit_arm(arm.body);
        }
    };

    if (kind == cfire::ir::IrMatchKind::Slice) {
        std::string target_expr = emit_expr(target);
        std::optional<std::string> slice_elem_cpp;
        bool is_str_slice = false;
        if (target_type.is_valid()) {
            const TypeDesc& td = cf_.type_table.get(target_type);
            if (target_type == TypeId::Str() || (td.kind == TypeKind::Borrow && td.elem_type == TypeId::Str())) {
                is_str_slice = true;
                slice_elem_cpp = "std::uint8_t";
            } else if (td.kind == TypeKind::Slice || td.kind == TypeKind::Array) {
                slice_elem_cpp = lower_type_id(td.elem_type, LowerContext::Value);
            }
        }
        write_ln(is_expr ? match_lambda_header() : std::string("{"));
        ++indent_;
        write_ln(std::format("const auto& {} = {};", tvar, target_expr));
        write_ln(std::format("bool {} = false;", mvar));

        for (const auto& arm : arms) {
            for (const auto& pat : arm.patterns) {
                if (pat.is_slice_pattern) {
                    std::size_t head_count = pat.slice_head.size();
                    std::size_t tail_count = pat.slice_tail.size();
                    std::size_t min_size = head_count + tail_count;
                    std::string cond = !pat.slice_has_rest
                        ? std::format("{}.size() == {}", tvar, min_size)
                        : (min_size == 0 ? std::string("true") : std::format("{}.size() >= {}", tvar, min_size));
                    write_ln(std::format("if (!{} && {}) {{", mvar, cond));
                    ++indent_;

                    std::string elem_bind = slice_elem_cpp ? std::format("const {}&", *slice_elem_cpp) : std::string("const auto&");
                    for (std::size_t i = 0; i < head_count; ++i) {
                        const std::string& raw = pat.slice_head[i];
                        const std::string& cpp = pat.cpp_slice_head[i];
                        if (raw != "_" && (stmts_reference_ident(arm.body, raw) || expr_references_ident(arm.guard, raw))) {
                            write_ln(std::format("{} {} = {}[{}];", elem_bind, cpp, tvar, i));
                        }
                    }
                    if (pat.slice_has_rest && !pat.slice_rest.empty() && pat.slice_rest != "_" &&
                        (stmts_reference_ident(arm.body, pat.slice_rest) || expr_references_ident(arm.guard, pat.slice_rest))) {
                        std::string rest_start = std::to_string(head_count);
                        std::string rest_end = tail_count == 0 ? (tvar + ".size()") : std::format("({}.size() - {})", tvar, tail_count);
                        std::string rest_type = "auto";
                        if (is_str_slice) {
                            rest_type = "cfire::str_ref";
                        } else if (slice_elem_cpp && *slice_elem_cpp != "bool") {
                            rest_type = std::format("cfire::slice_ref<{}>", *slice_elem_cpp);
                        }
                        write_ln(std::format("{} {} = cfire::slice({}, {}, {});", rest_type, pat.cpp_slice_rest, tvar, rest_start, rest_end));
                    }
                    for (std::size_t i = 0; i < tail_count; ++i) {
                        const std::string& raw = pat.slice_tail[i];
                        const std::string& cpp = pat.cpp_slice_tail[i];
                        if (raw != "_" && (stmts_reference_ident(arm.body, raw) || expr_references_ident(arm.guard, raw))) {
                            write_ln(std::format("{} {} = {}[{}.size() - {}];", elem_bind, cpp, tvar, tvar, tail_count - i));
                        }
                    }
                    emit_guarded_arm(arm);
                    --indent_;
                    write_ln("}");
                } else if (pat.variant_name == "_") {
                    write_ln(std::format("if (!{}) {{", mvar));
                    ++indent_;
                    emit_guarded_arm(arm);
                    --indent_;
                    write_ln("}");
                }
            }
        }
        if (is_expr || !hoisted_match_dest_.empty()) {
            write_ln(is_expr ? std::string("cfire::assert_true(false, \"unreachable slice match\");")
                             : std::format("cfire::assert_true({}, \"unreachable slice match\");", mvar));
        }
        --indent_;
        if (is_expr) write_tail("})()");
        else write_ln("}");
        return;
    }

    if (kind == cfire::ir::IrMatchKind::Optional) {
        std::string target_expr = emit_expr(target);
        auto opt_cpp = lower_type_id(target_type, LowerContext::Value);
        auto some_cpp = lower_type_id(cf_.type_table.unwrap_optional(target_type), LowerContext::Value);
        write_ln(is_expr ? match_lambda_header() : std::string("{"));
        ++indent_;
        write_ln(std::format("const {}& {} = {};", opt_cpp.value_or("auto"), tvar, target_expr));
        write_ln(std::format("bool {} = false;", mvar));
        for (const auto& arm : arms) {
            const auto& pat0 = arm.patterns[0];
            bool is_none_arm = pat0.is_none || pat0.variant_name == "none";
            bool is_some_arm = pat0.is_some || pat0.variant_name == "Some";
            std::string cond = is_none_arm ? std::format("!{}.has_value()", tvar)
                                           : (is_some_arm ? std::format("{}.has_value()", tvar) : std::string("true"));
            write_ln(std::format("if (!{} && ({})) {{", mvar, cond));
            ++indent_;
            if (is_some_arm && !pat0.bindings.empty() && pat0.bindings[0] != "_") {
                write_ln(std::format("const {}& {} = *{};", some_cpp.value_or("auto"), pat0.cpp_bindings[0], tvar));
            }
            emit_guarded_arm(arm);
            --indent_;
            write_ln("}");
        }
        if (is_expr || !hoisted_match_dest_.empty()) {
            write_ln(is_expr ? std::string("cfire::assert_true(false, \"unreachable optional match\");")
                             : std::format("cfire::assert_true({}, \"unreachable optional match\");", mvar));
        }
        --indent_;
        if (is_expr) write_tail("})()");
        else write_ln("}");
        return;
    }

    if (kind == cfire::ir::IrMatchKind::Fallible) {
        std::string target_expr = emit_expr(target);
        auto res_cpp = lower_type_id(target_type, LowerContext::Value);
        auto ok_cpp = lower_type_id(cf_.type_table.unwrap_fallible(target_type), LowerContext::Value);
        write_ln(is_expr ? match_lambda_header() : std::string("{"));
        ++indent_;
        write_ln(std::format("const {}& {} = {};", res_cpp.value_or("auto"), tvar, target_expr));
        write_ln(std::format("bool {} = false;", mvar));
        for (const auto& arm : arms) {
            const auto& pat0 = arm.patterns[0];
            bool is_err_arm = pat0.is_err || pat0.variant_name == "Err";
            bool is_ok_arm = pat0.is_ok || pat0.variant_name == "Ok";
            std::string cond = is_err_arm ? std::format("!{}.has_value()", tvar)
                                          : (is_ok_arm ? std::format("{}.has_value()", tvar) : std::string("true"));
            write_ln(std::format("if (!{} && ({})) {{", mvar, cond));
            ++indent_;
            if (is_ok_arm && !pat0.bindings.empty() && pat0.bindings[0] != "_") {
                write_ln(std::format("const {}& {} = {}.value();", ok_cpp.value_or("auto"), pat0.cpp_bindings[0], tvar));
            } else if (is_err_arm && !pat0.bindings.empty() && pat0.bindings[0] != "_") {
                write_ln(std::format("const cfire::Error& {} = {}.error();", pat0.cpp_bindings[0], tvar));
            }
            emit_guarded_arm(arm);
            --indent_;
            write_ln("}");
        }
        if (is_expr || !hoisted_match_dest_.empty()) {
            write_ln(is_expr ? std::string("cfire::assert_true(false, \"unreachable result match\");")
                             : std::format("cfire::assert_true({}, \"unreachable result match\");", mvar));
        }
        --indent_;
        if (is_expr) write_tail("})()");
        else write_ln("}");
        return;
    }

    std::string enum_name = resolve_enum_cpp_name(enum_hint);
    bool is_primitive_match = (kind == cfire::ir::IrMatchKind::Literal || kind == cfire::ir::IrMatchKind::Range ||
                               kind == cfire::ir::IrMatchKind::Bool || kind == cfire::ir::IrMatchKind::CatchAll);
    if (!is_primitive_match && (enum_name.empty() || !cf_.enums.contains(enum_name))) is_primitive_match = true;

    if (is_primitive_match) {
        std::string target_expr = emit_expr(target);
        const TypeDesc& prim_td = cf_.type_table.get(target_type);
        std::string target_decl = "const auto&";
        std::string catchall_decl = "const auto&";
        if ((prim_td.kind == TypeKind::Borrow && prim_td.elem_type == TypeId::Str()) || target_type == TypeId::Str()) {
            if (cfire::ir::is_provably_persistent_view_init(target, /*is_str_view=*/true)) {
                target_decl = "cfire::str_ref";
                catchall_decl = "cfire::str_ref";
            } else {
                target_decl = "const std::string&";
                catchall_decl = "const std::string&";
            }
        } else if (auto t_cpp = lower_type_id(target_type, LowerContext::Value)) {
            target_decl = std::format("const {}&", *t_cpp);
            catchall_decl = target_decl;
        }
        write_ln(is_expr ? match_lambda_header() : std::string("{"));
        ++indent_;
        write_ln(std::format("{} {} = {};", target_decl, tvar, target_expr));
        write_ln(std::format("bool {} = false;", mvar));
        auto lower_match_lit = [](std::string_view v) -> std::string {
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
                return lower_string_literal_cpp(v.substr(1, v.size() - 2));
            }
            if (v.size() >= 4 && v.starts_with("b'") && v.back() == '\'') {
                return std::format("std::uint8_t{{0x{:02X}u}}", decode_byte_literal(v).value_or(0u));
            }
            if (v.size() >= 3 && v.front() == '\'' && v.back() == '\'') {
                return std::format("cfire::Char{{0x{:X}u}}", decode_char_literal(v).value_or(0xFFFDu));
            }
            return lower_cpp_int_literal(v);
        };
        for (const auto& arm : arms) {
            const auto& pats = arm.patterns;
            const bool is_catchall_bind = arm.is_catchall_binding && !pats.empty() && !pats[0].variant_name.empty();
            if ((pats.size() == 1 && pats[0].variant_name == "_" && pats[0].literal_val.empty() && !pats[0].is_range) || is_catchall_bind) {
                write_ln(std::format("if (!{}) {{", mvar));
                ++indent_;
                if (is_catchall_bind && pats[0].variant_name != "_") {
                    write_ln(std::format("{} {} = {};", catchall_decl, sanitize_cpp_ident(pats[0].variant_name), tvar));
                }
                emit_guarded_arm(arm);
                --indent_;
                write_ln("}");
            } else {
                std::string cond;
                for (std::size_t pi = 0; pi < pats.size(); ++pi) {
                    if (pi > 0) cond += " || ";
                    if (pats[pi].is_range) {
                        std::string op = pats[pi].range_inclusive ? "<=" : "<";
                        cond += std::format("({} >= {} && {} {} {})",
                            tvar, lower_match_lit(pats[pi].range_start), tvar, op, lower_match_lit(pats[pi].range_end));
                    } else {
                        std::string pat;
                        if (!pats[pi].literal_val.empty()) {
                            pat = lower_match_lit(pats[pi].literal_val);
                        } else if (!pats[pi].enum_prefix.empty()) {
                            std::string ep = pats[pi].enum_prefix;
                            if (auto dot = ep.find('.'); dot != std::string::npos) {
                                std::string mod = ep.substr(0, dot);
                                std::string ename = ep.substr(dot + 1);
                                if (auto it = core_aliases_.find(mod); it != core_aliases_.end()) mod = it->second;
                                else if (auto it2 = cf_.core_aliases.find(mod); it2 != cf_.core_aliases.end()) mod = it2->second;
                                pat = std::format("cfire::{}::{}::{}", mod, ename, pats[pi].variant_name);
                            } else {
                                pat = std::format("{}::{}", ep, pats[pi].variant_name);
                            }
                        } else {
                            pat = pats[pi].variant_name;
                        }
                        cond += std::format("({} == {})", tvar, pat);
                    }
                }
                write_ln(std::format("if (!{} && ({})) {{", mvar, cond));
                ++indent_;
                emit_guarded_arm(arm);
                --indent_;
                write_ln("}");
            }
        }
        if (is_expr || !hoisted_match_dest_.empty()) {
            write_ln(is_expr ? std::string("cfire::assert_true(false, \"unreachable match\");")
                             : std::format("cfire::assert_true({}, \"unreachable match\");", mvar));
        }
        --indent_;
        if (is_expr) write_tail("})()");
        else write_ln("}");
        return;
    }

    const bool is_rvalue = is_move || (target && (std::holds_alternative<cfire::ir::IrFnCall>(target->node) ||
                                                  std::holds_alternative<cfire::ir::IrMethodCall>(target->node) ||
                                                  std::holds_alternative<cfire::ir::IrBuiltinCall>(target->node) ||
                                                  std::holds_alternative<cfire::ir::IrClosureCall>(target->node)));
    const EnumDecl* matched_enum = nullptr;
    if (auto eit = cf_.enums.find(enum_name); eit != cf_.enums.end()) {
        matched_enum = &eit->second;
    }
    const bool is_generic_enum = (matched_enum && !matched_enum->type_params.empty());
    write_ln(is_expr ? match_lambda_header() : std::string("{"));
    ++indent_;
    if (is_rvalue) {
        write_ln(std::format("auto&& {} = {};", tvar, emit_expr(target)));
    } else {
        auto enum_cpp = lower_type_id(target_type, LowerContext::Value);
        std::string bind_t = enum_cpp.value_or(enum_name);
        write_ln(std::format("const {}& {} = {};", bind_t.empty() ? std::string("auto") : bind_t, tvar, emit_expr(target)));
    }
    write_ln(std::format("bool {} = false;", mvar));

    for (const auto& arm : arms) {
        for (const auto& pat : arm.patterns) {
            if (pat.variant_name == "_") {
                write_ln(std::format("if (!{}) {{", mvar));
                ++indent_;
                emit_guarded_arm(arm);
                --indent_;
                write_ln("}");
            } else {
                write_ln(std::format("if (!{}) {{", mvar));
                ++indent_;
                std::string variant_type = is_generic_enum
                    ? std::format("typename std::decay_t<decltype({})>::_{}", tvar, pat.variant_name)
                    : std::format("{}::_{}", enum_name, pat.variant_name);
                write_ln(std::format("if (auto* {} = std::get_if<{}>(&{}._v)) {{", pvar, variant_type, tvar));
                ++indent_;
                const EnumVariant* matched_var = nullptr;
                if (matched_enum && matched_enum->type_params.empty()) {
                    for (const auto& v : matched_enum->variants) {
                        if (v.name == pat.variant_name) { matched_var = &v; break; }
                    }
                }
                for (std::size_t i = 0; i < pat.bindings.size(); ++i) {
                    if (pat.bindings[i] == "_") continue;
                    const std::string& bname = pat.cpp_bindings[i];
                    if (is_rvalue) {
                        write_ln(std::format("auto&& {} = std::move({}->_{});", bname, pvar, i));
                    } else if (matched_var && i < matched_var->payload_types.size()) {
                        std::string p_cpp = lower_owning_type(matched_var->payload_types[i]);
                        write_ln(std::format("const {}& {} = {}->_{};", p_cpp, bname, pvar, i));
                    } else {
                        write_ln(std::format("const auto& {} = {}->_{};", bname, pvar, i));
                    }
                }
                emit_guarded_arm(arm);
                --indent_;
                write_ln("}");
                --indent_;
                write_ln("}");
            }
        }
    }
    if (is_expr || !hoisted_match_dest_.empty()) {
        write_ln(is_expr ? std::string("cfire::assert_true(false, \"unreachable enum match\");")
                         : std::format("cfire::assert_true({}, \"unreachable enum match\");", mvar));
    }
    --indent_;
    if (is_expr) write_tail("})()");
    else write_ln("}");
}

CFIRE_CG_INLINE void Emitter::emit_match_stmt(const cfire::ir::IrMatch& ms, bool in_main) {
    std::ostringstream dummy;
    emit_match_common(ms.target, ms.target_type, ms.kind, ms.enum_name, ms.is_move, ms.arms, false, in_main, dummy);
    last_source_line_ = -1;
}

CFIRE_CG_INLINE void Emitter::emit_match_arm_body(
    std::ostringstream& sb,
    const std::vector<cfire::ir::IrStmtPtr>& body,
    bool is_expr,
    bool in_main
) {
    if (body.empty()) {
        if (is_expr) {
            for (int i = 0; i < indent_; ++i) sb << "    ";
            if (!hoisted_match_dest_.empty()) {
                if (hoisted_match_dest_ != "__VOID__") sb << hoisted_match_dest_ << ".emplace();\n";
            } else {
                sb << "return {};\n";
            }
        }
        return;
    }
    for (std::size_t i = 0; i < body.size(); ++i) {
        bool is_last = (i + 1 == body.size());
        if (is_expr && is_last) {
            if (std::holds_alternative<cfire::ir::IrExprStmt>(body[i]->node)) {
                const auto& es = std::get<cfire::ir::IrExprStmt>(body[i]->node);
                if (!hoisted_match_dest_.empty()) {
                    Emitter sub = make_sub_emitter();
                    sub.in_main_ = in_main;
                    sub.hoisted_match_dest_.clear();
                    const int sline = body[i]->span.line;
                    sub.hoist_subexpr_tries(es.expr, in_main, sline, false);
                    std::string em = sub.emit_expr(es.expr);
                    try_count_ = sub.try_count_;
                    defer_count_ = sub.defer_count_;
                    if (es.expr) {
                        if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&es.expr->node)) {
                            if ((lit->kind == TokenKind::String || lit->kind == TokenKind::RawString) &&
                                !em.starts_with("std::format(") && !em.starts_with("std::string(") &&
                                !em.starts_with("cfire::rt_fmt::")) {
                                em = std::format("std::string({})", em);
                            }
                        }
                    }
                    sb << sub.buf_.str();
                    for (int j = 0; j < indent_; ++j) sb << "    ";
                    if (hoisted_match_dest_ == "__VOID__") {
                        sb << "(void)(" << em << ");\n";
                    } else {
                        sb << hoisted_match_dest_ << ".emplace(" << em << ");\n";
                    }
                    continue;
                }
                std::string em = emit_expr(es.expr);
                if (es.expr) {
                    if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&es.expr->node)) {
                        if ((lit->kind == TokenKind::String || lit->kind == TokenKind::RawString) &&
                            !em.starts_with("std::format(") && !em.starts_with("std::string(") &&
                            !em.starts_with("cfire::rt_fmt::")) {
                            em = std::format("std::string({})", em);
                        }
                    }
                }
                for (int j = 0; j < indent_; ++j) sb << "    ";
                sb << "return " << em << ";\n";
                continue;
            }
        }
        Emitter sub = make_sub_emitter();
        sub.in_main_ = in_main;
        sub.hoisted_match_dest_.clear();
        sub.emit_stmt(body[i], in_main);
        try_count_ = sub.try_count_;
        defer_count_ = sub.defer_count_;
        sb << sub.buf_.str();
    }
}

[[nodiscard]] CFIRE_CG_INLINE auto Emitter::emit_match_expr(const cfire::ir::IrMatchExpr& me) -> std::string {
    std::ostringstream sb;
    TypeId saved_tid = std::exchange(match_expr_result_tid_, me.result_type);
    emit_match_common(me.target, me.target_type, me.kind, me.enum_name, me.is_move, me.arms, true, false, sb);
    match_expr_result_tid_ = saved_tid;
    last_source_line_ = -1;
    return sb.str();
}

} // namespace cfire::frontend
