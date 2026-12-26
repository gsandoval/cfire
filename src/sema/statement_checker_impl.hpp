// Generated shard for SemaFnChecker (stmt)



    CFIRE_SEMA_INLINE void SemaFnChecker::save_var_before_redecl(const std::string& name) {
        if (scope_stack_.empty() || name.empty() || name == "_") return;
        auto* top = scope_stack_.back();
        if (top->contains(name)) return;
        SavedVarDeclState st;
        if (auto it = var_scope_depth_.find(name); it != var_scope_depth_.end()) st.scope_depth = it->second;
        if (auto it = var_decl_line_.find(name); it != var_decl_line_.end()) st.decl_line = it->second;
        st.was_local_defined = local_defined_vars_.contains(name);
        st.was_mut = mut_vars_.contains(name);
        st.was_imm = imm_vars_.contains(name);
        if (auto it = var_types_.find(name); it != var_types_.end()) st.var_type = it->second;
        if (auto it = var_type_ids_.find(name); it != var_type_ids_.end()) {
            st.had_type_id = true;
            st.prev_type_id = it->second;
        }
        st.was_optional = optional_vars_.contains(name);
        st.was_fallible = fallible_vars_.contains(name);
        st.was_reported_unhandled = reported_unhandled_vars_.contains(name);
        st.was_scalar_primitive = scalar_primitive_vars_.contains(name);
        st.was_ptr_or_smart = ptr_or_smart_vars_.contains(name);
        st.was_raw_or_smart_ptr = raw_or_smart_ptr_vars_.contains(name);
        if (auto it = ptr_null_state_.find(name); it != ptr_null_state_.end()) st.null_state = it->second;
        if (auto it = fixed_array_lens_.find(name); it != fixed_array_lens_.end()) st.fixed_array_len = it->second;
        st.was_map = map_vars_.contains(name);
        if (auto it = borrow_origin_.find(name); it != borrow_origin_.end()) st.borrow_origin = it->second;
        if (auto it = moved_at_line_.find(name); it != moved_at_line_.end()) st.moved_at_line = it->second;
        if (auto it = invalidated_loans_.find(name); it != invalidated_loans_.end()) st.invalidated_loan = it->second;
        top->emplace(name, std::move(st));
    }


    CFIRE_SEMA_INLINE void SemaFnChecker::register_tracked_binding(
        std::string_view name, int line, int col, bool is_param, bool is_mut_param, bool is_self
    ) {
        if (name.empty() || name == "_" || name.starts_with('_') || is_self) return;
        active_bindings_.push_back(TrackedBinding{
            .name = std::string(name),
            .line = line > 0 ? line : 1,
            .col = col > 0 ? col : 1,
            .is_param = is_param,
            .is_mut_param = is_mut_param,
            .is_self = is_self,
            .read = false,
            .written_after_init = false,
            .scope_depth = scope_depth_,
        });
    }

    CFIRE_SEMA_INLINE void SemaFnChecker::mark_binding_read(std::string_view name) const {
        if (name.empty() || name == "_") return;
        for (auto it = active_bindings_.rbegin(); it != active_bindings_.rend(); ++it) {
            if (it->name == name) {
                it->read = true;
                return;
            }
        }
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::mark_binding_written(std::string_view name) const -> bool {
        if (name.empty() || name == "_") return false;
        for (auto it = active_bindings_.rbegin(); it != active_bindings_.rend(); ++it) {
            if (it->name == name) {
                if (it->is_mut_param) {
                    it->read = true;
                } else {
                    it->written_after_init = true;
                }
                return it->read;
            }
        }
        return false;
    }

    CFIRE_SEMA_INLINE void SemaFnChecker::emit_unused_bindings_at_depth(int depth) {
        while (!active_bindings_.empty() && active_bindings_.back().scope_depth >= depth) {
            TrackedBinding b = std::move(active_bindings_.back());
            active_bindings_.pop_back();
            if (b.is_self || b.name.empty() || b.name == "_" || b.name.starts_with('_') || b.read) continue;
            if (b.is_param) {
                emit_warning(diag_at(b.line, b.col, "cfire/UNUSED-PARAM",
                    std::format("unused parameter '{}'; prefix with '_' to ignore", b.name),
                    {{"name", b.name}}));
            } else {
                std::unordered_map<std::string, std::string> facts{{"name", b.name}};
                if (b.written_after_init) facts["write_only"] = "1";
                emit_warning(diag_at(b.line, b.col, "cfire/UNUSED-VAR",
                    b.written_after_init
                        ? std::format("variable '{}' is assigned but never read", b.name)
                        : std::format("unused variable '{}'; prefix with '_' to ignore", b.name),
                    std::move(facts)));
            }
        }
    }

    CFIRE_SEMA_INLINE void SemaFnChecker::discard_bindings_at_depth(int depth) {
        while (!active_bindings_.empty() && active_bindings_.back().scope_depth >= depth) {
            active_bindings_.pop_back();
        }
    }

    CFIRE_SEMA_INLINE void SemaFnChecker::finish_unused_checks() {
        emit_unused_bindings_at_depth(0);
    }

    CFIRE_SEMA_INLINE void SemaFnChecker::check_cross_package_decl(
        std::string_view decl_pkg,
        bool is_pub,
        std::string_view kind,
        std::string_view orig_name,
        std::string_view decl_path,
        int decl_line,
        int use_line,
        int use_col
    ) const {
        if (is_pub || orig_name.empty()) return;
        std::string cur_pkg = cf_.normalize_pkg(pkg_name_);
        std::string target_pkg = cf_.normalize_pkg(decl_pkg);
        if (cur_pkg == target_pkg) return;
        std::string dedup = std::format("{}:{}:{}:{}.{}",
            cf_.normalize_file_key(path_), use_line, kind, target_pkg, orig_name);
        if (!cf_.reported_private_uses.insert(std::move(dedup)).second) return;
        (void)const_cast<SemaFnChecker*>(this)->emit_error(diag_at(
            use_line, use_col, "cfire/PRIVATE-SYMBOL",
            std::format("{} '{}.{}' is private to package '{}'; mark it 'pub' to export it",
                kind, target_pkg, orig_name, target_pkg),
            {
                {"symbol", std::string(orig_name)},
                {"kind", std::string(kind)},
                {"package", target_pkg},
                {"target_file", std::string(decl_path)},
                {"target_line", std::to_string(decl_line > 0 ? decl_line : 1)},
            }));
    }

    CFIRE_SEMA_INLINE void SemaFnChecker::record_typeref_use_and_check_visibility(
        const TypeRef& tr, int line, int col
    ) const {
        auto check_one = [&](auto& self, const TypeRef& cur) -> void {
            if (!cur.raw_name.empty()) {
                auto dot = cur.raw_name.find('.');
                auto dcol = cur.raw_name.find("::");
                std::size_t sep = std::min(dot, dcol);
                if (sep != std::string::npos) {
                    std::string q = cur.raw_name.substr(0, sep);
                    cf_.mark_qualifier_used(path_, q);
                }
            }
            if (!cur.name.empty()) {
                std::string mp = CheckedFile::extract_mangled_pkg(cur.name);
                if (!mp.empty() && mp != cf_.normalize_pkg(pkg_name_)) {
                    cf_.mark_qualifier_used(path_, mp);
                }
                if (std::string leaf = CheckedFile::extract_mangled_stdlib_leaf(cur.name); !leaf.empty()) {
                    cf_.mark_qualifier_used(path_, leaf);
                }
                if (auto dot = cur.name.find('.'); dot != std::string::npos) {
                    cf_.mark_qualifier_used(path_, cur.name.substr(0, dot));
                }
                if (!fn_type_params_.contains(cur.name)) {
                    if (const DeclVisInfo* dv = cf_.lookup_type_vis(cur.name, pkg_name_)) {
                        cf_.mark_type_used(dv->package_name, dv->name);
                        cf_.mark_package_import_used(path_, pkg_name_, dv->package_name);
                        check_cross_package_decl(dv->package_name, dv->is_pub, dv->kind, dv->name,
                            dv->source_path, dv->line, line, col);
                    }
                }
            }
            if (cur.elem_type) self(self, *cur.elem_type);
            if (cur.key_type) self(self, *cur.key_type);
            for (const auto& ta : cur.type_args) self(self, ta);
            for (const auto& tt : cur.tuple_types) self(self, tt);
            for (const auto& fp : cur.fn_params) self(self, fp);
            if (cur.fn_ret) self(self, *cur.fn_ret);
        };
        check_one(check_one, tr);
    }

    CFIRE_SEMA_INLINE void SemaFnChecker::bind_scoped_var(const std::string& name, bool is_mut, int line, int col, bool track) {
        if (name.empty() || name == "_") return;
        bool is_dup = false;
        if (auto sit = var_scope_depth_.find(name); sit != var_scope_depth_.end()) {
            const int prev_depth = sit->second;
            if (prev_depth == scope_depth_ || (scope_depth_ == 1 && prev_depth == 0)) {
                is_dup = true;
                int prev_line = 0;
                if (auto lit = var_decl_line_.find(name); lit != var_decl_line_.end()) prev_line = lit->second;
                std::string msg;
                if (prev_depth == 0) {
                    msg = prev_line > 0
                        ? std::format("duplicate declaration of variable '{}' (conflicts with parameter declared at line {}); use '=' to reassign or choose a different name", name, prev_line)
                        : std::format("duplicate declaration of variable '{}' (conflicts with parameter); use '=' to reassign or choose a different name", name);
                } else {
                    msg = prev_line > 0
                        ? std::format("duplicate declaration of variable '{}'; previously declared at line {} (use '=' to reassign or choose a different name)", name, prev_line)
                        : std::format("duplicate declaration of variable '{}' in the same scope (use '=' to reassign or choose a different name)", name);
                }
                (void)emit_error(diag_at(line, col, "cfire/DUPLICATE-DECLARATION", std::move(msg), {{"name", name}}));
            }
        }
        save_var_before_redecl(name);
        if (!is_dup) {
            var_scope_depth_[name] = scope_depth_;
            var_decl_line_[name] = line;
        }
        local_defined_vars_.insert(name);
        moved_at_line_.erase(name);
        invalidated_loans_.erase(name);
        borrow_origin_.erase(name);
        if (is_mut) {
            imm_vars_.erase(name);
            mut_vars_.insert(name);
        } else {
            mut_vars_.erase(name);
            imm_vars_.insert(name);
        }
        if (track && !is_dup) {
            register_tracked_binding(name, line, col, false, false, false);
        }
    }


    CFIRE_SEMA_INLINE void SemaFnChecker::bind_match_arm_vars(const MatchArm& arm, const std::string& target_t) {
        auto set_arm_var_type = [&](const std::string& name, const std::string& tstr) {
            if (name.empty() || name == "_" || tstr.empty()) return;
            var_types_[name] = tstr;
            TypeId tid = type_id_of(tstr);
            if (tid.is_valid()) var_type_ids_[name] = tid;
        };
        if (cf_.match_catchall_bindings.contains(&arm) && !arm.variant_name.empty()) {
            bind_scoped_var(arm.variant_name, false, arm.line, 1);
            set_arm_var_type(arm.variant_name, target_t);
        }
        for (const auto& b : arm.bindings) {
            bind_scoped_var(b, false, arm.line, 1);
        }
        if (!arm.bindings.empty()) {
            if (arm.is_some || arm.variant_name == "Some") {
                if (target_t.ends_with('?')) {
                    set_arm_var_type(arm.bindings[0], target_t.substr(0, target_t.size() - 1));
                }
            } else if (arm.is_ok || arm.variant_name == "Ok") {
                if (target_t.ends_with('!')) {
                    set_arm_var_type(arm.bindings[0], target_t.substr(0, target_t.size() - 1));
                }
            } else if (arm.is_err || arm.variant_name == "Err") {
                set_arm_var_type(arm.bindings[0], "Error");
            } else {
                const EnumDecl* en = !arm.enum_prefix.empty()
                    ? resolve_enum_by_prefix_sema(arm.enum_prefix)
                    : resolve_enum_by_prefix_sema(target_t);
                if (!en && !arm.variant_name.empty()) {
                    if (auto vit = cf_.variant_to_enum.find(arm.variant_name); vit != cf_.variant_to_enum.end()) {
                        if (auto eit = cf_.enums.find(vit->second); eit != cf_.enums.end()) en = &eit->second;
                    }
                }
                if (en) {
                    for (const auto& v : en->variants) {
                        if (v.name == arm.variant_name) {
                            for (std::size_t k = 0; k < arm.bindings.size() && k < v.payload_types.size(); ++k) {
                                if (arm.bindings[k].empty() || arm.bindings[k] == "_") continue;
                                TypeId p_tid = resolve_typeref(v.payload_types[k]);
                                if (p_tid.is_valid()) var_type_ids_[arm.bindings[k]] = p_tid;
                                var_types_[arm.bindings[k]] = format_type_ref_sema(v.payload_types[k]);
                            }
                            break;
                        }
                    }
                }
            }
        }
        if (arm.is_slice_pattern) {
            std::string elem_t;
            std::string rest_t;
            if (target_t.starts_with("[]")) {
                elem_t = target_t.substr(2);
                rest_t = target_t;
            } else if (target_t.starts_with('[')) {
                if (auto rb = target_t.find(']'); rb != std::string::npos) {
                    elem_t = target_t.substr(rb + 1);
                    rest_t = "[]" + elem_t;
                }
            } else if (target_t == "str") {
                elem_t = "u8";
                rest_t = "&str";
            }
            for (const auto& h : arm.slice_head) {
                bind_scoped_var(h, false, arm.line, 1);
                set_arm_var_type(h, elem_t);
            }
            if (!arm.slice_rest.empty()) {
                bind_scoped_var(arm.slice_rest, false, arm.line, 1);
                set_arm_var_type(arm.slice_rest, rest_t);
            }
            for (const auto& t : arm.slice_tail) {
                bind_scoped_var(t, false, arm.line, 1);
                set_arm_var_type(t, elem_t);
            }
        }
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_block_stmts(const std::vector<StmtPtr>& stmts, bool tail_is_value) -> std::expected<void, std::string> {
        for (std::size_t i = 0; i < stmts.size(); ++i) {
            if (tail_is_value && i + 1 == stmts.size() && stmts[i]) {
                if (const auto* es = std::get_if<ExprStmt>(&stmts[i]->node)) {
                    if (auto r = check_expr(es->expr); !r) return r;
                    continue;
                }
            }
            if (auto r = check_stmt(stmts[i]); !r) return r;
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_stmt(const StmtPtr& s) -> std::expected<void, std::string> {
        if (!s) return {};
        if (const auto* vd = std::get_if<VarDeclStmt>(&s->node)) {
            return check_var_decl_stmt(*vd);
        }
        if (const auto* dvs = std::get_if<DestructureVarDeclStmt>(&s->node)) {
            return check_destructure_var_decl_stmt(*dvs);
        }
        if (const auto* as = std::get_if<AssignStmt>(&s->node)) {
            return check_assign_stmt(*as);
        }
        if (const auto* das = std::get_if<DestructureAssignStmt>(&s->node)) {
            return check_destructure_assign_stmt(*das);
        }
        if (const auto* df = std::get_if<DeferStmt>(&s->node)) {
            return check_defer_stmt(*df);
        }
        if (const auto* rt = std::get_if<ReturnStmt>(&s->node)) {
            return check_return_stmt(*rt);
        }
        if (const auto* bs = std::get_if<BreakStmt>(&s->node)) {
            if (loop_depth_ == 0) {
                return emit_error(diag_at(bs->line, 0, "cfire/BREAK-OUTSIDE-LOOP", std::format("'break' cannot be used outside of a 'for' loop")));
            }
            return {};
        }
        if (const auto* cs = std::get_if<ContinueStmt>(&s->node)) {
            if (loop_depth_ == 0) {
                return emit_error(diag_at(cs->line, 0, "cfire/BREAK-OUTSIDE-LOOP", std::format("'continue' cannot be used outside of a 'for' loop")));
            }
            return {};
        }
        if (const auto* ifs = std::get_if<IfStmt>(&s->node)) {
            return check_if_stmt(*ifs);
        }
        if (const auto* fs = std::get_if<ForStmt>(&s->node)) {
            return check_for_stmt(*fs);
        }
        if (const auto* ms = std::get_if<MatchStmt>(&s->node)) {
            return check_match_common(ms->target, ms->is_move, ms->arms, ms->line, ms->col, false);
        }
        if (const auto* sc = std::get_if<AsyncScopeStmt>(&s->node)) {
            return check_async_scope_stmt(*sc);
        }
        if (const auto* es = std::get_if<ExprStmt>(&s->node)) {
            if (es->expr) {
                if (const auto* or_ex = std::get_if<OrExpr>(&es->expr->node); or_ex && !or_ex->handler_body.empty()) {
                    discarded_or_exprs_.insert(es->expr);
                }
            }
            std::size_t errors_before = errors_.size();
            if (auto r = check_expr(es->expr); !r) return r;
            if (errors_.size() == errors_before && es->expr && !is_effectful_stmt_expr(es->expr)) {
                auto [ln, col] = expr_start_loc(es->expr);
                if (ln <= 0) ln = s->line;
                if (const auto* bin = std::get_if<BinaryExpr>(&es->expr->node); bin && bin->op == "==") {
                    return emit_error(diag_at(ln, col, "cfire/NO-EFFECT-STMT", std::format("equality comparison '==' statement has no effect; did you mean '=' assignment?")));
                }
                return emit_error(diag_at(ln, col, "cfire/NO-EFFECT-STMT", std::format("expression statement has no effect; assign the result or call a function")));
            }
            return {};
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_var_decl_stmt(const VarDeclStmt& vd) -> std::expected<void, std::string> {
        if (vd.is_mut && !vd.type && vd.init) {
            TypeId it = infer_expr_type_id_sema(vd.init);
            if (it == TypeId::Str() || it == type_id_of("&str")) cf_.owned_text_decls.insert(&vd);
            if (cf_.type_table.get(it).kind == TypeKind::Slice) cf_.owned_slice_decls.insert(&vd);
        }
        if (!vd.type && vd.init) {
            if (const auto* me = std::get_if<MatchExpr>(&vd.init->node); me && !me->arms.empty()) {
                const bool all_const = std::all_of(me->arms.begin(), me->arms.end(), [](const MatchArm& arm) {
                    const ExprStmt* es = arm.body.empty() || !arm.body.back() ? nullptr : std::get_if<ExprStmt>(&arm.body.back()->node);
                    return es && const_int_value(es->expr).has_value();
                });
                if (all_const) cf_.int64_decls.insert(&vd);
            }
        }
        const std::size_t errors_before_type = errors_.size();
        TypeId decl_tid = TypeId::Unknown();
        if (vd.type) {
            if (auto r = check_type_ref_separators(*vd.type, vd.line, vd.col, true); !r) return r;
            record_typeref_use_and_check_visibility(*vd.type, vd.line, vd.col);
            decl_tid = resolve_typeref(*vd.type);
            if (decl_tid.is_void()) {
                if (auto r = emit_error(diag_at(vd.line, vd.col, "cfire/TYPE-MISMATCH",
                    std::format("cannot declare variable '{}' with type 'void'", vd.name))); !r) return r;
            }
            if (!vd.type->is_slice && !vd.type->is_array && !vd.type->is_optional && !vd.type->is_ptr) {
                if (auto r = check_int_literal_fits(vd.init, vd.type->name, vd.line, vd.col); !r) return r;
            }
            if (auto iface = find_interface_in_slice(*vd.type, cf_.interfaces)) {
                if (auto r = emit_error(diag_at(vd.line, vd.col, "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", std::format("dynamic slice or array of interface '{}' is unsupported; structural interfaces lower to C++ concepts and cannot be stored dynamically", *iface))); !r) return r;
            }
        }
        const bool decl_type_reported = errors_.size() != errors_before_type;
        if (vd.init && (vd.name == "_" || (vd.type && vd.type->is_fallible))) {
            unwrapped_exprs_.insert(vd.init);
        }
        const std::size_t errors_before_init = errors_.size();
        // Check initializer expression before binding the new variable so `x := x + 1` reads outer `x` first
        if (auto r = check_expr(vd.init, decl_tid); !r) return r;
        const bool init_reported = errors_.size() != errors_before_init;
        if (vd.init && vd.name != "_" && (!vd.type || (!vd.type->is_borrow && !vd.type->is_mut_borrow))) {
            if (auto r = check_move_only_copy(vd.init, std::format("variable '{}'", vd.name), vd.line, vd.col); !r) return r;
        }

        bool is_byte_slice = (vd.type && (vd.type->is_slice || vd.type->is_array) &&
                              (vd.type->name == "byte" || (vd.type->elem_type && vd.type->elem_type->name == "byte"))) ||
                             (!vd.type && is_byte_slice_expr(vd.init));
        bool byte_slice_reported = false;
        if (is_byte_slice && vd.init) {
            if (const auto* arr_lit = std::get_if<ArrayLitExpr>(&vd.init->node)) {
                for (const auto& el : arr_lit->elements) {
                    if (is_non_byte_int_or_u8_expr(el)) {
                        byte_slice_reported = true;
                        if (auto r = emit_error(diag_at(el->line, el->col, "cfire/TYPE-MISMATCH", std::format("a '[]byte' literal element must be 0..=255 or a 'byte'; convert wider integers with 'byte(...)'"))); !r) return r;
                    }
                }
            }
        }

        // Type compatibility check for declared type vs initializer (skipped when the declared type itself
        // was just reported, so a bad stdlib type name is one error, not two).
        if (vd.type && vd.init && !decl_type_reported && !byte_slice_reported) {
            TypeId src_t = infer_expr_type_id_sema(vd.init);
            if (!(is_numeric_literal_expr(vd.init) && vd.type->is_optional)) {
                if (auto r = check_type_compatible(decl_tid, src_t, vd.init, std::format("variable '{}' of type '{}'", vd.name, cf_.type_table.to_string(decl_tid)), vd.line, vd.col); !r) {
                    return r;
                }
            } else if (decl_tid.is_valid()) {
                bool h = false;
                if (auto r = check_value_for(decl_tid, vd.init, h); !r) return r;
            }
        }
        if (!vd.type && vd.name != "_" && vd.init) {
            TypeId src_t = infer_expr_type_id_sema(vd.init);
            if (src_t.is_void() && !init_reported) {
                if (auto r = emit_error(diag_at(vd.line, vd.col, "cfire/TYPE-MISMATCH",
                    std::format("cannot initialize variable '{}' with a 'void' expression", vd.name))); !r) return r;
            }
            if ((src_t.is_unknown() || cf_.type_table.contains_unknown(src_t)) &&
                !src_t.is_foreign() && !cf_.type_table.contains_foreign(src_t)) {
                bool is_foreign = false;
                auto check_foreign_expr = [&](auto& self, const ExprPtr& ex) -> bool {
                    if (!ex) return false;
                    if (const auto* call = std::get_if<CallExpr>(&ex->node)) {
                        if (const auto* mem = std::get_if<MemberExpr>(&call->callee->node)) {
                            if (const auto* oid = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr) {
                                if (oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) || is_vendor_alias_sema(oid->name)) return true;
                            }
                        } else if (const auto* cid = std::get_if<IdentExpr>(&call->callee->node)) {
                            if (cid->name.starts_with("cpp.") || is_vendor_alias_sema(cid->name) || is_cpp_qualifier_sema(cid->name)) return true;
                        }
                    } else if (const auto* slit = std::get_if<StructLitExpr>(&ex->node)) {
                        auto dot = slit->type_name.find('.');
                        if (dot != std::string::npos) {
                            std::string qual = slit->type_name.substr(0, dot);
                            if (qual == "cpp" || is_cpp_qualifier_sema(qual) || is_vendor_alias_sema(qual)) return true;
                        }
                    } else if (const auto* mem = std::get_if<MemberExpr>(&ex->node)) {
                        if (const auto* oid = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr) {
                            if (oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) || is_vendor_alias_sema(oid->name) || foreign_vars_.contains(oid->name)) return true;
                        }
                    } else if (const auto* id = std::get_if<IdentExpr>(&ex->node)) {
                        if (foreign_vars_.contains(id->name)) return true;
                    } else if (const auto* bin = std::get_if<BinaryExpr>(&ex->node)) {
                        if (self(self, bin->left) || self(self, bin->right)) return true;
                    } else if (const auto* un = std::get_if<UnaryExpr>(&ex->node)) {
                        if (self(self, un->operand)) return true;
                    } else if (const auto* or_ex = std::get_if<OrExpr>(&ex->node)) {
                        if (self(self, or_ex->inner)) return true;
                    }
                    return false;
                };
                is_foreign = check_foreign_expr(check_foreign_expr, vd.init);
                if (is_foreign) {
                    foreign_vars_.insert(vd.name);
                } else if (!init_reported && !src_t.is_error() && !cf_.type_table.contains_error(src_t)) {
                    if (auto r = emit_error(diag_at(vd.line, vd.col, "cfire/UNKNOWN-TYPE",
                        std::format("could not infer concrete type for variable '{}'; add an explicit type annotation", vd.name))); !r) {
                        return r;
                    }
                }
            }
        }

        const bool explicit_owned_dest = vd.type && !vd.type->is_borrow && !vd.type->is_mut_borrow &&
            !vd.type->is_ptr && !vd.type->is_mut_ptr && !decl_tid.is_foreign();
        if (explicit_owned_dest) {
            if (decl_tid == TypeId::Str()) cf_.owned_text_decls.insert(&vd);
            if (cf_.type_table.get(decl_tid).kind == TypeKind::Slice &&
                vd.init && !std::holds_alternative<ArrayLitExpr>(vd.init->node)) {
                cf_.owned_slice_decls.insert(&vd);
            }
        }
        const bool is_owned_var_decl = explicit_owned_dest || (vd.is_mut && !vd.type);

        if (!is_owned_var_decl) {
            if (auto r = check_view_of_temporary(vd.init, std::format("'{}'", vd.name), vd.line, vd.col); !r) return r;
        }
        if (vd.init && is_constant_string_expr(vd.init)) const_string_vars_.insert(vd.name);
        else const_string_vars_.erase(vd.name);
        disjoint_slot_ptrs_.erase(vd.name);
        if (vd.init) {
            if (const auto* un = std::get_if<UnaryExpr>(&vd.init->node); un && (un->op == "&mut" || un->op == "&")) {
                if (const auto* ix = un->operand ? std::get_if<IndexExpr>(&un->operand->node) : nullptr) {
                    if (const auto* iv = ix->index ? std::get_if<IdentExpr>(&ix->index->node) : nullptr;
                        iv && active_loop_index_vars_.contains(iv->name)) {
                        disjoint_slot_ptrs_.insert(vd.name);
                    }
                }
            }
        }
        std::optional<std::string> src;
        if (!is_owned_var_decl) {
            src = extract_borrow_source(vd.init);
            if (!src) {
                if (auto owners = extract_borrow_sources(vd.init); !owners.empty()) src = owners.front();
            }
            record_borrow_origins(vd.name, vd.init);
        } else {
            extra_borrow_origins_.erase(vd.name);
        }
        std::string inferred_t;
        if (vd.type && !vd.type->smart_wrap.empty() && vd.type->elem_type && !vd.type->elem_type->name.empty()) {
            inferred_t = vd.type->elem_type->name;
        } else if (vd.type) {
            inferred_t = format_type_ref_sema(*vd.type);
        } else {
            inferred_t = type_name_of(vd.init);
        }
        auto dot = inferred_t.find('.');
        if (dot != std::string::npos) {
            std::string qual = inferred_t.substr(0, dot);
            if (qual == "cpp" || is_cpp_qualifier_sema(qual) || is_vendor_alias_sema(qual)) {
                foreign_vars_.insert(vd.name);
            }
        }
        TypeId bound_tid = decl_tid.is_valid() && !decl_tid.is_unknown() ? decl_tid : infer_expr_type_id_sema(vd.init);
        if (!vd.type && vd.is_mut && bound_tid.is_valid()) {
            const auto& bd = cf_.type_table.get(bound_tid);
            if ((bd.kind == TypeKind::Borrow || bd.kind == TypeKind::MutBorrow) && bd.elem_type == TypeId::Str()) {
                bound_tid = TypeId::Str();
                inferred_t = "str";
            } else if (bd.kind == TypeKind::SeqView && bd.elem_type.is_valid()) {
                bound_tid = cf_.type_table.make_slice(bd.elem_type);
                inferred_t = cf_.type_table.to_string(bound_tid);
                cf_.owned_slice_decls.insert(&vd);
            }
        }
        if (bound_tid.is_foreign() || cf_.type_table.contains_foreign(bound_tid)) {
            foreign_vars_.insert(vd.name);
        }
        vd.resolved_type_id = bound_tid.index;
        bool is_opt_var = (vd.type && vd.type->is_optional) || cf_.type_table.is_optional(bound_tid) || (!vd.type && expr_returns_optional_sema(vd.init));
        bool is_fallible_var = (vd.type && vd.type->is_fallible);
        bool init_was_unhandled_fallible = (!vd.type && vd.name != "_" && expr_returns_fallible_sema(vd.init));
        bool is_smart = (vd.type && !vd.type->smart_wrap.empty());
        if (!is_smart && vd.init) {
            const Expr* cur_init = vd.init;
            if (const auto* tr = std::get_if<TryExpr>(&cur_init->node)) cur_init = tr->inner;
            else if (const auto* or_ex = std::get_if<OrExpr>(&cur_init->node)) cur_init = or_ex->inner;
            if (cur_init) {
                if (const auto* id = std::get_if<IdentExpr>(&cur_init->node)) {
                    if (smart_ptr_vars_.contains(id->name)) is_smart = true;
                } else if (const auto* call_ex = std::get_if<CallExpr>(&cur_init->node)) {
                    if (const auto* fmem = std::get_if<MemberExpr>(&call_ex->callee->node);
                        fmem && fmem->field == "from_raw" && !own_type_prefix(fmem->object).empty()) {
                        is_smart = true;  // `own[T].from_raw(p)`
                    }
                    if (const auto* cid = std::get_if<IdentExpr>(&call_ex->callee->node)) {
                        if (cid->name == "make" && call_ex->type_args.size() == 1 && !call_ex->type_args[0].smart_wrap.empty()) {
                            is_smart = true;
                        } else if (auto fit = cf_.fn_sigs.find(cid->name); fit != cf_.fn_sigs.end() && !fit->second.return_type.smart_wrap.empty()) {
                            is_smart = true;
                        }
                    }
                }
            }
        }
        bool is_raw_or_smart_ptr = (vd.type && (vd.type->is_ptr || vd.type->is_mut_ptr || !vd.type->smart_wrap.empty())) ||
                                   is_ptr_or_smart_init(vd.init);
        bool is_ptr_or_smart = is_raw_or_smart_ptr || is_opt_var;
        bool is_scalar_prim = false;
        if (vd.type) {
            is_scalar_prim = is_scalar_primitive_typeref(*vd.type);
        } else if (!is_opt_var && !is_fallible_var && !init_was_unhandled_fallible && !is_raw_or_smart_ptr && !is_byte_slice && vd.init) {
            if (const auto* lit = std::get_if<LiteralExpr>(&vd.init->node)) {
                is_scalar_prim = (lit->kind == TokenKind::Int || lit->kind == TokenKind::Float || lit->kind == TokenKind::Char ||
                                  lit->kind == TokenKind::Byte || lit->kind == TokenKind::KwTrue || lit->kind == TokenKind::KwFalse);
            } else if (std::holds_alternative<BinaryExpr>(vd.init->node) || std::holds_alternative<UnaryExpr>(vd.init->node)) {
                is_scalar_prim = is_scalar_primitive_type_name(inferred_t);
            } else {
                const Expr* cur_init = vd.init;
                if (const auto* tr = std::get_if<TryExpr>(&cur_init->node)) cur_init = tr->inner;
                else if (const auto* or_ex = std::get_if<OrExpr>(&cur_init->node)) cur_init = or_ex->inner;
                if (cur_init) {
                    if (const auto* call_ex = std::get_if<CallExpr>(&cur_init->node)) {
                        if (const auto* cid = std::get_if<IdentExpr>(&call_ex->callee->node)) {
                            if (auto fit = cf_.fn_sigs.find(cid->name); fit != cf_.fn_sigs.end()) {
                                TypeRef rt = fit->second.return_type;
                                rt.is_fallible = false;
                                rt.is_optional = false;
                                is_scalar_prim = is_scalar_primitive_typeref(rt);
                            } else if (is_scalar_primitive_type_name(cid->name)) {
                                is_scalar_prim = true;
                            }
                        } else if (const auto* mem = std::get_if<MemberExpr>(&call_ex->callee->node)) {
                            if (const auto* sig = resolve_member_call_sig(*mem)) {
                                TypeRef rt = sig->return_type;
                                rt.is_fallible = false;
                                rt.is_optional = false;
                                is_scalar_prim = is_scalar_primitive_typeref(rt);
                            } else if (const auto* recv_id = std::get_if<IdentExpr>(&mem->object->node)) {
                                std::string ns = resolve_stdlib_ns_sema(recv_id->name);
                                if (!ns.empty()) {
                                    if (const auto* std_sig = StdlibCatalogIndex::instance().find_ns_fn(ns, mem->field)) {
                                        is_scalar_prim = is_scalar_primitive_type_name(std_sig->unwrapped_return_type);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        auto init_ns = infer_expr_null_state(vd.init);

        bind_scoped_var(vd.name, vd.is_mut, vd.line, vd.col);
        map_vars_.erase(vd.name);
        fixed_array_lens_.erase(vd.name);
        if (is_byte_slice) byte_slice_vars_.insert(vd.name);
        else byte_slice_vars_.erase(vd.name);
        if (is_smart) smart_ptr_vars_.insert(vd.name);
        else smart_ptr_vars_.erase(vd.name);
        {
            // remember which smart pointers are `shared[T]` (no `release`).
            bool is_shared = vd.type && vd.type->smart_wrap == "shared";
            if (!is_shared && vd.init) {
                if (const auto* call_ex = std::get_if<CallExpr>(&vd.init->node)) {
                    if (const auto* cid = std::get_if<IdentExpr>(&call_ex->callee->node);
                        cid && cid->name == "make" && call_ex->type_args.size() == 1 && call_ex->type_args[0].smart_wrap == "shared") {
                        is_shared = true;
                    }
                } else if (const auto* id = std::get_if<IdentExpr>(&vd.init->node)) {
                    is_shared = shared_ptr_var_names_.contains(id->name);
                }
            }
            if (is_smart && is_shared) shared_ptr_var_names_.insert(vd.name);
            else shared_ptr_var_names_.erase(vd.name);
        }
        if (is_fallible_var) fallible_vars_.insert(vd.name);
        else fallible_vars_.erase(vd.name);
        if (init_was_unhandled_fallible) reported_unhandled_vars_.insert(vd.name);
        else reported_unhandled_vars_.erase(vd.name);
        if (is_raw_or_smart_ptr) raw_or_smart_ptr_vars_.insert(vd.name);
        else raw_or_smart_ptr_vars_.erase(vd.name);
        if (is_scalar_prim) scalar_primitive_vars_.insert(vd.name);
        else scalar_primitive_vars_.erase(vd.name);
        if (vd.type && vd.type->is_fn && vd.type->fn_ret) {
            if (vd.type->fn_ret->is_fallible) fn_ret_fallible_vars_.insert(vd.name);
            else fn_ret_fallible_vars_.erase(vd.name);
            if (vd.type->fn_ret->is_optional) fn_ret_optional_vars_.insert(vd.name);
            else fn_ret_optional_vars_.erase(vd.name);
        } else {
            fn_ret_fallible_vars_.erase(vd.name);
            fn_ret_optional_vars_.erase(vd.name);
        }

        if (vd.type) {
            if (vd.type->is_map || is_collections_type_name(vd.type->name, "Map") ||
                is_collections_type_name(vd.type->name, "SortedMap")) {
                map_vars_.insert(vd.name);
            }
            if (vd.type->is_array && !vd.type->array_len.empty()) {
                if (auto n = parse_int_literal<std::size_t>(vd.type->array_len)) {
                    fixed_array_lens_[vd.name] = *n;
                }
            }
        } else if (!vd.is_mut && vd.init) {
            if (const auto* arr_lit = std::get_if<ArrayLitExpr>(&vd.init->node)) {
                fixed_array_lens_[vd.name] = arr_lit->elements.size();
            }
        }
        if (vd.init) {
            if (const auto* call_ex = std::get_if<CallExpr>(&vd.init->node)) {
                if (const auto* cid = std::get_if<IdentExpr>(&call_ex->callee->node);
                    cid && cid->name == "make" && call_ex->type_args.size() == 1 &&
                    (call_ex->type_args[0].is_map ||
                     is_collections_type_name(call_ex->type_args[0].name, "Map") ||
                     is_collections_type_name(call_ex->type_args[0].name, "SortedMap"))) {
                    map_vars_.insert(vd.name);
                }
            }
        }

        if (src) {
            borrow_origin_[vd.name] = *src;
        }
        if (bound_tid.is_valid() && !bound_tid.is_unknown()) {
            var_type_ids_[vd.name] = bound_tid;
        } else {
            var_type_ids_.erase(vd.name);
        }
        if (!inferred_t.empty()) {
            var_types_[vd.name] = std::move(inferred_t);
        } else {
            var_types_.erase(vd.name);
        }
        if (is_opt_var) {
            optional_vars_.insert(vd.name);
        } else {
            optional_vars_.erase(vd.name);
        }
        if (is_ptr_or_smart) {
            ptr_or_smart_vars_.insert(vd.name);
        } else {
            ptr_or_smart_vars_.erase(vd.name);
        }
        if (init_ns) {
            ptr_null_state_[vd.name] = *init_ns;
        } else if (!vd.init && is_ptr_or_smart) {
            ptr_null_state_[vd.name] = NullState::Null;
        } else if (is_opt_var) {
            if (vd.init && (std::holds_alternative<StructLitExpr>(vd.init->node) ||
                            (std::holds_alternative<LiteralExpr>(vd.init->node) &&
                             std::get<LiteralExpr>(vd.init->node).kind != TokenKind::KwNone))) {
                ptr_null_state_[vd.name] = NullState::NonNull;
            } else {
                ptr_null_state_[vd.name] = NullState::MaybeNull;
            }
        } else if (vd.type && (vd.type->is_ptr || vd.type->is_mut_ptr || !vd.type->smart_wrap.empty())) {
            ptr_null_state_[vd.name] = vd.type->is_optional ? NullState::MaybeNull : NullState::NonNull;
        } else {
            ptr_null_state_.erase(vd.name);
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_destructure_var_decl_stmt(const DestructureVarDeclStmt& dvs) -> std::expected<void, std::string> {
        if (auto r = check_expr(dvs.init); !r) return r;
        TypeId init_t = infer_expr_type_id_sema(dvs.init);
        if (init_t.is_void()) {
            return emit_error(diag_at(dvs.line, dvs.col, "cfire/TYPE-MISMATCH", "cannot destructure a 'void' expression"));
        }
        std::vector<TypeId> elem_tids;
        std::string elem_type;
        if (init_t.is_valid() && !init_t.is_unknown() && !init_t.is_error() && !init_t.is_foreign()) {
            const auto& idesc = cf_.type_table.get(init_t);
            if (idesc.kind == TypeKind::Optional) {
                return emit_error(diag_at(dvs.line, dvs.col, "cfire/UNWRAPPED-OPTIONAL",
                    std::format("cannot destructure optional value of type '{}' without unwrapping with 'or'", cf_.type_table.to_string(init_t))));
            }
            if (idesc.kind == TypeKind::Fallible) {
                return emit_error(diag_at(dvs.line, dvs.col, "cfire/UNHANDLED-RESULT",
                    std::format("cannot destructure fallible value of type '{}' without unwrapping with 'try' or 'or'", cf_.type_table.to_string(init_t))));
            }
            if (idesc.kind == TypeKind::Tuple) {
                if (idesc.param_types.size() != dvs.bindings.size()) {
                    return emit_error(diag_at(dvs.line, dvs.col, "cfire/TYPE-MISMATCH",
                        std::format("tuple destructuring binds {} variables, but expression has type '{}' with {} elements",
                            dvs.bindings.size(), cf_.type_table.to_string(init_t), idesc.param_types.size())));
                }
                elem_tids = idesc.param_types;
            } else {
                return emit_error(diag_at(dvs.line, dvs.col, "cfire/TYPE-MISMATCH",
                    std::format("cannot destructure non-tuple value of type '{}'", cf_.type_table.to_string(init_t))));
            }
        }
        if (elem_tids.empty() && dvs.init) {
            const Expr* inner = dvs.init;
            if (const auto* tr = std::get_if<TryExpr>(&inner->node)) inner = tr->inner;
            else if (const auto* orex = std::get_if<OrExpr>(&inner->node)) inner = orex->inner;
            if (inner) {
                if (const auto* call = std::get_if<CallExpr>(&inner->node)) {
                    if (const auto* mem = std::get_if<MemberExpr>(&call->callee->node)) {
                        if (const auto* obj_id = std::get_if<IdentExpr>(&mem->object->node)) {
                            if (obj_id->name == "os" && mem->field == "pipe") elem_type = "File";
                            else if (obj_id->name == "net" && mem->field == "socketpair") elem_type = "TcpConn";
                            else if (obj_id->name == "websocket" && mem->field == "pair") elem_type = "websocket.Conn";
                        }
                    }
                }
            }
        }
        dvs.resolved_binding_types.clear();
        dvs.resolved_binding_types.reserve(dvs.bindings.size());
        for (std::size_t i = 0; i < dvs.bindings.size(); ++i) {
            const auto& [name, is_mut] = dvs.bindings[i];
            bind_scoped_var(name, is_mut, dvs.line, dvs.col);
            TypeId bt = i < elem_tids.size() ? elem_tids[i] : (!elem_type.empty() ? type_id_of(elem_type) : TypeId::Unknown());
            dvs.resolved_binding_types.push_back(bt.index);
            if (bt.is_valid() && !bt.is_unknown()) {
                var_type_ids_[name] = bt;
                var_types_[name] = cf_.type_table.to_string(bt);
            } else if (!elem_type.empty()) {
                var_types_[name] = elem_type;
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::get_root_variable_name(const ExprPtr& e) const -> std::string {
        if (!e) return "";
        if (const auto* id = std::get_if<IdentExpr>(&e->node)) return id->name;
        if (const auto* mem = std::get_if<MemberExpr>(&e->node)) return get_root_variable_name(mem->object);
        if (const auto* idx = std::get_if<IndexExpr>(&e->node)) return get_root_variable_name(idx->object);
        return "";
    }


    // (G1): inside a `scope.spawn` closure, writing through a captured outer pointer (`*p = v`,
    // `p.field = v` via auto-deref) races with every other task holding the same pointer. The one provably
    // disjoint form is allowed: a pointer created inside a `for` body as `&mut xs[i]` from that loop's own
    // index variable, so each task writes a different slot (examples/04-async-workers).
    CFIRE_SEMA_INLINE auto SemaFnChecker::check_spawn_pointer_write(const ExprPtr& target, int line, bool* reported) -> std::expected<void, std::string> {
        const Expr* e = target;
        bool through_deref = false;
        while (e) {
            if (const auto* un = std::get_if<UnaryExpr>(&e->node); un && un->op == "*") { through_deref = true; e = un->operand; continue; }
            if (const auto* m = std::get_if<MemberExpr>(&e->node)) { e = m->object; continue; }
            if (const auto* ix = std::get_if<IndexExpr>(&e->node)) { e = ix->object; continue; }
            break;
        }
        const auto* id = e ? std::get_if<IdentExpr>(&e->node) : nullptr;
        if (!id) return {};
        auto sit = var_scope_depth_.find(id->name);
        if (sit == var_scope_depth_.end() || sit->second > spawn_entry_scope_) return {};  // task-local
        std::string ty;
        if (auto tit = var_types_.find(id->name); tit != var_types_.end()) ty = tit->second;
        bool is_pointer = raw_or_smart_ptr_vars_.contains(id->name) || ptr_or_smart_vars_.contains(id->name) ||
                          ty.starts_with("*") || ty.starts_with("&mut") || ty.starts_with("shared[") || ty.starts_with("own[");
        if (!is_pointer || (!through_deref && !ty.starts_with("shared[") && !ty.starts_with("own[") &&
                            !raw_or_smart_ptr_vars_.contains(id->name) && !ptr_or_smart_vars_.contains(id->name))) {
            return {};
        }
        if (disjoint_slot_ptrs_.contains(id->name)) return {};
        if (reported) *reported = true;
        return emit_error(diag_at(line, 0, "cfire/SPAWN-SHARED-MUT", std::format("spawned task writes through captured pointer '{}', which other tasks can also reach (data race); protect the target with 'sync.Mutex[T]'/'sync.Atomic[T]', send results over a 'sync.Channel[T]', or give each task its own slot with 'slot := &mut xs[i]' inside the spawning loop", id->name)));
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_concurrency_safe_type(const std::string& ty) const -> bool {
        if (ty.starts_with("sync.Mutex") || ty.starts_with("cfire::sync::Mutex")) return true;
        if (ty.starts_with("sync.Atomic") || ty.starts_with("cfire::sync::Atomic")) return true;
        if (ty.starts_with("sync.Channel") || ty.starts_with("cfire::sync::Channel")) return true;
        if (ty.starts_with("sync.WaitGroup") || ty.starts_with("sync.RwLock")) return true;
        // shared[T] shares ownership, not access: its pointee is unsynchronized.
        return false;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_assign_stmt(const AssignStmt& as) -> std::expected<void, std::string> {
        if (as.value && as.target) {
            if (const auto* id = std::get_if<IdentExpr>(&as.target->node)) {
                if (id->name == "_" || fallible_vars_.contains(id->name)) {
                    unwrapped_exprs_.insert(as.value);
                }
            }
        }
        TypeId expected_rhs = (as.target && as.op == "=") ? infer_expr_type_id_sema(as.target) : TypeId::Unknown();
        if (auto r = check_expr(as.value, expected_rhs); !r) return r;
        const bool target_is_discard = as.target && std::holds_alternative<IdentExpr>(as.target->node) &&
                                       std::get<IdentExpr>(as.target->node).name == "_";
        if (!target_is_discard) {
            if (auto r = reject_void_value(as.value, "assignment", as.line, 1); !r) return r;
        }
        if (as.op == "<<=" || as.op == ">>=") {
            if (auto r = check_const_shift_count(as.target, as.value, as.line, 1); !r) return r;
        }
        if ((as.op == "/=" || as.op == "%=") && is_const_zero_expr(as.value)) {
            if (auto r = emit_error(diag_at(as.line, 0, "cfire/DIVIDE-BY-ZERO", std::format("division or modulo assignment by constant zero"))); !r) return r;
        }
        if (as.op != "=") {
            if (auto r = check_expr(as.target); !r) return r;
        }
        if (const auto* tid = as.target ? std::get_if<IdentExpr>(&as.target->node) : nullptr) {
            bool stays_constant = as.op == "=" ? is_constant_string_expr(as.value)
                                : (as.op == "+=" && const_string_vars_.contains(tid->name) && is_constant_string_expr(as.value));
            if (stays_constant) const_string_vars_.insert(tid->name);
            else const_string_vars_.erase(tid->name);
        }
        bool spawn_ptr_reported = false;
        if (in_spawn_closure_depth_ > 0 && as.target) {
            if (auto r = check_spawn_pointer_write(as.target, as.line, &spawn_ptr_reported); !r) return r;
        }
        if (in_escaping_closure_depth_ > 0 && as.target && !spawn_ptr_reported) {
            std::string root = get_root_variable_name(as.target);
            if (!root.empty() && root != "_" && !active_slot_captures_.contains(root)) {
                auto sit = var_scope_depth_.find(root);
                if (sit != var_scope_depth_.end() && sit->second <= escaping_closure_entry_scope_) {
                    std::string r_ty;
                    if (auto tit = var_types_.find(root); tit != var_types_.end()) r_ty = tit->second;
                    if (!is_concurrency_safe_type(r_ty)) {
                        return emit_error(diag_at(as.line, 0, "cfire/ESCAPING-CAPTURE-MUT", std::format("cannot mutate captured outer variable '{}' inside escaping closure; wrap shared mutable state in 'sync.Mutex[T]', 'sync.Atomic[T]', or communicate via 'sync.Channel[T]'", root)));
                    }
                }
            }
        }
        if (as.op == "=" && as.target && as.value) {
            if (const auto* tid_mv = std::get_if<IdentExpr>(&as.target->node); !tid_mv || tid_mv->name != "_") {
                std::string tdesc = (tid_mv && !tid_mv->name.empty()) ? std::format("'{}'", tid_mv->name) : std::string("assignment target");
                if (auto r = check_move_only_copy(as.value, tdesc, as.line, 1); !r) return r;
            }
        }
        if (auto* id = std::get_if<IdentExpr>(&as.target->node)) {
            if (id->name == "_") {
                if (as.op != "=") {
                    int err_line = as.target->line > 0 ? as.target->line : as.line;
                    int err_col = as.target->col > 0 ? as.target->col : 1;
                    if (auto r = emit_error(diag_at(err_line, err_col, "cfire/INVALID-ASSIGN-TARGET",
                        std::format("cannot use compound assignment '{}' with discard '_'", as.op))); !r) return r;
                }
                return {};
            }
            const bool is_local_target =
                param_names_.contains(id->name) ||
                local_defined_vars_.contains(id->name) ||
                mut_vars_.contains(id->name) ||
                imm_vars_.contains(id->name);
            if (is_local_target) {
                if (!id->resolution) id->resolution = resolve_ident(id->name);
            } else {
                if (auto res = resolve_ident(id->name); res && res->kind == SymbolKind::Global) {
                    id->resolution = *res;
                    for (const auto& gv : cf_.ast.global_vars) {
                        if (gv.name == id->name &&
                            cf_.normalize_pkg(gv.package_name) == cf_.normalize_pkg(res->package_name)) {
                            cf_.mark_global_used(gv.package_name, gv.name);
                            cf_.mark_package_import_used(path_, pkg_name_, gv.package_name);
                            check_cross_package_decl(gv.package_name, gv.is_pub, "global", gv.name,
                                gv.source_path, gv.line, as.line, 1);
                            if (!gv.is_mut) {
                                int err_line = as.target->line > 0 ? as.target->line : as.line;
                                int err_col = as.target->col > 0 ? as.target->col : 1;
                                if (auto r = emit_error(diag_at(err_line, err_col, "cfire/ASSIGN-IMMUTABLE",
                                    std::format("cannot assign to immutable global '{}'", id->name))); !r) return r;
                            }
                            break;
                        }
                    }
                } else {
                    int err_line = as.target->line > 0 ? as.target->line : as.line;
                    int err_col = as.target->col > 0 ? as.target->col : 1;
                    if (!is_known_identifier_sema(id->name)) {
                        if (as.op == "=") {
                            if (cf_.shadowed_default_qualifiers.contains(id->name)) {
                                std::string active_alias = lookup_or_empty(cf_.shadowed_default_qualifiers, id->name);
                                if (auto r = emit_error(diag_at(err_line, err_col, "cfire/UNDECLARED-IDENT",
                                    std::format("module '{}' is imported as '{}'; use '{}.<member>'", id->name, active_alias, active_alias))); !r) return r;
                            } else if (cf_.cpp_fn_params.contains(id->name)) {
                                std::string cpp_q = cf_.cpp_qualifiers.empty() ? "cpp" : *cf_.cpp_qualifiers.begin();
                                if (auto r = emit_error(diag_at(err_line, err_col, "cfire/UNDECLARED-IDENT",
                                    std::format("undeclared identifier '{}'; did you mean '{}.{}'?", id->name, cpp_q, id->name))); !r) return r;
                            } else {
                                if (auto r = emit_error(diag_at(err_line, err_col, "cfire/UNDECLARED-IDENT",
                                    std::format("undeclared identifier '{}'", id->name))); !r) return r;
                            }
                        }
                        return {};
                    }
                    if (auto r = emit_error(diag_at(err_line, err_col, "cfire/INVALID-ASSIGN-TARGET",
                        std::format("cannot assign to '{}'; expected a mutable variable, field, index, or dereference", id->name))); !r) return r;
                    return {};
                }
            }
            if (as.op == "=") {
                (void)mark_binding_written(id->name);
            }
            if (byte_slice_vars_.contains(id->name) && as.value) {
                if (const auto* arr_lit = std::get_if<ArrayLitExpr>(&as.value->node)) {
                    for (const auto& el : arr_lit->elements) {
                        if (is_non_byte_int_or_u8_expr(el)) {
                            if (auto r = emit_error(diag_at(el->line, el->col, "cfire/TYPE-MISMATCH", std::format("a '[]byte' literal element must be 0..=255 or a 'byte'; convert wider integers with 'byte(...)'"))); !r) return r;
                        }
                    }
                }
            }
            if (imm_vars_.contains(id->name)) {
                if (auto r = emit_error(diag_at(as.line, 1, "cfire/ASSIGN-IMMUTABLE", std::format("cannot assign to immutable variable '{}'", id->name))); !r) return r;
            }
            if (auto r = check_not_iterated_collection(id->name, as.line, 1); !r) return r;
            moved_at_line_.erase(id->name);
            if (as.op == "=") {
                invalidate_loans_for_owner(
                    id->name,
                    std::format("underlying owner '{}' was reassigned at line {}", id->name, as.line),
                    as.line);
                const bool target_is_view_or_ptr =
                    borrow_origin_.contains(id->name) ||
                    extra_borrow_origins_.contains(id->name) ||
                    raw_or_smart_ptr_vars_.contains(id->name);
                if (target_is_view_or_ptr) {
                    if (auto r = check_view_of_temporary(as.value, std::format("'{}'", id->name), as.line, 1); !r) return r;
                    std::optional<std::string> src = extract_borrow_source(as.value);
                    if (!src) {
                        if (auto owners = extract_borrow_sources(as.value); !owners.empty()) src = owners.front();
                    }
                    record_borrow_origins(id->name, as.value);
                    if (src) {
                        auto d_target = var_scope_depth_.find(id->name);
                        auto d_src = var_scope_depth_.find(*src);
                        if (d_target != var_scope_depth_.end() && d_src != var_scope_depth_.end()) {
                            if (d_src->second > d_target->second) {
                                if (auto r = emit_error(diag_at(as.line, 0, "cfire/DANGLING-POINTER", std::format("pointer/view '{}' cannot borrow '{}' from an inner scope", id->name, *src))); !r) return r;
                            }
                        }
                        borrow_origin_[id->name] = *src;
                        invalidated_loans_.erase(id->name);
                    } else {
                        borrow_origin_.erase(id->name);
                        invalidated_loans_.erase(id->name);
                    }
                } else {
                    borrow_origin_.erase(id->name);
                    extra_borrow_origins_.erase(id->name);
                    invalidated_loans_.erase(id->name);
                }
                if (is_ptr_or_smart_init(as.value)) {
                    ptr_or_smart_vars_.insert(id->name);
                }
                if (auto ns = infer_expr_null_state(as.value)) {
                    ptr_null_state_[id->name] = *ns;
                } else if (ptr_null_state_.contains(id->name)) {
                    ptr_null_state_[id->name] = NullState::NonNull;
                }
            }
        } else {
            if (const auto* idx = std::get_if<IndexExpr>(&as.target->node)) {
                if (is_byte_slice_expr(idx->object) && is_non_byte_int_or_u8_expr(as.value)) {
                    if (auto r = emit_error(diag_at(as.line, 0, "cfire/TYPE-MISMATCH", std::format("cannot assign integer/u8 value to '[]byte' element without explicit 'byte(...)' conversion"))); !r) return r;
                }
                if (idx->object) {
                    TypeId obj_t = unwrap_receiver_type(infer_expr_type_id_sema(idx->object), /*unwrap_opt=*/false);
                    if (obj_t == TypeId::Str()) {
                        if (as.op != "=") {
                            return emit_error(diag_at(as.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("compound assignment '{}' cannot be used on 'str' character index", as.op)));
                        }
                        if (as.value) {
                            TypeId rhs_t = infer_expr_type_id_sema(as.value);
                            if (rhs_t.is_valid() && !rhs_t.is_unknown() && !rhs_t.is_error() && !rhs_t.is_foreign() &&
                                rhs_t != TypeId::Char() && !rhs_t.is_never()) {
                                return emit_error(diag_at(as.value->line > 0 ? as.value->line : as.line, as.value->col, "cfire/TYPE-MISMATCH",
                                    std::format("assigning to a 'str' character index requires 'char', got '{}'", cf_.type_table.to_string(rhs_t))));
                            }
                        }
                    }
                }
            }
            if (as.op == "=") {
                if (auto r = check_expr(as.target); !r) return r;
            }
            if (as.target) {
                if (auto r = check_mutable_place(as.target, "cfire/ASSIGN-IMMUTABLE", "assign to", as.line, 1); !r) return r;
            }
        }
        // Type & operator compatibility check for assignment and compound assignments.
        if (as.target && as.value) {
            TypeId dest_t = infer_expr_type_id_sema(as.target);
            if (as.target->resolved_type_id == 0 && dest_t.is_valid() && !dest_t.is_unknown()) {
                as.target->resolved_type_id = dest_t.index;
            }
            TypeId src_t = infer_expr_type_id_sema(as.value);
            if (as.op != "=") {
                if (!dest_t.is_unknown() && !dest_t.is_error() && !dest_t.is_foreign() &&
                    !src_t.is_unknown() && !src_t.is_error() && !src_t.is_foreign()) {
                    if (cf_.type_table.is_optional(dest_t) || cf_.type_table.is_optional(src_t)) {
                        return emit_error(diag_at(as.line, 1, "cfire/UNWRAPPED-OPTIONAL",
                            std::format("compound assignment '{}' cannot operate on optional values; unwrap with 'or' first", as.op)));
                    }
                    if (cf_.type_table.is_fallible(src_t)) {
                        return emit_error(diag_at(as.line, 1, "cfire/UNHANDLED-RESULT",
                            std::format("compound assignment '{}' cannot use unhandled fallible value '{}'", as.op, cf_.type_table.to_string(src_t))));
                    }
                    const TypeId str_view = type_id_of("&str");
                    const bool dest_str = dest_t == TypeId::Str();
                    const bool src_str = src_t == TypeId::Str() || (str_view.is_valid() && src_t == str_view);
                    if (as.op == "+=") {
                        if (dest_str) {
                            if (!src_str) {
                                return emit_error(diag_at(as.line, 1, "cfire/TYPE-MISMATCH",
                                    std::format("cannot append '{}' to 'str' with '+='", cf_.type_table.to_string(src_t))));
                            }
                        } else if (!cf_.type_table.is_numeric_or_constrained(dest_t) ||
                                   !cf_.type_table.is_numeric_or_constrained(src_t)) {
                            return emit_error(diag_at(as.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("compound assignment '+=' cannot be applied to '{}' and '{}'",
                                    cf_.type_table.to_string(dest_t), cf_.type_table.to_string(src_t))));
                        }
                    } else if (as.op == "-=" || as.op == "*=" || as.op == "/=") {
                        if (!cf_.type_table.is_numeric_or_constrained(dest_t) ||
                            !cf_.type_table.is_numeric_or_constrained(src_t)) {
                            return emit_error(diag_at(as.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("compound assignment '{}' cannot be applied to '{}' and '{}'",
                                    as.op, cf_.type_table.to_string(dest_t), cf_.type_table.to_string(src_t))));
                        }
                    } else if (as.op == "%=" || as.op == "&=" || as.op == "|=" ||
                               as.op == "^=" || as.op == "<<=" || as.op == ">>=") {
                        const bool float_mod_assign = (as.op == "%=") &&
                            cf_.type_table.is_float(dest_t) &&
                            (cf_.type_table.is_float(src_t) || is_numeric_literal_expr(as.value));
                        const bool enum_flags = (as.op == "|=" || as.op == "&=") &&
                            cf_.type_table.get(dest_t).kind == TypeKind::NominalEnum &&
                            (dest_t == src_t || cf_.type_table.is_integer(src_t));
                        if (!float_mod_assign && !enum_flags &&
                            (!cf_.type_table.is_integer_or_constrained(dest_t) ||
                             !cf_.type_table.is_integer_or_constrained(src_t))) {
                            return emit_error(diag_at(as.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("compound assignment '{}' requires integer operands, got '{}' and '{}'",
                                    as.op, cf_.type_table.to_string(dest_t), cf_.type_table.to_string(src_t))));
                        }
                    }
                }
                if (as.op != "<<=" && as.op != ">>=" && cf_.type_table.is_integer(dest_t) && !const_int_value(as.value)) {
                    if (!cf_.type_table.is_type_param(dest_t) && !cf_.type_table.is_type_param(src_t)) {
                        const auto [db, ds] = cf_.type_table.int_shape(dest_t);
                        const auto [sb, ss] = cf_.type_table.int_shape(src_t);
                        if (db > 0 && sb > 0 && ds != ss && !cf_.type_table.int_widens(dest_t, src_t) && !cf_.type_table.int_widens(src_t, dest_t)) {
                            return emit_error(diag_at(as.line, 1, "cfire/MIXED-SIGN-ARITH",
                                std::format("mixed signed/unsigned compound assignment '{}' between '{}' and '{}' can wrap silently; convert explicitly with '{}(...)'",
                                    as.op, cf_.type_table.to_string(dest_t), cf_.type_table.to_string(src_t), cf_.type_table.to_string(dest_t))));
                        }
                    }
                    bool handled = false;
                    if (auto r = check_value_for(dest_t, as.value, handled); !r) return r;
                }
            } else {
                if (auto r = check_type_compatible(dest_t, src_t, as.value, "assignment target", as.line, 1); !r) return r;
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_destructure_assign_stmt(const DestructureAssignStmt& das) -> std::expected<void, std::string> {
        if (auto r = check_expr(das.value); !r) return r;
        for (const auto& targ : das.targets) {
            if (!targ || (!std::holds_alternative<IdentExpr>(targ->node) &&
                          !std::holds_alternative<MemberExpr>(targ->node) &&
                          !std::holds_alternative<IndexExpr>(targ->node))) {
                return emit_error(diag_at(das.line, 1, "cfire/INVALID-ASSIGN-TARGET",
                    "invalid destructuring assignment target; expected a variable, field, or index expression"));
            }
            if (const auto* id = std::get_if<IdentExpr>(&targ->node)) {
                if (id->name == "_") continue;
                if (auto r = check_expr(targ); !r) return r;
                const bool is_local_target =
                    param_names_.contains(id->name) ||
                    local_defined_vars_.contains(id->name) ||
                    mut_vars_.contains(id->name) ||
                    imm_vars_.contains(id->name);
                if (!is_local_target) {
                    if (id->resolution && id->resolution->kind == SymbolKind::Global) {
                        for (const auto& gv : cf_.ast.global_vars) {
                            if (gv.name == id->name &&
                                cf_.normalize_pkg(gv.package_name) == cf_.normalize_pkg(id->resolution->package_name)) {
                                if (!gv.is_mut) {
                                    int err_line = targ->line > 0 ? targ->line : das.line;
                                    int err_col = targ->col > 0 ? targ->col : 1;
                                    if (auto r = emit_error(diag_at(err_line, err_col, "cfire/ASSIGN-IMMUTABLE",
                                        std::format("cannot assign to immutable global '{}'", id->name))); !r) return r;
                                }
                                break;
                            }
                        }
                    } else if (is_known_identifier_sema(id->name)) {
                        int err_line = targ->line > 0 ? targ->line : das.line;
                        int err_col = targ->col > 0 ? targ->col : 1;
                        if (auto r = emit_error(diag_at(err_line, err_col, "cfire/INVALID-ASSIGN-TARGET",
                            std::format("cannot assign to '{}'; expected a mutable variable, field, index, or dereference", id->name))); !r) return r;
                    }
                }
                if (das.op == "=") {
                    (void)mark_binding_written(id->name);
                }
                if (imm_vars_.contains(id->name)) {
                    if (auto r = emit_error(diag_at(das.line, 1, "cfire/ASSIGN-IMMUTABLE", std::format("cannot assign to immutable variable '{}'", id->name))); !r) return r;
                }
                moved_at_line_.erase(id->name);
            } else {
                if (auto r = check_expr(targ); !r) return r;
                if (auto r = check_mutable_place(targ, "cfire/ASSIGN-IMMUTABLE", "assign to", das.line, 1); !r) return r;
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_defer_stmt(const DeferStmt& df) -> std::expected<void, std::string> {
        if (df.call) {
            if (!std::holds_alternative<CallExpr>(df.call->node) &&
                !std::holds_alternative<TryExpr>(df.call->node) &&
                !std::holds_alternative<OrExpr>(df.call->node)) {
                return emit_error(diag_at(df.line, 1, "cfire/INVALID-DEFER",
                    "'defer' requires a function or method call, or a '{ ... }' block"));
            }
            unwrapped_exprs_.insert(df.call);
            return check_expr(df.call);
        }
        ++in_defer_depth_;
        int saved_loop_depth = loop_depth_;
        loop_depth_ = 0;
        auto defer_guard = cfire::scope_exit([this, saved_loop_depth] {
            --in_defer_depth_;
            loop_depth_ = saved_loop_depth;
        });
        ScopeGuard sg(*this);
        return check_block_stmts(df.body);
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_return_stmt(const ReturnStmt& rt) -> std::expected<void, std::string> {
        if (in_defer_depth_ > 0) {
            if (auto r = emit_error(diag_at(rt.line, 0, "cfire/RETURN-IN-DEFER", std::format("cannot use 'return' inside a 'defer {{ ... }}' block"))); !r) return r;
        }
        if (rt.value) {
            auto mark_escaping_closures = [](const auto& self, Expr* e) -> void {
                if (!e) return;
                if (auto* cl = std::get_if<ClosureExpr>(&e->node)) {
                    cl->is_escaping = true;
                } else if (auto* tup = std::get_if<TupleExpr>(&e->node)) {
                    for (Expr* el : tup->elements) self(self, el);
                } else if (auto* arr = std::get_if<ArrayLitExpr>(&e->node)) {
                    for (Expr* el : arr->elements) self(self, el);
                } else if (auto* st = std::get_if<StructLitExpr>(&e->node)) {
                    for (const auto& fld : st->fields) self(self, fld.value);
                }
            };
            mark_escaping_closures(mark_escaping_closures, rt.value);
        }
        if (rt.value && (fn_is_fallible_ || in_closure_depth_ > 0)) {
            unwrapped_exprs_.insert(rt.value);
        }
        TypeId expected_ret = TypeId::Unknown();
        if (fn_ret_tid_.is_valid() && !fn_ret_tid_.is_void() && !fn_ret_tid_.is_unknown() && in_closure_depth_ == 0) {
            expected_ret = fn_ret_tid_;
            if (fn_is_fallible_ && cf_.type_table.is_fallible(expected_ret)) {
                expected_ret = cf_.type_table.unwrap_fallible(expected_ret);
            }
        } else if (in_closure_depth_ > 0 && !closure_expected_ret_stack_.empty() &&
                   closure_expected_ret_stack_.back().second == in_closure_depth_) {
            TypeId cl_exp = closure_expected_ret_stack_.back().first;
            if (cl_exp.is_valid() && !cl_exp.is_void() && !cl_exp.is_unknown()) {
                expected_ret = cf_.type_table.is_fallible(cl_exp) ? cf_.type_table.unwrap_fallible(cl_exp) : cl_exp;
            }
        }
        if (auto r = check_expr(rt.value, expected_ret); !r) return r;
        const bool returning_error = rt.value && type_name_of(rt.value) == "Error";
        if (rt.value && !returning_error && !closure_ret_stack_.empty() && closure_ret_stack_.back().second == in_closure_depth_) {
            TypeId t = infer_expr_type_id_sema(rt.value);
            if (t.is_void()) {
                closure_ret_types_.try_emplace(closure_ret_stack_.back().first, "void");
            } else if (t.is_valid() && !t.is_unknown()) {
                closure_ret_types_.try_emplace(closure_ret_stack_.back().first, cf_.type_table.to_string(t));
            }
        }
        if (rt.value) {
            bool returns_borrow_or_ptr = false;
            if (fn_ret_tid_.is_valid() && !fn_ret_tid_.is_unknown() && in_closure_depth_ == 0) {
                TypeId want_t = fn_is_fallible_ ? cf_.type_table.unwrap_fallible(fn_ret_tid_) : fn_ret_tid_;
                const TypeDesc& wd = cf_.type_table.get(want_t);
                returns_borrow_or_ptr = (wd.kind == TypeKind::Borrow || wd.kind == TypeKind::MutBorrow ||
                                         wd.kind == TypeKind::RawPtr || wd.kind == TypeKind::MutPtr ||
                                         wd.kind == TypeKind::SeqView || want_t.is_foreign());
            }
            if (returns_borrow_or_ptr || !fn_ret_tid_.is_valid() || fn_ret_tid_.is_unknown()) {
                bool is_direct = false;
                if (auto r = check_view_of_temporary(rt.value, "returned value", rt.line, 1); !r) return r;
                if (!extract_borrow_source(rt.value)) {
                    // a call returning a view of a local (e.g. `return head(local)`) dangles too.
                    for (const auto& owner : extract_borrow_sources(rt.value)) {
                        if (local_defined_vars_.contains(owner) || move_params_.contains(owner)) {
                            if (auto r = emit_error(diag_at(rt.line, 0, "cfire/DANGLING-RETURN", std::format("cannot return pointer/view borrowing local variable '{}'", owner))); !r) return r;
                            break;
                        }
                    }
                }
                if (auto src = extract_borrow_source(rt.value, &is_direct)) {
                    if (local_defined_vars_.contains(*src) || move_params_.contains(*src)) {
                        if (auto r = emit_error(diag_at(rt.line, 0, "cfire/DANGLING-RETURN", std::format("cannot return pointer/view borrowing local variable '{}'", *src))); !r) return r;
                    }
                }
            }
        }
        if (returning_error && in_closure_depth_ == 0) {
            if (!fn_is_fallible_ && fn_name_ != "main" && !fn_name_.starts_with("__cfire_test_")) {
                return emit_error(diag_at(rt.line, 0, "cfire/TYPE-MISMATCH", std::format("cannot return 'Error' from non-fallible function '{}'", fn_name_)));
            }
            return {};
        }
        // Type compatibility check for return statement
        if (rt.value && fn_ret_tid_.is_valid() && !fn_ret_tid_.is_void() && !fn_ret_tid_.is_unknown() && in_closure_depth_ == 0) {
            TypeId ret_t = fn_ret_tid_;
            TypeId want_t = fn_is_fallible_ ? cf_.type_table.unwrap_fallible(ret_t) : ret_t;
            TypeId val_t = infer_expr_type_id_sema(rt.value);
            if (want_t.is_void() && !val_t.is_unknown() && !val_t.is_void() && !val_t.is_never() && !val_t.is_error()) {
                if (!fn_is_fallible_ || (type_name_of(rt.value) != "Error" && !cf_.type_table.is_fallible(val_t))) {
                    return emit_error(diag_at(rt.line, 0, "cfire/TYPE-MISMATCH",
                        std::format("return type mismatch: function '{}' returns '{}', got '{}'", fn_name_, cf_.type_table.to_string(ret_t), cf_.type_table.to_string(val_t))));
                }
            }
            if (auto r = check_type_compatible(want_t, val_t, rt.value, std::format("return value of function '{}'", fn_name_), rt.line, rt.value->col); !r) {
                return r;
            }
        } else if (rt.value && in_closure_depth_ > 0 && !closure_ret_stack_.empty() &&
                   closure_ret_stack_.back().second == in_closure_depth_ &&
                   closure_ret_stack_.back().first->return_type.has_value() &&
                   !closure_expected_ret_stack_.empty() &&
                   closure_expected_ret_stack_.back().second == in_closure_depth_) {
            TypeId cl_ret = closure_expected_ret_stack_.back().first;
            if (cl_ret.is_valid() && !cl_ret.is_unknown()) {
                const bool cl_fallible = cf_.type_table.is_fallible(cl_ret);
                TypeId want_t = cl_fallible ? cf_.type_table.unwrap_fallible(cl_ret) : cl_ret;
                TypeId val_t = infer_expr_type_id_sema(rt.value);
                if (want_t.is_void() && !val_t.is_unknown() && !val_t.is_void() && !val_t.is_never() && !val_t.is_error()) {
                    if (!cl_fallible || (!returning_error && !cf_.type_table.is_fallible(val_t))) {
                        return emit_error(diag_at(rt.line, 0, "cfire/TYPE-MISMATCH",
                            std::format("return type mismatch: closure returns '{}', got '{}'",
                                cf_.type_table.to_string(cl_ret), cf_.type_table.to_string(val_t))));
                    }
                }
                if (!(cl_fallible && returning_error)) {
                    TypeId cmp_want = (cl_fallible && cf_.type_table.is_fallible(val_t)) ? cl_ret : want_t;
                    if (auto r = check_type_compatible(cmp_want, val_t, rt.value, "return value of closure", rt.line, rt.value->col); !r) {
                        return r;
                    }
                }
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_if_stmt(const IfStmt& ifs) -> std::expected<void, std::string> {
        std::string unwrap_elem_ty;
        TypeId unwrap_elem_tid = TypeId::Unknown();
        if (ifs.unwrap_init) {
            unwrapped_exprs_.insert(ifs.unwrap_init);
            if (auto r = check_expr(ifs.unwrap_init); !r) return r;
            TypeId init_tid = infer_expr_type_id_sema(ifs.unwrap_init);
            if (init_tid.is_valid() && !init_tid.is_unknown() && !init_tid.is_error() && !init_tid.is_foreign()) {
                const auto& d = cf_.type_table.get(init_tid);
                if (d.kind == TypeKind::Optional) {
                    unwrap_elem_tid = d.elem_type;
                } else if (d.kind == TypeKind::Fallible) {
                    unwrap_elem_tid = d.elem_type;
                } else {
                    if (auto r = emit_error(diag_at(ifs.unwrap_init->line, ifs.unwrap_init->col, "cfire/TYPE-MISMATCH",
                        std::format("conditional unwrap 'if {} :=' requires an optional value, got '{}'",
                            ifs.unwrap_var, cf_.type_table.to_string(init_tid)))); !r) return r;
                }
            }
            if (unwrap_elem_tid.is_valid() && !unwrap_elem_tid.is_unknown()) {
                unwrap_elem_ty = cf_.type_table.to_string(unwrap_elem_tid);
                ifs.resolved_unwrap_type_id = unwrap_elem_tid.index;
            } else {
                unwrap_elem_ty = "auto";
            }
        }
        bool unwrap_read_in_cond = false;
        if (ifs.cond) {
            ScopeGuard sg_cond(*this, /*unused_check=*/false);
            if (ifs.unwrap_init && !ifs.unwrap_var.empty()) {
                bind_scoped_var(ifs.unwrap_var, ifs.unwrap_mut, ifs.line, 1);
                var_types_[ifs.unwrap_var] = unwrap_elem_ty;
                if (unwrap_elem_tid.is_valid()) var_type_ids_[ifs.unwrap_var] = unwrap_elem_tid;
            }
            if (auto r = check_expr(ifs.cond); !r) return r;
            if (!ifs.unwrap_init) {
                const std::size_t eb = errors_.size();
                if (auto r = reject_void_value(ifs.cond, "'if' condition", ifs.line, 1); !r) return r;
                if (errors_.size() == eb) {
                    if (auto r = check_bool_condition(ifs.cond, "'if' condition"); !r) return r;
                }
            }
            if (ifs.unwrap_init && !ifs.unwrap_var.empty()) {
                for (auto it = active_bindings_.rbegin(); it != active_bindings_.rend(); ++it) {
                    if (it->scope_depth == scope_depth_ && it->name == ifs.unwrap_var) {
                        unwrap_read_in_cond = it->read;
                        break;
                    }
                }
            }
        }
        auto initial_moves = moved_at_line_;
        auto initial_loans = invalidated_loans_;
        auto initial_null = ptr_null_state_;
        auto nc = ifs.cond ? extract_null_check(ifs.cond) : std::nullopt;

        if (nc) {
            ptr_null_state_[nc->first] = nc->second ? NullState::NonNull : NullState::Null;
        }
        {
            ScopeGuard sg(*this);
            if (ifs.unwrap_init && !ifs.unwrap_var.empty()) {
                bind_scoped_var(ifs.unwrap_var, ifs.unwrap_mut, ifs.line, 1);
                if (unwrap_read_in_cond) {
                    mark_binding_read(ifs.unwrap_var);
                }
                var_types_[ifs.unwrap_var] = unwrap_elem_ty;
                if (unwrap_elem_tid.is_valid()) var_type_ids_[ifs.unwrap_var] = unwrap_elem_tid;
            }
            if (auto r = check_block_stmts(ifs.then_body); !r) return r;
        }
        auto then_moves = moved_at_line_;
        auto then_loans = invalidated_loans_;
        auto then_null = ptr_null_state_;

        moved_at_line_ = initial_moves;
        invalidated_loans_ = initial_loans;
        ptr_null_state_ = initial_null;
        if (nc) {
            ptr_null_state_[nc->first] = nc->second ? NullState::Null : NullState::NonNull;
        }
        {
            ScopeGuard sg(*this);
            if (auto r = check_block_stmts(ifs.else_body); !r) return r;
        }
        auto else_moves = moved_at_line_;
        auto else_loans = invalidated_loans_;
        auto else_null = ptr_null_state_;

        bool then_div = block_diverges(ifs.then_body);
        bool else_div = !ifs.else_body.empty() && block_diverges(ifs.else_body);

        if (ifs.else_body.empty()) {
            moved_at_line_ = initial_moves;
            if (then_div) {
                invalidated_loans_ = else_loans;
                ptr_null_state_ = else_null;
            } else {
                invalidated_loans_ = then_loans;
                for (const auto& [k, v] : initial_loans) {
                    invalidated_loans_.try_emplace(k, v);
                }
                std::unordered_map<std::string, NullState> merged_null = initial_null;
                for (const auto& [var, st] : then_null) {
                    if (nc && var == nc->first) {
                        continue;
                    }
                    auto it = initial_null.find(var);
                    if (it == initial_null.end() || it->second == st) {
                        merged_null[var] = st;
                    } else {
                        merged_null[var] = NullState::MaybeNull;
                    }
                }
                ptr_null_state_ = std::move(merged_null);
            }
        } else {
            if (then_div) {
                moved_at_line_ = else_moves;
                invalidated_loans_ = else_loans;
                ptr_null_state_ = else_null;
            } else if (else_div) {
                moved_at_line_ = then_moves;
                invalidated_loans_ = then_loans;
                ptr_null_state_ = then_null;
            } else {
                std::unordered_map<std::string, int> post_moves = initial_moves;
                for (const auto& [var, line] : then_moves) {
                    if (else_moves.contains(var)) {
                        post_moves[var] = std::max(line, else_moves[var]);
                    }
                }
                moved_at_line_ = std::move(post_moves);

                std::unordered_map<std::string, InvalidatedLoan> post_loans = then_loans;
                for (const auto& [var, loan] : else_loans) {
                    post_loans.try_emplace(var, loan);
                }
                invalidated_loans_ = std::move(post_loans);

                std::unordered_map<std::string, NullState> merged_null = initial_null;
                for (const auto& [var, st_then] : then_null) {
                    auto it_else = else_null.find(var);
                    if (it_else != else_null.end() && it_else->second == st_then) {
                        merged_null[var] = st_then;
                    } else {
                        merged_null[var] = NullState::MaybeNull;
                    }
                }
                ptr_null_state_ = std::move(merged_null);
            }
        }
        return {};
    }


    // conditions and logical operands must be `bool`; no implicit truthiness for numbers, strings,
    // optionals or pointers. Only reported when the type is known, so inference gaps never produce errors.
    CFIRE_SEMA_INLINE auto SemaFnChecker::check_bool_condition(const ExprPtr& e, std::string_view what) -> std::expected<void, std::string> {
        if (!e) return {};
        TypeId t = infer_expr_type_id_sema(e);
        if (t == TypeId::Bool() || t.is_never() || t.is_error() || t.is_foreign() ||
            cf_.type_table.contains_foreign(t) || cf_.type_table.contains_error(t)) {
            return {};
        }
        std::string fix;
        if (t.is_unknown()) {
            if (!expr_returns_optional_sema(e)) return {};
            fix = "compare explicitly: 'x != none'";
        } else {
            const auto& d = cf_.type_table.get(t);
            if (cf_.type_table.is_integer_or_constrained(t) || cf_.type_table.is_float(t) || cf_.type_table.is_numeric_or_constrained(t)) {
                fix = "compare explicitly: 'x != 0'";
            } else if (t == TypeId::Str() || (d.kind == TypeKind::Borrow && d.elem_type == TypeId::Str())) {
                fix = "compare explicitly: 's.length() > 0'";
            } else if (d.kind == TypeKind::RawPtr || d.kind == TypeKind::MutPtr || d.kind == TypeKind::Optional) {
                fix = "compare explicitly: 'p != none'";
            } else if (d.kind == TypeKind::Slice || d.kind == TypeKind::Array || d.kind == TypeKind::Map) {
                fix = "compare explicitly: 'xs.length() > 0'";
            } else {
                fix = "use a boolean expression";
            }
        }
        std::string tname = type_name_of(e);
        return emit_error(diag_at(e->line, e->col, "cfire/NON-BOOL-CONDITION",
            std::format("{} must be 'bool', got '{}'; {}", what, tname.empty() ? "optional" : tname, fix)));
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_for_stmt(const ForStmt& fs) -> std::expected<void, std::string> {
        if (fs.is_unwrap) {
            if (fs.iter_expr) unwrapped_exprs_.insert(fs.iter_expr);
            if (auto r = check_expr(fs.iter_expr); !r) return r;
            TypeId init_t = infer_expr_type_id_sema(fs.iter_expr);
            TypeId elem_tid = TypeId::Unknown();
            if (init_t.is_valid() && !init_t.is_unknown() && !init_t.is_error() && !init_t.is_foreign()) {
                const auto& d = cf_.type_table.get(init_t);
                if (d.kind == TypeKind::Optional || d.kind == TypeKind::Fallible) {
                    elem_tid = d.elem_type;
                } else if (d.kind == TypeKind::GenericInst &&
                           (d.base_name == "sync.Channel" || d.base_name == "Channel") &&
                           !d.type_args.empty()) {
                    elem_tid = d.type_args[0];
                } else {
                    if (auto r = emit_error(diag_at(fs.iter_expr->line, fs.iter_expr->col, "cfire/TYPE-MISMATCH",
                        std::format("unwrap loop 'for {} :=' requires an optional value or channel, got '{}'",
                            fs.item_var, cf_.type_table.to_string(init_t)))); !r) return r;
                }
            }
            ++loop_depth_;
            auto loop_guard = cfire::scope_exit([this] { --loop_depth_; });
            ScopeGuard sg(*this);
            bind_scoped_var(fs.item_var, fs.unwrap_mut, fs.line, 1);
            if (elem_tid.is_valid() && !elem_tid.is_unknown()) {
                fs.resolved_unwrap_type_id = elem_tid.index;
                var_type_ids_[fs.item_var] = elem_tid;
                var_types_[fs.item_var] = cf_.type_table.to_string(elem_tid);
            } else {
                var_types_[fs.item_var] = "auto";
            }
            return check_block_stmts(fs.body);
        }
        if (fs.item_var.empty()) {
            ++in_invalid_unwrap_context_;
            auto guard = cfire::scope_exit([this] { --in_invalid_unwrap_context_; });
            if (auto r = check_expr(fs.iter_expr); !r) return r;
            if (auto r = check_bool_condition(fs.iter_expr, "'for' condition"); !r) return r;
        } else {
            if (auto r = check_expr(fs.iter_expr); !r) return r;
            if (fs.range_end) {
                if (auto r = check_expr(fs.range_end); !r) return r;
            }
        }
        auto pre_loop_moves = moved_at_line_;
        auto pre_loop_loans = invalidated_loans_;
        std::string locked_col;
        if (!fs.item_var.empty() && !fs.range_end) {
            if (auto pi = extract_path_info(fs.iter_expr); pi && pi->path == pi->root) {
                if (!active_loop_collections_.contains(pi->root)) {
                    locked_col = pi->root;
                    active_loop_collections_.insert(locked_col);
                }
            }
        }
        auto unlock_guard = cfire::scope_exit([this, &locked_col] {
            if (!locked_col.empty()) active_loop_collections_.erase(locked_col);
        });
        std::string loop_index = fs.range_end ? fs.item_var : fs.index_var;
        if (!loop_index.empty()) ++active_loop_index_vars_[loop_index];
        auto index_guard = cfire::scope_exit([this, loop_index] {
            if (!loop_index.empty() && --active_loop_index_vars_[loop_index] <= 0) active_loop_index_vars_.erase(loop_index);
        });
        {
            ++loop_depth_;
            auto loop_guard = cfire::scope_exit([this] { --loop_depth_; });
            ScopeGuard sg(*this);
            if (fs.range_end) {
                bind_scoped_var(fs.item_var, false, fs.line, 1);
                TypeId a = infer_expr_type_id_sema(fs.iter_expr);
                TypeId b = infer_expr_type_id_sema(fs.range_end);
                auto validate_bound = [&](const ExprPtr& bound_e, TypeId bt, std::string_view side) -> std::expected<bool, std::string> {
                    if (!bound_e || bt.is_unknown() || bt.is_error() || bt.is_foreign() || bt.is_never()) return true;
                    if (cf_.type_table.is_optional(bt)) {
                        TypeId inner = cf_.type_table.unwrap_optional(bt);
                        if (cf_.type_table.is_integer_or_constrained(inner)) {
                            if (auto r = emit_error(diag_at(bound_e->line, bound_e->col, "cfire/UNWRAPPED-OPTIONAL",
                                std::format("range {} bound has optional type '{}' and must be unwrapped before looping; use 'or' (e.g. 'val or 0')",
                                    side, cf_.type_table.to_string(bt)))); !r) return std::unexpected(r.error());
                            return false;
                        }
                    }
                    if (cf_.type_table.is_fallible(bt)) {
                        if (auto r = emit_error(diag_at(bound_e->line, bound_e->col, "cfire/UNHANDLED-RESULT",
                            std::format("range {} bound has fallible type '{}' and must be handled with 'try' or 'or'",
                                side, cf_.type_table.to_string(bt)))); !r) return std::unexpected(r.error());
                        return false;
                    }
                    if (!cf_.type_table.is_integer_or_constrained(bt)) {
                        if (auto r = emit_error(diag_at(bound_e->line, bound_e->col, "cfire/TYPE-MISMATCH",
                            std::format("range {} bound must be an integer type, got '{}'",
                                side, cf_.type_table.to_string(bt)))); !r) return std::unexpected(r.error());
                        return false;
                    }
                    return true;
                };
                auto a_ok = validate_bound(fs.iter_expr, a, "start");
                if (!a_ok) return std::unexpected(a_ok.error());
                auto b_ok = validate_bound(fs.range_end, b, "end");
                if (!b_ok) return std::unexpected(b_ok.error());

                TypeId idx_tid = TypeId::Int64();
                const bool lit_start = is_numeric_literal_expr(fs.iter_expr);
                const bool lit_end = is_numeric_literal_expr(fs.range_end);
                if (*a_ok && *b_ok) {
                    if (lit_start != lit_end) {
                        const ExprPtr& typed = lit_start ? fs.range_end : fs.iter_expr;
                        const ExprPtr& lit = lit_start ? fs.iter_expr : fs.range_end;
                        TypeId tt = infer_expr_type_id_sema(typed);
                        if (cf_.type_table.is_integer(tt)) {
                            idx_tid = tt;
                            if (auto r = check_int_literal_fits(lit, cf_.type_table.to_string(tt), lit->line, lit->col); !r) return r;
                        } else if (cf_.type_table.has_constraint(tt, "Integer")) {
                            idx_tid = tt;
                        }
                    } else if (!lit_start) {
                        if (cf_.type_table.is_integer(a) && cf_.type_table.is_integer(b)) {
                            if (!cf_.type_table.int_widens(a, b) && !cf_.type_table.int_widens(b, a)) {
                                if (auto r = emit_error(diag_at(fs.line, 1, "cfire/TYPE-MISMATCH",
                                    std::format("incompatible range bound types '{}' and '{}'",
                                        cf_.type_table.to_string(a), cf_.type_table.to_string(b)))); !r) return r;
                            } else {
                                idx_tid = cf_.type_table.int_widens(a, b) ? a : b;
                            }
                        } else if (a.is_valid() && b.is_valid() &&
                                   cf_.type_table.is_integer_or_constrained(a) &&
                                   cf_.type_table.is_integer_or_constrained(b)) {
                            idx_tid = cf_.type_table.has_constraint(a, "Integer") ? a : b;
                        }
                    }
                }
                fs.resolved_index_type_id = idx_tid.index;
                var_type_ids_[fs.item_var] = idx_tid;
                var_types_[fs.item_var] = cf_.type_table.to_string(idx_tid);
            } else if (!fs.item_var.empty()) {
                TypeId raw_ct = infer_expr_type_id_sema(fs.iter_expr);
                if (fs.index_var.empty() && raw_ct.is_valid() && !raw_ct.is_unknown() && !raw_ct.is_error() && !raw_ct.is_foreign() &&
                    !cf_.type_table.is_optional(raw_ct) && !cf_.type_table.is_fallible(raw_ct)) {
                    TypeId ct = unwrap_receiver_type(raw_ct, false);
                    const auto& cd = cf_.type_table.get(ct);
                    if (cd.kind == TypeKind::Map || is_map_like_tid(raw_ct) ||
                        (cd.kind == TypeKind::GenericInst && cd.base_name.ends_with("BTreeMap") && cd.type_args.size() == 2)) {
                        return emit_error(diag_at(fs.iter_expr->line, fs.iter_expr->col, "cfire/TYPE-MISMATCH",
                            std::format("cannot iterate directly over map '{}' with a single variable '{}'; use 'for k, v in ...' or iterate explicitly with '.keys()', '.values()', or '.entries()'",
                                cf_.type_table.to_string(raw_ct), fs.item_var)));
                    }
                }
                auto iter_res = resolve_iterable_types(fs.iter_expr, raw_ct);
                if (!iter_res) return std::unexpected(iter_res.error());
                TypeId idx_tid = iter_res->first;
                TypeId item_tid = iter_res->second;
                if (!fs.index_var.empty()) {
                    bind_scoped_var(fs.index_var, false, fs.line, 1);
                    fs.resolved_index_type_id = idx_tid.index;
                    var_type_ids_[fs.index_var] = idx_tid;
                    var_types_[fs.index_var] = cf_.type_table.to_string(idx_tid);
                }
                bind_scoped_var(fs.item_var, false, fs.line, 1);
                if (item_tid.is_valid() && !item_tid.is_unknown()) {
                    fs.resolved_item_type_id = item_tid.index;
                    var_type_ids_[fs.item_var] = item_tid;
                    var_types_[fs.item_var] = cf_.type_table.to_string(item_tid);
                } else {
                    var_types_[fs.item_var] = "auto";
                }
            }
            if (auto r = check_block_stmts(fs.body); !r) return r;
            for (const auto& dc : fs.decreases_clauses) {
                if (auto r = check_contract_expr(dc, "decreases", false, true); !r) return r;
            }
        }

        for (const auto& [var, line] : moved_at_line_) {
            if (!pre_loop_moves.contains(var)) {
                if (auto r = emit_error(diag_at(line, 1, "cfire/USE-AFTER-MOVE", std::format("variable '{}' moved inside loop body without reassignment before next iteration", var))); !r) return r;
            }
        }
        for (const auto& [var, loan] : invalidated_loans_) {
            if (!pre_loop_loans.contains(var) && var_scope_depth_.contains(var) && var_scope_depth_[var] <= scope_depth_) {
                // Loan on outer pointer invalidated inside loop; remains invalidated after loop
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_async_scope_stmt(const AsyncScopeStmt& sc) -> std::expected<void, std::string> {
        if (auto r = check_expr(sc.workers); !r) return r;
        const bool yields = !sc.result_var.empty() || sc.result_return;
        std::vector<const ClosureExpr*> spawned;
        {
            std::unordered_set<std::string> saved_slot_vars = slot_captured_vars_;
            auto slot_vars_guard = cfire::scope_exit([this, saved_slot_vars] { slot_captured_vars_ = saved_slot_vars; });
            ScopeGuard sg(*this);
            if (!sc.scope_var.empty()) {
                bind_scoped_var(sc.scope_var, false, sc.line, 1);
                var_types_[sc.scope_var] = "async.Scope";
                if (TypeId stid = type_id_of("async.Scope"); stid.is_valid() && !stid.is_unknown()) {
                    var_type_ids_[sc.scope_var] = stid;
                }
            }
            if (yields) value_scope_spawns_[sc.scope_var].clear();
            auto spawns_guard = cfire::scope_exit([&] {
                if (!yields) return;
                if (auto it = value_scope_spawns_.find(sc.scope_var); it != value_scope_spawns_.end()) {
                    spawned = std::move(it->second);
                    value_scope_spawns_.erase(it);
                }
            });
            if (auto r = check_block_stmts(sc.body); !r) return r;
        }
        if (!yields) return {};
        // the scope's value is `[]T`, `T` being what every spawned task returns.
        std::string elem;
        for (const auto* cl : spawned) {
            std::string t;
            if (cl->return_type) t = format_type_ref_sema(*cl->return_type);
            else if (auto it = closure_ret_types_.find(cl); it != closure_ret_types_.end()) t = it->second;
            if (t.empty() || t == "void") {
                return emit_error(diag_at(sc.line, 0, "cfire/SCOPE-RESULT",
                    "every task spawned in a value-producing 'async.scope' must return a value ('scope.spawn || { return v }')"));
            }
            if (elem.empty()) elem = t;
            else if (type_id_of(elem) != type_id_of(t)) {
                return emit_error(diag_at(sc.line, 0, "cfire/SCOPE-RESULT",
                    std::format("tasks spawned in this 'async.scope' return different types ('{}' and '{}'); its value is one '[]T'", elem, t)));
            }
        }
        if (elem.empty()) {
            return emit_error(diag_at(sc.line, 0, "cfire/SCOPE-RESULT",
                std::format("this 'async.scope' produces a value but spawns no task on '{}'", sc.scope_var)));
        }
        sc.result_elem_type = elem;
        TypeId elem_tid = type_id_of(elem);
        if (elem_tid.is_valid() && !elem_tid.is_unknown()) {
            sc.resolved_result_elem_type_id = elem_tid.index;
        }
        const std::string slice_t = "[]" + elem;
        if (sc.result_return) {
            std::string want = fn_ret_str_;
            if (want.ends_with('!')) want.pop_back();
            if (!want.empty() && type_id_of(want) != type_id_of(slice_t)) {
                return emit_error(diag_at(sc.line, 0, "cfire/TYPE-MISMATCH",
                    std::format("this 'async.scope' returns '{}', but the function returns '{}'", slice_t, want)));
            }
            return {};
        }
        bind_scoped_var(sc.result_var, sc.result_mut, sc.line, sc.result_col);
        var_types_[sc.result_var] = slice_t;
        if (elem_tid.is_valid() && !elem_tid.is_unknown()) {
            var_type_ids_[sc.result_var] = cf_.type_table.make_slice(elem_tid);
        }
        local_defined_vars_.insert(sc.result_var);
        return {};
    }


    // `scope.spawn |mut xs[i]| { xs[i] = v }`: each task owns one element. The index is the spawning loop's own index
    // variable (so tasks own different elements), and inside the task `xs` appears only as `xs[i]`.
    CFIRE_SEMA_INLINE auto SemaFnChecker::check_slot_captures(const ClosureExpr& cl, int line) -> std::expected<void, std::string> {
        if (cl.slot_captures.empty()) return {};
        if (!spawn_closures_.contains(&cl)) {
            return emit_error(diag_at(line, 0, "cfire/SLOT-CAPTURE", "only a task passed to 'scope.spawn' can capture a slot ('|mut xs[i]|')"));
        }
        for (const auto& [name, index] : cl.slot_captures) {
            std::string ty;
            if (auto it = var_types_.find(name); it != var_types_.end()) ty = it->second;
            if (!mut_vars_.contains(name) || !(ty.starts_with("[]") || ty.starts_with("["))) {
                return emit_error(diag_at(line, 0, "cfire/SLOT-CAPTURE", std::format("'|mut {}[...]|' needs '{}' to be a 'mut' slice or array", name, name)));
            }
            const auto* iv = index ? std::get_if<IdentExpr>(&index->node) : nullptr;
            if (index) {
                if (auto r = check_expr(index); !r) return r;
            }
            if (!iv || !active_loop_index_vars_.contains(iv->name)) {
                return emit_error(diag_at(line, 0, "cfire/SPAWN-SHARED-MUT", std::format(
                    "every task would write the same element of '{}' (data race); index the slot with the spawning loop's own index variable ('for i, x in {}' ... '|mut {}[i]|')", name, name, name)));
            }
            bool other_use = false;
            visit_exprs(cl.body, [&](const ExprPtr& e) {
                if (const auto* ix = std::get_if<IndexExpr>(&e->node)) {
                    const auto* obj = ix->object ? std::get_if<IdentExpr>(&ix->object->node) : nullptr;
                    const auto* idx = ix->index ? std::get_if<IdentExpr>(&ix->index->node) : nullptr;
                    if (obj && obj->name == name && idx && idx->name == iv->name) return false;  // the owned slot
                }
                if (const auto* id = std::get_if<IdentExpr>(&e->node); id && id->name == name) other_use = true;
                return true;
            });
            if (other_use) {
                return emit_error(diag_at(line, 0, "cfire/SLOT-CAPTURE", std::format(
                    "this task owns only '{0}[{1}]'; other tasks write the rest of '{0}' at the same time, so it cannot use '{0}' any other way", name, iv->name)));
            }
            slot_captured_vars_.insert(name);
        }
        return {};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::resolve_iterable_types(const ExprPtr& iter_expr, TypeId raw_ct)
        -> std::expected<std::pair<TypeId, TypeId>, std::string> {
        TypeId idx_tid = TypeId::Int64();
        TypeId item_tid = TypeId::Unknown();
        if (raw_ct.is_valid() && !raw_ct.is_unknown() && !raw_ct.is_error() && !raw_ct.is_foreign()) {
            if (cf_.type_table.is_optional(raw_ct)) {
                if (auto r = emit_error(diag_at(iter_expr->line, iter_expr->col, "cfire/UNWRAPPED-OPTIONAL",
                    std::format("cannot iterate over optional value '{}' without unwrapping; use 'or' or 'if v :='",
                        cf_.type_table.to_string(raw_ct)))); !r) return std::unexpected(r.error());
            } else if (cf_.type_table.is_fallible(raw_ct)) {
                if (auto r = emit_error(diag_at(iter_expr->line, iter_expr->col, "cfire/UNHANDLED-RESULT",
                    std::format("cannot iterate over fallible result '{}' without unwrapping with 'try' or 'or'",
                        cf_.type_table.to_string(raw_ct)))); !r) return std::unexpected(r.error());
            } else {
                TypeId ct = unwrap_receiver_type(raw_ct, false);
                const auto& cd = cf_.type_table.get(ct);
                if (ct == TypeId::Str()) {
                    idx_tid = TypeId::Int64();
                    item_tid = TypeId::Char();
                } else if (cd.kind == TypeKind::Slice || cd.kind == TypeKind::SeqView || cd.kind == TypeKind::Array) {
                    idx_tid = TypeId::Int64();
                    item_tid = cd.elem_type;
                } else if (cd.kind == TypeKind::Map) {
                    idx_tid = cd.key_type;
                    item_tid = cd.elem_type;
                } else if (is_map_like_tid(raw_ct, &idx_tid, &item_tid)) {
                } else if (cd.kind == TypeKind::GenericInst) {
                    if (cd.base_name.ends_with("BTreeMap") && cd.type_args.size() == 2) {
                        idx_tid = cd.type_args[0];
                        item_tid = cd.type_args[1];
                    } else if ((cd.base_name.ends_with("Set") || cd.base_name.ends_with("Deque") ||
                                cd.base_name.ends_with("Channel") || cd.base_name.ends_with("Vector")) &&
                               !cd.type_args.empty()) {
                        idx_tid = TypeId::Int64();
                        item_tid = cd.type_args[0];
                    } else if (cd.base_name.ends_with("BitSet")) {
                        idx_tid = TypeId::Int64();
                        item_tid = TypeId::Int64();
                    } else {
                        if (auto r = emit_error(diag_at(iter_expr->line, iter_expr->col, "cfire/TYPE-MISMATCH",
                            std::format("cannot iterate over value of type '{}'", cf_.type_table.to_string(raw_ct)))); !r) return std::unexpected(r.error());
                    }
                } else if (!ct.is_unknown() && !ct.is_foreign() && !ct.is_error()) {
                    if (auto r = emit_error(diag_at(iter_expr->line, iter_expr->col, "cfire/TYPE-MISMATCH",
                        std::format("cannot iterate over non-iterable type '{}'", cf_.type_table.to_string(raw_ct)))); !r) return std::unexpected(r.error());
                }
            }
        }
        return std::pair<TypeId, TypeId>{idx_tid, item_tid};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::type_id_to_typeref(TypeId tid) const -> TypeRef {
        if (!tid.is_valid() || tid.is_unknown() || tid.is_error()) return TypeRef{"i64"};
        const auto& d = cf_.type_table.get(tid);
        TypeRef tr;
        switch (d.kind) {
            case TypeKind::Slice:
                tr.is_slice = true;
                tr.elem_type = std::make_shared<TypeRef>(type_id_to_typeref(d.elem_type));
                return tr;
            case TypeKind::Array:
                tr.is_array = true;
                tr.array_len = std::to_string(d.array_len);
                tr.elem_type = std::make_shared<TypeRef>(type_id_to_typeref(d.elem_type));
                return tr;
            case TypeKind::Map:
                tr.is_map = true;
                tr.key_type = std::make_shared<TypeRef>(type_id_to_typeref(d.key_type));
                tr.elem_type = std::make_shared<TypeRef>(type_id_to_typeref(d.elem_type));
                return tr;
            case TypeKind::Optional:
                tr = type_id_to_typeref(d.elem_type);
                tr.is_optional = true;
                return tr;
            case TypeKind::Fallible:
                tr = type_id_to_typeref(d.elem_type);
                tr.is_fallible = true;
                return tr;
            case TypeKind::Tuple:
                tr.is_tuple = true;
                for (const auto& pt : d.param_types) tr.tuple_types.push_back(type_id_to_typeref(pt));
                return tr;
            case TypeKind::Borrow:
                if (d.elem_type == TypeId::Str()) return TypeRef{"&str"};
                tr = type_id_to_typeref(d.elem_type);
                tr.is_borrow = true;
                return tr;
            case TypeKind::GenericInst:
                tr.name = d.base_name;
                for (const auto& ta : d.type_args) tr.type_args.push_back(type_id_to_typeref(ta));
                return tr;
            default:
                tr.name = cf_.type_table.to_string(tid);
                return tr;
        }
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_test_header(TestDecl& td) -> std::expected<void, std::string> {
        for (const auto& p : td.params) {
            TypeId ptid = resolve_typeref(p.type);
            if (ptid.is_void()) {
                if (auto r = emit_error(diag_at(p.line, p.col, "cfire/TYPE-MISMATCH",
                    std::format("test parameter '{}' cannot have type 'void'", p.name))); !r) return r;
            } else if (ptid.is_valid() && cf_.type_table.get(ptid).kind == TypeKind::SeqView) {
                if (auto r = emit_error(diag_at(p.line, p.col, "cfire/TYPE-MISMATCH",
                    std::format("test parameter '{}' cannot have lazy view type '{}'; use '[]...' instead",
                        p.name, cf_.type_table.to_string(ptid)))); !r) return r;
            }
            if (p.default_val) {
                if (auto r = check_expr(p.default_val, ptid); !r) return r;
                if (ptid.is_valid() && !ptid.is_unknown() && !ptid.is_error()) {
                    if (!p.type.is_slice && !p.type.is_array && !p.type.is_optional && !p.type.is_ptr) {
                        if (auto r = check_int_literal_fits(p.default_val, p.type.name, p.line, p.col); !r) return r;
                    }
                    TypeId def_t = infer_expr_type_id_sema(p.default_val);
                    if (auto r = check_type_compatible(ptid, def_t, p.default_val,
                        std::format("default value for test parameter '{}'", p.name), p.line, p.col); !r) return r;
                    if (auto r = check_view_of_temporary(p.default_val, std::format("parameter '{}'", p.name), p.line, p.col); !r) return r;
                }
            }
        }
        for (auto& bv : td.bench_variations) {
            TypeId elem_tid = TypeId::Unknown();
            if (bv.source_expr) {
                if (auto r = check_expr(bv.source_expr); !r) return r;
                TypeId raw_ct = infer_expr_type_id_sema(bv.source_expr);
                if (raw_ct.is_valid() && !raw_ct.is_unknown() && !raw_ct.is_error() && !raw_ct.is_foreign()) {
                    TypeId uc = unwrap_receiver_type(raw_ct, false);
                    if (cf_.type_table.get(uc).kind == TypeKind::Map || is_map_like_tid(raw_ct)) {
                        if (auto r = emit_error(diag_at(bv.source_expr->line, bv.source_expr->col, "cfire/TYPE-MISMATCH",
                            std::format("cannot bind single test variation '{}' directly to map '{}'; use '.entries()'",
                                bv.name, cf_.type_table.to_string(raw_ct)))); !r) return r;
                    } else {
                        auto iter_res = resolve_iterable_types(bv.source_expr, raw_ct);
                        if (!iter_res) return std::unexpected(iter_res.error());
                        elem_tid = iter_res->second;
                    }
                }
            } else if (bv.range_start && bv.range_end) {
                if (auto r = check_expr(bv.range_start); !r) return r;
                if (auto r = check_expr(bv.range_end); !r) return r;
                TypeId a = infer_expr_type_id_sema(bv.range_start);
                TypeId b = infer_expr_type_id_sema(bv.range_end);
                auto validate_b = [&](const ExprPtr& be, TypeId bt, std::string_view side) -> std::expected<bool, std::string> {
                    if (!be || bt.is_unknown() || bt.is_error() || bt.is_foreign() || bt.is_never()) return true;
                    if (cf_.type_table.is_optional(bt)) {
                        if (auto r = emit_error(diag_at(be->line, be->col, "cfire/UNWRAPPED-OPTIONAL",
                            std::format("variation range {} bound has optional type '{}' and must be unwrapped",
                                side, cf_.type_table.to_string(bt)))); !r) return std::unexpected(r.error());
                        return false;
                    }
                    if (cf_.type_table.is_fallible(bt)) {
                        if (auto r = emit_error(diag_at(be->line, be->col, "cfire/UNHANDLED-RESULT",
                            std::format("variation range {} bound has fallible type '{}' and must be unwrapped with 'try' or 'or'",
                                side, cf_.type_table.to_string(bt)))); !r) return std::unexpected(r.error());
                        return false;
                    }
                    if (!cf_.type_table.is_integer_or_constrained(bt)) {
                        if (auto r = emit_error(diag_at(be->line, be->col, "cfire/TYPE-MISMATCH",
                            std::format("variation range {} bound must be an integer type, got '{}'",
                                side, cf_.type_table.to_string(bt)))); !r) return std::unexpected(r.error());
                        return false;
                    }
                    return true;
                };
                auto a_ok = validate_b(bv.range_start, a, "start");
                if (!a_ok) return std::unexpected(a_ok.error());
                auto b_ok = validate_b(bv.range_end, b, "end");
                if (!b_ok) return std::unexpected(b_ok.error());
                elem_tid = TypeId::Int64();
                if (*a_ok && *b_ok && cf_.type_table.is_integer(a) && !is_numeric_literal_expr(bv.range_start)) elem_tid = a;
                else if (*a_ok && *b_ok && cf_.type_table.is_integer(b) && !is_numeric_literal_expr(bv.range_end)) elem_tid = b;
            } else {
                for (std::size_t i = 0; i < bv.values.size(); ++i) {
                    const auto& vex = bv.values[i];
                    if (!vex) continue;
                    if (auto r = check_expr(vex); !r) return r;
                    TypeId vt = infer_expr_type_id_sema(vex);
                    if (i == 0) {
                        if (vt.is_void()) {
                            if (auto r = emit_error(diag_at(vex->line, vex->col, "cfire/TYPE-MISMATCH",
                                std::format("variation '{}' element cannot be 'void'", bv.name))); !r) return r;
                        } else if (cf_.type_table.is_fallible(vt)) {
                            if (auto r = emit_error(diag_at(vex->line, vex->col, "cfire/UNHANDLED-RESULT",
                                std::format("variation '{}' element has fallible type '{}' and must be unwrapped with 'try' or 'or'",
                                    bv.name, cf_.type_table.to_string(vt)))); !r) return r;
                        } else if (vt.is_valid() && !vt.is_unknown() && !vt.is_error()) {
                            elem_tid = vt;
                        }
                    } else if (elem_tid.is_valid() && !elem_tid.is_unknown() && !elem_tid.is_error()) {
                        if (auto r = check_type_compatible(elem_tid, vt, vex,
                            std::format("element of variation '{}'", bv.name), vex->line, vex->col); !r) return r;
                    }
                }
            }
            if (elem_tid.is_valid() && !elem_tid.is_unknown() && !elem_tid.is_error()) {
                bv.resolved_elem_type_id = elem_tid.index;
                bv.inferred_type = type_id_to_typeref(elem_tid);
            }
        }
        return {};
    }
