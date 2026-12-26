    void emit_globals(std::ostringstream& out) {
        bool any = false;
        for (const auto& gv : mir_.globals) {
            if (shard_.enabled) {
                bool owned = shard_.owned_globals.contains(gv.sym);
                bool refd = shard_ref_globals_.contains(gv.sym);
                if (!owned && !refd) continue;
                std::string cname = global_c_name(gv.sym);
                if (!owned) {
                    out << "extern " << c_type_name(gv.type) << " " << cname << ";\n";
                    any = true;
                    continue;
                }
                out << c_type_name(gv.type) << " " << cname;
            } else {
                std::string cname = global_c_name(gv.sym);
                out << "static " << c_type_name(gv.type) << " " << cname;
            }
            any = true;
            if (gv.init) {
                if (const auto* uv = std::get_if<ir::MirRvUse>(&*gv.init)) {
                    if (const auto* ci = std::get_if<ir::MirConstInt>(&uv->operand)) {
                        if (auto uval = parse_mir_const_int_u64(ci->value)) {
                            if (*uval > static_cast<std::uint64_t>(INT64_MAX)) {
                                out << " = " << *uval << "ULL;\n";
                            } else {
                                out << " = " << static_cast<std::int64_t>(*uval) << "LL;\n";
                            }
                        } else {
                            out << " = " << format_mir_signed_int_literal(ci->value) << ";\n";
                        }
                        continue;
                    }
                    if (const auto* cf = std::get_if<ir::MirConstFloat>(&uv->operand)) {
                        out << " = " << cf->value << ";\n"; continue;
                    }
                    if (const auto* cb = std::get_if<ir::MirConstBool>(&uv->operand)) {
                        out << " = " << (cb->value ? "true" : "false") << ";\n"; continue;
                    }
                    if (const auto* cs = std::get_if<ir::MirConstStr>(&uv->operand)) {
                        std::string dec = decode_cfire_str(cs->value, cs->is_raw);
                        out << " = { (char*)" << c_escape_string(dec)
                            << ", " << dec.size() << "u, 0u };\n";
                        continue;
                    }
                }
            }
            out << " = {0};\n";
        }
        if (any) out << "\n";
    }

    [[nodiscard]] auto fn_signature_decl(const ir::MirFn& fn, bool for_def) -> std::string {
        std::ostringstream ss;
        ss << c_type_name(fn.return_type) << " " << fn_c_name_.at(fn.sym) << "(";
        std::vector<std::string> params;
        if (fn.is_lifted_closure) {
            params.push_back(for_def ? "void* _ctx" : "void*");
        }
        if (fn.receiver_local) {
            const auto& rl = fn.locals[*fn.receiver_local];
            std::string pt = c_type_name(rl.type) + (rl.is_mut ? "*" : "");
            params.push_back(for_def ? std::format("{} _l{}", pt, rl.id) : pt);
        }
        for (ir::LocalId lid : fn.param_locals) {
            const auto& pl = fn.locals[lid];
            if (fn.is_lifted_closure && pl.debug_name == "_env") continue;
            std::string pt = c_type_name(pl.type) + (pl.is_mut ? "*" : "");
            params.push_back(for_def ? std::format("{} _l{}", pt, pl.id) : pt);
        }
        if (params.empty()) ss << "void";
        else {
            for (std::size_t i = 0; i < params.size(); ++i) {
                if (i > 0) ss << ", ";
                ss << params[i];
            }
        }
        ss << ")";
        return ss.str();
    }

    void emit_fn_forward_decls(std::ostringstream& out, const std::string& bodies_str = {}) {
        const std::string deferred_str = deferred_helpers_.str();
        std::unordered_set<ir::SymId> entry_needed_fns;
        if (shard_.enabled && shard_.emit_entry_point) {
            for (const auto& td : mir_.tests) entry_needed_fns.insert(td.fn_sym);
        }
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.is_extern_c) continue;
            if (shard_.enabled) {
                if (shard_.owned_fns.contains(fn.sym)) {
                    out << fn_signature_decl(fn, false) << ";\n";
                } else {
                    const std::string& cname = fn_c_name_.at(fn.sym);
                    bool need_ext = bodies_str.contains(cname) || deferred_str.contains(cname) ||
                                    (shard_.emit_entry_point && (fn.is_main || fn.is_global_init || entry_needed_fns.contains(fn.sym)));
                    if (need_ext) {
                        out << "extern " << fn_signature_decl(fn, false) << ";\n";
                    }
                }
            } else {
                out << fn_signature_decl(fn, false) << ";\n";
            }
        }
        out << "\n";
        for (const auto& ce : mir_.closure_envs) {
            if (ce.fields.empty()) continue;
            if (shard_.enabled && !shard_.owned_fns.contains(ce.fn_sym)) continue;
            for (const auto& f : ce.fields) {
                if (type_needs_drop(f.type)) (void)ensure_type_helpers(f.type);
            }
        }
        // Emit deferred drop/move/assign/clone/eq inline helpers AFTER user function forward decls (so custom drop() fns are in scope)
        out << deferred_helpers_.str();
        // Emit closure env drop callbacks
        bool any_ce = false;
        for (const auto& ce : mir_.closure_envs) {
            if (ce.fields.empty()) continue;
            if (shard_.enabled && !shard_.owned_fns.contains(ce.fn_sym)) continue;
            any_ce = true;
            std::string ctag = cenv_tag(ce);
            std::string ec = std::format("cfire_cenv_{}", ctag);
            out << std::format("static void cfire_cenv_drop_{}(void* _ctx) {{\n", ctag);
            out << "    if (!_ctx) return;\n";
            out << std::format("    {}* _env = ({}*)_ctx;\n", ec, ec);
            out << "    if (!cfire_arc_release(&_env->_rc)) return;\n";
            for (const auto& f : ce.fields) {
                if (!f.is_mut_ref && type_needs_drop(f.type)) {
                    std::string dfn = ensure_type_helpers(f.type);
                    out << std::format("    {}(&_env->{});\n", dfn, c_ident(f.name));
                }
            }
            out << std::format("    cfire_free(_ctx, sizeof({}), _Alignof({}));\n", ec, ec);
            out << "}\n";
        }
        if (any_ce) out << "\n";
    }

    [[nodiscard]] auto local_expr(std::size_t fi, ir::LocalId lid) const -> std::string {
        const auto& lmap = fn_locals_[fi];
        auto it = lmap.find(lid);
        if (it != lmap.end() && it->second.is_mut_param_ptr) {
            return std::format("(*_l{})", lid);
        }
        return std::format("_l{}", lid);
    }

    [[nodiscard]] auto local_addr_expr(std::size_t fi, ir::LocalId lid) const -> std::string {
        const auto& lmap = fn_locals_[fi];
        auto it = lmap.find(lid);
        if (it != lmap.end() && it->second.is_mut_param_ptr) {
            return std::format("_l{}", lid);
        }
        return std::format("&_l{}", lid);
    }

    [[nodiscard]] auto emit_place_expr(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirPlace& p,
        bool is_lvalue_target,
        std::ostringstream& pre,
        const ir::IrSpan& sp
    ) -> std::string {
        const auto& lmap = fn_locals_[fi];
        std::string cur_expr;
        frontend::TypeId cur_t = frontend::TypeId::Unknown();
        if (p.global_sym != ir::kInvalidId) {
            cur_expr = global_c_name(p.global_sym);
            for (const auto& gv : mir_.globals) {
                if (gv.sym == p.global_sym) { cur_t = gv.type; break; }
            }
        } else {
            cur_expr = local_expr(fi, p.base);
            cur_t = lmap.at(p.base).mir_type;
        }
        std::size_t start_i = 0;
        if (p.global_sym == ir::kInvalidId && p.base < fn.locals.size() && fn.locals[p.base].debug_name == "_env" &&
            p.projections.size() >= 2 && std::holds_alternative<ir::MirProjDeref>(p.projections[0])) {
            if (const auto* fld = std::get_if<ir::MirProjField>(&p.projections[1])) {
                for (const auto& ce : mir_.closure_envs) {
                    if (ce.fn_sym == fn.sym && fld->idx < ce.fields.size()) {
                        if (ce.fields[fld->idx].is_mut_ref) {
                            cur_expr = std::format("(*(((*({}))).{}))", cur_expr, c_ident(fld->name));
                        } else {
                            cur_expr = std::format("((*({}))).{}", cur_expr, c_ident(fld->name));
                        }
                        cur_t = ce.fields[fld->idx].type;
                        start_i = 2;
                        break;
                    }
                }
            }
        }
        for (std::size_t i = start_i; i < p.projections.size(); ++i) {
            const auto& pr = p.projections[i];
            if (std::holds_alternative<ir::MirProjDeref>(pr)) {
                if (cur_t.is_valid() && tt_.get(cur_t).kind == frontend::TypeKind::Shared) {
                    cur_expr = std::format("(({})->val)", cur_expr);
                } else if (cur_t.is_valid() && tt_.get(cur_t).kind == frontend::TypeKind::Optional) {
                    cur_expr = std::format("(({}).value)", cur_expr);
                } else {
                    cur_expr = std::format("(*({}))", cur_expr);
                }
                if (cur_t.is_valid()) cur_t = tt_.get(cur_t).elem_type;
            } else if (const auto* te = std::get_if<ir::MirProjTupleElem>(&pr)) {
                cur_expr = std::format("({})._{}", cur_expr, te->idx);
                if (cur_t.is_valid()) {
                    const auto& td = tt_.get(cur_t);
                    if (td.kind == frontend::TypeKind::Tuple && te->idx < td.param_types.size()) cur_t = td.param_types[te->idx];
                }
            } else if (const auto* ix = std::get_if<ir::MirProjIndex>(&pr)) {
                std::string idx_s = local_expr(fi, ix->index_local);
                frontend::TypeId idx_t = frontend::TypeId::Int64();
                if (auto it = fn_locals_[fi].find(ix->index_local); it != fn_locals_[fi].end() && it->second.mir_type.is_valid()) {
                    idx_t = it->second.mir_type;
                }
                std::string fesc = c_escape_string(sp.source_path);
                if (cur_t.is_valid() && is_json_value_type(tt_, cur_t)) {
                    const auto& itd = tt_.get(idx_t);
                    if (idx_t == frontend::TypeId::Str() ||
                        (itd.kind == frontend::TypeKind::Borrow && itd.elem_type == frontend::TypeId::Str())) {
                        std::string ksv = (itd.kind == frontend::TypeKind::Borrow)
                            ? idx_s
                            : std::format("cfire_c11_str_view_of({})", idx_s);
                        cur_expr = std::format("cfire_json_index_key_borrowed({}, {})", cur_expr, ksv);
                    } else {
                        cur_expr = std::format("cfire_json_index_at_borrowed({}, (size_t)({}))", cur_expr, idx_s);
                    }
                } else if (cur_t.is_valid() && (is_col_map_type(tt_, cur_t) || is_col_sorted_map_type(tt_, cur_t))) {
                    const bool is_sorted = is_col_sorted_map_type(tt_, cur_t);
                    frontend::TypeId kt = col_arg0(tt_, cur_t);
                    frontend::TypeId vt = col_arg1(tt_, cur_t);
                    std::string kc = c_type_name(kt);
                    std::string vc = c_type_name(vt);
                    std::string kv = fresh_tmp("_mk");
                    const auto& itd = tt_.get(idx_t);
                    std::string ks = (kt == frontend::TypeId::Str() && idx_t.is_valid() &&
                                      itd.kind == frontend::TypeKind::Borrow && itd.elem_type == frontend::TypeId::Str())
                        ? std::format("cfire_c11_str_borrow_view({})", idx_s)
                        : coerce_value_to_type(idx_s, idx_t, kt);
                    pre << std::format("        {} {} = {};\n", kc, kv, ks);
                    if (is_lvalue_target || ix->is_mut_access) {
                        const char* fn_nm = is_sorted
                            ? "cfire_col_sorted_map_get_or_insert_mut"
                            : "cfire_col_map_get_or_insert_mut";
                        cur_expr = std::format("(*(({}*){}({}, &{})))", vc, fn_nm, cur_expr, kv);
                    } else {
                        const char* fn_nm = is_sorted
                            ? "cfire_col_sorted_map_get_ptr"
                            : "cfire_col_map_get_ptr";
                        std::string vp = fresh_tmp("_mvp");
                        pre << std::format("        const {}* {} = (const {}*){}({}, &{});\n", vc, vp, vc, fn_nm, cur_expr, kv);
                        pre << std::format("        if (!{}) cfire_c11_panic_at(\"map key not found\", {}, {});\n",
                            vp, fesc, sp.line);
                        cur_expr = std::format("(*{})", vp);
                    }
                    cur_t = vt;
                } else if (cur_t.is_valid() && tt_.get(cur_t).kind == frontend::TypeKind::Array) {
                    const auto& td = tt_.get(cur_t);
                    std::string tmp_idx = fresh_tmp("_ix");
                    pre << std::format("        int64_t {} = (int64_t)({});\n", tmp_idx, idx_s);
                    pre << std::format("        if ({} < 0 || (uint64_t){} >= {}ULL) cfire_c11_panic_at(\"index out of bounds\", {}, {});\n",
                        tmp_idx, tmp_idx, td.array_len, fesc, sp.line);
                    cur_expr = std::format("({}).data[{}]", cur_expr, tmp_idx);
                    cur_t = td.elem_type;
                } else if (cur_t.is_valid() && (tt_.get(cur_t).kind == frontend::TypeKind::Str ||
                           (tt_.get(cur_t).kind == frontend::TypeKind::Borrow && tt_.get(cur_t).elem_type == frontend::TypeId::Str()))) {
                    std::string sv = (tt_.get(cur_t).kind == frontend::TypeKind::Borrow)
                        ? std::format("cfire_c11_str_borrow_view({})", cur_expr)
                        : cur_expr;
                    cur_expr = std::format("cfire_c11_str_char_at({}, (int64_t)({}), {}, {})", sv, idx_s, fesc, sp.line);
                    cur_t = frontend::TypeId::Char();
                } else {
                    frontend::TypeId el_t = slice_elem_type(cur_t);
                    std::string ec = c_type_name(el_t);
                    if (is_lvalue_target) {
                        cur_expr = std::format("((*({}*)cfire_c11_vec_mut_ptr(&({}), (int64_t)({}), sizeof({}), {}, {})))",
                            ec, cur_expr, idx_s, ec, fesc, sp.line);
                    } else {
                        cur_expr = std::format("((*(const {}*)cfire_c11_vec_get_ptr(&({}), (int64_t)({}), sizeof({}), {}, {})))",
                            ec, cur_expr, idx_s, ec, fesc, sp.line);
                    }
                    cur_t = el_t;
                }
            } else if (const auto* dc = std::get_if<ir::MirProjDowncast>(&pr)) {
                if (i + 1 < p.projections.size()) {
                    if (const auto* fld = std::get_if<ir::MirProjField>(&p.projections[i + 1])) {
                        std::string vfield = std::format(".payload.v{}._{}", dc->variant_idx, fld->idx);
                        cur_expr = std::format("({}){}", cur_expr, vfield);
                        if (cur_t.is_valid()) {
                            const auto& td = tt_.get(cur_t);
                            std::string_view en = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                            if (const auto* em = find_concrete_enum(mir_, en, td.type_args)) {
                                if (dc->variant_idx < em->variants.size() && fld->idx < em->variants[dc->variant_idx].payload_types.size()) {
                                    cur_t = em->variants[dc->variant_idx].payload_types[fld->idx];
                                }
                            }
                        }
                        ++i;
                        continue;
                    }
                }
            } else if (const auto* fld = std::get_if<ir::MirProjField>(&pr)) {
                while (cur_t.is_valid() && !cur_t.is_unknown()) {
                    const auto& td = tt_.get(cur_t);
                    if (td.kind == frontend::TypeKind::Shared) {
                        cur_expr = std::format("(({})->val)", cur_expr);
                        cur_t = td.elem_type;
                        continue;
                    }
                    if (td.kind == frontend::TypeKind::Own ||
                        td.kind == frontend::TypeKind::Borrow ||
                        td.kind == frontend::TypeKind::MutBorrow) {
                        cur_expr = std::format("(*({}))", cur_expr);
                        cur_t = td.elem_type;
                        continue;
                    }
                    if (td.kind == frontend::TypeKind::Optional) {
                        cur_expr = std::format("(({}).value)", cur_expr);
                        cur_t = td.elem_type;
                        continue;
                    }
                    break;
                }
                if (cur_t.is_valid() && is_sync_mutex_guard_type(tt_, cur_t) && fld->name == "value") {
                    frontend::TypeId inner = sync_generic_arg(tt_, cur_t);
                    std::string ic = c_type_name(inner);
                    cur_expr = std::format("(*(({}*)cfire_mutex_box_data(({}).box)))", ic, cur_expr);
                    cur_t = inner;
                    continue;
                }
                if (cur_t.is_valid() && is_map_entry_type(tt_, cur_t)) {
                    cur_expr = std::format("({}).{}", cur_expr, c_ident(fld->name));
                    if (fld->name == "key") cur_t = col_arg0(tt_, cur_t);
                    else if (fld->name == "value") cur_t = col_arg1(tt_, cur_t);
                    continue;
                }
                if (frontend::TypeId hft = resolve_http_ws_field_type(cur_t, fld->name); hft.is_valid() && !hft.is_unknown()) {
                    cur_expr = std::format("({}).{}", cur_expr, c_ident(fld->name));
                    cur_t = hft;
                    continue;
                }
                if (frontend::TypeId aft = resolve_ai_field_type(cur_t, fld->name); aft.is_valid() && !aft.is_unknown()) {
                    cur_expr = std::format("({}).{}", cur_expr, c_ident(fld->name));
                    cur_t = aft;
                    continue;
                }
                if (frontend::TypeId tft = resolve_tako_field_type(cur_t, fld->name); tft.is_valid() && !tft.is_unknown()) {
                    cur_expr = std::format("({}).{}", cur_expr, c_ident(fld->name));
                    cur_t = tft;
                    continue;
                }
                cur_expr = std::format("({}).{}", cur_expr, c_ident(fld->name));
                if (cur_t.is_valid()) {
                    const auto& td = tt_.get(cur_t);
                    std::string_view sn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                    if (const auto* sm = find_concrete_struct(mir_, sn, td.type_args)) {
                        for (const auto& f : sm->fields) {
                            if (f.name == fld->name) { cur_t = f.type; break; }
                        }
                    }
                }
            }
        }
        (void)fn;
        return cur_expr;
    }

    [[nodiscard]] auto is_move_only_or_own_type(frontend::TypeId tid) const -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Own || is_sqlite_conn_type(tt_, tid) ||
            is_sync_mutex_guard_type(tt_, tid) || is_http_server_type(tt_, tid, mir_.cf_types) ||
            is_ws_conn_type(tt_, tid, mir_.cf_types) || is_ws_server_type(tt_, tid, mir_.cf_types)) return true;
        std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
        if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args); sm && (sm->has_drop || sm->is_move_only)) {
            return true;
        }
        return false;
    }

    [[nodiscard]] auto emit_operand(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirOperand& op,
        std::ostringstream& pre,
        const ir::IrSpan& sp,
        bool consume_move = true
    ) -> std::string {
        return std::visit([&](const auto& x) -> std::string {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, ir::MirConstInt>) {
                if (auto uval = parse_mir_const_int_u64(x.value)) {
                    if (*uval > static_cast<std::uint64_t>(INT64_MAX)) {
                        return std::format("((uint64_t){}ULL)", *uval);
                    }
                    return std::format("((int64_t){}LL)", static_cast<std::int64_t>(*uval));
                }
                return std::format("((int64_t){})", format_mir_signed_int_literal(x.value));
            } else if constexpr (std::is_same_v<T, ir::MirConstFloat>) {
                return std::format("((double)({}))", x.value);
            } else if constexpr (std::is_same_v<T, ir::MirConstBool>) {
                return x.value ? "true" : "false";
            } else if constexpr (std::is_same_v<T, ir::MirConstChar>) {
                auto cp = frontend::decode_char_literal(x.value);
                if (cp) return std::format("((uint32_t)0x{:X}u)", *cp);
                if (!x.value.empty() && std::isdigit(static_cast<unsigned char>(x.value[0]))) {
                    return std::format("((uint32_t){}u)", x.value);
                }
                uint32_t c0 = x.value.empty() ? 0u : static_cast<unsigned char>(x.value[0]);
                return std::format("((uint32_t){}u)", c0);
            } else if constexpr (std::is_same_v<T, ir::MirConstByte>) {
                auto bv = frontend::decode_byte_literal(x.value);
                if (bv) return std::format("((uint8_t)0x{:02X}u)", *bv);
                return std::format("((uint8_t){})", x.value);
            } else if constexpr (std::is_same_v<T, ir::MirConstStr>) {
                std::string dec = decode_cfire_str(x.value, x.is_raw);
                return std::format("cfire_c11_str_lit({}, {}u)", c_escape_string(dec), dec.size());
            } else if constexpr (std::is_same_v<T, ir::MirConstNone>) {
                return "0";
            } else if constexpr (std::is_same_v<T, ir::MirOpCopy>) {
                const auto& linfo = fn_locals_[fi].at(x.local);
                if (linfo.c_type == "void") return "0";
                std::string le = local_expr(fi, x.local);
                if (consume_move && linfo.mir_type.is_valid() && type_needs_drop(linfo.mir_type)) {
                    if (tt_.get(linfo.mir_type).kind == frontend::TypeKind::Own || is_sqlite_conn_type(tt_, linfo.mir_type)) {
                        return std::format("cfire_move_{}({})", type_helper_tag(linfo.mir_type), local_addr_expr(fi, x.local));
                    }
                    if (is_move_only_or_own_type(linfo.mir_type)) {
                        if (!fn.locals[x.local].is_param) {
                            return std::format("cfire_move_{}({})", type_helper_tag(linfo.mir_type), local_addr_expr(fi, x.local));
                        }
                        return le;
                    }
                    return std::format("cfire_clone_{}({})", type_helper_tag(linfo.mir_type), le);
                }
                return le;
            } else if constexpr (std::is_same_v<T, ir::MirOpMove>) {
                const auto& linfo = fn_locals_[fi].at(x.local);
                if (linfo.c_type == "void") return "0";
                std::string addr = local_addr_expr(fi, x.local);
                if (consume_move && linfo.mir_type.is_valid() && type_needs_drop(linfo.mir_type)) {
                    if (fn.locals[x.local].is_param && fn.locals[x.local].ownership != ir::MirOwnershipKind::MoveOnly) {
                        if (is_move_only_or_own_type(linfo.mir_type)) {
                            return local_expr(fi, x.local);
                        }
                        return std::format("cfire_clone_{}({})", type_helper_tag(linfo.mir_type), local_expr(fi, x.local));
                    }
                    return std::format("cfire_move_{}({})", type_helper_tag(linfo.mir_type), addr);
                }
                return local_expr(fi, x.local);
            } else if constexpr (std::is_same_v<T, ir::MirOpBorrow> || std::is_same_v<T, ir::MirOpMutBorrow>) {
                const auto& linfo = fn_locals_[fi].at(x.local);
                if (linfo.mir_type == frontend::TypeId::Str()) {
                    return std::format("cfire_c11_str_view_of({})", local_expr(fi, x.local));
                }
                if (linfo.mir_type.is_valid() && tt_.get(linfo.mir_type).kind == frontend::TypeKind::Slice) {
                    return local_expr(fi, x.local);
                }
                return local_addr_expr(fi, x.local);
            } else if constexpr (std::is_same_v<T, ir::MirOpPlaceRead>) {
                std::string pe = emit_place_expr(fi, fn, x.place, false, pre, sp);
                frontend::TypeId pt = place_mir_type(fn, fn_locals_[fi], x.place);
                bool has_idx_proj = false;
                for (const auto& pr : x.place.projections) {
                    if (std::holds_alternative<ir::MirProjIndex>(pr)) { has_idx_proj = true; break; }
                }
                if (has_idx_proj && is_json_value_type(tt_, pt)) {
                    if (consume_move) {
                        return std::format("cfire_clone_{}({})", type_helper_tag(pt), pe);
                    }
                    return pe;
                }
                if (x.is_move && consume_move && pt.is_valid() && type_needs_drop(pt)) {
                    return std::format("cfire_move_{}(&({}))", type_helper_tag(pt), pe);
                }
                if (consume_move && !x.is_move && pt.is_valid() && type_needs_drop(pt)) {
                    if (!is_move_only_or_own_type(pt)) {
                        return std::format("cfire_clone_{}({})", type_helper_tag(pt), pe);
                    }
                    if (x.place.global_sym == ir::kInvalidId && x.place.base < fn.locals.size() &&
                        !fn.locals[x.place.base].is_param) {
                        frontend::TypeId bt = fn.locals[x.place.base].type;
                        auto bk = bt.is_valid() ? tt_.get(bt).kind : frontend::TypeKind::Unknown;
                        if (bk != frontend::TypeKind::Borrow && bk != frontend::TypeKind::MutBorrow &&
                            bk != frontend::TypeKind::Shared) {
                            return std::format("cfire_move_{}(&({}))", type_helper_tag(pt), pe);
                        }
                    }
                }
                return pe;
            } else if constexpr (std::is_same_v<T, ir::MirOpFnSym>) {
                return ensure_fn_closure_wrapper(x.sym);
            } else if constexpr (std::is_same_v<T, ir::MirOpGlobalSym>) {
                std::string ge = global_c_name(x.sym);
                frontend::TypeId gt = frontend::TypeId::Unknown();
                for (const auto& gv : mir_.globals) {
                    if (gv.sym == x.sym) { gt = gv.type; break; }
                }
                if (consume_move && gt.is_valid() && type_needs_drop(gt) && !is_move_only_or_own_type(gt)) {
                    return std::format("cfire_clone_{}({})", type_helper_tag(gt), ge);
                }
                return ge;
            } else if constexpr (std::is_same_v<T, ir::MirOpEnumTag>) {
                for (const auto& em : mir_.enums) {
                    if (!em.is_generic_template && em.enum_sym == x.enum_sym) {
                        if (!em.is_tagged_union) {
                            return std::format("((int32_t){})", x.variant_idx);
                        }
                        std::string ec = std::format("cfire_en_{}", c_ident(mir_.sym_name(em.enum_sym)));
                        return std::format("(({}){{ .tag = {} }})", ec, x.variant_idx);
                    }
                }
                return std::format("{}", x.variant_idx);
            }
            return "0";
        }, op);
    }

    [[nodiscard]] static auto is_numeric_scalar_kind(frontend::TypeKind k) noexcept -> bool {
        return k == frontend::TypeKind::Int8 || k == frontend::TypeKind::Int16 ||
               k == frontend::TypeKind::Int32 || k == frontend::TypeKind::Int64 ||
               k == frontend::TypeKind::Isize || k == frontend::TypeKind::Uint8 ||
               k == frontend::TypeKind::Uint16 || k == frontend::TypeKind::Uint32 ||
               k == frontend::TypeKind::Uint64 || k == frontend::TypeKind::Usize ||
               k == frontend::TypeKind::Byte || k == frontend::TypeKind::Float32 ||
               k == frontend::TypeKind::Float64;
    }

    [[nodiscard]] auto types_need_c11_coercion(frontend::TypeId src_t, frontend::TypeId dst_t) -> bool {
        if (!src_t.is_valid() || src_t.is_unknown() || !dst_t.is_valid() || dst_t.is_unknown() ||
            dst_t.is_void() || src_t == dst_t) {
            return false;
        }
        const auto& std_ = tt_.get(src_t);
        const auto& dtd = tt_.get(dst_t);
        if (dtd.kind == frontend::TypeKind::Slice && std_.kind == frontend::TypeKind::Slice) {
            return types_need_c11_coercion(std_.elem_type, dtd.elem_type);
        }
        if (dtd.kind == frontend::TypeKind::Tuple && std_.kind == frontend::TypeKind::Tuple &&
            dtd.param_types.size() == std_.param_types.size()) {
            return c_type_name(src_t) != c_type_name(dst_t);
        }
        if (is_numeric_scalar_kind(dtd.kind) && is_numeric_scalar_kind(std_.kind)) {
            return c_type_name(src_t) != c_type_name(dst_t);
        }
        return false;
    }

    [[nodiscard]] auto ensure_slice_coerce_helper(frontend::TypeId src_t, frontend::TypeId dst_t) -> std::string {
        std::uint64_t key = (static_cast<std::uint64_t>(src_t.index) << 32) | static_cast<std::uint64_t>(dst_t.index);
        std::string fname = std::format("cfire_slice_cast_h{}_to_h{}",
            fnv1a64_hex12(tt_.to_string(src_t)), fnv1a64_hex12(tt_.to_string(dst_t)));
        if (!slice_cast_emitted_.insert(key).second) return fname;
        frontend::TypeId src_el = tt_.get(src_t).elem_type;
        frontend::TypeId dst_el = tt_.get(dst_t).elem_type;
        std::string sec = c_type_name(src_el);
        std::string dec = c_type_name(dst_el);
        std::string elem_conv = coerce_value_to_type("_el", src_el, dst_el);
        std::ostringstream hb;
        hb << std::format("static inline cfire_owned_vec {}(cfire_owned_vec _v) {{\n", fname);
        hb << "    if (_v.len == 0u || !_v.ptr) {\n";
        hb << "        if (_v.cap > 0u && _v.ptr) cfire_free(_v.ptr);\n";
        hb << "        return ((cfire_owned_vec){ NULL, 0u, 0u });\n";
        hb << "    }\n";
        hb << std::format("    cfire_owned_vec _out = cfire_c11_vec_alloc_exact(sizeof({}), _Alignof({}), _v.len, _v.len);\n", dec, dec);
        hb << "    for (size_t _i = 0u; _i < _v.len; ++_i) {\n";
        hb << std::format("        {} _el = ((const {}*)_v.ptr)[_i];\n", sec, sec);
        hb << std::format("        (({}*)_out.ptr)[_i] = {};\n", dec, elem_conv);
        hb << "    }\n";
        hb << "    if (_v.cap > 0u && _v.ptr) cfire_free(_v.ptr);\n";
        hb << "    return _out;\n";
        hb << "}\n";
        deferred_helpers_ << hb.str();
        return fname;
    }

    [[nodiscard]] auto ensure_tuple_coerce_helper(frontend::TypeId src_t, frontend::TypeId dst_t) -> std::string {
        std::uint64_t key = (static_cast<std::uint64_t>(src_t.index) << 32) | static_cast<std::uint64_t>(dst_t.index);
        std::string fname = std::format("cfire_tup_cast_h{}_to_h{}",
            fnv1a64_hex12(tt_.to_string(src_t)), fnv1a64_hex12(tt_.to_string(dst_t)));
        if (!tuple_cast_emitted_.insert(key).second) return fname;
        std::string sc = c_type_name(src_t);
        std::string dc = c_type_name(dst_t);
        const auto& std_ = tt_.get(src_t);
        const auto& dtd = tt_.get(dst_t);
        std::size_t n = std::min(std_.param_types.size(), dtd.param_types.size());
        std::ostringstream hb;
        hb << std::format("static inline {} {}({} _v) {{\n", dc, fname, sc);
        hb << std::format("    return (({}){{\n", dc);
        for (std::size_t i = 0; i < n; ++i) {
            std::string fval = coerce_value_to_type(std::format("_v._{}", i), std_.param_types[i], dtd.param_types[i]);
            hb << std::format("        ._{} = {}{}\n", i, fval, (i + 1 < n) ? "," : "");
        }
        hb << "    });\n}\n";
        deferred_helpers_ << hb.str();
        return fname;
    }

    [[nodiscard]] auto ensure_slice_to_array_helper(frontend::TypeId src_t, frontend::TypeId dst_t) -> std::string {
        std::uint64_t key = (static_cast<std::uint64_t>(src_t.index) << 32) | static_cast<std::uint64_t>(dst_t.index);
        std::string fname = std::format("cfire_slice_to_arr_h{}_to_h{}",
            fnv1a64_hex12(tt_.to_string(src_t)), fnv1a64_hex12(tt_.to_string(dst_t)));
        if (!slice_cast_emitted_.insert(key).second) return fname;
        frontend::TypeId src_el = tt_.get(src_t).elem_type;
        frontend::TypeId dst_el = tt_.get(dst_t).elem_type;
        std::size_t arr_len = tt_.get(dst_t).array_len;
        std::string sec = c_type_name(src_el);
        std::string ac = c_type_name(dst_t);
        std::string elem_conv = coerce_value_to_type("_el", src_el, dst_el);
        if (dst_el.is_valid() && type_needs_drop(dst_el) && !is_move_only_or_own_type(dst_el) && src_el == dst_el) {
            elem_conv = std::format("cfire_clone_{}({})", type_helper_tag(dst_el), elem_conv);
        }
        std::ostringstream hb;
        hb << std::format("static inline {} {}(cfire_owned_vec _v) {{\n", ac, fname);
        hb << std::format("    {} _out = {{0}};\n", ac);
        hb << std::format("    size_t _n = _v.len < {}u ? _v.len : {}u;\n", arr_len, arr_len);
        hb << "    if (_v.ptr) {\n";
        hb << "        for (size_t _i = 0u; _i < _n; ++_i) {\n";
        hb << std::format("            {} _el = ((const {}*)_v.ptr)[_i];\n", sec, sec);
        hb << std::format("            _out.data[_i] = {};\n", elem_conv);
        hb << "        }\n    }\n    return _out;\n}\n";
        deferred_helpers_ << hb.str();
        return fname;
    }

    [[nodiscard]] auto coerce_value_to_type(
        const std::string& expr,
        frontend::TypeId src_t,
        frontend::TypeId dst_t
    ) -> std::string {
        if (!dst_t.is_valid() || dst_t.is_unknown() || dst_t.is_void() || dst_t == src_t) return expr;
        const auto& dtd = tt_.get(dst_t);
        if (src_t.is_valid() && !src_t.is_unknown()) {
            const auto& std_ = tt_.get(src_t);
            if (dtd.kind == frontend::TypeKind::Array && std_.kind == frontend::TypeKind::Slice) {
                return std::format("{}({})", ensure_slice_to_array_helper(src_t, dst_t), expr);
            }
            if (dtd.kind == frontend::TypeKind::Slice && std_.kind == frontend::TypeKind::Slice &&
                types_need_c11_coercion(src_t, dst_t)) {
                return std::format("{}({})", ensure_slice_coerce_helper(src_t, dst_t), expr);
            }
            if (dtd.kind == frontend::TypeKind::Tuple && std_.kind == frontend::TypeKind::Tuple &&
                dtd.param_types.size() == std_.param_types.size()) {
                if (c_type_name(src_t) != c_type_name(dst_t)) {
                    return std::format("{}({})", ensure_tuple_coerce_helper(src_t, dst_t), expr);
                }
                return expr;
            }
            if (is_numeric_scalar_kind(dtd.kind) && is_numeric_scalar_kind(std_.kind)) {
                std::string dc = c_type_name(dst_t);
                if (c_type_name(src_t) != dc) {
                    return std::format("(({})({}))", dc, expr);
                }
                return expr;
            }
        }
        if (dtd.kind == frontend::TypeKind::Borrow && dtd.elem_type == frontend::TypeId::Str()) {
            if (src_t == frontend::TypeId::Str()) return std::format("cfire_c11_str_view_of({})", expr);
        }
        if (dst_t == frontend::TypeId::Str() && src_t.is_valid()) {
            const auto& std_ = tt_.get(src_t);
            if (std_.kind == frontend::TypeKind::Borrow && std_.elem_type == frontend::TypeId::Str()) {
                return std::format("cfire_c11_str_materialize_view({})", expr);
            }
        }
        if (dtd.kind == frontend::TypeKind::Slice &&
            (dtd.elem_type == frontend::TypeId::Uint8() || dtd.elem_type == frontend::TypeId::Byte()) &&
            src_t.is_valid()) {
            const auto& std_ = tt_.get(src_t);
            if (src_t == frontend::TypeId::Str()) {
                return std::format("cfire_c11_bytes_view_from_str({})", expr);
            }
            if (std_.kind == frontend::TypeKind::Borrow && std_.elem_type == frontend::TypeId::Str()) {
                return std::format("cfire_c11_bytes_view_from_view({})", expr);
            }
        }
        if (dtd.kind == frontend::TypeKind::Optional) {
            if (src_t.is_unknown() || (src_t.is_valid() && tt_.get(src_t).kind != frontend::TypeKind::Optional)) {
                std::string inner = (dtd.elem_type.is_valid() && !dtd.elem_type.is_void())
                    ? coerce_value_to_type(expr, src_t, dtd.elem_type)
                    : expr;
                return std::format("(({}){{ .has_val = 1, .value = {} }})", c_type_name(dst_t), inner);
            }
        }
        if (dtd.kind == frontend::TypeKind::Fallible) {
            if (is_error_type(src_t)) {
                return std::format("(({}){{ .is_ok = 0, .data = {{ .err = {} }} }})", c_type_name(dst_t), expr);
            }
            if (src_t.is_valid() && tt_.get(src_t).kind != frontend::TypeKind::Fallible) {
                std::string inner = (dtd.elem_type.is_valid() && !dtd.elem_type.is_void())
                    ? coerce_value_to_type(expr, src_t, dtd.elem_type)
                    : expr;
                return std::format("(({}){{ .is_ok = 1, .data = {{ .ok = {} }} }})", c_type_name(dst_t), inner);
            }
        }
        return expr;
    }

    [[nodiscard]] auto coerce_operand_to_type(
        const ir::MirOperand& op,
        const std::string& expr,
        frontend::TypeId src_t,
        frontend::TypeId dst_t
    ) -> std::string {
        if (std::holds_alternative<ir::MirConstNone>(op) &&
            dst_t.is_valid() && !dst_t.is_unknown() &&
            tt_.get(dst_t).kind == frontend::TypeKind::Optional) {
            return std::format("(({}){{0}})", c_type_name(dst_t));
        }
        return coerce_value_to_type(expr, src_t, dst_t);
    }

    [[nodiscard]] auto emit_assign_to_place(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirPlace& dst,
        frontend::TypeId dst_t,
        const std::string& rhs_expr,
        std::ostringstream& pre,
        const ir::IrSpan& sp
    ) -> std::string {
        const auto& lmap = fn_locals_[fi];
        if (dst.global_sym == ir::kInvalidId) {
            auto lit = lmap.find(dst.base);
            if ((lit != lmap.end() && lit->second.c_type == "void") ||
                (dst_t.is_valid() && (dst_t.is_void() || dst_t.is_never()))) {
                return (rhs_expr.empty() || rhs_expr == "0")
                    ? std::string{}
                    : std::format("        (void)({});\n", rhs_expr);
            }
        } else if (dst_t.is_valid() && (dst_t.is_void() || dst_t.is_never())) {
            return (rhs_expr.empty() || rhs_expr == "0")
                ? std::string{}
                : std::format("        (void)({});\n", rhs_expr);
        }
        if (!dst.projections.empty()) {
            if (const auto* pidx = std::get_if<ir::MirProjIndex>(&dst.projections.back())) {
                ir::MirPlace parent = dst;
                parent.projections.pop_back();
                frontend::TypeId parent_t = place_mir_type(fn, lmap, parent);
                const bool is_str_val = (parent_t == frontend::TypeId::Str());
                const bool is_str_mut_borrow = parent_t.is_valid() &&
                                               tt_.get(parent_t).kind == frontend::TypeKind::MutBorrow &&
                                               tt_.get(parent_t).elem_type == frontend::TypeId::Str();
                if (is_str_val || is_str_mut_borrow) {
                    std::string base_pe = emit_place_expr(fi, fn, parent, true, pre, sp);
                    std::string base_ptr = is_str_val ? std::format("&({})", base_pe) : base_pe;
                    std::string idx_s = local_expr(fi, pidx->index_local);
                    std::string fesc = c_escape_string(sp.source_path);
                    return std::format(
                        "        {{ int64_t _si = (int64_t)({}); uint8_t _u8[4]; size_t _n = cfire_c11_utf8_encode_cp((uint32_t)({}), _u8); cfire_owned_str _rep = {{ (char*)_u8, _n, 0u }}; cfire_c11_str_replace_range({}, _si, _si + 1, _rep, {}, {}); }}\n",
                        idx_s, rhs_expr, base_ptr, fesc, sp.line);
                }
            }
        }
        std::string pe = emit_place_expr(fi, fn, dst, true, pre, sp);
        if (dst_t.is_valid() && type_needs_drop(dst_t)) {
            return std::format("        cfire_assign_{}(&({}), {});\n", type_helper_tag(dst_t), pe, rhs_expr);
        }
        return std::format("        {} = {};\n", pe, rhs_expr);
    }

    [[nodiscard]] static auto parse_spec_str(std::string_view spec) -> ir::MirFmtSpec {
        ir::MirFmtSpec s{};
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
        if (pos < spec.size() && (spec[pos] == '+' || spec[pos] == '-' || spec[pos] == ' ')) s.sign = spec[pos++];
        if (pos < spec.size() && spec[pos] == '#') { s.alt = true; ++pos; }
        if (pos < spec.size() && spec[pos] == '0') { s.zero = true; ++pos; }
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
        if (pos < spec.size()) s.type = spec[pos];
        return s;
    }

    [[nodiscard]] auto needs_fmt_helper_fn(frontend::TypeId tid) const -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView || td.kind == frontend::TypeKind::Array ||
            td.kind == frontend::TypeKind::Tuple || td.kind == frontend::TypeKind::Optional ||
            td.kind == frontend::TypeKind::Fallible || td.kind == frontend::TypeKind::Borrow ||
            td.kind == frontend::TypeKind::MutBorrow) {
            return true;
        }
        if (is_col_container_type(tt_, tid) || is_map_entry_type(tt_, tid)) return true;
        if (resolve_enum_meta(tid) != nullptr) return true;
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            return find_concrete_struct(mir_, qn, td.type_args) != nullptr;
        }
        return false;
    }

    [[nodiscard]] auto fmt_elem_top_in_range(frontend::TypeId tid) const -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView || td.kind == frontend::TypeKind::Array ||
            td.kind == frontend::TypeKind::Tuple) return true;
        if (td.kind == frontend::TypeKind::Borrow && td.elem_type.is_valid()) {
            const auto& etd = tt_.get(td.elem_type);
            if (etd.kind == frontend::TypeKind::Slice || etd.kind == frontend::TypeKind::SeqView || etd.kind == frontend::TypeKind::Array ||
                etd.kind == frontend::TypeKind::Tuple) return true;
        }
        return false;
    }

    [[nodiscard]] auto ensure_fmt_helper(frontend::TypeId tid) -> std::string {
        std::string tag = c_ident(c_type_name(tid)) + "_h" + fnv1a64_hex12(tt_.to_string(tid));
        std::string fn_nm = "cfire_fmt_val_" + tag;
        if (!fmt_helper_emitted_.insert(tid.index).second) return fn_nm;

        std::string ct = c_type_name(tid);
        const auto& td = tt_.get(tid);
        const std::string def_spec = "((cfire_fmt_spec){ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 })";
        auto child_stmt = [&](frontend::TypeId ft, std::string_view val_e, std::string_view range_e) -> std::string {
            if (!ft.is_valid() || ft.is_unknown()) {
                return std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_i64((int64_t)({}), {}));\n", val_e, def_spec);
            }
            const auto& ftd = tt_.get(ft);
            if (ft == frontend::TypeId::Str() || (ftd.kind == frontend::TypeKind::Borrow && ftd.elem_type == frontend::TypeId::Str())) {
                return std::format(
                    "    if ({}) {{ cfire_c11_fmt_append_quoted_str(_b, ({}).ptr, ({}).len); }}\n"
                    "    else {{ cfire_c11_fmt_buf_append_bytes(_b, ({}).ptr, ({}).len); }}\n",
                    range_e, val_e, val_e, val_e, val_e);
            }
            if (ft == frontend::TypeId::Char()) {
                return std::format(
                    "    {{ uint8_t _u8[4]; size_t _n = cfire_c11_utf8_encode_cp((uint32_t)({}), _u8);\n"
                    "      if ({}) cfire_c11_fmt_append_quoted_str(_b, (const char*)_u8, _n);\n"
                    "      else cfire_c11_fmt_buf_append_bytes(_b, (const char*)_u8, _n); }}\n",
                    val_e, range_e);
            }
            if (ft == frontend::TypeId::Bool()) {
                return std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_bool(({}) ? 1 : 0, {}));\n", val_e, def_spec);
            }
            if (ftd.kind == frontend::TypeKind::Float32) {
                return std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_f32((float)({}), {}));\n", val_e, def_spec);
            }
            if (ftd.kind == frontend::TypeKind::Float64) {
                return std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_f64((double)({}), {}));\n", val_e, def_spec);
            }
            if (ftd.kind == frontend::TypeKind::Uint8 || ftd.kind == frontend::TypeKind::Uint16 ||
                ftd.kind == frontend::TypeKind::Uint32 || ftd.kind == frontend::TypeKind::Uint64 ||
                ftd.kind == frontend::TypeKind::Usize || ftd.kind == frontend::TypeKind::Byte) {
                return std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_u64((uint64_t)({}), {}));\n", val_e, def_spec);
            }
            if (ftd.kind == frontend::TypeKind::RawPtr || ftd.kind == frontend::TypeKind::MutPtr) {
                return std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_ptr((const void*)({}), {}));\n", val_e, def_spec);
            }
            if (is_error_type(ft)) {
                return std::format(
                    "    if ({}) cfire_c11_fmt_append_quoted_str(_b, ({}).message.ptr, ({}).message.len);\n"
                    "    else cfire_c11_fmt_buf_append_bytes(_b, ({}).message.ptr, ({}).message.len);\n",
                    range_e, val_e, val_e, val_e, val_e);
            }
            if (is_json_value_type(tt_, ft)) {
                return std::format(
                    "    {{ cfire_owned_str _js = cfire_json_stringify_dynamic({}, 0);\n"
                    "      if ({}) cfire_c11_fmt_append_quoted_str(_b, _js.ptr, _js.len);\n"
                    "      else cfire_c11_fmt_buf_append_bytes(_b, _js.ptr, _js.len);\n"
                    "      cfire_owned_str_free(&_js); }}\n",
                    val_e, range_e);
            }
            if (needs_fmt_helper_fn(ft)) {
                return std::format("    {}(_b, {}, {});\n", ensure_fmt_helper(ft), val_e, range_e);
            }
            if (const auto* em = resolve_enum_meta(ft)) {
                std::ostringstream es;
                es << std::format("    {{ const char* _en = \"?\"; int32_t _et = (int32_t)({});\n", val_e);
                es << "      switch (_et) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    es << std::format("        case {}: _en = {}; break;\n", vi, c_escape_string(em->variants[vi].name));
                }
                es << "        default: break;\n      }\n";
                es << std::format(
                    "      if ({}) cfire_c11_fmt_append_quoted_str(_b, _en, strlen(_en));\n"
                    "      else cfire_c11_fmt_buf_append_bytes(_b, _en, strlen(_en)); }}\n",
                    range_e);
                return es.str();
            }
            return std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_i64((int64_t)({}), {}));\n", val_e, def_spec);
        };

        std::ostringstream hb;
        hb << std::format("static inline void {}(cfire_c11_fmt_buf* _b, {} _v, bool _in_range) {{\n", fn_nm, ct);
        hb << "    (void)_in_range;\n";
        if ((td.kind == frontend::TypeKind::Borrow || td.kind == frontend::TypeKind::MutBorrow) &&
            td.elem_type.is_valid() && td.elem_type != frontend::TypeId::Str() &&
            tt_.get(td.elem_type).kind != frontend::TypeKind::Slice) {
            hb << child_stmt(td.elem_type, "(*_v)", "_in_range");
        } else if (td.kind == frontend::TypeKind::Slice ||
                   (td.kind == frontend::TypeKind::Borrow && td.elem_type.is_valid() && tt_.get(td.elem_type).kind == frontend::TypeKind::Slice)) {
            frontend::TypeId el_t = slice_elem_type(tid);
            std::string ec = c_type_name(el_t);
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"[\", 1u);\n";
            hb << "    for (size_t _i = 0u; _i < _v.len; ++_i) {\n";
            hb << "        if (_i > 0u) cfire_c11_fmt_buf_append_bytes(_b, \", \", 2u);\n";
            hb << "    " << child_stmt(el_t, std::format("((const {}*)_v.ptr)[_i]", ec), "_in_range");
            hb << "    }\n    cfire_c11_fmt_buf_append_bytes(_b, \"]\", 1u);\n";
        } else if (td.kind == frontend::TypeKind::Array) {
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"[\", 1u);\n";
            hb << std::format("    for (size_t _i = 0u; _i < {}u; ++_i) {{\n", td.array_len);
            hb << "        if (_i > 0u) cfire_c11_fmt_buf_append_bytes(_b, \", \", 2u);\n";
            hb << "    " << child_stmt(td.elem_type, "_v.data[_i]", "_in_range");
            hb << "    }\n    cfire_c11_fmt_buf_append_bytes(_b, \"]\", 1u);\n";
        } else if (td.kind == frontend::TypeKind::Tuple) {
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"(\", 1u);\n";
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (i > 0) hb << "    cfire_c11_fmt_buf_append_bytes(_b, \", \", 2u);\n";
                hb << child_stmt(td.param_types[i], std::format("_v._{}", i), "_in_range");
            }
            if (td.param_types.size() == 1) hb << "    cfire_c11_fmt_buf_append_bytes(_b, \",\", 1u);\n";
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \")\", 1u);\n";
        } else if (td.kind == frontend::TypeKind::Optional) {
            hb << "    if (!_v.has_val) { cfire_c11_fmt_buf_append_bytes(_b, \"none\", 4u); }\n";
            hb << "    else { cfire_c11_fmt_buf_append_bytes(_b, \"some(\", 5u);\n";
            if (td.elem_type.is_valid() && !td.elem_type.is_void()) {
                hb << "    " << child_stmt(td.elem_type, "_v.value", "false");
            }
            hb << "        cfire_c11_fmt_buf_append_bytes(_b, \")\", 1u); }\n";
        } else if (td.kind == frontend::TypeKind::Fallible) {
            hb << "    if (!_v.is_ok) { cfire_c11_fmt_buf_append_bytes(_b, \"err(\", 4u);\n";
            hb << "        cfire_c11_fmt_buf_append_bytes(_b, _v.data.err.message.ptr, _v.data.err.message.len);\n";
            hb << "        cfire_c11_fmt_buf_append_bytes(_b, \")\", 1u); }\n";
            hb << "    else { cfire_c11_fmt_buf_append_bytes(_b, \"ok(\", 3u);\n";
            if (td.elem_type.is_valid() && !td.elem_type.is_void()) {
                hb << "    " << child_stmt(td.elem_type, "_v.data.ok", "false");
            }
            hb << "        cfire_c11_fmt_buf_append_bytes(_b, \")\", 1u); }\n";
        } else if (is_col_deque_type(tt_, tid)) {
            frontend::TypeId el_t = col_arg0(tt_, tid);
            std::string ec = c_type_name(el_t);
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"[\", 1u);\n";
            hb << "    size_t _len = (size_t)cfire_col_deque_length(_v);\n";
            hb << "    for (size_t _i = 0u; _i < _len; ++_i) {\n";
            hb << "        if (_i > 0u) cfire_c11_fmt_buf_append_bytes(_b, \", \", 2u);\n";
            hb << std::format("        const {}* _ep = (const {}*)cfire_col_deque_at_ptr(_v, _i);\n", ec, ec);
            hb << "        if (_ep) {\n    " << child_stmt(el_t, "(*_ep)", "false") << "        }\n";
            hb << "    }\n    cfire_c11_fmt_buf_append_bytes(_b, \"]\", 1u);\n";
        } else if (is_col_set_type(tt_, tid) || is_col_sorted_set_type(tt_, tid)) {
            const bool is_s = is_col_sorted_set_type(tt_, tid);
            frontend::TypeId el_t = col_arg0(tt_, tid);
            std::string ec = c_type_name(el_t);
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"{\", 1u);\n";
            hb << std::format("    cfire_col_iter_t _it = {}(_v);\n", is_s ? "cfire_col_sorted_set_iter_new" : "cfire_col_set_iter_new");
            hb << "    const void* _ep = NULL; bool _first = true;\n";
            hb << "    while (cfire_col_iter_next_elem(_it, &_ep)) {\n";
            hb << "        if (!_first) cfire_c11_fmt_buf_append_bytes(_b, \", \", 2u);\n        _first = false;\n";
            hb << "    " << child_stmt(el_t, std::format("(*(const {}*)_ep)", ec), "false");
            hb << "    }\n    cfire_col_iter_free(_it);\n    cfire_c11_fmt_buf_append_bytes(_b, \"}\", 1u);\n";
        } else if (is_col_map_type(tt_, tid) || is_col_sorted_map_type(tt_, tid)) {
            const bool is_s = is_col_sorted_map_type(tt_, tid);
            frontend::TypeId kt = col_arg0(tt_, tid);
            frontend::TypeId vt = col_arg1(tt_, tid);
            std::string kc = c_type_name(kt);
            std::string vc = c_type_name(vt);
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"{\", 1u);\n";
            hb << std::format("    cfire_col_iter_t _it = {}(_v);\n", is_s ? "cfire_col_sorted_map_iter_new" : "cfire_col_map_iter_new");
            hb << "    const void* _kp = NULL; const void* _vp = NULL; bool _first = true;\n";
            hb << "    while (cfire_col_iter_next_kv(_it, &_kp, &_vp)) {\n";
            hb << "        if (!_first) cfire_c11_fmt_buf_append_bytes(_b, \", \", 2u);\n        _first = false;\n";
            hb << "    " << child_stmt(kt, std::format("(*(const {}*)_kp)", kc), "false");
            hb << "        cfire_c11_fmt_buf_append_bytes(_b, \": \", 2u);\n";
            hb << "    " << child_stmt(vt, std::format("(*(const {}*)_vp)", vc), "false");
            hb << "    }\n    cfire_col_iter_free(_it);\n    cfire_c11_fmt_buf_append_bytes(_b, \"}\", 1u);\n";
        } else if (is_col_pq_type(tt_, tid) || is_col_minq_type(tt_, tid)) {
            frontend::TypeId el_t = col_arg0(tt_, tid);
            std::string ec = c_type_name(el_t);
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"[\", 1u);\n";
            hb << "    cfire_owned_vec _sv = cfire_col_pq_to_sorted_vec(_v);\n";
            hb << "    for (size_t _i = 0u; _i < _sv.len; ++_i) {\n";
            hb << "        if (_i > 0u) cfire_c11_fmt_buf_append_bytes(_b, \", \", 2u);\n";
            hb << "    " << child_stmt(el_t, std::format("((const {}*)_sv.ptr)[_i]", ec), "false");
            hb << "    }\n";
            if (el_t.is_valid() && type_needs_drop(el_t)) {
                std::string dfn = ensure_type_helpers(el_t);
                hb << std::format("    if (_sv.ptr) {{ for (size_t _i = 0u; _i < _sv.len; ++_i) {{ {}(&(({}*)_sv.ptr)[_i]); }} }}\n",
                    dfn, ec);
            }
            hb << std::format("    cfire_owned_vec_free(&_sv, sizeof({}));\n", ec);
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"]\", 1u);\n";
        } else if (is_map_entry_type(tt_, tid)) {
            hb << child_stmt(col_arg0(tt_, tid), "_v.key", "false");
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \": \", 2u);\n";
            hb << child_stmt(col_arg1(tt_, tid), "_v.value", "false");
        } else if (const auto* tfn = find_to_string_fn(tid)) {
            frontend::TypeId rvt = tfn->locals[*tfn->receiver_local].type;
            std::string arg_e = (tt_.get(rvt).kind == frontend::TypeKind::Borrow)
                ? "&_v"
                : ((type_needs_drop(tid) && !is_move_only_or_own_type(tid))
                    ? std::format("cfire_clone_{}(_v)", type_helper_tag(tid))
                    : "_v");
            hb << std::format("    cfire_c11_fmt_buf_append_owned(_b, {}({}));\n", fn_c_name_.at(tfn->sym), arg_e);
        } else if (const auto* em = resolve_enum_meta(tid)) {
            if (!em->is_tagged_union) {
                hb << "    const char* _ename = \"?\";\n    switch ((int32_t)_v) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    hb << std::format("        case {}: _ename = {}; break;\n", vi, c_escape_string(em->variants[vi].name));
                }
                hb << "        default: break;\n    }\n";
                hb << "    if (_in_range) cfire_c11_fmt_append_quoted_str(_b, _ename, strlen(_ename));\n"
                      "    else cfire_c11_fmt_buf_append_bytes(_b, _ename, strlen(_ename));\n";
            } else {
                hb << "    switch (_v.tag) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& v = em->variants[vi];
                    hb << std::format("        case {}: {{\n", vi);
                    if (v.payload_types.empty()) {
                        hb << std::format("            cfire_c11_fmt_buf_append_bytes(_b, {}, {}u);\n",
                            c_escape_string(v.name), v.name.size());
                    } else {
                        std::string pfx = v.name + "(";
                        hb << std::format("            cfire_c11_fmt_buf_append_bytes(_b, {}, {}u);\n",
                            c_escape_string(pfx), pfx.size());
                        for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                            if (pi > 0) hb << "            cfire_c11_fmt_buf_append_bytes(_b, \", \", 2u);\n";
                            hb << "        " << child_stmt(v.payload_types[pi], std::format("_v.payload.v{}._{}", vi, pi), "false");
                        }
                        hb << "            cfire_c11_fmt_buf_append_bytes(_b, \")\", 1u);\n";
                    }
                    hb << "            break;\n        }\n";
                }
                hb << "        default: cfire_c11_fmt_buf_append_bytes(_b, \"?\", 1u); break;\n    }\n";
            }
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args)) {
                std::string disp = frontend::CheckedFile::strip_pkg_mangle(sm->name);
                if (auto mp = disp.find("__mono_"); mp != std::string::npos) disp = disp.substr(0, mp);
                if (auto bp = disp.find('['); bp != std::string::npos) disp = disp.substr(0, bp);
                if (sm->fields.empty()) {
                    std::string s = disp + "{}";
                    hb << std::format("    cfire_c11_fmt_buf_append_bytes(_b, {}, {}u);\n", c_escape_string(s), s.size());
                } else {
                    std::string pfx = disp + "{";
                    hb << std::format("    cfire_c11_fmt_buf_append_bytes(_b, {}, {}u);\n", c_escape_string(pfx), pfx.size());
                    for (std::size_t fi2 = 0; fi2 < sm->fields.size(); ++fi2) {
                        const auto& fld = sm->fields[fi2];
                        std::string fp = (fi2 > 0 ? ", " : "") + fld.name + ": ";
                        hb << std::format("    cfire_c11_fmt_buf_append_bytes(_b, {}, {}u);\n", c_escape_string(fp), fp.size());
                        hb << child_stmt(fld.type, "_v." + c_ident(fld.name), "false");
                    }
                    hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"}\", 1u);\n";
                }
            } else {
                hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"<...>\", 5u);\n";
            }
        } else {
            hb << "    cfire_c11_fmt_buf_append_bytes(_b, \"<...>\", 5u);\n";
        }
        hb << "}\n\n";
        deferred_helpers_ << hb.str();
        return fn_nm;
    }

    void emit_fmt_append_val_buf_name(
        std::size_t fi,
        const ir::MirFn& fn,
        std::ostringstream& out,
        const std::string& buf_var,
        const ir::MirOperand& val_op,
        const ir::MirFmtSpec& spec,
        const ir::IrSpan& sp
    ) {
        std::string spec_init = std::format(
            "((cfire_fmt_spec){{ .fill = {}, .align = {}, .sign = {}, .type = {}, .alt = {}, .zero = {}, ._pad = 0, .width = {}, .prec = {} }})",
            static_cast<int>(static_cast<unsigned char>(spec.fill)),
            static_cast<int>(static_cast<unsigned char>(spec.align)),
            static_cast<int>(static_cast<unsigned char>(spec.sign)),
            static_cast<int>(static_cast<unsigned char>(spec.type)),
            spec.alt ? 1 : 0,
            spec.zero ? 1 : 0,
            spec.width,
            spec.prec);
        frontend::TypeId vt = operand_mir_type(fn, fn_locals_[fi], val_op);
        std::string val_s = emit_operand(fi, fn, val_op, out, sp, false);
        const auto& vd = tt_.get(vt);
        if (vt == frontend::TypeId::Str()) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str(cfire_c11_str_view_of({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::Borrow && vd.elem_type == frontend::TypeId::Str()) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str({}, {}));\n", buf_var, val_s, spec_init);
        } else if (vt == frontend::TypeId::Bool()) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_bool(({}) ? 1 : 0, {}));\n", buf_var, val_s, spec_init);
        } else if (vt == frontend::TypeId::Char()) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_c11_fmt_char_val((uint32_t)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::Float32) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_f32((float)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::Float64) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_f64((double)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::Uint8 || vd.kind == frontend::TypeKind::Uint16 ||
                   vd.kind == frontend::TypeKind::Uint32 || vd.kind == frontend::TypeKind::Uint64 ||
                   vd.kind == frontend::TypeKind::Usize || vd.kind == frontend::TypeKind::Byte) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_u64((uint64_t)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vd.kind == frontend::TypeKind::RawPtr || vd.kind == frontend::TypeKind::MutPtr) {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_ptr((const void*)({}), {}));\n", buf_var, val_s, spec_init);
        } else if (vt == frontend::TypeId::Error() || vd.name == "Error") {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str(cfire_c11_str_view_of(({}).message), {}));\n", buf_var, val_s, spec_init);
        } else if (is_json_value_type(tt_, vt)) {
            std::string js = fresh_tmp("_fjs");
            out << std::format("        cfire_owned_str {} = cfire_json_stringify_dynamic({}, 0);\n", js, val_s);
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str(cfire_c11_str_view_of({}), {}));\n", buf_var, js, spec_init);
            out << std::format("        cfire_owned_str_free(&{});\n", js);
        } else if (needs_fmt_helper_fn(vt)) {
            std::string ffn = ensure_fmt_helper(vt);
            out << std::format("        {}(&{}, {}, {});\n", ffn, buf_var, val_s, fmt_elem_top_in_range(vt) ? "true" : "false");
        } else if (const auto* em = resolve_enum_meta(vt)) {
            out << std::format("        {{ const char* _ename = \"?\"; int32_t _etag = {};\n",
                em->is_tagged_union ? std::format("({}).tag", val_s) : val_s);
            out << "          switch (_etag) {\n";
            for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                out << std::format("            case {}: _ename = {}; break;\n", vi, c_escape_string(em->variants[vi].name));
            }
            out << "            default: break;\n          }\n";
            out << std::format("          cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str((cfire_str_view){{ _ename, strlen(_ename) }}, {})); }}\n",
                buf_var, spec_init);
        } else {
            out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_i64((int64_t)({}), {}));\n", buf_var, val_s, spec_init);
        }
    }

    void emit_fmt_append_val(
        std::size_t fi,
        const ir::MirFn& fn,
        std::ostringstream& out,
        const ir::MirStmtFmtAppendVal& fv
    ) {
        emit_fmt_append_val_buf_name(fi, fn, out, std::format("_fmt_{}", fv.buf), fv.value, fv.spec, fv.span);
    }

    [[nodiscard]] auto emit_eq_ne_expr(
        bool is_ne,
        frontend::TypeId lt,
        frontend::TypeId rt,
        const ir::MirOperand& lop,
        const ir::MirOperand& rop,
        const std::string& ls,
        const std::string& rs
    ) -> std::string {
        const auto& ltd = tt_.get(lt);
        const auto& rtd = tt_.get(rt);
        auto is_unsigned_kind = [](frontend::TypeKind k) {
            return k == frontend::TypeKind::Uint8 || k == frontend::TypeKind::Uint16 ||
                   k == frontend::TypeKind::Uint32 || k == frontend::TypeKind::Uint64 ||
                   k == frontend::TypeKind::Usize || k == frontend::TypeKind::Byte;
        };
        auto is_signed_kind = [](frontend::TypeKind k) {
            return k == frontend::TypeKind::Int8 || k == frontend::TypeKind::Int16 ||
                   k == frontend::TypeKind::Int32 || k == frontend::TypeKind::Int64 ||
                   k == frontend::TypeKind::Isize;
        };
        auto is_str_like = [](const frontend::TypeDesc& td, frontend::TypeId t) {
            return t == frontend::TypeId::Str() || (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str());
        };
        auto as_owned_str = [&](const std::string& s, const frontend::TypeDesc& td) {
            return (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str())
                ? std::format("cfire_c11_str_borrow_view({})", s)
                : s;
        };
        if (is_str_like(ltd, lt) && is_str_like(rtd, rt)) {
            std::string a = as_owned_str(ls, ltd);
            std::string c = as_owned_str(rs, rtd);
            return is_ne ? std::format("!cfire_c11_str_eq({}, {})", a, c)
                         : std::format("cfire_c11_str_eq({}, {})", a, c);
        }
        if (ltd.kind == frontend::TypeKind::Optional || rtd.kind == frontend::TypeKind::Optional) {
            if (std::holds_alternative<ir::MirConstNone>(rop)) {
                return std::format("(({}).has_val {} 0)", ls, is_ne ? "!=" : "==");
            }
            if (std::holds_alternative<ir::MirConstNone>(lop)) {
                return std::format("(({}).has_val {} 0)", rs, is_ne ? "!=" : "==");
            }
            std::string al = ls;
            std::string ar = rs;
            frontend::TypeId cmp_t = lt;
            if (ltd.kind == frontend::TypeKind::Optional && rtd.kind != frontend::TypeKind::Optional) {
                ar = coerce_value_to_type(rs, rt, lt);
                cmp_t = lt;
            } else if (rtd.kind == frontend::TypeKind::Optional && ltd.kind != frontend::TypeKind::Optional) {
                al = coerce_value_to_type(ls, lt, rt);
                cmp_t = rt;
            }
            std::string eq_e = emit_eq_cmp_expr(cmp_t, al, ar);
            return is_ne ? ("!(" + eq_e + ")") : eq_e;
        }
        if (needs_eq_helper(lt) || needs_eq_helper(rt) || is_json_value_type(tt_, lt) || is_json_value_type(tt_, rt)) {
            frontend::TypeId cmp_t = (needs_eq_helper(lt) || is_json_value_type(tt_, lt)) ? lt : rt;
            std::string eq_e = emit_eq_cmp_expr(cmp_t, ls, rs);
            return is_ne ? ("!(" + eq_e + ")") : eq_e;
        }
        if (is_signed_kind(ltd.kind) && is_unsigned_kind(rtd.kind)) {
            return is_ne ? std::format("((int64_t)({}) < 0 || (uint64_t)((int64_t)({})) != (uint64_t)({}))", ls, ls, rs)
                         : std::format("((int64_t)({}) >= 0 && (uint64_t)((int64_t)({})) == (uint64_t)({}))", ls, ls, rs);
        }
        if (is_unsigned_kind(ltd.kind) && is_signed_kind(rtd.kind)) {
            return is_ne ? std::format("((int64_t)({}) < 0 || (uint64_t)({}) != (uint64_t)((int64_t)({})))", rs, ls, rs)
                         : std::format("((int64_t)({}) >= 0 && (uint64_t)({}) == (uint64_t)((int64_t)({})))", rs, ls, rs);
        }
        return std::format("(({}) {} ({}))", ls, is_ne ? "!=" : "==", rs);
    }

    void emit_binary_rvalue(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirPlace& dst,
        frontend::TypeId dst_t,
        const ir::MirRvBinary& b,
        std::ostringstream& out,
        const ir::IrSpan& sp
    ) {
        frontend::TypeId lt = operand_mir_type(fn, fn_locals_[fi], b.left);
        frontend::TypeId rt = operand_mir_type(fn, fn_locals_[fi], b.right);
        std::string ls = emit_operand(fi, fn, b.left, out, sp, false);
        std::string rs = emit_operand(fi, fn, b.right, out, sp, false);
        std::string fesc = c_escape_string(sp.source_path);
        const auto& ltd = tt_.get(lt);
        const auto& rtd = tt_.get(rt);

        auto is_unsigned_kind = [](frontend::TypeKind k) {
            return k == frontend::TypeKind::Uint8 || k == frontend::TypeKind::Uint16 ||
                   k == frontend::TypeKind::Uint32 || k == frontend::TypeKind::Uint64 ||
                   k == frontend::TypeKind::Usize || k == frontend::TypeKind::Byte;
        };
        auto is_signed_kind = [](frontend::TypeKind k) {
            return k == frontend::TypeKind::Int8 || k == frontend::TypeKind::Int16 ||
                   k == frontend::TypeKind::Int32 || k == frontend::TypeKind::Int64 ||
                   k == frontend::TypeKind::Isize;
        };
        auto is_str_like = [](const frontend::TypeDesc& td, frontend::TypeId t) {
            return t == frontend::TypeId::Str() || (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str());
        };
        auto as_owned_str = [&](const std::string& s, frontend::TypeId t, const frontend::TypeDesc& td) {
            return (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str())
                ? std::format("cfire_c11_str_borrow_view({})", s)
                : ((void)t, s);
        };

        std::string expr;
        if (b.str_concat || (b.op == "+" && (is_str_like(ltd, lt) || is_str_like(rtd, rt)))) {
            expr = std::format("cfire_c11_str_concat({}, {})", as_owned_str(ls, lt, ltd), as_owned_str(rs, rt, rtd));
        } else if (b.op == "==" || b.op == "!=") {
            expr = emit_eq_ne_expr(b.op == "!=", lt, rt, b.left, b.right, ls, rs);
        } else if ((b.op == "<" || b.op == "<=" || b.op == ">" || b.op == ">=") &&
                   is_str_like(ltd, lt) && is_str_like(rtd, rt)) {
            std::string a = as_owned_str(ls, lt, ltd);
            std::string c = as_owned_str(rs, rt, rtd);
            expr = std::format("(cfire_c11_str_cmp({}, {}) {} 0)", a, c, b.op);
        } else if ((b.op == "<" || b.op == "<=" || b.op == ">" || b.op == ">=") &&
                   (needs_cmp_helper(lt) || needs_cmp_helper(rt))) {
            frontend::TypeId cmp_t = needs_cmp_helper(lt) ? lt : rt;
            expr = std::format("({} {} 0)", emit_cmp_expr(cmp_t, ls, rs), b.op);
        } else if (ltd.kind == frontend::TypeKind::Float32 || ltd.kind == frontend::TypeKind::Float64 ||
                   rtd.kind == frontend::TypeKind::Float32 || rtd.kind == frontend::TypeKind::Float64) {
            if (b.op == "%") {
                expr = (ltd.kind == frontend::TypeKind::Float32 && rtd.kind == frontend::TypeKind::Float32)
                    ? std::format("fmodf((float)({}), (float)({}))", ls, rs)
                    : std::format("fmod((double)({}), (double)({}))", ls, rs);
            } else {
                expr = std::format("(({}) {} ({}))", ls, b.op, rs);
            }
        } else if (b.op == "<" || b.op == "<=" || b.op == ">" || b.op == ">=") {
            if (is_signed_kind(ltd.kind) && is_unsigned_kind(rtd.kind)) {
                if (b.op == "<") expr = std::format("((int64_t)({}) < 0 || (uint64_t)((int64_t)({})) < (uint64_t)({}))", ls, ls, rs);
                else if (b.op == "<=") expr = std::format("((int64_t)({}) < 0 || (uint64_t)((int64_t)({})) <= (uint64_t)({}))", ls, ls, rs);
                else if (b.op == ">") expr = std::format("((int64_t)({}) >= 0 && (uint64_t)((int64_t)({})) > (uint64_t)({}))", ls, ls, rs);
                else expr = std::format("((int64_t)({}) >= 0 && (uint64_t)((int64_t)({})) >= (uint64_t)({}))", ls, ls, rs);
            } else if (is_unsigned_kind(ltd.kind) && is_signed_kind(rtd.kind)) {
                if (b.op == "<") expr = std::format("((int64_t)({}) >= 0 && (uint64_t)({}) < (uint64_t)((int64_t)({})))", rs, ls, rs);
                else if (b.op == "<=") expr = std::format("((int64_t)({}) >= 0 && (uint64_t)({}) <= (uint64_t)((int64_t)({})))", rs, ls, rs);
                else if (b.op == ">") expr = std::format("((int64_t)({}) < 0 || (uint64_t)({}) > (uint64_t)((int64_t)({})))", rs, ls, rs);
                else expr = std::format("((int64_t)({}) < 0 || (uint64_t)({}) >= (uint64_t)((int64_t)({})))", rs, ls, rs);
            } else {
                expr = std::format("(({}) {} ({}))", ls, b.op, rs);
            }
        } else if (is_unsigned_kind(ltd.kind) || is_unsigned_kind(dst_t.is_valid() ? tt_.get(dst_t).kind : frontend::TypeKind::Unknown)) {
            unsigned width = (dst_t == frontend::TypeId::Uint8() || dst_t == frontend::TypeId::Byte()) ? 8u
                : (dst_t == frontend::TypeId::Uint16() ? 16u : (dst_t == frontend::TypeId::Uint32() ? 32u : 64u));
            uint64_t mask = (width == 64u) ? UINT64_MAX : ((UINT64_C(1) << width) - 1u);
            if (b.op == "+") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_add_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_unsigned_val((uint64_t)({}) + (uint64_t)({}), {}ULL, \"+\", {}, {})", ls, rs, mask, fesc, sp.line);
            } else if (b.op == "-") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_sub_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_unsigned_val((uint64_t)({}) - (uint64_t)({}), {}ULL, \"-\", {}, {})", ls, rs, mask, fesc, sp.line);
            } else if (b.op == "*") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_mul_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_unsigned_val((uint64_t)({}) * (uint64_t)({}), {}ULL, \"*\", {}, {})", ls, rs, mask, fesc, sp.line);
            } else if (b.op == "/") {
                expr = std::format("cfire_c11_div_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line);
            } else if (b.op == "%") {
                expr = std::format("cfire_c11_mod_u64((uint64_t)({}), (uint64_t)({}), {}, {})", ls, rs, fesc, sp.line);
            } else if (b.op == "<<") {
                expr = std::format("(cfire_c11_shl_u64((uint64_t)({}), (uint64_t)({}), {}u, {}, {}) & {}ULL)", ls, rs, width, fesc, sp.line, mask);
            } else if (b.op == ">>") {
                expr = std::format("cfire_c11_shr_u64((uint64_t)({}), (uint64_t)({}), {}u, {}, {})", ls, rs, width, fesc, sp.line);
            } else {
                expr = std::format("((uint64_t)({}) {} (uint64_t)({}))", ls, b.op, rs);
            }
            if (dst_t.is_valid() && !dst_t.is_void() && dst_t != frontend::TypeId::Bool()) {
                expr = std::format("(({})({}))", c_type_name(dst_t), expr);
            }
        } else {
            unsigned width = (dst_t == frontend::TypeId::Int8()) ? 8u
                : (dst_t == frontend::TypeId::Int16() ? 16u : (dst_t == frontend::TypeId::Int32() ? 32u : 64u));
            int64_t lo = (width == 8u) ? -128 : ((width == 16u) ? -32768 : INT32_MIN);
            int64_t hi = (width == 8u) ? 127 : ((width == 16u) ? 32767 : INT32_MAX);
            if (b.op == "+") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_add_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_signed_val((int64_t)({}) + (int64_t)({}), {}LL, {}LL, \"+\", {}, {})", ls, rs, lo, hi, fesc, sp.line);
            } else if (b.op == "-") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_sub_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_signed_val((int64_t)({}) - (int64_t)({}), {}LL, {}LL, \"-\", {}, {})", ls, rs, lo, hi, fesc, sp.line);
            } else if (b.op == "*") {
                expr = (width == 64u)
                    ? std::format("cfire_c11_mul_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line)
                    : std::format("cfire_c11_checked_signed_val((int64_t)({}) * (int64_t)({}), {}LL, {}LL, \"*\", {}, {})", ls, rs, lo, hi, fesc, sp.line);
            } else if (b.op == "/") {
                expr = std::format("cfire_c11_div_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line);
            } else if (b.op == "%") {
                expr = std::format("cfire_c11_mod_i64((int64_t)({}), (int64_t)({}), {}, {})", ls, rs, fesc, sp.line);
            } else if (b.op == "<<") {
                expr = std::format("cfire_c11_shl_i64((int64_t)({}), (int64_t)({}), {}u, {}, {})", ls, rs, width, fesc, sp.line);
            } else if (b.op == ">>") {
                expr = std::format("cfire_c11_shr_i64((int64_t)({}), (int64_t)({}), {}u, {}, {})", ls, rs, width, fesc, sp.line);
            } else {
                expr = std::format("(({}) {} ({}))", ls, b.op, rs);
            }
            if (dst_t.is_valid() && !dst_t.is_void() && dst_t != frontend::TypeId::Bool()) {
                expr = std::format("(({})({}))", c_type_name(dst_t), expr);
            }
        }
        out << emit_assign_to_place(fi, fn, dst, dst_t, expr, out, sp);
    }

    [[nodiscard]] auto emit_checked_scalar_cast_expr(
        const std::string& val,
        frontend::TypeId st,
        frontend::TypeId dt,
        std::string_view op_name,
        const std::string& fesc,
        int line
    ) -> std::string {
        const auto& std_ = tt_.get(st);
        const auto& dtd = tt_.get(dt);
        std::string dc = c_type_name(dt);
        if (op_name == "wrapping_as") {
            return std::format("(({})({}))", dc, val);
        }
        if (dtd.kind == frontend::TypeKind::Float32 || dtd.kind == frontend::TypeKind::Float64) {
            return std::format("(({})({}))", dc, val);
        }
        if (std_.kind == frontend::TypeKind::Float32 || std_.kind == frontend::TypeKind::Float64) {
            bool is_u = (dtd.kind == frontend::TypeKind::Uint8 || dtd.kind == frontend::TypeKind::Uint16 ||
                         dtd.kind == frontend::TypeKind::Uint32 || dtd.kind == frontend::TypeKind::Uint64 ||
                         dtd.kind == frontend::TypeKind::Usize || dtd.kind == frontend::TypeKind::Byte ||
                         dtd.kind == frontend::TypeKind::Char);
            if (is_u) {
                uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                    : (dt == frontend::TypeId::Uint16() ? 65535ULL
                    : (dt == frontend::TypeId::Uint32() || dt == frontend::TypeId::Char() ? 4294967295ULL : UINT64_MAX));
                return std::format("(({})cfire_c11_f64_to_unsigned((double)({}), {}ULL, {}, {}))", dc, val, hi, fesc, line);
            }
            std::string lo_s = (dt == frontend::TypeId::Int8()) ? "-128LL" : (dt == frontend::TypeId::Int16() ? "-32768LL" : (dt == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
            std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
            return std::format("(({})cfire_c11_f64_to_signed((double)({}), {}, {}, {}, {}))", dc, val, lo_s, hi_s, fesc, line);
        }
        if (op_name == "byte_cast" || op_name == "char_cast" || dtd.kind != frontend::TypeKind::Bool) {
            bool dst_u = (dtd.kind == frontend::TypeKind::Uint8 || dtd.kind == frontend::TypeKind::Uint16 ||
                          dtd.kind == frontend::TypeKind::Uint32 || dtd.kind == frontend::TypeKind::Uint64 ||
                          dtd.kind == frontend::TypeKind::Usize || dtd.kind == frontend::TypeKind::Byte ||
                          dtd.kind == frontend::TypeKind::Char);
            bool src_u = (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                          std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                          std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte ||
                          std_.kind == frontend::TypeKind::Char);
            if (!src_u && dst_u) {
                uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                    : (dt == frontend::TypeId::Uint16() ? 65535ULL
                    : (dt == frontend::TypeId::Uint32() ? 4294967295ULL
                    : (dt == frontend::TypeId::Char() ? 0x10FFFFULL : UINT64_MAX)));
                return std::format("(({})cfire_c11_narrow_s2u((int64_t)({}), {}ULL, {}, {}))", dc, val, hi, fesc, line);
            }
            if (src_u && !dst_u) {
                std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
                return std::format("(({})cfire_c11_narrow_u2s((uint64_t)({}), {}, {}, {}))", dc, val, hi_s, fesc, line);
            }
            if (dst_u && src_u) {
                uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                    : (dt == frontend::TypeId::Uint16() ? 65535ULL
                    : (dt == frontend::TypeId::Uint32() ? 4294967295ULL
                    : (dt == frontend::TypeId::Char() ? 0x10FFFFULL : UINT64_MAX)));
                return std::format("(({})cfire_c11_narrow_u2u((uint64_t)({}), {}ULL, {}, {}))", dc, val, hi, fesc, line);
            }
            std::string lo_s = (dt == frontend::TypeId::Int8()) ? "-128LL" : (dt == frontend::TypeId::Int16() ? "-32768LL" : (dt == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
            std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
            return std::format("(({})cfire_c11_narrow_signed((int64_t)({}), {}, {}, {}, {}))", dc, val, lo_s, hi_s, fesc, line);
        }
        return std::format("(({})({}))", dc, val);
    }

    void emit_assign_stmt(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirStmtAssign& asg,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        frontend::TypeId dst_t = place_mir_type(fn, lmap, asg.place);
        std::string fesc = c_escape_string(asg.span.source_path);

        if (const auto* uv = std::get_if<ir::MirRvUse>(&asg.rvalue)) {
            if (std::holds_alternative<ir::MirConstNone>(uv->operand) &&
                dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional) {
                std::string z = std::format("(({}){{0}})", c_type_name(dst_t));
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, z, out, asg.span);
                return;
            }
            frontend::TypeId src_t = operand_mir_type(fn, lmap, uv->operand);
            bool dst_is_borrow = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Borrow) ||
                                 (asg.place.projections.empty() && asg.place.base < fn.locals.size() &&
                                  fn.locals[asg.place.base].ownership == ir::MirOwnershipKind::Borrow);
            std::string val = emit_operand(fi, fn, uv->operand, out, asg.span, !dst_is_borrow);
            val = coerce_value_to_type(val, src_t, dst_t);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, val, out, asg.span);
            return;
        }
        if (const auto* mo = std::get_if<ir::MirRvMaterializeOwned>(&asg.rvalue)) {
            frontend::TypeId st = operand_mir_type(fn, lmap, mo->operand);
            const bool src_is_borrow_str = st.is_valid() && tt_.get(st).kind == frontend::TypeKind::Borrow &&
                                           tt_.get(st).elem_type == frontend::TypeId::Str();
            std::string val = emit_operand(fi, fn, mo->operand, out, asg.span, !src_is_borrow_str);
            if (mo->is_text || dst_t == frontend::TypeId::Str()) {
                if (src_is_borrow_str) {
                    val = std::format("cfire_c11_str_materialize_view({})", val);
                } else if (st.is_valid() && tt_.get(st).kind == frontend::TypeKind::Borrow) {
                    val = std::format("cfire_c11_str_materialize_view({})", val);
                } else {
                    val = std::format("cfire_c11_str_materialize({})", val);
                }
            } else if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Slice) {
                frontend::TypeId el = slice_elem_type(dst_t);
                std::string ec = c_type_name(el);
                val = std::format("cfire_c11_vec_materialize_owned({}, sizeof({}), _Alignof({}))", val, ec, ec);
            }
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, val, out, asg.span);
            return;
        }
        if (const auto* un = std::get_if<ir::MirRvUnary>(&asg.rvalue)) {
            frontend::TypeId ot = operand_mir_type(fn, lmap, un->operand);
            std::string expr;
            if (un->op == "-") {
                if (const auto* ci = std::get_if<ir::MirConstInt>(&un->operand)) {
                    if (auto uval = parse_mir_const_int_u64(ci->value)) {
                        if (*uval == 9223372036854775808ULL) {
                            expr = (dst_t.is_valid() && dst_t != frontend::TypeId::Int64())
                                ? std::format("(({})INT64_MIN)", c_type_name(dst_t))
                                : std::string("INT64_MIN");
                        } else if (*uval <= static_cast<std::uint64_t>(INT64_MAX)) {
                            std::int64_t sv = static_cast<std::int64_t>(*uval);
                            expr = (dst_t.is_valid() && dst_t != frontend::TypeId::Int64())
                                ? std::format("(({})(-((int64_t){}LL)))", c_type_name(dst_t), sv)
                                : std::format("(-((int64_t){}LL))", sv);
                        } else {
                            std::string cl = format_mir_signed_int_literal(ci->value);
                            expr = (dst_t.is_valid() && dst_t != frontend::TypeId::Int64())
                                ? std::format("(({})(-((int64_t){})))", c_type_name(dst_t), cl)
                                : std::format("(-((int64_t){}))", cl);
                        }
                    } else {
                        std::string cl = format_mir_signed_int_literal(ci->value);
                        expr = (dst_t.is_valid() && dst_t != frontend::TypeId::Int64())
                            ? std::format("(({})(-((int64_t){})))", c_type_name(dst_t), cl)
                            : std::format("(-((int64_t){}))", cl);
                    }
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                    return;
                }
                std::string val = emit_operand(fi, fn, un->operand, out, asg.span);
                const auto& otd = tt_.get(ot);
                if (otd.kind == frontend::TypeKind::Float32 || otd.kind == frontend::TypeKind::Float64) {
                    expr = std::format("(-({}))", val);
                } else if (ot == frontend::TypeId::Int64()) {
                    expr = std::format("cfire_c11_neg_i64((int64_t)({}), {}, {})", val, fesc, asg.span.line);
                } else {
                    expr = std::format("(({})cfire_c11_neg_i64((int64_t)({}), {}, {}))", c_type_name(dst_t), val, fesc, asg.span.line);
                }
            } else {
                std::string val = emit_operand(fi, fn, un->operand, out, asg.span);
                expr = std::format("({}({}))", un->op, val);
            }
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            return;
        }
        if (const auto* b = std::get_if<ir::MirRvBinary>(&asg.rvalue)) {
            emit_binary_rvalue(fi, fn, asg.place, dst_t, *b, out, asg.span);
            return;
        }
        if (const auto* ca = std::get_if<ir::MirRvCast>(&asg.rvalue)) {
            frontend::TypeId st = operand_mir_type(fn, lmap, ca->operand);
            frontend::TypeId dt = ca->target_type.is_valid() ? ca->target_type : dst_t;
            std::string val = emit_operand(fi, fn, ca->operand, out, asg.span, false);
            std::string dc = c_type_name(dt);
            const auto& dtd = tt_.get(dt);
            const auto& std_ = tt_.get(st);
            std::string expr;
            if (ca->op == "try_as") {
                frontend::TypeId it = (dtd.kind == frontend::TypeKind::Optional && dtd.elem_type.is_valid()) ? dtd.elem_type : dt;
                const auto& itd = tt_.get(it);
                std::string ic = c_type_name(it);
                std::string oc = (dtd.kind == frontend::TypeKind::Optional) ? dc : c_type_name(dst_t);
                std::string ov = fresh_tmp("_try");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                bool dst_u = (itd.kind == frontend::TypeKind::Uint8 || itd.kind == frontend::TypeKind::Uint16 ||
                              itd.kind == frontend::TypeKind::Uint32 || itd.kind == frontend::TypeKind::Uint64 ||
                              itd.kind == frontend::TypeKind::Usize || itd.kind == frontend::TypeKind::Byte ||
                              itd.kind == frontend::TypeKind::Char);
                bool src_u = (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                              std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                              std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte ||
                              std_.kind == frontend::TypeKind::Char);
                if (std_.kind == frontend::TypeKind::Float32 || std_.kind == frontend::TypeKind::Float64) {
                    if (dst_u) {
                        uint64_t hi = (it == frontend::TypeId::Uint8() || it == frontend::TypeId::Byte()) ? 255ULL
                            : (it == frontend::TypeId::Uint16() ? 65535ULL
                            : (it == frontend::TypeId::Uint32() || it == frontend::TypeId::Char() ? 4294967295ULL : UINT64_MAX));
                        std::string iv = fresh_tmp("_tiu");
                        out << std::format("        uint64_t {} = 0; if (cfire_c11_try_f64_to_unsigned((double)({}), {}ULL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                            iv, val, hi, iv, ov, ov, ic, iv);
                    } else {
                        int64_t lo = (it == frontend::TypeId::Int8()) ? -128LL : (it == frontend::TypeId::Int16() ? -32768LL : (it == frontend::TypeId::Int32() ? INT32_MIN : INT64_MIN));
                        int64_t hi = (it == frontend::TypeId::Int8()) ? 127LL : (it == frontend::TypeId::Int16() ? 32767LL : (it == frontend::TypeId::Int32() ? INT32_MAX : INT64_MAX));
                        std::string iv = fresh_tmp("_tis");
                        out << std::format("        int64_t {} = 0; if (cfire_c11_try_f64_to_signed((double)({}), {}LL, {}LL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                            iv, val, lo, hi, iv, ov, ov, ic, iv);
                    }
                } else if (!src_u && dst_u) {
                    uint64_t hi = (it == frontend::TypeId::Uint8() || it == frontend::TypeId::Byte()) ? 255ULL
                        : (it == frontend::TypeId::Uint16() ? 65535ULL
                        : (it == frontend::TypeId::Uint32() ? 4294967295ULL : (it == frontend::TypeId::Char() ? 0x10FFFFULL : UINT64_MAX)));
                    std::string iv = fresh_tmp("_tiu");
                    out << std::format("        uint64_t {} = 0; if (cfire_c11_try_s2u((int64_t)({}), {}ULL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                        iv, val, hi, iv, ov, ov, ic, iv);
                } else if (src_u && !dst_u) {
                    int64_t hi = (it == frontend::TypeId::Int8()) ? 127LL : (it == frontend::TypeId::Int16() ? 32767LL : (it == frontend::TypeId::Int32() ? INT32_MAX : INT64_MAX));
                    std::string iv = fresh_tmp("_tis");
                    out << std::format("        int64_t {} = 0; if (cfire_c11_try_u2s((uint64_t)({}), {}LL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                        iv, val, hi, iv, ov, ov, ic, iv);
                } else if (dst_u && src_u) {
                    uint64_t hi = (it == frontend::TypeId::Uint8() || it == frontend::TypeId::Byte()) ? 255ULL
                        : (it == frontend::TypeId::Uint16() ? 65535ULL
                        : (it == frontend::TypeId::Uint32() ? 4294967295ULL : (it == frontend::TypeId::Char() ? 0x10FFFFULL : UINT64_MAX)));
                    std::string iv = fresh_tmp("_tiu");
                    out << std::format("        uint64_t {} = 0; if (cfire_c11_try_u2u((uint64_t)({}), {}ULL, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                        iv, val, hi, iv, ov, ov, ic, iv);
                } else {
                    std::string iv = fresh_tmp("_tis");
                    std::string lo_s = (it == frontend::TypeId::Int8()) ? "-128LL" : (it == frontend::TypeId::Int16() ? "-32768LL" : (it == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
                    std::string hi_s = (it == frontend::TypeId::Int8()) ? "127LL" : (it == frontend::TypeId::Int16() ? "32767LL" : (it == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
                    out << std::format("        int64_t {} = 0; if (cfire_c11_try_signed((int64_t)({}), {}, {}, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                        iv, val, lo_s, hi_s, iv, ov, ov, ic, iv);
                }
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, ov, out, asg.span);
                return;
            }
            if (ca->op == "str_cast" || dt == frontend::TypeId::Str()) {
                const std::string def_spec = "((cfire_fmt_spec){ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 })";
                if (st == frontend::TypeId::Str() || tt_.get(st).name == "path" || tt_.get(st).name == "fs.Path" || tt_.get(st).name == "fs::Path") expr = std::format("cfire_c11_str_copy_if_owned({})", val);
                else if (std_.kind == frontend::TypeKind::Slice && (std_.elem_type == frontend::TypeId::Byte() || std_.elem_type == frontend::TypeId::Uint8())) {
                    std::string sv = fresh_tmp("_bs2s");
                    out << std::format("        cfire_owned_vec {} = {};\n", sv, val);
                    expr = std::format("cfire_owned_str_copy({}.ptr ? (const char*)({}.ptr) : \"\", {}.len)", sv, sv, sv);
                } else if (std_.kind == frontend::TypeKind::Array && (std_.elem_type == frontend::TypeId::Byte() || std_.elem_type == frontend::TypeId::Uint8())) {
                    std::string av = fresh_tmp("_ba2s");
                    out << std::format("        {} {} = {};\n", c_type_name(st), av, val);
                    expr = std::format("cfire_owned_str_copy((const char*)({}.data), {}u)", av, std_.array_len);
                }
                else if (std_.kind == frontend::TypeKind::Borrow && std_.elem_type == frontend::TypeId::Str()) expr = std::format("cfire_c11_str_materialize_view({})", val);
                else if ((std_.kind == frontend::TypeKind::RawPtr || std_.kind == frontend::TypeKind::MutPtr) &&
                         std_.elem_type.is_valid() && tt_.get(std_.elem_type).name == "c_char") expr = std::format("cfire_c11_str_from_cstr((const char*)({}))", val);
                else if (st == frontend::TypeId::Char()) expr = std::format("cfire_c11_fmt_char_val((uint32_t)({}), {})", val, def_spec);
                else if (st == frontend::TypeId::Bool()) expr = std::format("cfire_fmt_bool(({}) ? 1 : 0, {})", val, def_spec);
                else if (resolve_enum_meta(st) != nullptr) {
                    std::string fnh = ensure_fmt_helper(st);
                    std::string fb = fresh_tmp("_esb");
                    out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", fb);
                    out << std::format("        {}(&{}, {}, false);\n", fnh, fb, val);
                    expr = std::format("cfire_c11_fmt_buf_finish(&{})", fb);
                } else if (std_.kind == frontend::TypeKind::Float32) expr = std::format("cfire_fmt_f32((float)({}), {})", val, def_spec);
                else if (std_.kind == frontend::TypeKind::Float64) expr = std::format("cfire_fmt_f64((double)({}), {})", val, def_spec);
                else if (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                         std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                         std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte) {
                    expr = std::format("cfire_fmt_u64((uint64_t)({}), {})", val, def_spec);
                } else if (const auto* tfn = find_to_string_fn(st)) {
                    std::string sv = fresh_tmp("_tsv");
                    out << std::format("        {} {} = {};\n", c_type_name(st), sv, val);
                    frontend::TypeId rvt = tfn->locals[*tfn->receiver_local].type;
                    std::string arg_e = (tt_.get(rvt).kind == frontend::TypeKind::Borrow)
                        ? ("&" + sv)
                        : ((type_needs_drop(st) && !is_move_only_or_own_type(st))
                            ? std::format("cfire_clone_{}({})", type_helper_tag(st), sv)
                            : sv);
                    expr = std::format("{}({})", fn_c_name_.at(tfn->sym), arg_e);
                } else {
                    expr = std::format("cfire_fmt_i64((int64_t)({}), {})", val, def_spec);
                }
            } else if (ca->op == "wrapping_as") {
                expr = std::format("(({})({}))", dc, val);
            } else if (ca->op == "saturating_as") {
                if (std_.kind == frontend::TypeKind::Float32 || std_.kind == frontend::TypeKind::Float64) {
                    if (dtd.kind == frontend::TypeKind::Uint8 || dtd.kind == frontend::TypeKind::Uint16 ||
                        dtd.kind == frontend::TypeKind::Uint32 || dtd.kind == frontend::TypeKind::Uint64 ||
                        dtd.kind == frontend::TypeKind::Usize || dtd.kind == frontend::TypeKind::Byte) {
                        uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                            : (dt == frontend::TypeId::Uint16() ? 65535ULL : (dt == frontend::TypeId::Uint32() ? 4294967295ULL : UINT64_MAX));
                        expr = std::format("(({})(isnan((double)({})) || (double)({}) <= 0.0 ? 0ULL : ((double)({}) >= (double){}ULL ? {}ULL : (uint64_t)trunc((double)({})))))",
                            dc, val, val, val, hi, hi, val);
                    } else if (dtd.kind == frontend::TypeKind::Float32 || dtd.kind == frontend::TypeKind::Float64) {
                        expr = std::format("(({})({}))", dc, val);
                    } else {
                        std::string lo_s = (dt == frontend::TypeId::Int8()) ? "-128LL" : (dt == frontend::TypeId::Int16() ? "-32768LL" : (dt == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
                        std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
                        expr = std::format("(({})(isnan((double)({})) ? 0LL : ((double)({}) <= (double){} ? {} : ((double)({}) >= (double){} ? {} : (int64_t)trunc((double)({}))))))",
                            dc, val, val, lo_s, lo_s, val, hi_s, hi_s, val);
                    }
                } else {
                    if (dtd.kind == frontend::TypeKind::Uint8 || dtd.kind == frontend::TypeKind::Uint16 ||
                        dtd.kind == frontend::TypeKind::Uint32 || dtd.kind == frontend::TypeKind::Uint64 ||
                        dtd.kind == frontend::TypeKind::Usize || dtd.kind == frontend::TypeKind::Byte) {
                        uint64_t hi = (dt == frontend::TypeId::Uint8() || dt == frontend::TypeId::Byte()) ? 255ULL
                            : (dt == frontend::TypeId::Uint16() ? 65535ULL : (dt == frontend::TypeId::Uint32() ? 4294967295ULL : UINT64_MAX));
                        bool su = (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                                   std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                                   std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte);
                        if (su) expr = std::format("(({})((uint64_t)({}) > {}ULL ? {}ULL : (uint64_t)({})))", dc, val, hi, hi, val);
                        else expr = std::format("(({})((int64_t)({}) < 0 ? 0ULL : ((uint64_t)({}) > {}ULL ? {}ULL : (uint64_t)({}))))", dc, val, val, hi, hi, val);
                    } else {
                        std::string lo_s = (dt == frontend::TypeId::Int8()) ? "-128LL" : (dt == frontend::TypeId::Int16() ? "-32768LL" : (dt == frontend::TypeId::Int32() ? "INT32_MIN" : "INT64_MIN"));
                        std::string hi_s = (dt == frontend::TypeId::Int8()) ? "127LL" : (dt == frontend::TypeId::Int16() ? "32767LL" : (dt == frontend::TypeId::Int32() ? "INT32_MAX" : "INT64_MAX"));
                        bool su = (std_.kind == frontend::TypeKind::Uint8 || std_.kind == frontend::TypeKind::Uint16 ||
                                   std_.kind == frontend::TypeKind::Uint32 || std_.kind == frontend::TypeKind::Uint64 ||
                                   std_.kind == frontend::TypeKind::Usize || std_.kind == frontend::TypeKind::Byte);
                        if (su) expr = std::format("(({})((uint64_t)({}) > (uint64_t){} ? {} : (int64_t)({})))", dc, val, hi_s, hi_s, val);
                        else expr = std::format("(({})((int64_t)({}) < {} ? {} : ((int64_t)({}) > {} ? {} : (int64_t)({}))))", dc, val, lo_s, lo_s, val, hi_s, hi_s, val);
                    }
                }
            } else {
                expr = emit_checked_scalar_cast_expr(val, st, dt, ca->op, fesc, asg.span.line);
            }
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            return;
        }
        if (const auto* ms = std::get_if<ir::MirRvMakeStruct>(&asg.rvalue)) {
            if (is_col_container_type(tt_, dst_t)) {
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, emit_default_container_expr(dst_t), out, asg.span);
                return;
            }
            if (is_http_ws_value_struct_type(tt_, dst_t, mir_.cf_types)) {
                emit_http_ws_make_struct(fi, fn, asg, *ms, dst_t, out);
                return;
            }
            if (is_ai_value_struct_type(tt_, dst_t, mir_.cf_types)) {
                emit_ai_make_struct(fi, fn, asg, *ms, dst_t, out);
                return;
            }
            if (is_tako_value_struct_type(tt_, dst_t, mir_.cf_types)) {
                emit_tako_make_struct(fi, fn, asg, *ms, dst_t, out);
                return;
            }
            bool wrap_opt = false;
            frontend::TypeId struct_t = dst_t;
            if (tt_.get(dst_t).kind == frontend::TypeKind::Optional && tt_.get(dst_t).elem_type.is_valid()) {
                wrap_opt = true;
                struct_t = tt_.get(dst_t).elem_type;
            }
            std::string sc = c_type_name(struct_t);
            const auto& dtd = tt_.get(struct_t);
            std::string_view qn = dtd.base_name.empty() ? std::string_view(dtd.name) : std::string_view(dtd.base_name);
            const auto* sm = find_concrete_struct(mir_, qn, dtd.type_args);
            std::vector<std::string> init_fnames;
            std::vector<std::string> vals;
            std::unordered_set<std::string> present;
            for (const auto& [fnm, fv] : ms->fields) {
                present.insert(fnm);
                frontend::TypeId st = operand_mir_type(fn, lmap, fv);
                std::string v = emit_operand(fi, fn, fv, out, asg.span);
                if (sm) {
                    for (const auto& sf : sm->fields) {
                        if (sf.name == fnm) {
                            v = coerce_operand_to_type(fv, v, st, sf.type);
                            break;
                        }
                    }
                }
                init_fnames.push_back(fnm);
                vals.push_back(std::move(v));
            }
            if (sm) {
                for (const auto& sf : sm->fields) {
                    if (present.contains(sf.name)) continue;
                    if (has_col_default_init(sf.type)) {
                        init_fnames.push_back(sf.name);
                        vals.push_back(emit_col_default_init_expr(sf.type));
                    }
                }
            }
            std::ostringstream lit;
            lit << "((" << sc << "){";
            if (init_fnames.empty()) lit << "0";
            else {
                for (std::size_t i = 0; i < init_fnames.size(); ++i) {
                    if (i > 0) lit << ", ";
                    lit << "." << c_ident(init_fnames[i]) << " = " << vals[i];
                }
            }
            lit << "})";
            std::string final_expr = wrap_opt
                ? std::format("(({}){{ .has_val = 1, .value = {} }})", c_type_name(dst_t), lit.str())
                : lit.str();
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, final_expr, out, asg.span);
            return;
        }
        if (const auto* mt = std::get_if<ir::MirRvMakeTuple>(&asg.rvalue)) {
            std::string tc = c_type_name(dst_t);
            const auto& dtd = tt_.get(dst_t);
            std::vector<std::string> vals;
            for (std::size_t i = 0; i < mt->elems.size(); ++i) {
                frontend::TypeId et = operand_mir_type(fn, lmap, mt->elems[i]);
                std::string ev = emit_operand(fi, fn, mt->elems[i], out, asg.span);
                if (dtd.kind == frontend::TypeKind::Tuple && i < dtd.param_types.size()) {
                    ev = coerce_operand_to_type(mt->elems[i], ev, et, dtd.param_types[i]);
                }
                vals.push_back(std::move(ev));
            }
            std::ostringstream lit;
            lit << "((" << tc << "){";
            for (std::size_t i = 0; i < vals.size(); ++i) {
                if (i > 0) lit << ", ";
                lit << std::format("._{} = {}", i, vals[i]);
            }
            if (vals.empty()) lit << "0";
            lit << "})";
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit.str(), out, asg.span);
            return;
        }
        if (const auto* ma = std::get_if<ir::MirRvMakeArray>(&asg.rvalue)) {
            frontend::TypeId el_t = (dst_t.is_valid() && (tt_.get(dst_t).kind == frontend::TypeKind::Array || tt_.get(dst_t).kind == frontend::TypeKind::Slice) &&
                                    tt_.get(dst_t).elem_type.is_valid())
                ? tt_.get(dst_t).elem_type
                : (ma->elem_type.is_valid() ? ma->elem_type : slice_elem_type(dst_t));
            std::vector<std::string> vals;
            for (const auto& el : ma->elems) {
                frontend::TypeId et = operand_mir_type(fn, lmap, el);
                std::string ev = emit_operand(fi, fn, el, out, asg.span);
                vals.push_back(coerce_operand_to_type(el, ev, et, el_t));
            }
            if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Array) {
                std::string ac = c_type_name(dst_t);
                std::ostringstream lit;
                lit << "((" << ac << "){ .data = { ";
                for (std::size_t i = 0; i < vals.size(); ++i) {
                    if (i > 0) lit << ", ";
                    lit << vals[i];
                }
                if (vals.empty()) lit << "0";
                lit << " } })";
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit.str(), out, asg.span);
            } else {
                std::string ec = c_type_name(el_t);
                if (vals.empty()) {
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, "((cfire_owned_vec){ NULL, 0u, 0u })", out, asg.span);
                } else {
                    std::string tmpv = fresh_tmp("_mkarr");
                    out << std::format("        cfire_owned_vec {} = cfire_c11_vec_alloc_exact(sizeof({}), _Alignof({}), {}u, {}u);\n",
                        tmpv, ec, ec, vals.size(), vals.size());
                    for (std::size_t i = 0; i < vals.size(); ++i) {
                        out << std::format("        (({}*){}.ptr)[{}] = {};\n", ec, tmpv, i, vals[i]);
                    }
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, tmpv, out, asg.span);
                }
            }
            return;
        }
        if (const auto* mc = std::get_if<ir::MirRvMakeContainer>(&asg.rvalue)) {
            if (mc->kind == ir::IrMakeKind::Own && dst_t.is_valid()) {
                frontend::TypeId el_t = tt_.get(dst_t).elem_type;
                std::string ec = c_type_name(el_t);
                std::string ov = fresh_tmp("_own");
                out << std::format("        {}* {} = ({}*)cfire_alloc(sizeof({}), _Alignof({}));\n", ec, ov, ec, ec, ec);
                out << std::format("        if (!{}) cfire_c11_panic_at(\"out of memory in make(own)\", {}, {});\n", ov, fesc, asg.span.line);
                if (!mc->args.empty()) {
                    frontend::TypeId at = operand_mir_type(fn, lmap, mc->args[0]);
                    std::string av = coerce_value_to_type(emit_operand(fi, fn, mc->args[0], out, asg.span, true), at, el_t);
                    out << std::format("        *{} = {};\n", ov, av);
                } else {
                    out << std::format("        memset({}, 0, sizeof({}));\n", ov, ec);
                }
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, ov, out, asg.span);
            } else if (mc->kind == ir::IrMakeKind::Shared && dst_t.is_valid()) {
                frontend::TypeId el_t = tt_.get(dst_t).elem_type;
                std::string sh_struct = shared_struct_name(dst_t);
                std::string sv = fresh_tmp("_sh");
                out << std::format("        {}* {} = ({}*)cfire_alloc(sizeof({}), _Alignof({}));\n", sh_struct, sv, sh_struct, sh_struct, sh_struct);
                out << std::format("        if (!{}) cfire_c11_panic_at(\"out of memory in make(shared)\", {}, {});\n", sv, fesc, asg.span.line);
                out << std::format("        {}->rc = 1u;\n", sv);
                if (!mc->args.empty()) {
                    frontend::TypeId at = operand_mir_type(fn, lmap, mc->args[0]);
                    std::string av = coerce_value_to_type(emit_operand(fi, fn, mc->args[0], out, asg.span, true), at, el_t);
                    out << std::format("        {}->val = {};\n", sv, av);
                } else {
                    out << std::format("        memset(&{}->val, 0, sizeof({}->val));\n", sv, sv);
                }
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, sv, out, asg.span);
            } else if (mc->kind == ir::IrMakeKind::Slice) {
                frontend::TypeId el = slice_elem_type(dst_t);
                std::string ec = c_type_name(el);
                if (mc->args.empty()) {
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, "((cfire_owned_vec){ NULL, 0u, 0u })", out, asg.span);
                } else {
                    std::string l_s = emit_operand(fi, fn, mc->args[0], out, asg.span);
                    std::string c_s = (mc->args.size() > 1) ? emit_operand(fi, fn, mc->args[1], out, asg.span) : l_s;
                    std::string expr = std::format("cfire_c11_vec_make_len_cap((int64_t)({}), (int64_t)({}), sizeof({}), _Alignof({}), {}, {})",
                        l_s, c_s, ec, ec, fesc, asg.span.line);
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                }
            } else if ((mc->kind == ir::IrMakeKind::UserCtor || mc->kind == ir::IrMakeKind::StdlibCtor) && is_sync_channel_type(tt_, mc->target_type)) {
                frontend::TypeId el_t = sync_generic_arg(tt_, mc->target_type);
                std::string ec = c_type_name(el_t);
                std::string cap_s = mc->args.empty() ? "0" : emit_operand(fi, fn, mc->args[0], out, asg.span, false);
                std::string dfn = ensure_sync_elem_drop_fn(el_t);
                std::string expr = std::format("cfire_chan_create((size_t)({}), sizeof({}), _Alignof({}), {})",
                    cap_s, ec, ec, dfn);
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            } else if ((mc->kind == ir::IrMakeKind::UserCtor || mc->kind == ir::IrMakeKind::StdlibCtor) && is_sync_mutex_type(tt_, mc->target_type)) {
                frontend::TypeId el_t = sync_generic_arg(tt_, mc->target_type);
                if (el_t.is_void()) {
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, "cfire_mutex_create()", out, asg.span);
                } else {
                    std::string ec = c_type_name(el_t);
                    std::string dfn = ensure_sync_elem_drop_fn(el_t);
                    std::string iv = fresh_tmp("_mi");
                    if (!mc->args.empty()) {
                        frontend::TypeId at = operand_mir_type(fn, lmap, mc->args[0]);
                        std::string av = coerce_value_to_type(emit_operand(fi, fn, mc->args[0], out, asg.span, true), at, el_t);
                        out << std::format("        {} {} = {};\n", ec, iv, av);
                    } else {
                        out << std::format("        {} {} = {{0}};\n", ec, iv);
                    }
                    std::string expr = std::format("cfire_mutex_box_create(&{}, sizeof({}), _Alignof({}), {})",
                        iv, ec, ec, dfn);
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                }
            } else if ((mc->kind == ir::IrMakeKind::UserCtor || mc->kind == ir::IrMakeKind::StdlibCtor) && is_sync_atomic_type(tt_, mc->target_type)) {
                frontend::TypeId el_t = sync_generic_arg(tt_, mc->target_type);
                std::string iv = mc->args.empty() ? "0" : emit_operand(fi, fn, mc->args[0], out, asg.span, false);
                std::string uval = atomic_val_to_u64_expr(iv, el_t);
                std::size_t wbytes = atomic_width_bytes(el_t);
                std::string expr = std::format("cfire_atomic_create({}, {}u)", uval, wbytes);
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            } else if (mc->kind == ir::IrMakeKind::UserCtor || mc->kind == ir::IrMakeKind::StdlibCtor) {
                frontend::TypeId ut = (mc->target_type.is_valid() && tt_.get(mc->target_type).kind == frontend::TypeKind::Fallible)
                    ? tt_.unwrap_fallible(mc->target_type) : mc->target_type;
                if (!ut.is_valid() || ut.is_unknown()) {
                    ut = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible)
                        ? tt_.unwrap_fallible(dst_t) : dst_t;
                }
                if (is_http_router_type(tt_, ut, mir_.cf_types)) {
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, "cfire_http_router_create()", out, asg.span);
                } else if (is_http_server_type(tt_, ut, mir_.cf_types)) {
                    emit_http_ws_server_bind_assign(fi, fn, asg.place, mc->args, mc->arg_labels, false, dst_t, asg.span, out);
                } else if (is_ws_server_type(tt_, ut, mir_.cf_types)) {
                    emit_http_ws_server_bind_assign(fi, fn, asg.place, mc->args, mc->arg_labels, true, dst_t, asg.span, out);
                } else if (is_webui_app_type(tt_, ut, mir_.cf_types)) {
                    emit_webui_make_app_assign(fi, fn, asg.place, mc->args, mc->arg_labels, dst_t, asg.span, out);
                } else if (is_ai_agent_type(tt_, ut, mir_.cf_types)) {
                    std::string expr = emit_ai_agent_make_expr(fi, fn, mc->args, mc->arg_labels, asg.span, out);
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                } else if (is_ai_mcp_type(tt_, ut, mir_.cf_types)) {
                    std::string expr = emit_ai_mcp_make_expr(fi, fn, mc->args, mc->arg_labels, asg.span, out);
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                } else {
                    std::string sv = fresh_tmp("_mkdef");
                    std::string sc = c_type_name(dst_t);
                    out << std::format("        {} {} = {{0}};\n", sc, sv);
                    const auto& utd = tt_.get(ut);
                    std::string_view qn = utd.base_name.empty() ? std::string_view(utd.name) : std::string_view(utd.base_name);
                    if (const auto* sm = find_concrete_struct(mir_, qn, utd.type_args)) {
                        for (const auto& sf : sm->fields) {
                            if (has_col_default_init(sf.type)) {
                                out << std::format("        {}.{} = {};\n", sv, c_ident(sf.name), emit_col_default_init_expr(sf.type));
                            }
                        }
                        for (const auto& ir_st : hir_.structs) {
                            if (ir_st.ast.name != sm->name) continue;
                            for (std::size_t fii = 0; fii < ir_st.ast.fields.size() && fii < ir_st.field_defaults.size(); ++fii) {
                                if (!ir_st.field_defaults[fii]) continue;
                                std::string fname = c_ident(ir_st.ast.fields[fii].name);
                                const auto& dn = ir_st.field_defaults[fii]->node;
                                if (const auto* lit = std::get_if<ir::IrLiteral>(&dn)) {
                                    if (lit->kind == frontend::TokenKind::Int || lit->kind == frontend::TokenKind::Float) {
                                        out << std::format("        {}.{} = {};\n", sv, fname, lit->value);
                                    } else if (lit->kind == frontend::TokenKind::KwTrue) {
                                        out << std::format("        {}.{} = true;\n", sv, fname);
                                    } else if (lit->kind == frontend::TokenKind::KwFalse) {
                                        out << std::format("        {}.{} = false;\n", sv, fname);
                                    } else if (lit->kind == frontend::TokenKind::String || lit->kind == frontend::TokenKind::RawString) {
                                        std::string dec = decode_cfire_str(lit->value, lit->kind == frontend::TokenKind::RawString);
                                        out << std::format("        {}.{} = cfire_c11_str_lit({}, {}u);\n", sv, fname, c_escape_string(dec), dec.size());
                                    } else if (lit->kind == frontend::TokenKind::Char) {
                                        out << std::format("        {}.{} = (uint32_t)({});\n", sv, fname, lit->value);
                                    }
                                } else if (const auto* un = std::get_if<ir::IrUnary>(&dn); un && un->op == "-" && un->operand) {
                                    if (const auto* lit2 = std::get_if<ir::IrLiteral>(&un->operand->node)) {
                                        out << std::format("        {}.{} = -{};\n", sv, fname, lit2->value);
                                    }
                                }
                            }
                            break;
                        }
                    }
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, sv, out, asg.span);
                }
            } else if (mc->kind == ir::IrMakeKind::Set || mc->kind == ir::IrMakeKind::Map ||
                       mc->kind == ir::IrMakeKind::SortedSet || mc->kind == ir::IrMakeKind::SortedMap ||
                       mc->kind == ir::IrMakeKind::PriorityQueue || mc->kind == ir::IrMakeKind::MinQueue ||
                       mc->kind == ir::IrMakeKind::Deque) {
                const bool is_map = (mc->kind == ir::IrMakeKind::Map || mc->kind == ir::IrMakeKind::SortedMap);
                frontend::TypeId k_or_el = col_arg0(tt_, dst_t);
                frontend::TypeId v_t = is_map ? col_arg1(tt_, dst_t) : frontend::TypeId::Void();
                std::string ops0 = ensure_col_type_ops(k_or_el);
                std::string ops1 = is_map ? ensure_col_type_ops(v_t) : std::string{};
                const ir::MirOperand* op_less = nullptr;
                const ir::MirOperand* op_by = nullptr;
                const ir::MirOperand* op_uniq = nullptr;
                const ir::MirOperand* op_eq = nullptr;
                const ir::MirOperand* op_hash = nullptr;
                for (std::size_t ai = 0; ai < mc->args.size(); ++ai) {
                    std::string lbl = (ai < mc->arg_labels.size()) ? mc->arg_labels[ai] : std::string{};
                    if (lbl == "less") op_less = &mc->args[ai];
                    else if (lbl == "by") op_by = &mc->args[ai];
                    else if (lbl == "unique_by") op_uniq = &mc->args[ai];
                    else if (lbl == "eq") op_eq = &mc->args[ai];
                    else if (lbl == "hash") op_hash = &mc->args[ai];
                }
                std::string zero_pred = "((cfire_col_pred){ NULL, { NULL, NULL, NULL } })";
                auto make_custom_pred = [&](std::string_view kind_tag, const ir::MirOperand* cop) -> std::string {
                    ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, *cop);
                    std::string tr = ensure_closure_pred_tramp(kind_tag, k_or_el, csig);
                    std::string cl_s = emit_operand(fi, fn, *cop, out, asg.span, true);
                    std::string pv = fresh_tmp("_cprd");
                    out << std::format("        cfire_col_pred {} = {{ (void*){}, {} }};\n", pv, tr, cl_s);
                    return pv;
                };
                std::string less_pred = zero_pred;
                if (op_less) {
                    less_pred = make_custom_pred("less", op_less);
                } else if (op_by) {
                    less_pred = make_custom_pred("by", op_by);
                } else if (mc->kind == ir::IrMakeKind::SortedSet || mc->kind == ir::IrMakeKind::SortedMap ||
                           mc->kind == ir::IrMakeKind::PriorityQueue || mc->kind == ir::IrMakeKind::MinQueue) {
                    less_pred = std::format("((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }})",
                        ensure_col_less_tramp(k_or_el));
                }
                bool has_uniq = (op_uniq != nullptr || op_eq != nullptr);
                std::string hash_pred = zero_pred;
                std::string eq_pred = zero_pred;
                if (op_uniq) {
                    ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, *op_uniq);
                    std::string htr = ensure_closure_pred_tramp("uniq_hash", k_or_el, csig);
                    std::string etr = ensure_closure_pred_tramp("uniq_eq", k_or_el, csig);
                    std::string cl_s = emit_operand(fi, fn, *op_uniq, out, asg.span, true);
                    std::string uc = fresh_tmp("_ucl");
                    hash_pred = fresh_tmp("_uhp");
                    eq_pred = fresh_tmp("_uep");
                    out << std::format("        cfire_closure_void {} = {};\n", uc, cl_s);
                    out << std::format("        cfire_closure_void {}_c2 = {}; if ({}.ctx && {}.drop) cfire_arc_retain((uint64_t*){}.ctx);\n",
                        uc, uc, uc, uc, uc);
                    out << std::format("        cfire_col_pred {} = {{ (void*){}, {} }};\n", hash_pred, htr, uc);
                    out << std::format("        cfire_col_pred {} = {{ (void*){}, {}_c2 }};\n", eq_pred, etr, uc);
                } else if (op_eq || op_hash) {
                    if (op_eq) eq_pred = make_custom_pred("eq", op_eq);
                    else eq_pred = std::format("((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }})", ensure_col_eq_tramp(k_or_el));
                    if (op_hash) hash_pred = make_custom_pred("hash", op_hash);
                    else hash_pred = zero_pred;
                } else if (mc->kind == ir::IrMakeKind::Set || mc->kind == ir::IrMakeKind::Map) {
                    hash_pred = std::format("((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }})", ensure_col_hash_tramp(k_or_el));
                    eq_pred = std::format("((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }})", ensure_col_eq_tramp(k_or_el));
                }
                std::string expr;
                if (mc->kind == ir::IrMakeKind::Set) {
                    expr = std::format("cfire_col_set_new({}(), {}, {})", ops0, hash_pred, eq_pred);
                } else if (mc->kind == ir::IrMakeKind::Map) {
                    expr = std::format("cfire_col_map_new({}(), {}(), {}, {})", ops0, ops1, hash_pred, eq_pred);
                } else if (mc->kind == ir::IrMakeKind::SortedSet) {
                    expr = std::format("cfire_col_sorted_set_new({}(), {}, {}, {}, {})",
                        ops0, less_pred, has_uniq ? "true" : "false", hash_pred, eq_pred);
                } else if (mc->kind == ir::IrMakeKind::SortedMap) {
                    expr = std::format("cfire_col_sorted_map_new({}(), {}(), {}, {}, {}, {})",
                        ops0, ops1, less_pred, has_uniq ? "true" : "false", hash_pred, eq_pred);
                } else if (mc->kind == ir::IrMakeKind::PriorityQueue || mc->kind == ir::IrMakeKind::MinQueue) {
                    expr = std::format("cfire_col_pq_new({}(), {}, {})",
                        ops0, less_pred, mc->kind == ir::IrMakeKind::MinQueue ? "true" : "false");
                } else {
                    expr = std::format("cfire_col_deque_new({}())", ops0);
                }
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            } else {
                std::string z = std::format("(({}){{0}})", c_type_name(dst_t));
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, z, out, asg.span);
            }
            return;
        }
        if (const auto* me = std::get_if<ir::MirRvMakeEnum>(&asg.rvalue)) {
            const ir::MirEnumMeta* em = nullptr;
            if (dst_t.is_valid()) {
                const auto& dtd = tt_.get(dst_t);
                std::string_view en = dtd.base_name.empty() ? std::string_view(dtd.name) : std::string_view(dtd.base_name);
                em = find_concrete_enum(mir_, en, dtd.type_args);
            }
            if (!em) em = find_concrete_enum(mir_, mir_.sym_name(me->enum_sym), me->type_args);
            if (em && !em->is_tagged_union) {
                if ((me->variant_name == "from_i32" || me->variant_name == "from_i64") && !me->payload.empty()) {
                    std::string oc = c_type_name(dst_t);
                    std::string av = emit_operand(fi, fn, me->payload[0], out, asg.span);
                    std::string ov = fresh_tmp("_efro");
                    std::string iv = fresh_tmp("_efri");
                    out << std::format("        {} {} = {{0}};\n", oc, ov);
                    out << std::format("        int64_t {} = (int64_t)({});\n", iv, av);
                    out << std::format("        if ({} >= 0 && (uint64_t){} < {}u) {{ {}.has_val = 1; {}.value = (int32_t){}; }}\n",
                        iv, iv, em->variants.size(), ov, ov, iv);
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, ov, out, asg.span);
                } else if (me->variant_name == "from_string" && !me->payload.empty()) {
                    frontend::TypeId at = operand_mir_type(fn, lmap, me->payload[0]);
                    std::string av = emit_operand(fi, fn, me->payload[0], out, asg.span, false);
                    if (at.is_valid() && tt_.get(at).kind == frontend::TypeKind::Borrow &&
                        tt_.get(at).elem_type == frontend::TypeId::Str()) {
                        av = std::format("cfire_c11_str_borrow_view({})", av);
                    }
                    std::string oc = c_type_name(dst_t);
                    std::string ov = fresh_tmp("_efso");
                    std::string sv = fresh_tmp("_efsv");
                    out << std::format("        {} {} = {{0}};\n", oc, ov);
                    out << std::format("        cfire_owned_str {} = {};\n", sv, av);
                    for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                        const auto& vn = em->variants[vi].name;
                        out << std::format("        {}(cfire_c11_str_eq({}, cfire_c11_str_lit({}, {}u))) {{ {}.has_val = 1; {}.value = (int32_t){}; }}\n",
                            vi == 0 ? "if " : "else if ", sv, c_escape_string(vn), vn.size(), ov, ov, vi);
                    }
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, ov, out, asg.span);
                } else {
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, std::format("((int32_t){})", me->variant_idx), out, asg.span);
                }
            } else {
                std::string ec = c_type_name(dst_t);
                std::vector<std::string> pvals;
                for (const auto& pv : me->payload) pvals.push_back(emit_operand(fi, fn, pv, out, asg.span));
                std::ostringstream lit;
                lit << std::format("(({}){{ .tag = {}", ec, me->variant_idx);
                if (!pvals.empty()) {
                    lit << std::format(", .payload = {{ .v{} = {{ ", me->variant_idx);
                    for (std::size_t i = 0; i < pvals.size(); ++i) {
                        if (i > 0) lit << ", ";
                        lit << std::format("._{} = {}", i, pvals[i]);
                    }
                    lit << " } }";
                }
                lit << " })";
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit.str(), out, asg.span);
            }
            return;
        }
        if (const auto* sr = std::get_if<ir::MirRvSliceRange>(&asg.rvalue)) {
            frontend::TypeId ot = operand_mir_type(fn, lmap, sr->object);
            std::string os = emit_operand(fi, fn, sr->object, out, asg.span, false);
            std::string st_s = sr->start ? emit_operand(fi, fn, *sr->start, out, asg.span) : "0";
            std::string en_s = sr->end ? emit_operand(fi, fn, *sr->end, out, asg.span) : "0";
            const auto& otd = tt_.get(ot);
            if (ot == frontend::TypeId::Str() || (otd.kind == frontend::TypeKind::Borrow && otd.elem_type == frontend::TypeId::Str())) {
                std::string s_in = (otd.kind == frontend::TypeKind::Borrow) ? std::format("cfire_c11_str_borrow_view({})", os) : os;
                std::string expr;
                if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Borrow) {
                    expr = std::format("cfire_c11_str_slice_view({}, {}, (int64_t)({}), {}, (int64_t)({}), {}, {})",
                        s_in, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, fesc, asg.span.line);
                } else {
                    expr = std::format("cfire_c11_str_slice({}, {}, (int64_t)({}), {}, (int64_t)({}), {}, {})",
                        s_in, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, fesc, asg.span.line);
                }
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            } else {
                frontend::TypeId el = slice_elem_type(ot);
                std::string ec = c_type_name(el);
                const bool dst_is_borrow = asg.place.projections.empty() && asg.place.base < fn.locals.size() &&
                                           fn.locals[asg.place.base].ownership == ir::MirOwnershipKind::Borrow;
                if (otd.kind == frontend::TypeKind::Array) {
                    const bool src_is_lval =
                        std::holds_alternative<ir::MirOpCopy>(sr->object) ||
                        std::holds_alternative<ir::MirOpMove>(sr->object) ||
                        std::holds_alternative<ir::MirOpBorrow>(sr->object) ||
                        std::holds_alternative<ir::MirOpPlaceRead>(sr->object);
                    std::string av = fresh_tmp("_arrslice");
                    if (dst_is_borrow && src_is_lval) {
                        out << std::format("        cfire_owned_vec {} = {{ ({}).data, {}u, 0u }};\n", av, os, otd.array_len);
                    } else {
                        std::string lv = fresh_tmp("_arrval");
                        out << std::format("        {} {} = {};\n", c_type_name(ot), lv, os);
                        out << std::format("        cfire_owned_vec {} = {{ {}.data, {}u, 0u }};\n", av, lv, otd.array_len);
                    }
                    std::string expr;
                    if (!dst_is_borrow && type_needs_drop(el) && !is_move_only_or_own_type(el)) {
                        std::string sv = fresh_tmp("_slv");
                        (void)ensure_type_helpers(el);
                        std::string cl_fn = (el == frontend::TypeId::Str())
                            ? std::string("cfire_c11_str_clone_owned")
                            : ("cfire_clone_" + type_helper_tag(el));
                        out << std::format("        cfire_owned_vec {} = cfire_c11_vec_slice({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), _Alignof({}), {}, {});\n",
                            sv, av, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, ec, fesc, asg.span.line);
                        out << std::format("        {{ {}* _se = ({}*){}.ptr; for (size_t _si = 0u; _si < {}.len; ++_si) {{ _se[_si] = {}(_se[_si]); }} }}\n",
                            ec, ec, sv, sv, cl_fn);
                        expr = sv;
                    } else {
                        expr = dst_is_borrow
                            ? std::format("cfire_c11_vec_slice_view({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), {}, {})",
                                  av, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, fesc, asg.span.line)
                            : std::format("cfire_c11_vec_slice({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), _Alignof({}), {}, {})",
                                  av, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, ec, fesc, asg.span.line);
                    }
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                } else {
                    std::string expr;
                    if (!dst_is_borrow && type_needs_drop(el) && !is_move_only_or_own_type(el)) {
                        std::string sv = fresh_tmp("_slv");
                        (void)ensure_type_helpers(el);
                        std::string cl_fn = (el == frontend::TypeId::Str())
                            ? std::string("cfire_c11_str_clone_owned")
                            : ("cfire_clone_" + type_helper_tag(el));
                        out << std::format("        cfire_owned_vec {} = cfire_c11_vec_slice({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), _Alignof({}), {}, {});\n",
                            sv, os, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, ec, fesc, asg.span.line);
                        out << std::format("        {{ {}* _se = ({}*){}.ptr; for (size_t _si = 0u; _si < {}.len; ++_si) {{ _se[_si] = {}(_se[_si]); }} }}\n",
                            ec, ec, sv, sv, cl_fn);
                        expr = sv;
                    } else {
                        expr = dst_is_borrow
                            ? std::format("cfire_c11_vec_slice_view({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), {}, {})",
                                  os, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, fesc, asg.span.line)
                            : std::format("cfire_c11_vec_slice({}, {}, (int64_t)({}), {}, (int64_t)({}), sizeof({}), _Alignof({}), {}, {})",
                                  os, sr->start ? "true" : "false", st_s, sr->end ? "true" : "false", en_s, ec, ec, fesc, asg.span.line);
                    }
                    out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
                }
            }
            return;
        }
        if (const auto* ln = std::get_if<ir::MirRvLen>(&asg.rvalue)) {
            frontend::TypeId ot = operand_mir_type(fn, lmap, ln->object);
            std::string os = emit_operand(fi, fn, ln->object, out, asg.span, false);
            const auto& otd = tt_.get(ot);
            std::string expr;
            if (ln->is_str || ot == frontend::TypeId::Str() || (otd.kind == frontend::TypeKind::Borrow && otd.elem_type == frontend::TypeId::Str())) {
                std::string sv = (otd.kind == frontend::TypeKind::Borrow) ? std::format("cfire_c11_str_borrow_view({})", os) : os;
                expr = std::format("cfire_c11_str_char_len({})", sv);
            } else if (otd.kind == frontend::TypeKind::Array) {
                expr = std::format("((int64_t){}ULL)", otd.array_len);
            } else {
                expr = std::format("((int64_t)({}).len)", os);
            }
            if (dst_t.is_valid() && dst_t != frontend::TypeId::Int64()) {
                expr = std::format("(({})({}))", c_type_name(dst_t), expr);
            }
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            return;
        }
        if (const auto* is_s = std::get_if<ir::MirRvIsSome>(&asg.rvalue)) {
            std::string os = emit_operand(fi, fn, is_s->opt, out, asg.span, false);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, std::format("((bool)({}).has_val)", os), out, asg.span);
            return;
        }
        if (const auto* us = std::get_if<ir::MirRvUnwrapSome>(&asg.rvalue)) {
            frontend::TypeId ot = operand_mir_type(fn, lmap, us->opt);
            std::string os = emit_operand(fi, fn, us->opt, out, asg.span, true);
            frontend::TypeId el_t = (ot.is_valid() && tt_.get(ot).kind == frontend::TypeKind::Optional) ? tt_.get(ot).elem_type : dst_t;
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, coerce_value_to_type(std::format("({}).value", os), el_t, dst_t), out, asg.span);
            return;
        }
        if (const auto* io = std::get_if<ir::MirRvIsOk>(&asg.rvalue)) {
            std::string rs = emit_operand(fi, fn, io->res, out, asg.span, false);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, std::format("((bool)({}).is_ok)", rs), out, asg.span);
            return;
        }
        if (const auto* uo = std::get_if<ir::MirRvUnwrapOk>(&asg.rvalue)) {
            frontend::TypeId rt = operand_mir_type(fn, lmap, uo->res);
            std::string rs = emit_operand(fi, fn, uo->res, out, asg.span, true);
            frontend::TypeId ok_t = (rt.is_valid() && tt_.get(rt).kind == frontend::TypeKind::Fallible) ? tt_.unwrap_fallible(rt) : dst_t;
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, coerce_value_to_type(std::format("({}).data.ok", rs), ok_t, dst_t), out, asg.span);
            return;
        }
        if (const auto* ue = std::get_if<ir::MirRvUnwrapErr>(&asg.rvalue)) {
            std::string rs = emit_operand(fi, fn, ue->res, out, asg.span, true);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, std::format("({}).data.err", rs), out, asg.span);
            return;
        }
        if (const auto* ed = std::get_if<ir::MirRvEnumDiscriminant>(&asg.rvalue)) {
            frontend::TypeId et = operand_mir_type(fn, lmap, ed->enum_val);
            std::string es = emit_operand(fi, fn, ed->enum_val, out, asg.span, false);
            const auto& etd = tt_.get(et);
            std::string_view en = etd.base_name.empty() ? std::string_view(etd.name) : std::string_view(etd.base_name);
            const auto* em = find_concrete_enum(mir_, en, etd.type_args);
            std::string expr = (em && em->is_tagged_union) ? std::format("({}).tag", es) : es;
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            return;
        }
        if (const auto* ep = std::get_if<ir::MirRvErrorPushFrame>(&asg.rvalue)) {
            std::string es = emit_operand(fi, fn, ep->err, out, asg.span);
            std::string pe = emit_place_expr(fi, fn, asg.place, true, out, asg.span);
            out << std::format("        {{ cfire_error _pe = {};\n", es);
            out << std::format("          cfire_error_push_frame(&_pe, (cfire_str_view){{ {}, {}u }}, (cfire_str_view){{ {}, {}u }}, {}u);\n",
                c_escape_string(ep->fn_name), ep->fn_name.size(), c_escape_string(ep->file), ep->file.size(), ep->line);
            if (dst_t.is_valid() && type_needs_drop(dst_t)) {
                out << std::format("          cfire_assign_{}(&({}), _pe); }}\n", type_helper_tag(dst_t), pe);
            } else {
                out << std::format("          {} = _pe; }}\n", pe);
            }
            return;
        }
        if (std::holds_alternative<ir::MirRvFmtBufInit>(asg.rvalue)) {
            out << std::format("        _fmt_{} = cfire_c11_fmt_buf_init();\n", asg.place.base);
            return;
        }
        if (const auto* ff = std::get_if<ir::MirRvFmtBufFinish>(&asg.rvalue)) {
            std::string fbv = fresh_tmp("_fbfin");
            out << std::format("        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&_fmt_{});\n", fbv, ff->buf);
            out << std::format("        memset(&_fmt_{}, 0, sizeof(_fmt_{}));\n", ff->buf, ff->buf);
            out << emit_assign_to_place(fi, fn, asg.place, dst_t, fbv, out, asg.span);
            return;
        }
        if (const auto* ci = std::get_if<ir::MirRvCursorInit>(&asg.rvalue)) {
            std::string cname = lmap.at(asg.place.base).c_type;
            std::string cur_v = emit_place_expr(fi, fn, asg.place, true, out, asg.span);
            std::string it_s = emit_operand(fi, fn, ci->iterable, out, asg.span, false);
            if (ci->kind == ir::IrForKind::Range) {
                std::string en_s = ci->range_end ? emit_operand(fi, fn, *ci->range_end, out, asg.span) : "0";
                out << std::format("        {} = ({}){{ .cur = (int64_t)({}), .end = (int64_t)({}), .inclusive = {}, .done = 0 }};\n",
                    cur_v, cname, it_s, en_s, ci->inclusive ? 1 : 0);
            } else if (ci->kind == ir::IrForKind::StrRunes) {
                frontend::TypeId it_t = operand_mir_type(fn, lmap, ci->iterable);
                const auto& itd = tt_.get(it_t);
                std::string sv = (itd.kind == frontend::TypeKind::Borrow) ? std::format("cfire_c11_str_borrow_view({})", it_s) : it_s;
                out << std::format("        {{ cfire_owned_str _cs = {}; {} = (cfire_cursor_str){{ _cs.ptr, 0u, _cs.len, 0u }}; }}\n", sv, cur_v);
            } else if (ci->kind == ir::IrForKind::Channel) {
                out << std::format("        {} = ({});\n", cur_v, it_s);
            } else if (ci->kind == ir::IrForKind::MapKV) {
                frontend::TypeId it_t = lmap.at(asg.place.base).cursor_info.iter_type;
                const char* fn_nm = is_col_sorted_map_type(tt_, it_t)
                    ? "cfire_col_sorted_map_iter_new"
                    : "cfire_col_map_iter_new";
                out << std::format("        if ({}) cfire_col_iter_free({});\n", cur_v, cur_v);
                out << std::format("        {} = {}({});\n", cur_v, fn_nm, it_s);
            } else if (ci->kind == ir::IrForKind::Set) {
                frontend::TypeId it_t = lmap.at(asg.place.base).cursor_info.iter_type;
                const char* fn_nm = is_col_sorted_set_type(tt_, it_t)
                    ? "cfire_col_sorted_set_iter_new"
                    : "cfire_col_set_iter_new";
                out << std::format("        if ({}) cfire_col_iter_free({});\n", cur_v, cur_v);
                out << std::format("        {} = {}({});\n", cur_v, fn_nm, it_s);
            } else if (ci->kind == ir::IrForKind::Deque) {
                out << std::format("        {} = (cfire_cursor_deque){{ ({}), 0u, (size_t)cfire_col_deque_length({}) }};\n",
                    cur_v, it_s, it_s);
            } else {
                frontend::TypeId it_t = lmap.at(asg.place.base).cursor_info.iter_type;
                frontend::TypeId el_t = slice_elem_type(it_t);
                std::string ec = c_type_name(el_t);
                if (it_t.is_valid() && tt_.get(it_t).kind == frontend::TypeKind::Array) {
                    out << std::format("        {{ const {}* _ap = ({}).data; {} = ({}){{ (const uint8_t*)_ap, 0u, {}u, sizeof({}) }}; }}\n",
                        ec, it_s, cur_v, cname, tt_.get(it_t).array_len, ec);
                } else {
                    out << std::format("        {{ cfire_owned_vec _cv = {}; {} = ({}){{ (const uint8_t*)_cv.ptr, 0u, _cv.len, sizeof({}) }}; }}\n",
                        it_s, cur_v, cname, ec);
                }
            }
            return;
        }
        if (const auto* cn = std::get_if<ir::MirRvCursorNext>(&asg.rvalue)) {
            std::string sc = c_type_name(dst_t);
            std::string pe = emit_place_expr(fi, fn, asg.place, true, out, asg.span);
            std::string cur_v = local_expr(fi, cn->cursor);
            const auto& step_info = lmap.at(asg.place.base).cursor_info;
            if (cn->kind == ir::IrForKind::Range) {
                out << std::format("        if (!{}.done && ({}.inclusive ? ({}.cur <= {}.end) : ({}.cur < {}.end))) {{\n",
                    cur_v, cur_v, cur_v, cur_v, cur_v, cur_v);
                out << std::format("            {} = ({}){{ .has_val = 1, .value = {}.cur }};\n", pe, sc, cur_v);
                out << std::format("            if ({}.cur == INT64_MAX) {{ {}.done = 1; }} else {{ {}.cur += 1; }}\n", cur_v, cur_v, cur_v);
                out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
            } else if (cn->kind == ir::IrForKind::StrRunes) {
                out << std::format("        if ({}.pos < {}.len) {{\n", cur_v, cur_v);
                out << std::format("            uint32_t _cp = cfire_c11_utf8_decode_one({}.ptr, {}.len, &{}.pos);\n", cur_v, cur_v, cur_v);
                if (step_info.is_indexed) {
                    std::string vt = c_type_name(tt_.unwrap_optional(dst_t));
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = ({}){{ ._0 = (ptrdiff_t)({}.cp_idx++), ._1 = _cp }} }};\n",
                        pe, sc, vt, cur_v);
                } else {
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = _cp }};\n", pe, sc);
                }
                out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
            } else if (cn->kind == ir::IrForKind::Channel) {
                if (type_needs_drop(dst_t)) {
                    std::string dfn = ensure_type_helpers(dst_t);
                    out << std::format("        {}(&({}));\n", dfn, pe);
                }
                out << std::format("        {{ {} _cr = {{0}}; if (cfire_chan_recv({}, &_cr.value)) {{ _cr.has_val = 1; }} {} = _cr; }}\n",
                    sc, cur_v, pe);
            } else if (cn->kind == ir::IrForKind::MapKV) {
                if (type_needs_drop(dst_t)) {
                    std::string dfn = ensure_type_helpers(dst_t);
                    out << std::format("        {}(&({}));\n", dfn, pe);
                }
                frontend::TypeId pair_t = tt_.unwrap_optional(dst_t);
                std::string pt_c = c_type_name(pair_t);
                frontend::TypeId kt = tt_.get(pair_t).param_types[0];
                frontend::TypeId vt = tt_.get(pair_t).param_types[1];
                std::string kc = c_type_name(kt);
                std::string vc = c_type_name(vt);
                std::string k_expr = std::format("(*(const {}*)_kp)", kc);
                std::string v_expr = std::format("(*(const {}*)_vp)", vc);
                if (kt.is_valid() && type_needs_drop(kt) && !is_move_only_or_own_type(kt)) {
                    k_expr = std::format("cfire_clone_{}({})", type_helper_tag(kt), k_expr);
                }
                if (vt.is_valid() && type_needs_drop(vt) && !is_move_only_or_own_type(vt)) {
                    v_expr = std::format("cfire_clone_{}({})", type_helper_tag(vt), v_expr);
                }
                out << std::format(
                    "        {{ const void* _kp = NULL; const void* _vp = NULL;\n"
                    "          if (cfire_col_iter_next_kv({}, &_kp, &_vp)) {{\n"
                    "              {} = ({}){{ .has_val = 1, .value = ({}){{ ._0 = {}, ._1 = {} }} }};\n"
                    "          }} else {{\n"
                    "              cfire_col_iter_free({}); {} = NULL;\n"
                    "              {} = ({}){{0}};\n"
                    "          }} }}\n",
                    cur_v, pe, sc, pt_c, k_expr, v_expr, cur_v, cur_v, pe, sc);
            } else if (cn->kind == ir::IrForKind::Set) {
                if (type_needs_drop(dst_t)) {
                    std::string dfn = ensure_type_helpers(dst_t);
                    out << std::format("        {}(&({}));\n", dfn, pe);
                }
                frontend::TypeId el_t = tt_.unwrap_optional(dst_t);
                std::string ec = c_type_name(el_t);
                std::string ev = std::format("(*(const {}*)_ep)", ec);
                if (el_t.is_valid() && type_needs_drop(el_t) && !is_move_only_or_own_type(el_t)) {
                    ev = std::format("cfire_clone_{}({})", type_helper_tag(el_t), ev);
                }
                out << std::format(
                    "        {{ const void* _ep = NULL;\n"
                    "          if (cfire_col_iter_next_elem({}, &_ep)) {{\n"
                    "              {} = ({}){{ .has_val = 1, .value = {} }};\n"
                    "          }} else {{\n"
                    "              cfire_col_iter_free({}); {} = NULL;\n"
                    "              {} = ({}){{0}};\n"
                    "          }} }}\n",
                    cur_v, pe, sc, ev, cur_v, cur_v, pe, sc);
            } else if (cn->kind == ir::IrForKind::Deque) {
                if (type_needs_drop(dst_t)) {
                    std::string dfn = ensure_type_helpers(dst_t);
                    out << std::format("        {}(&({}));\n", dfn, pe);
                }
                if (step_info.is_indexed) {
                    frontend::TypeId pair_t = tt_.unwrap_optional(dst_t);
                    std::string pt_c = c_type_name(pair_t);
                    frontend::TypeId el_t = tt_.get(pair_t).param_types[1];
                    std::string ec = c_type_name(el_t);
                    std::string raw_el = std::format("(*(const {}*)cfire_col_deque_at_ptr({}.dq, _ci))", ec, cur_v);
                    std::string ev_expr = (el_t.is_valid() && type_needs_drop(el_t) && !is_move_only_or_own_type(el_t))
                        ? std::format("cfire_clone_{}({})", type_helper_tag(el_t), raw_el)
                        : raw_el;
                    out << std::format("        if ({}.idx < {}.len) {{\n", cur_v, cur_v);
                    out << std::format("            size_t _ci = {}.idx++;\n", cur_v);
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = ({}){{ ._0 = (ptrdiff_t)_ci, ._1 = {} }} }};\n",
                        pe, sc, pt_c, ev_expr);
                    out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
                } else {
                    frontend::TypeId el_t = tt_.unwrap_optional(dst_t);
                    std::string ec = c_type_name(el_t);
                    std::string raw_el = std::format("(*(const {}*)cfire_col_deque_at_ptr({}.dq, {}.idx++))", ec, cur_v, cur_v);
                    std::string ev_expr = (el_t.is_valid() && type_needs_drop(el_t) && !is_move_only_or_own_type(el_t))
                        ? std::format("cfire_clone_{}({})", type_helper_tag(el_t), raw_el)
                        : raw_el;
                    out << std::format("        if ({}.idx < {}.len) {{\n", cur_v, cur_v);
                    out << std::format("            {} _v = {};\n", ec, ev_expr);
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = _v }};\n", pe, sc);
                    out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
                }
            } else {
                if (type_needs_drop(dst_t)) {
                    std::string dfn = ensure_type_helpers(dst_t);
                    out << std::format("        {}(&({}));\n", dfn, pe);
                }
                if (step_info.is_indexed) {
                    frontend::TypeId pair_t = tt_.unwrap_optional(dst_t);
                    std::string pt_c = c_type_name(pair_t);
                    frontend::TypeId el_t = tt_.get(pair_t).param_types[1];
                    std::string ec = c_type_name(el_t);
                    out << std::format("        if ({}.idx < {}.len) {{\n", cur_v, cur_v);
                    out << std::format("            size_t _ci = {}.idx++;\n", cur_v);
                    std::string raw_el = std::format("((const {}*)({}.ptr))[_ci]", ec, cur_v);
                    std::string ev_expr = (el_t.is_valid() && type_needs_drop(el_t) && !is_move_only_or_own_type(el_t))
                        ? std::format("cfire_clone_{}({})", type_helper_tag(el_t), raw_el)
                        : raw_el;
                    out << std::format("            {} _ev = {};\n", ec, ev_expr);
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = ({}){{ ._0 = (ptrdiff_t)_ci, ._1 = _ev }} }};\n",
                        pe, sc, pt_c);
                    out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
                } else {
                    frontend::TypeId el_t = tt_.unwrap_optional(dst_t);
                    std::string ec = c_type_name(el_t);
                    out << std::format("        if ({}.idx < {}.len) {{\n", cur_v, cur_v);
                    std::string raw_el = std::format("((const {}*)({}.ptr))[{}.idx++]", ec, cur_v, cur_v);
                    std::string ev_expr = (el_t.is_valid() && type_needs_drop(el_t) && !is_move_only_or_own_type(el_t))
                        ? std::format("cfire_clone_{}({})", type_helper_tag(el_t), raw_el)
                        : raw_el;
                    out << std::format("            {} _v = {};\n", ec, ev_expr);
                    out << std::format("            {} = ({}){{ .has_val = 1, .value = _v }};\n", pe, sc);
                    out << std::format("        }} else {{ {} = ({}){{0}}; }}\n", pe, sc);
                }
            }
            return;
        }
        if (const auto* opq = std::get_if<ir::MirRvOpaqueForeign>(&asg.rvalue)) {
            if (opq->is_c_import) {
                std::string expr = (dst_t == frontend::TypeId::Str())
                    ? std::format("cfire_c11_str_from_cstr((const char*)({}))", opq->raw)
                    : std::format("(({})({}))", c_type_name(dst_t), opq->raw);
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            }
            return;
        }
        if (const auto* mcl = std::get_if<ir::MirRvMakeClosure>(&asg.rvalue)) {
            const auto& env = mir_.closure_envs[mcl->closure_id];
            std::string ctag = cenv_tag(env);
            std::string ec = std::format("cfire_cenv_{}", ctag);
            std::string fn_c = fn_c_name_.at(mcl->fn_sym);
            if (env.fields.empty()) {
                std::string expr = std::format("((cfire_closure_void){{ .fn = (void (*)(void*))({}), .ctx = NULL, .drop = NULL }})", fn_c);
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            } else {
                std::string ev = std::format("_cenv_{}", asg.place.base);
                out << std::format("        {}* {} = ({}*)cfire_alloc(sizeof({}), _Alignof({}));\n", ec, ev, ec, ec, ec);
                out << std::format("        memset({}, 0, sizeof({}));\n", ev, ec);
                out << std::format("        {}->_rc = 1u;\n", ev);
                for (std::size_t ci = 0; ci < mcl->captures.size() && ci < env.fields.size(); ++ci) {
                    std::string cap_v;
                    if (env.fields[ci].is_mut_ref) {
                        if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&mcl->captures[ci])) {
                            cap_v = local_addr_expr(fi, mb->local);
                        } else if (const auto* br = std::get_if<ir::MirOpBorrow>(&mcl->captures[ci])) {
                            cap_v = local_addr_expr(fi, br->local);
                        } else if (const auto* cp = std::get_if<ir::MirOpCopy>(&mcl->captures[ci])) {
                            cap_v = local_addr_expr(fi, cp->local);
                        } else if (const auto* mv = std::get_if<ir::MirOpMove>(&mcl->captures[ci])) {
                            cap_v = local_addr_expr(fi, mv->local);
                        } else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&mcl->captures[ci])) {
                            cap_v = std::format("&({})", emit_place_expr(fi, fn, pr->place, true, out, asg.span));
                        } else {
                            cap_v = emit_operand(fi, fn, mcl->captures[ci], out, asg.span);
                        }
                    } else {
                        cap_v = emit_operand(fi, fn, mcl->captures[ci], out, asg.span);
                    }
                    out << std::format("        {}->{} = {};\n", ev, c_ident(env.fields[ci].name), cap_v);
                }
                std::string drop_arg = std::format("cfire_cenv_drop_{}", ctag);
                std::string expr = std::format("((cfire_closure_void){{ .fn = (void (*)(void*))({}), .ctx = {}, .drop = {} }})",
                    fn_c, ev, drop_arg);
                out << emit_assign_to_place(fi, fn, asg.place, dst_t, expr, out, asg.span);
            }
            return;
        }
    }

    struct IntTypeInfo {
        bool is_unsigned = false;
        unsigned bits = 64;
        std::string lo_lit = "INT64_MIN";
        std::string hi_lit = "INT64_MAX";
        std::string u_ctype = "uint64_t";
    };

    [[nodiscard]] auto get_int_type_info(frontend::TypeId t) const -> IntTypeInfo {
        if (!t.is_valid()) return {};
        switch (tt_.get(t).kind) {
            case frontend::TypeKind::Int8:   return {false, 8,  "-128LL",    "127LL",     "uint8_t"};
            case frontend::TypeKind::Int16:  return {false, 16, "-32768LL",  "32767LL",   "uint16_t"};
            case frontend::TypeKind::Int32:  return {false, 32, "INT32_MIN", "INT32_MAX", "uint32_t"};
            case frontend::TypeKind::Int64:
            case frontend::TypeKind::Isize:  return {false, 64, "INT64_MIN", "INT64_MAX", "uint64_t"};
            case frontend::TypeKind::Uint8:
            case frontend::TypeKind::Byte:   return {true,  8,  "0", "UINT8_MAX",  "uint8_t"};
            case frontend::TypeKind::Uint16: return {true,  16, "0", "UINT16_MAX", "uint16_t"};
            case frontend::TypeKind::Uint32: return {true,  32, "0", "UINT32_MAX", "uint32_t"};
            case frontend::TypeKind::Uint64:
            case frontend::TypeKind::Usize:  return {true,  64, "0", "UINT64_MAX", "uint64_t"};
            default:                         return {};
        }
    }

    [[nodiscard]] auto to_str_view_expr(const std::string& expr, frontend::TypeId t) const -> std::string {
        if (t.is_valid() && tt_.get(t).kind == frontend::TypeKind::Borrow &&
            tt_.get(t).elem_type == frontend::TypeId::Str()) {
            return expr;
        }
        return std::format("cfire_c11_str_view_of({})", expr);
    }

    void emit_sqlite_bind_args(
        std::size_t fi,
        const ir::MirFn& fn,
        const std::vector<ir::MirOperand>& args,
        std::size_t start_idx,
        const std::string& stmt_var,
        const ir::IrSpan& sp,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        int bind_idx = 1;
        for (std::size_t ai = start_idx; ai < args.size(); ++ai, ++bind_idx) {
            frontend::TypeId at = operand_mir_type(fn, lmap, args[ai]);
            std::string av = emit_operand(fi, fn, args[ai], out, sp, false);
            const auto& atd = tt_.get(at);
            if (at == frontend::TypeId::Str() ||
                (atd.kind == frontend::TypeKind::Borrow && atd.elem_type == frontend::TypeId::Str())) {
                out << std::format("                cfire_sqlite_bind_text({}, {}, {});\n",
                    stmt_var, bind_idx, to_str_view_expr(av, at));
            } else if (at == frontend::TypeId::Bool()) {
                out << std::format("                cfire_sqlite_bind_i32({}, {}, ({}) ? 1 : 0);\n",
                    stmt_var, bind_idx, av);
            } else if (atd.kind == frontend::TypeKind::Float32 || atd.kind == frontend::TypeKind::Float64) {
                out << std::format("                cfire_sqlite_bind_f64({}, {}, (double)({}));\n",
                    stmt_var, bind_idx, av);
            } else if (atd.kind == frontend::TypeKind::Slice ||
                       (atd.kind == frontend::TypeKind::Borrow && atd.elem_type.is_valid() &&
                        tt_.get(atd.elem_type).kind == frontend::TypeKind::Slice)) {
                frontend::TypeId st = (atd.kind == frontend::TypeKind::Borrow) ? atd.elem_type : at;
                frontend::TypeId el = slice_elem_type(st);
                std::string bv = fresh_tmp("_sbv");
                if (el == frontend::TypeId::Float32()) {
                    out << std::format("                cfire_bytes_view {} = {{ (const uint8_t*)(({}).ptr), ({}).len * sizeof(float) }};\n",
                        bv, av, av);
                } else {
                    out << std::format("                cfire_bytes_view {} = {{ (const uint8_t*)(({}).ptr), ({}).len }};\n",
                        bv, av, av);
                }
                out << std::format("                cfire_sqlite_bind_blob({}, {}, {});\n", stmt_var, bind_idx, bv);
            } else if (atd.kind == frontend::TypeKind::Int8 || atd.kind == frontend::TypeKind::Int16 ||
                       atd.kind == frontend::TypeKind::Int32 || atd.kind == frontend::TypeKind::Uint8 ||
                       atd.kind == frontend::TypeKind::Uint16 || atd.kind == frontend::TypeKind::Byte) {
                out << std::format("                cfire_sqlite_bind_i32({}, {}, (int32_t)({}));\n",
                    stmt_var, bind_idx, av);
            } else {
                out << std::format("                cfire_sqlite_bind_i64({}, {}, (int64_t)({}));\n",
                    stmt_var, bind_idx, av);
            }
        }
    }

    void emit_sqlite_map_row(
        frontend::TypeId row_t,
        const ir::MirStructMeta* sm,
        const std::string& stmt_var,
        const std::string& row_var,
        std::ostringstream& out
    ) {
        std::string rc = c_type_name(row_t);
        out << std::format("                    {} {} = {{0}};\n", rc, row_var);
        if (!sm) return;
        int col = 0;
        for (const auto& f : sm->fields) {
            if (f.db_column.empty()) continue;
            std::string fnm = c_ident(f.name);
            const auto& ftd = tt_.get(f.type);
            if (ftd.kind == frontend::TypeKind::Slice) {
                frontend::TypeId el = slice_elem_type(f.type);
                std::string bv = fresh_tmp("_qb");
                out << std::format("                    cfire_owned_bytes {} = cfire_sqlite_column_bytes({}, {});\n", bv, stmt_var, col);
                if (el == frontend::TypeId::Float32()) {
                    std::string cnt = fresh_tmp("_qf");
                    out << std::format("                    size_t {} = {}.len / sizeof(float);\n", cnt, bv);
                    out << std::format("                    {}.{} = cfire_c11_vec_alloc_exact(sizeof(float), _Alignof(float), {}, {});\n",
                        row_var, fnm, cnt, cnt);
                    out << std::format("                    if ({} > 0u && {}.ptr) memcpy({}.{}.ptr, {}.ptr, {} * sizeof(float));\n",
                        cnt, bv, row_var, fnm, bv, cnt);
                } else {
                    out << std::format("                    {}.{} = cfire_c11_vec_alloc_exact(1u, 1u, {}.len, {}.len);\n",
                        row_var, fnm, bv, bv);
                    out << std::format("                    if ({}.len > 0u && {}.ptr) memcpy({}.{}.ptr, {}.ptr, {}.len);\n",
                        bv, bv, row_var, fnm, bv, bv);
                }
                out << std::format("                    cfire_owned_bytes_free(&{});\n", bv);
            } else if (f.type == frontend::TypeId::Uint64() || f.type == frontend::TypeId::Usize() ||
                       f.type == frontend::TypeId::Int64() || f.type == frontend::TypeId::Isize()) {
                out << std::format("                    {}.{} = ({})cfire_sqlite_column_i64({}, {});\n",
                    row_var, fnm, c_type_name(f.type), stmt_var, col);
            } else if (f.type == frontend::TypeId::Int32() || f.type == frontend::TypeId::Int16() ||
                       f.type == frontend::TypeId::Int8() || f.type == frontend::TypeId::Uint32() ||
                       f.type == frontend::TypeId::Uint16() || f.type == frontend::TypeId::Uint8() ||
                       f.type == frontend::TypeId::Byte()) {
                out << std::format("                    {}.{} = ({})cfire_sqlite_column_i32({}, {});\n",
                    row_var, fnm, c_type_name(f.type), stmt_var, col);
            } else if (f.type == frontend::TypeId::Float64()) {
                out << std::format("                    {}.{} = cfire_sqlite_column_f64({}, {});\n", row_var, fnm, stmt_var, col);
            } else if (f.type == frontend::TypeId::Float32()) {
                out << std::format("                    {}.{} = (float)cfire_sqlite_column_f64({}, {});\n", row_var, fnm, stmt_var, col);
            } else if (f.type == frontend::TypeId::Bool()) {
                out << std::format("                    {}.{} = (cfire_sqlite_column_i32({}, {}) != 0);\n", row_var, fnm, stmt_var, col);
            } else {
                out << std::format("                    {}.{} = cfire_sqlite_column_str({}, {});\n", row_var, fnm, stmt_var, col);
            }
            ++col;
        }
    }

    [[nodiscard]] auto find_custom_bin_method(frontend::TypeId tid, std::string_view mname) const -> const ir::MirFn* {
        if (!tid.is_valid() || tid.is_unknown()) return nullptr;
        frontend::TypeId ut = tid;
        while (ut.is_valid() && !ut.is_unknown()) {
            const auto k = tt_.get(ut).kind;
            if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                k == frontend::TypeKind::Borrow || k == frontend::TypeKind::MutBorrow) {
                ut = tt_.get(ut).elem_type;
                continue;
            }
            break;
        }
        const auto& utd = tt_.get(ut);
        std::string_view qn = utd.base_name.empty() ? std::string_view(utd.name) : std::string_view(utd.base_name);
        const ir::MirStructMeta* target_sm = find_concrete_struct(mir_, qn, utd.type_args);
        const ir::MirEnumMeta* target_em = find_concrete_enum(mir_, qn, utd.type_args);
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.debug_name != mname || !fn.receiver_local || fn.param_locals.size() != 1) continue;
            if (*fn.receiver_local >= fn.locals.size()) continue;
            frontend::TypeId rt = fn.locals[*fn.receiver_local].type;
            while (rt.is_valid() && !rt.is_unknown()) {
                const auto k = tt_.get(rt).kind;
                if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                    k == frontend::TypeKind::Borrow || k == frontend::TypeKind::MutBorrow) {
                    rt = tt_.get(rt).elem_type;
                    continue;
                }
                break;
            }
            if (rt == ut) return &fn;
            if (target_sm) {
                const auto& rtd = tt_.get(rt);
                std::string_view rn = rtd.base_name.empty() ? std::string_view(rtd.name) : std::string_view(rtd.base_name);
                if (find_concrete_struct(mir_, rn, rtd.type_args) == target_sm) return &fn;
            }
            if (target_em) {
                const auto& rtd = tt_.get(rt);
                std::string_view rn = rtd.base_name.empty() ? std::string_view(rtd.name) : std::string_view(rtd.base_name);
                if (find_concrete_enum(mir_, rn, rtd.type_args) == target_em) return &fn;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto find_custom_eq_fn(frontend::TypeId tid) const -> const ir::MirFn* {
        return find_custom_bin_method(tid, "_eq");
    }

    [[nodiscard]] auto find_custom_cmp_fn(frontend::TypeId tid) const -> const ir::MirFn* {
        return find_custom_bin_method(tid, "_cmp");
    }

    [[nodiscard]] auto find_to_string_fn(frontend::TypeId tid) const -> const ir::MirFn* {
        if (!tid.is_valid() || tid.is_unknown()) return nullptr;
        frontend::TypeId ut = tid;
        while (ut.is_valid() && !ut.is_unknown()) {
            const auto k = tt_.get(ut).kind;
            if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                k == frontend::TypeKind::Borrow || k == frontend::TypeKind::MutBorrow) {
                ut = tt_.get(ut).elem_type;
                continue;
            }
            break;
        }
        const auto& utd = tt_.get(ut);
        std::string_view qn = utd.base_name.empty() ? std::string_view(utd.name) : std::string_view(utd.base_name);
        const ir::MirStructMeta* target_sm = find_concrete_struct(mir_, qn, utd.type_args);
        const ir::MirEnumMeta* target_em = find_concrete_enum(mir_, qn, utd.type_args);
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.debug_name != "to_string" || !fn.receiver_local || !fn.param_locals.empty()) continue;
            if (*fn.receiver_local >= fn.locals.size()) continue;
            frontend::TypeId rt = fn.locals[*fn.receiver_local].type;
            while (rt.is_valid() && !rt.is_unknown()) {
                const auto k = tt_.get(rt).kind;
                if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                    k == frontend::TypeKind::Borrow || k == frontend::TypeKind::MutBorrow) {
                    rt = tt_.get(rt).elem_type;
                    continue;
                }
                break;
            }
            if (rt == ut) return &fn;
            if (target_sm) {
                const auto& rtd = tt_.get(rt);
                std::string_view rn = rtd.base_name.empty() ? std::string_view(rtd.name) : std::string_view(rtd.base_name);
                if (find_concrete_struct(mir_, rn, rtd.type_args) == target_sm) return &fn;
            }
            if (target_em) {
                const auto& rtd = tt_.get(rt);
                std::string_view rn = rtd.base_name.empty() ? std::string_view(rtd.name) : std::string_view(rtd.base_name);
                if (find_concrete_enum(mir_, rn, rtd.type_args) == target_em) return &fn;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto ensure_sync_elem_drop_fn(frontend::TypeId el_t) -> std::string {
        if (!el_t.is_valid() || el_t.is_void() || el_t.is_unknown() || !type_needs_drop(el_t)) {
            return "NULL";
        }
        std::string fn_name = "_cfire_sync_drop_h" + fnv1a64_hex12(tt_.to_string(el_t));
        if (sync_drop_fn_emitted_.insert(el_t.index).second) {
            std::string ec = c_type_name(el_t);
            std::string dfn = ensure_type_helpers(el_t);
            deferred_helpers_ << std::format(
                "static void {}(void* _p) {{ if (_p) {{ {}(({}*)_p); }} }}\n",
                fn_name, dfn, ec);
        }
        return fn_name;
    }

    [[nodiscard]] auto atomic_width_bytes(frontend::TypeId el_t) const -> std::size_t {
        if (!el_t.is_valid() || el_t.is_unknown()) return 8;
        switch (tt_.get(el_t).kind) {
            case frontend::TypeKind::Bool:
            case frontend::TypeKind::Int8:
            case frontend::TypeKind::Uint8:
            case frontend::TypeKind::Byte:
                return 1;
            case frontend::TypeKind::Int16:
            case frontend::TypeKind::Uint16:
                return 2;
            case frontend::TypeKind::Int32:
            case frontend::TypeKind::Uint32:
            case frontend::TypeKind::Char:
                return 4;
            default:
                return 8;
        }
    }

    [[nodiscard]] auto atomic_val_to_u64_expr(const std::string& v, frontend::TypeId el_t) const -> std::string {
        if (!el_t.is_valid() || el_t.is_unknown()) return std::format("((uint64_t)({}))", v);
        switch (tt_.get(el_t).kind) {
            case frontend::TypeKind::Bool:   return std::format("((uint64_t)(({}) ? 1u : 0u))", v);
            case frontend::TypeKind::Int8:   return std::format("((uint64_t)(uint8_t)(int8_t)({}))", v);
            case frontend::TypeKind::Int16:  return std::format("((uint64_t)(uint16_t)(int16_t)({}))", v);
            case frontend::TypeKind::Int32:  return std::format("((uint64_t)(uint32_t)(int32_t)({}))", v);
            case frontend::TypeKind::Int64:
            case frontend::TypeKind::Isize:  return std::format("((uint64_t)(int64_t)({}))", v);
            default:                         return std::format("((uint64_t)({}))", v);
        }
    }

    [[nodiscard]] auto atomic_u64_to_val_expr(const std::string& u, frontend::TypeId el_t) -> std::string {
        if (!el_t.is_valid() || el_t.is_unknown()) return std::format("((int64_t)({}))", u);
        switch (tt_.get(el_t).kind) {
            case frontend::TypeKind::Bool:   return std::format("(bool)(({}) != 0u)", u);
            case frontend::TypeKind::Int8:   return std::format("((int8_t)(uint8_t)({}))", u);
            case frontend::TypeKind::Int16:  return std::format("((int16_t)(uint16_t)({}))", u);
            case frontend::TypeKind::Int32:  return std::format("((int32_t)(uint32_t)({}))", u);
            case frontend::TypeKind::Int64:  return std::format("((int64_t)({}))", u);
            case frontend::TypeKind::Isize:  return std::format("((ptrdiff_t)(int64_t)({}))", u);
            default:                         return std::format("(({})({}))", c_type_name(el_t), u);
        }
    }

    [[nodiscard]] auto local_is_read_in_fn(std::size_t fi, ir::LocalId lid) const -> bool {
        if (lid == ir::kInvalidId || fi >= mir_.functions.size()) return false;
        const auto& fn = mir_.functions[fi];
        auto op_uses = [&](const ir::MirOperand& op) -> bool {
            if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) return cp->local == lid;
            if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) return mv->local == lid;
            if (const auto* br = std::get_if<ir::MirOpBorrow>(&op)) return br->local == lid;
            if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&op)) return mb->local == lid;
            if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) return pr->place.base == lid && pr->place.global_sym == ir::kInvalidId;
            return false;
        };
        auto rval_uses = [&](const ir::MirRValue& rv) -> bool {
            return std::visit([&](const auto& r) -> bool {
                using T = std::decay_t<decltype(r)>;
                if constexpr (std::is_same_v<T, ir::MirRvUse>) return op_uses(r.operand);
                else if constexpr (std::is_same_v<T, ir::MirRvUnary>) return op_uses(r.operand);
                else if constexpr (std::is_same_v<T, ir::MirRvBinary>) return op_uses(r.left) || op_uses(r.right);
                else if constexpr (std::is_same_v<T, ir::MirRvCast>) return op_uses(r.operand);
                else if constexpr (std::is_same_v<T, ir::MirRvMaterializeOwned>) return op_uses(r.operand);
                else if constexpr (std::is_same_v<T, ir::MirRvSliceRange>) {
                    return op_uses(r.object) || (r.start && op_uses(*r.start)) || (r.end && op_uses(*r.end));
                } else if constexpr (std::is_same_v<T, ir::MirRvLen>) return op_uses(r.object);
                else if constexpr (std::is_same_v<T, ir::MirRvEnumDiscriminant>) return op_uses(r.enum_val);
                else if constexpr (std::is_same_v<T, ir::MirRvErrorPushFrame>) return op_uses(r.err);
                else if constexpr (std::is_same_v<T, ir::MirRvMakeArray> || std::is_same_v<T, ir::MirRvMakeTuple>) {
                    for (const auto& e : r.elems) if (op_uses(e)) return true;
                    return false;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeEnum>) {
                    for (const auto& p : r.payload) if (op_uses(p)) return true;
                    return false;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeContainer>) {
                    for (const auto& a : r.args) if (op_uses(a)) return true;
                    return false;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeStruct>) {
                    for (const auto& f : r.fields) if (op_uses(f.second)) return true;
                    return false;
                } else if constexpr (std::is_same_v<T, ir::MirRvMakeClosure>) {
                    for (const auto& c : r.captures) if (op_uses(c)) return true;
                    return false;
                } else if constexpr (std::is_same_v<T, ir::MirRvIsSome>) return op_uses(r.opt);
                else if constexpr (std::is_same_v<T, ir::MirRvUnwrapSome>) return op_uses(r.opt);
                else if constexpr (std::is_same_v<T, ir::MirRvIsOk>) return op_uses(r.res);
                else if constexpr (std::is_same_v<T, ir::MirRvUnwrapOk>) return op_uses(r.res);
                else if constexpr (std::is_same_v<T, ir::MirRvUnwrapErr>) return op_uses(r.res);
                else return false;
            }, rv);
        };
        for (const auto& bb : fn.blocks) {
            for (const auto& st : bb.stmts) {
                if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                    if (asg->place.global_sym == ir::kInvalidId && asg->place.base == lid && !asg->place.projections.empty()) return true;
                    if (rval_uses(asg->rvalue)) return true;
                } else if (const auto* fv = std::get_if<ir::MirStmtFmtAppendVal>(&st)) {
                    if (op_uses(fv->value)) return true;
                }
            }
            if (const auto* mc = std::get_if<ir::MirTermCall>(&bb.terminator)) {
                for (const auto& a : mc->args) if (op_uses(a)) return true;
                if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc->callee)) {
                    if (cm->receiver && op_uses(*cm->receiver)) return true;
                } else if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc->callee)) {
                    if (cb->receiver && op_uses(*cb->receiver)) return true;
                    if (cb->closure_arg && *cb->closure_arg == lid) return true;
                } else if (const auto* cc = std::get_if<ir::MirCallClosure>(&mc->callee)) {
                    if (cc->callee_local == lid) return true;
                    if (cc->callee_place && cc->callee_place->base == lid) return true;
                }
            } else if (const auto* ret = std::get_if<ir::MirTermReturn>(&bb.terminator)) {
                if (ret->value && op_uses(*ret->value)) return true;
            } else if (const auto* br = std::get_if<ir::MirTermBranch>(&bb.terminator)) {
                if (op_uses(br->cond)) return true;
            } else if (const auto* sw = std::get_if<ir::MirTermSwitchInt>(&bb.terminator)) {
                if (op_uses(sw->discr)) return true;
            } else if (const auto* pan = std::get_if<ir::MirTermPanic>(&bb.terminator)) {
                if (op_uses(pan->msg)) return true;
            }
        }
        return false;
    }

    [[nodiscard]] auto ensure_async_task_trampoline(ir::ClosureId cid, frontend::TypeId val_t) -> std::string {
        const auto& env = mir_.closure_envs[cid];
        const std::uint32_t vt_idx = (val_t.is_valid() && !val_t.is_unknown()) ? val_t.index : 0u;
        const std::uint64_t key = (static_cast<std::uint64_t>(cid) << 32) | static_cast<std::uint64_t>(vt_idx);
        std::string tname = std::format("_cfire_task_tramp_c{}_t{}", cenv_tag(env), fnv1a64_hex12(tt_.to_string(val_t)));
        if (async_task_tramp_emitted_.insert(key).second) {
            std::string fn_c = fn_c_name_.at(env.fn_sym);
            const auto* cfn = find_fn_by_sym(mir_, env.fn_sym);
            frontend::TypeId actual_ret = cfn ? cfn->return_type : frontend::TypeId::Void();
            if (!val_t.is_valid() || val_t.is_void() || val_t.is_unknown()) {
                deferred_helpers_ << std::format("static void {}(void* _ctx, void* _out) {{\n", tname);
                deferred_helpers_ << "    (void)_out;\n";
                if (actual_ret.is_valid() && !actual_ret.is_void() && !actual_ret.is_unknown()) {
                    std::string rc = c_type_name(actual_ret);
                    if (type_needs_drop(actual_ret)) {
                        std::string dfn = ensure_type_helpers(actual_ret);
                        deferred_helpers_ << std::format("    {} _r = {}(_ctx); {}(&_r);\n}}\n", rc, fn_c, dfn);
                    } else {
                        deferred_helpers_ << std::format("    (void){}(_ctx);\n}}\n", fn_c);
                    }
                } else {
                    deferred_helpers_ << std::format("    {}(_ctx);\n}}\n", fn_c);
                }
            } else {
                std::string vc = c_type_name(val_t);
                std::string dfn = type_needs_drop(val_t) ? ensure_type_helpers(val_t) : std::string{};
                deferred_helpers_ << std::format("static void {}(void* _ctx, void* _out) {{\n", tname);
                std::string call_e = std::format("{}(_ctx)", fn_c);
                if (actual_ret.is_valid() && !actual_ret.is_void() && actual_ret != val_t) {
                    call_e = coerce_value_to_type(call_e, actual_ret, val_t);
                }
                deferred_helpers_ << std::format("    {} _rv = {};\n", vc, call_e);
                deferred_helpers_ << std::format("    if (_out) {{ *(({}*)_out) = _rv; }}", vc);
                if (!dfn.empty()) {
                    deferred_helpers_ << std::format(" else {{ {}(&_rv); }}\n}}\n", dfn);
                } else {
                    deferred_helpers_ << "\n}\n";
                }
            }
        }
        return tname;
    }

    void emit_async_scope_spawn_post(
        std::size_t fi,
        const ir::MirFn& fn,
        const std::string& scope_expr,
        const ir::MirOperand& cl_op,
        std::optional<ir::MirPlace> dest,
        frontend::TypeId result_elem_type,
        std::ostringstream& out,
        const ir::IrSpan& sp
    ) {
        const auto& lmap = fn_locals_[fi];
        std::optional<ir::LocalId> cl_lid;
        if (const auto* mv = std::get_if<ir::MirOpMove>(&cl_op)) cl_lid = mv->local;
        else if (const auto* cp = std::get_if<ir::MirOpCopy>(&cl_op)) cl_lid = cp->local;

        std::string cl_v = fresh_tmp("_spcl");
        out << std::format("        cfire_closure_void {} = {};\n",
            cl_v, emit_operand(fi, fn, cl_op, out, sp, false));
        if (cl_lid && *cl_lid < fn.locals.size() && lmap.at(*cl_lid).c_type == "cfire_closure_void") {
            out << std::format("        {} = ((cfire_closure_void){{0}});\n", local_expr(fi, *cl_lid));
        }

        const bool track_result = result_elem_type.is_valid() && !result_elem_type.is_void() && !result_elem_type.is_unknown();
        const bool dest_used = dest.has_value() && dest->global_sym == ir::kInvalidId && local_is_read_in_fn(fi, dest->base);

        if (!track_result && !dest_used) {
            out << std::format("        cfire_async_scope_post({}, {});\n", scope_expr, cl_v);
            return;
        }

        std::optional<ir::ClosureId> cid;
        if (cl_lid) {
            auto it = fn_closure_local_id_[fi].find(*cl_lid);
            if (it != fn_closure_local_id_[fi].end()) cid = it->second;
        }
        if (!cid) {
            out << std::format("        cfire_async_scope_post({}, {});\n", scope_expr, cl_v);
            return;
        }

        frontend::TypeId val_t = track_result ? result_elem_type : frontend::TypeId::Void();
        if (!track_result && dest_used) {
            frontend::TypeId dt = place_mir_type(fn, lmap, *dest);
            if (is_async_task_type(tt_, dt)) {
                frontend::TypeId ta = sync_generic_arg(tt_, dt);
                if (ta.is_valid() && !ta.is_void() && !ta.is_unknown()) val_t = ta;
            }
        }
        std::string tramp = ensure_async_task_trampoline(*cid, val_t);
        std::string tv = fresh_tmp("_task");
        if (val_t.is_void()) {
            out << std::format("        cfire_async_task_t {} = cfire_async_scope_spawn_task({}, {}, {}.ctx, {}.drop, 0u, 1u, NULL);\n",
                tv, scope_expr, tramp, cl_v, cl_v);
        } else {
            std::string vc = c_type_name(val_t);
            std::string dfn = ensure_sync_elem_drop_fn(val_t);
            out << std::format("        cfire_async_task_t {} = cfire_async_scope_spawn_task({}, {}, {}.ctx, {}.drop, sizeof({}), _Alignof({}), {});\n",
                tv, scope_expr, tramp, cl_v, cl_v, vc, vc, dfn);
        }
        if (track_result) {
            out << std::format("        cfire_async_scope_track_result({}, {});\n", scope_expr, tv);
        }
        if (dest_used && dest.has_value()) {
            frontend::TypeId dt = place_mir_type(fn, lmap, *dest);
            out << emit_assign_to_place(fi, fn, *dest, dt, tv, out, sp);
        } else {
            out << std::format("        cfire_async_task_release({});\n", tv);
        }
    }

    void emit_async_scope_stmt(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirStmtAsyncScopeOp& ao,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string sv = local_expr(fi, ao.scope_local);
        switch (ao.kind) {
            case ir::MirStmtAsyncScopeOp::Kind::Create: {
                std::string ws = ao.arg ? emit_operand(fi, fn, *ao.arg, out, ao.span, false) : "0";
                out << std::format("        {} = cfire_async_scope_create((size_t)({}));\n", sv, ws);
                break;
            }
            case ir::MirStmtAsyncScopeOp::Kind::Post: {
                if (ao.arg) {
                    emit_async_scope_spawn_post(fi, fn, sv, *ao.arg, ao.dest, ao.result_elem_type, out, ao.span);
                }
                break;
            }
            case ir::MirStmtAsyncScopeOp::Kind::Defer: {
                if (ao.arg) {
                    std::optional<ir::LocalId> cl_lid;
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&*ao.arg)) cl_lid = mv->local;
                    else if (const auto* cp = std::get_if<ir::MirOpCopy>(&*ao.arg)) cl_lid = cp->local;
                    std::string dv = fresh_tmp("_dfcl");
                    out << std::format("        cfire_closure_void {} = {};\n",
                        dv, emit_operand(fi, fn, *ao.arg, out, ao.span, false));
                    if (cl_lid && *cl_lid < fn.locals.size() && lmap.at(*cl_lid).c_type == "cfire_closure_void") {
                        out << std::format("        {} = ((cfire_closure_void){{0}});\n", local_expr(fi, *cl_lid));
                    }
                    out << std::format("        cfire_async_scope_defer({}, {});\n", sv, dv);
                }
                break;
            }
            case ir::MirStmtAsyncScopeOp::Kind::Finish: {
                out << std::format("        cfire_async_scope_finish({}, NULL, NULL);\n", sv);
                if (ao.dest && ao.result_elem_type.is_valid() && !ao.result_elem_type.is_void() && !ao.result_elem_type.is_unknown()) {
                    frontend::TypeId dt = place_mir_type(fn, lmap, *ao.dest);
                    std::string ec = c_type_name(ao.result_elem_type);
                    std::string cv = fresh_tmp("_asc");
                    out << std::format("        cfire_owned_vec {} = cfire_async_scope_collect_results({}, sizeof({}), _Alignof({}));\n",
                        cv, sv, ec, ec);
                    out << emit_assign_to_place(fi, fn, *ao.dest, dt, cv, out, ao.span);
                }
                break;
            }
            case ir::MirStmtAsyncScopeOp::Kind::Release: {
                out << std::format("        if ({}) {{ cfire_async_scope_release({}); {} = NULL; }}\n", sv, sv, sv);
                break;
            }
        }
    }

    void emit_sync_or_task_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        const ir::MirCallMethod& cm,
        frontend::TypeId owner_t,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        std::string rval = cm.receiver ? emit_operand(fi, fn, *cm.receiver, out, mc.span, false) : "NULL";
        const std::string& m = cm.name;

        if (is_sync_channel_type(tt_, owner_t)) {
            frontend::TypeId el_t = sync_generic_arg(tt_, owner_t);
            std::string ec = c_type_name(el_t);
            if (m == "send" && !mc.args.empty()) {
                std::string vv = fresh_tmp("_csv");
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                std::string av = coerce_value_to_type(emit_operand(fi, fn, mc.args[0], out, mc.span, true), at, el_t);
                out << std::format("        {} {} = {};\n", ec, vv, av);
                out << std::format("        (void)cfire_chan_send({}, &{});\n", rval, vv);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            if (m == "recv" || m == "try_recv" || m == "recv_timeout") {
                std::string oc = c_type_name(dst_t);
                std::string ov = fresh_tmp("_rcv");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                if (m == "recv") {
                    out << std::format("        if (cfire_chan_recv({}, &{}.value)) {{ {}.has_val = 1; }}\n", rval, ov, ov);
                } else if (m == "try_recv") {
                    out << std::format("        if (cfire_chan_try_recv({}, &{}.value)) {{ {}.has_val = 1; }}\n", rval, ov, ov);
                } else {
                    std::string ms_s = mc.args.empty() ? "0" : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                    out << std::format("        if (cfire_chan_recv_timeout({}, (int64_t)({}), &{}.value)) {{ {}.has_val = 1; }}\n",
                        rval, ms_s, ov, ov);
                }
                store_res(ov);
                return;
            }
            if (m == "recv_ctx" && !mc.args.empty()) {
                std::string rc = c_type_name(dst_t);
                std::string rv = fresh_tmp("_rctx");
                frontend::TypeId ct = operand_mir_type(fn, lmap, mc.args[0]);
                std::string cs = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                const auto& ctd = tt_.get(ct);
                std::string_view cqn = ctd.base_name.empty() ? std::string_view(ctd.name) : std::string_view(ctd.base_name);
                const auto* csm = find_concrete_struct(mir_, cqn, ctd.type_args);
                const bool has_inner = csm && std::any_of(csm->fields.begin(), csm->fields.end(),
                    [](const auto& f) { return f.name == "_inner"; });
                std::string ch_expr = has_inner
                    ? std::format("((cfire_ctx_t)(({})._inner->val._h))", cs)
                    : std::format("((cfire_ctx_t)({}))", cs);
                out << std::format("        {} {} = {{0}};\n", rc, rv);
                out << std::format("        if (cfire_chan_recv_ctx({}, {}, &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                    rval, ch_expr, rv, rv, rv);
                store_res(rv);
                return;
            }
            if (m == "length" || m == "len" || m == "size") {
                store_res(std::format("(({})cfire_chan_length({}))", c_type_name(dst_t), rval));
                return;
            }
            if (m == "close") {
                out << std::format("        cfire_chan_close({});\n", rval);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
        }

        if (is_sync_mutex_type(tt_, owner_t)) {
            frontend::TypeId el_t = sync_generic_arg(tt_, owner_t);
            if (el_t.is_void()) {
                if (m == "lock") {
                    out << std::format("        cfire_mutex_lock({});\n", rval);
                    out << "        goto bb" << mc.next_bb << ";\n";
                    return;
                }
                if (m == "unlock") {
                    out << std::format("        cfire_mutex_unlock({});\n", rval);
                    out << "        goto bb" << mc.next_bb << ";\n";
                    return;
                }
                if (m == "try_lock") {
                    store_res(std::format("cfire_mutex_try_lock({})", rval));
                    return;
                }
                if (m == "with_lock" && !mc.args.empty()) {
                    frontend::TypeId ft = operand_mir_type(fn, lmap, mc.args[0]);
                    const auto& ftd = tt_.get(ft);
                    frontend::TypeId ret_t = (ftd.kind == frontend::TypeKind::Function && ftd.ret_type.is_valid() && !ftd.ret_type.is_unknown())
                        ? ftd.ret_type : dst_t;
                    std::optional<ir::LocalId> cl_lid;
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&mc.args[0])) cl_lid = mv->local;
                    else if (const auto* cp = std::get_if<ir::MirOpCopy>(&mc.args[0])) cl_lid = cp->local;
                    if (cl_lid && fn_closure_local_id_[fi].contains(*cl_lid)) {
                        ir::ClosureId cid = fn_closure_local_id_[fi].at(*cl_lid);
                        if (const auto* cfn = find_fn_by_sym(mir_, mir_.closure_envs[cid].fn_sym)) {
                            ret_t = cfn->return_type;
                        }
                    }
                    std::string ret_c = c_type_name(ret_t);
                    std::string cl_s = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                    std::string clv = fresh_tmp("_wlcl");
                    out << std::format("        cfire_closure_void {} = {};\n", clv, cl_s);
                    out << std::format("        cfire_mutex_lock({});\n", rval);
                    if (ret_c == "void") {
                        out << std::format("        ((void (*)(void*))({}.fn))({}.ctx);\n", clv, clv);
                        out << std::format("        cfire_mutex_unlock({});\n", rval);
                        if (!dst_t.is_void() && !dst_t.is_never()) {
                            store_res(std::format("(({}){{0}})", c_type_name(dst_t)));
                        } else {
                            out << "        goto bb" << mc.next_bb << ";\n";
                        }
                    } else {
                        std::string wres = fresh_tmp("_wlr");
                        out << std::format("        {} {} = (({} (*)(void*))({}.fn))({}.ctx);\n", ret_c, wres, ret_c, clv, clv);
                        out << std::format("        cfire_mutex_unlock({});\n", rval);
                        if (dst_t.is_void() && type_needs_drop(ret_t)) {
                            std::string dfn = ensure_type_helpers(ret_t);
                            out << std::format("        {}(&{});\n", dfn, wres);
                            out << "        goto bb" << mc.next_bb << ";\n";
                        } else {
                            store_res(wres);
                        }
                    }
                    return;
                }
            } else {
                std::string ec = c_type_name(el_t);
                if (m == "lock") {
                    std::string gv = fresh_tmp("_mg");
                    out << std::format("        cfire_mutex_box_retain({});\n", rval);
                    out << std::format("        (void)cfire_mutex_box_lock({});\n", rval);
                    out << std::format("        cfire_mutex_guard_t {} = {{ .box = {} }};\n", gv, rval);
                    store_res(gv);
                    return;
                }
                if (m == "try_lock") {
                    std::string oc = c_type_name(dst_t);
                    std::string ov = fresh_tmp("_tlg");
                    out << std::format("        {} {} = {{0}};\n", oc, ov);
                    out << std::format("        if (cfire_mutex_box_try_lock({}) != NULL) {{ cfire_mutex_box_retain({}); {}.has_val = 1; {}.value.box = {}; }}\n",
                        rval, rval, ov, ov, rval);
                    store_res(ov);
                    return;
                }
                if (m == "get") {
                    std::string mv = fresh_tmp("_mgv");
                    std::string pv = fresh_tmp("_mgp");
                    out << std::format("        {}* {} = ({}*)cfire_mutex_box_lock({});\n", ec, pv, ec, rval);
                    std::string rd = (type_needs_drop(el_t) && !is_move_only_or_own_type(el_t))
                        ? std::format("cfire_clone_{}(*{})", type_helper_tag(el_t), pv)
                        : std::format("(*{})", pv);
                    out << std::format("        {} {} = {};\n", ec, mv, rd);
                    out << std::format("        cfire_mutex_box_unlock({});\n", rval);
                    store_res(mv);
                    return;
                }
                if (m == "set" && !mc.args.empty()) {
                    std::string nv = fresh_tmp("_msv");
                    std::string pv = fresh_tmp("_msp");
                    frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                    std::string av = coerce_value_to_type(emit_operand(fi, fn, mc.args[0], out, mc.span, true), at, el_t);
                    out << std::format("        {} {} = {};\n", ec, nv, av);
                    out << std::format("        {}* {} = ({}*)cfire_mutex_box_lock({});\n", ec, pv, ec, rval);
                    if (type_needs_drop(el_t)) {
                        std::string dfn = ensure_type_helpers(el_t);
                        out << std::format("        {}({});\n", dfn, pv);
                    }
                    out << std::format("        *{} = {};\n", pv, nv);
                    out << std::format("        cfire_mutex_box_unlock({});\n", rval);
                    out << "        goto bb" << mc.next_bb << ";\n";
                    return;
                }
                if (m == "with_lock" && !mc.args.empty()) {
                    frontend::TypeId ft = operand_mir_type(fn, lmap, mc.args[0]);
                    const auto& ftd = tt_.get(ft);
                    frontend::TypeId ret_t = (ftd.kind == frontend::TypeKind::Function && ftd.ret_type.is_valid() && !ftd.ret_type.is_unknown())
                        ? ftd.ret_type : dst_t;
                    std::optional<ir::LocalId> cl_lid;
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&mc.args[0])) cl_lid = mv->local;
                    else if (const auto* cp = std::get_if<ir::MirOpCopy>(&mc.args[0])) cl_lid = cp->local;
                    if (cl_lid && fn_closure_local_id_[fi].contains(*cl_lid)) {
                        ir::ClosureId cid = fn_closure_local_id_[fi].at(*cl_lid);
                        if (const auto* cfn = find_fn_by_sym(mir_, mir_.closure_envs[cid].fn_sym)) {
                            ret_t = cfn->return_type;
                        }
                    }
                    std::string ret_c = c_type_name(ret_t);
                    std::string cl_s = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                    std::string clv = fresh_tmp("_wlcl");
                    std::string pv = fresh_tmp("_wlp");
                    out << std::format("        cfire_closure_void {} = {};\n", clv, cl_s);
                    out << std::format("        {}* {} = ({}*)cfire_mutex_box_lock({});\n", ec, pv, ec, rval);
                    if (ret_c == "void") {
                        out << std::format("        ((void (*)(void*, {}*))({}.fn))({}.ctx, {});\n", ec, clv, clv, pv);
                        out << std::format("        cfire_mutex_box_unlock({});\n", rval);
                        if (!dst_t.is_void() && !dst_t.is_never()) {
                            store_res(std::format("(({}){{0}})", c_type_name(dst_t)));
                        } else {
                            out << "        goto bb" << mc.next_bb << ";\n";
                        }
                    } else {
                        std::string wres = fresh_tmp("_wlr");
                        out << std::format("        {} {} = (({} (*)(void*, {}*))({}.fn))({}.ctx, {});\n", ret_c, wres, ret_c, ec, clv, clv, pv);
                        out << std::format("        cfire_mutex_box_unlock({});\n", rval);
                        if (dst_t.is_void() && type_needs_drop(ret_t)) {
                            std::string dfn = ensure_type_helpers(ret_t);
                            out << std::format("        {}(&{});\n", dfn, wres);
                            out << "        goto bb" << mc.next_bb << ";\n";
                        } else {
                            store_res(wres);
                        }
                    }
                    return;
                }
            }
        }

        if (is_sync_mutex_guard_type(tt_, owner_t)) {
            frontend::TypeId el_t = sync_generic_arg(tt_, owner_t);
            std::string ec = c_type_name(el_t);
            if (m == "get") {
                std::string pv = std::format("(({}*)cfire_mutex_box_data(({}).box))", ec, rval);
                std::string rd = (type_needs_drop(el_t) && !is_move_only_or_own_type(el_t))
                    ? std::format("cfire_clone_{}(*{})", type_helper_tag(el_t), pv)
                    : std::format("(*{})", pv);
                store_res(rd);
                return;
            }
            if (m == "set" && !mc.args.empty()) {
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                std::string av = coerce_value_to_type(emit_operand(fi, fn, mc.args[0], out, mc.span, true), at, el_t);
                std::string pv = fresh_tmp("_gp");
                out << std::format("        {}* {} = ({}*)cfire_mutex_box_data(({}).box);\n", ec, pv, ec, rval);
                if (type_needs_drop(el_t)) {
                    std::string dfn = ensure_type_helpers(el_t);
                    out << std::format("        {}({});\n", dfn, pv);
                }
                out << std::format("        *{} = {};\n", pv, av);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
        }

        if (is_sync_atomic_type(tt_, owner_t)) {
            frontend::TypeId el_t = sync_generic_arg(tt_, owner_t);
            if (m == "load") {
                store_res(atomic_u64_to_val_expr(std::format("cfire_atomic_load({})", rval), el_t));
                return;
            }
            if (m == "store" && !mc.args.empty()) {
                std::string av = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                out << std::format("        cfire_atomic_store({}, {});\n", rval, atomic_val_to_u64_expr(av, el_t));
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            if ((m == "add" || m == "sub" || m == "fetch_add" || m == "fetch_sub") && !mc.args.empty()) {
                std::string dv = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                std::string call_e = std::format("cfire_atomic_{}({}, {})", m, rval, atomic_val_to_u64_expr(dv, el_t));
                store_res(atomic_u64_to_val_expr(call_e, el_t));
                return;
            }
            if (m == "cas" && mc.args.size() >= 2) {
                std::string ev = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                std::string dv = emit_operand(fi, fn, mc.args[1], out, mc.span, false);
                store_res(std::format("cfire_atomic_cas({}, {}, {})",
                    rval, atomic_val_to_u64_expr(ev, el_t), atomic_val_to_u64_expr(dv, el_t)));
                return;
            }
        }

        if (is_async_task_type(tt_, owner_t) && m == "join") {
            frontend::TypeId el_t = sync_generic_arg(tt_, owner_t);
            if (el_t.is_void() || dst_t.is_void()) {
                out << std::format("        cfire_async_task_join({}, NULL);\n", rval);
                out << "        goto bb" << mc.next_bb << ";\n";
            } else {
                std::string vc = c_type_name(el_t);
                std::string jv = fresh_tmp("_tjv");
                out << std::format("        {} {} = {{0}};\n", vc, jv);
                out << std::format("        cfire_async_task_join({}, &{});\n", rval, jv);
                store_res(jv);
            }
            return;
        }

        out << "        goto bb" << mc.next_bb << ";\n";
    }

    void emit_col_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        const ir::MirCallMethod& cm,
        frontend::TypeId owner_t,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string fesc = c_escape_string(mc.span.source_path);
        const bool want_ret = mc.dest && !dst_t.is_void() && !dst_t.is_never();
        auto store_res = [&](const std::string& expr) {
            if (want_ret) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        std::string rval = cm.receiver ? emit_operand(fi, fn, *cm.receiver, out, mc.span, false) : "NULL";
        if (cm.receiver) {
            frontend::TypeId raw_rt = operand_mir_type(fn, lmap, *cm.receiver);
            if (raw_rt.is_valid() && (tt_.get(raw_rt).kind == frontend::TypeKind::Borrow ||
                                      tt_.get(raw_rt).kind == frontend::TypeKind::MutBorrow)) {
                rval = std::format("(*({}))", rval);
            }
        }
        const std::string& m = cm.name;

        auto prep_take_val = [&](const ir::MirOperand& op, frontend::TypeId target_t, std::string_view pfx) -> std::string {
            frontend::TypeId at = operand_mir_type(fn, lmap, op);
            std::string tc = c_type_name(target_t);
            std::string av = emit_operand(fi, fn, op, out, mc.span, true);
            if (target_t == frontend::TypeId::Str() && at.is_valid() &&
                tt_.get(at).kind == frontend::TypeKind::Borrow && tt_.get(at).elem_type == frontend::TypeId::Str()) {
                av = std::format("cfire_c11_str_materialize_view({})", av);
            } else {
                av = coerce_value_to_type(av, at, target_t);
            }
            std::string tmpv = fresh_tmp(pfx);
            out << std::format("        {} {} = {};\n", tc, tmpv, av);
            return tmpv;
        };

        auto prep_borrow_val = [&](const ir::MirOperand& op, frontend::TypeId target_t, std::string_view pfx) -> std::string {
            frontend::TypeId at = operand_mir_type(fn, lmap, op);
            std::string tc = c_type_name(target_t);
            std::string av = emit_operand(fi, fn, op, out, mc.span, false);
            if (target_t == frontend::TypeId::Str() && at.is_valid() &&
                tt_.get(at).kind == frontend::TypeKind::Borrow && tt_.get(at).elem_type == frontend::TypeId::Str()) {
                av = std::format("cfire_c11_str_borrow_view({})", av);
            } else {
                av = coerce_value_to_type(av, at, target_t);
            }
            std::string tmpv = fresh_tmp(pfx);
            out << std::format("        {} {} = {};\n", tc, tmpv, av);
            return tmpv;
        };

        if (is_col_set_type(tt_, owner_t) || is_col_sorted_set_type(tt_, owner_t)) {
            const bool is_sorted = is_col_sorted_set_type(tt_, owner_t);
            const char* pfx = is_sorted ? "cfire_col_sorted_set" : "cfire_col_set";
            frontend::TypeId el_t = col_arg0(tt_, owner_t);
            if ((m == "insert" || m == "upsert") && !mc.args.empty()) {
                std::string vv = prep_take_val(mc.args[0], el_t, "_csv");
                store_res(std::format("{}_{}_take({}, &{})", pfx, m, rval, vv));
                return;
            }
            if ((m == "contains" || m == "remove") && !mc.args.empty()) {
                std::string vv = prep_borrow_val(mc.args[0], el_t, "_ckv");
                store_res(std::format("{}_{}({}, &{})", pfx, m, rval, vv));
                return;
            }
            if (m == "length" || m == "len" || m == "size") {
                store_res(std::format("(({}){}_length({}))", c_type_name(dst_t), pfx, rval));
                return;
            }
            if (m == "is_empty") {
                store_res(std::format("{}_is_empty({})", pfx, rval));
                return;
            }
            if (m == "clear") {
                out << std::format("        {}_clear({});\n", pfx, rval);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            if (m == "extend" && !mc.args.empty()) {
                std::string ov = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                out << std::format("        {}_extend({}, {});\n", pfx, rval, ov);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            if ((m == "union" || m == "intersection" || m == "difference" || m == "symmetric_difference" ||
                 m == "is_subset" || m == "is_superset" || m == "is_disjoint") && !mc.args.empty()) {
                std::string ov = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                store_res(std::format("{}_{}({}, {})", pfx, m, rval, ov));
                return;
            }
            if (m == "to_slice") {
                store_res(std::format("{}_to_vec({})", pfx, rval));
                return;
            }
            if (is_sorted && (m == "first" || m == "last")) {
                std::string oc = c_type_name(dst_t);
                std::string ov = fresh_tmp("_ssfl");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                out << std::format("        if (cfire_col_sorted_set_{}_clone({}, &{}.value)) {{ {}.has_val = 1; }}\n",
                    m, rval, ov, ov);
                store_res(ov);
                return;
            }
        }

        if (is_col_map_type(tt_, owner_t) || is_col_sorted_map_type(tt_, owner_t)) {
            const bool is_sorted = is_col_sorted_map_type(tt_, owner_t);
            const char* pfx = is_sorted ? "cfire_col_sorted_map" : "cfire_col_map";
            frontend::TypeId kt = col_arg0(tt_, owner_t);
            frontend::TypeId vt = col_arg1(tt_, owner_t);
            if (m == "contains" && !mc.args.empty()) {
                std::string kv = prep_borrow_val(mc.args[0], kt, "_cmk");
                store_res(std::format("{}_contains({}, &{})", pfx, rval, kv));
                return;
            }
            if (m == "get" && !mc.args.empty()) {
                std::string kv = prep_borrow_val(mc.args[0], kt, "_cmk");
                std::string oc = c_type_name(dst_t);
                std::string ov = fresh_tmp("_cmg");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                out << std::format("        if ({}_get_clone({}, &{}, &{}.value)) {{ {}.has_val = 1; }}\n",
                    pfx, rval, kv, ov, ov);
                store_res(ov);
                return;
            }
            if ((m == "insert" || m == "upsert") && mc.args.size() >= 2) {
                std::string kv = prep_take_val(mc.args[0], kt, "_cmk");
                std::string vv = prep_take_val(mc.args[1], vt, "_cmv");
                if (want_ret) {
                    std::string oc = c_type_name(dst_t);
                    std::string ov = fresh_tmp("_cmi");
                    out << std::format("        {} {} = {{0}};\n", oc, ov);
                    out << std::format("        if ({}_insert_take({}, &{}, &{}, &{}.value)) {{ {}.has_val = 1; }}\n",
                        pfx, rval, kv, vv, ov, ov);
                    store_res(ov);
                } else {
                    out << std::format("        (void){}_insert_take({}, &{}, &{}, NULL);\n",
                        pfx, rval, kv, vv);
                    out << "        goto bb" << mc.next_bb << ";\n";
                }
                return;
            }
            if (m == "remove" && !mc.args.empty()) {
                std::string kv = prep_borrow_val(mc.args[0], kt, "_cmk");
                if (want_ret) {
                    std::string oc = c_type_name(dst_t);
                    std::string ov = fresh_tmp("_cmr");
                    out << std::format("        {} {} = {{0}};\n", oc, ov);
                    out << std::format("        if ({}_remove_take({}, &{}, &{}.value)) {{ {}.has_val = 1; }}\n",
                        pfx, rval, kv, ov, ov);
                    store_res(ov);
                } else {
                    out << std::format("        (void){}_remove_take({}, &{}, NULL);\n",
                        pfx, rval, kv);
                    out << "        goto bb" << mc.next_bb << ";\n";
                }
                return;
            }
            if (m == "keys") {
                store_res(std::format("{}_keys_vec({})", pfx, rval));
                return;
            }
            if (m == "values") {
                store_res(std::format("{}_values_vec({})", pfx, rval));
                return;
            }
            if (m == "entries") {
                frontend::TypeId entry_t = slice_elem_type(dst_t);
                std::string ec = c_type_name(entry_t);
                store_res(std::format("{}_entries_vec({}, sizeof({}), _Alignof({}), offsetof({}, key), offsetof({}, value))",
                    pfx, rval, ec, ec, ec, ec));
                return;
            }
            if (is_sorted && (m == "first" || m == "last")) {
                frontend::TypeId entry_t = tt_.unwrap_optional(dst_t);
                std::string ec = c_type_name(entry_t);
                std::string oc = c_type_name(dst_t);
                std::string ov = fresh_tmp("_smfl");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                out << std::format("        if (cfire_col_sorted_map_{}_entry_clone({}, &{}.value, sizeof({}), offsetof({}, key), offsetof({}, value))) {{ {}.has_val = 1; }}\n",
                    m, rval, ov, ec, ec, ec, ov);
                store_res(ov);
                return;
            }
            if (m == "length" || m == "len" || m == "size") {
                store_res(std::format("(({}){}_length({}))", c_type_name(dst_t), pfx, rval));
                return;
            }
            if (m == "is_empty") {
                store_res(std::format("{}_is_empty({})", pfx, rval));
                return;
            }
            if (m == "clear") {
                out << std::format("        {}_clear({});\n", pfx, rval);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
        }

        if (is_col_pq_type(tt_, owner_t) || is_col_minq_type(tt_, owner_t)) {
            frontend::TypeId el_t = col_arg0(tt_, owner_t);
            std::string ec = c_type_name(el_t);
            if (m == "push" && !mc.args.empty()) {
                std::string vv = prep_take_val(mc.args[0], el_t, "_pqv");
                out << std::format("        cfire_col_pq_push_take({}, &{});\n", rval, vv);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            if (m == "peek") {
                std::string oc = c_type_name(dst_t);
                std::string ov = fresh_tmp("_pqp");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                out << std::format("        if (cfire_col_pq_peek_clone({}, &{}.value)) {{ {}.has_val = 1; }}\n",
                    rval, ov, ov);
                store_res(ov);
                return;
            }
            if (m == "top") {
                std::string tv = fresh_tmp("_pqt");
                out << std::format("        {} {} = {{0}};\n", ec, tv);
                out << std::format("        if (!cfire_col_pq_peek_clone({}, &{})) cfire_c11_panic_at(\"empty PriorityQueue\", {}, {});\n",
                    rval, tv, fesc, mc.span.line);
                store_res(tv);
                return;
            }
            if (m == "pop") {
                if (want_ret) {
                    std::string oc = c_type_name(dst_t);
                    std::string ov = fresh_tmp("_pqo");
                    out << std::format("        {} {} = {{0}};\n", oc, ov);
                    out << std::format("        if (cfire_col_pq_pop_take({}, &{}.value)) {{ {}.has_val = 1; }}\n",
                        rval, ov, ov);
                    store_res(ov);
                } else {
                    std::string dv = fresh_tmp("_pqd");
                    out << std::format("        {} {} = {{0}};\n", ec, dv);
                    if (el_t.is_valid() && type_needs_drop(el_t)) {
                        std::string dfn = ensure_type_helpers(el_t);
                        out << std::format("        if (cfire_col_pq_pop_take({}, &{})) {{ {}(&{}); }}\n",
                            rval, dv, dfn, dv);
                    } else {
                        out << std::format("        (void)cfire_col_pq_pop_take({}, &{});\n", rval, dv);
                    }
                    out << "        goto bb" << mc.next_bb << ";\n";
                }
                return;
            }
            if (m == "length" || m == "len" || m == "size") {
                store_res(std::format("(({})cfire_col_pq_length({}))", c_type_name(dst_t), rval));
                return;
            }
            if (m == "is_empty") {
                store_res(std::format("cfire_col_pq_is_empty({})", rval));
                return;
            }
            if (m == "clear") {
                out << std::format("        cfire_col_pq_clear({});\n", rval);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
        }

        if (is_col_deque_type(tt_, owner_t)) {
            frontend::TypeId el_t = col_arg0(tt_, owner_t);
            std::string ec = c_type_name(el_t);
            if ((m == "push_back" || m == "push_front") && !mc.args.empty()) {
                std::string vv = prep_take_val(mc.args[0], el_t, "_dqv");
                out << std::format("        cfire_col_deque_{}_take({}, &{});\n", m, rval, vv);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            if (m == "pop_back" || m == "pop_front") {
                if (want_ret) {
                    std::string oc = c_type_name(dst_t);
                    std::string ov = fresh_tmp("_dqo");
                    out << std::format("        {} {} = {{0}};\n", oc, ov);
                    out << std::format("        if (cfire_col_deque_{}_take({}, &{}.value)) {{ {}.has_val = 1; }}\n",
                        m, rval, ov, ov);
                    store_res(ov);
                } else {
                    std::string dv = fresh_tmp("_dqd");
                    out << std::format("        {} {} = {{0}};\n", ec, dv);
                    if (el_t.is_valid() && type_needs_drop(el_t)) {
                        std::string dfn = ensure_type_helpers(el_t);
                        out << std::format("        if (cfire_col_deque_{}_take({}, &{})) {{ {}(&{}); }}\n",
                            m, rval, dv, dfn, dv);
                    } else {
                        out << std::format("        (void)cfire_col_deque_{}_take({}, &{});\n", m, rval, dv);
                    }
                    out << "        goto bb" << mc.next_bb << ";\n";
                }
                return;
            }
            if (m == "front" || m == "back") {
                std::string oc = c_type_name(dst_t);
                std::string ov = fresh_tmp("_dqfb");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                out << std::format("        if (cfire_col_deque_{}_clone({}, &{}.value)) {{ {}.has_val = 1; }}\n",
                    m, rval, ov, ov);
                store_res(ov);
                return;
            }
            if (m == "get" && !mc.args.empty()) {
                std::string iv = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                std::string oc = c_type_name(dst_t);
                std::string ov = fresh_tmp("_dqg");
                out << std::format("        {} {} = {{0}};\n", oc, ov);
                out << std::format("        if (cfire_col_deque_get_clone({}, (int64_t)({}), &{}.value)) {{ {}.has_val = 1; }}\n",
                    rval, iv, ov, ov);
                store_res(ov);
                return;
            }
            if (m == "length" || m == "len" || m == "size") {
                store_res(std::format("(({})cfire_col_deque_length({}))", c_type_name(dst_t), rval));
                return;
            }
            if (m == "is_empty") {
                store_res(std::format("cfire_col_deque_is_empty({})", rval));
                return;
            }
            if (m == "clear") {
                out << std::format("        cfire_col_deque_clear({});\n", rval);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
        }

        out << "        goto bb" << mc.next_bb << ";\n";
    }

    void emit_json_value_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        const ir::MirCallMethod& cm,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        std::string rval = cm.receiver ? emit_operand(fi, fn, *cm.receiver, out, mc.span, false) : "((cfire_json_value){ NULL })";
        const std::string& m = cm.name;
        if (m == "is_null" || m == "is_bool" || m == "is_int" || m == "is_float" ||
            m == "is_number" || m == "is_string" || m == "is_array" || m == "is_object" ||
            m == "as_bool" || m == "as_int" || m == "as_float" || m == "keys" || m == "as_array") {
            store_res(std::format("cfire_json_{}({})", m, rval));
            return;
        }
        if (m == "size" || m == "length") {
            store_res(std::format("cfire_json_size({})", rval));
            return;
        }
        if (m == "as_str") {
            if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Borrow &&
                tt_.get(dst_t).elem_type == frontend::TypeId::Str()) {
                store_res(std::format("cfire_json_as_str_view({})", rval));
            } else {
                store_res(std::format("cfire_json_as_str_owned({})", rval));
            }
            return;
        }
        if (m == "get" && !mc.args.empty()) {
            frontend::TypeId kt = operand_mir_type(fn, fn_locals_[fi], mc.args[0]);
            std::string kv = to_str_view_expr(emit_operand(fi, fn, mc.args[0], out, mc.span, false), kt);
            std::string oc = c_type_name(dst_t);
            std::string ov = fresh_tmp("_jg");
            out << std::format("        {} {} = {{0}};\n", oc, ov);
            out << std::format("        if (cfire_json_get_opt({}, {}, &{}.value)) {{ {}.has_val = 1; }}\n", rval, kv, ov, ov);
            store_res(ov);
            return;
        }
        if (m == "at" && !mc.args.empty()) {
            std::string iv = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
            std::string oc = c_type_name(dst_t);
            std::string ov = fresh_tmp("_ja");
            out << std::format("        {} {} = {{0}};\n", oc, ov);
            out << std::format("        if (cfire_json_at_opt({}, (size_t)({}), &{}.value)) {{ {}.has_val = 1; }}\n", rval, iv, ov, ov);
            store_res(ov);
            return;
        }
        store_res("0");
    }

    [[nodiscard]] auto ensure_json_parse_helper(frontend::TypeId tid, bool strict = false) -> std::string {
        if (!tid.is_valid() || tid.is_unknown()) tid = frontend::TypeId::Int64();
        std::string fname = std::string(strict ? "cfire_json_parse_strict_h" : "cfire_json_parse_h") + fnv1a64_hex12(tt_.to_string(tid));
        const std::uint64_t cache_key = (static_cast<std::uint64_t>(tid.index) << 1) | (strict ? 1u : 0u);
        if (!json_parse_emitted_.insert(cache_key).second) return fname;

        std::string ct = c_type_name(tid);
        std::string drop_fn = type_needs_drop(tid) ? ensure_type_helpers(tid) : std::string{};
        deferred_helpers_ << std::format(
            "static cfire_status_t {}(cfire_json_value _jv, cfire_str_view _jkey, {}* _out, cfire_error* _err);\n",
            fname, ct);

        std::ostringstream pb;
        pb << std::format("static cfire_status_t {}(cfire_json_value _jv, cfire_str_view _jkey, {}* _out, cfire_error* _err) {{\n",
            fname, ct);
        pb << "    (void)_jkey;\n";

        const auto& td = tt_.get(tid);
        if (is_json_value_type(tt_, tid)) {
            pb << "    cfire_json_release(_out);\n";
            pb << "    *_out = cfire_json_retain(_jv);\n";
            pb << "    return CFIRE_OK;\n";
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId inner = (td.elem_type.is_valid() && !td.elem_type.is_void()) ? td.elem_type : frontend::TypeId::Int64();
            std::string ipfn = ensure_json_parse_helper(inner, strict);
            pb << "    if (cfire_json_is_null(_jv)) {\n";
            if (!drop_fn.empty()) pb << std::format("        {}(_out);\n", drop_fn);
            pb << "        memset(_out, 0, sizeof(*_out));\n";
            pb << "        return CFIRE_OK;\n";
            pb << "    }\n";
            pb << std::format("    if ({}(_jv, _jkey, &_out->value, _err) != CFIRE_OK) return 1;\n", ipfn);
            pb << "    _out->has_val = 1;\n";
            pb << "    return CFIRE_OK;\n";
        } else if (tid == frontend::TypeId::Str()) {
            pb << "    return cfire_json_decode_str(_jv, _jkey, _out, _err);\n";
        } else if (tid == frontend::TypeId::Bool()) {
            pb << "    return cfire_json_decode_bool(_jv, _jkey, _out, _err);\n";
        } else if (td.kind == frontend::TypeKind::Float32 || td.kind == frontend::TypeKind::Float64) {
            pb << "    double _dv = 0.0;\n";
            pb << "    if (cfire_json_decode_f64(_jv, _jkey, &_dv, _err) != CFIRE_OK) return 1;\n";
            pb << std::format("    *_out = ({})_dv;\n", ct);
            pb << "    return CFIRE_OK;\n";
        } else if (td.kind == frontend::TypeKind::Int8 || td.kind == frontend::TypeKind::Int16 ||
                   td.kind == frontend::TypeKind::Int32 || td.kind == frontend::TypeKind::Int64 ||
                   td.kind == frontend::TypeKind::Isize ||
                   td.kind == frontend::TypeKind::Uint8 || td.kind == frontend::TypeKind::Byte ||
                   td.kind == frontend::TypeKind::Uint16 || td.kind == frontend::TypeKind::Uint32 ||
                   td.kind == frontend::TypeKind::Uint64 || td.kind == frontend::TypeKind::Usize) {
            IntTypeInfo ii = get_int_type_info(tid);
            std::string_view lbl = td.name.empty() ? std::string_view("integer") : std::string_view(td.name);
            if (ii.is_unsigned) {
                pb << "    uint64_t _uv = 0;\n";
                pb << std::format("    if (cfire_json_decode_u64_range(_jv, _jkey, {}, (cfire_str_view){{ {}, {}u }}, &_uv, _err) != CFIRE_OK) return 1;\n",
                    ii.hi_lit, c_escape_string(lbl), lbl.size());
                pb << std::format("    *_out = ({})_uv;\n", ct);
            } else {
                pb << "    int64_t _iv = 0;\n";
                pb << std::format("    if (cfire_json_decode_i64_range(_jv, _jkey, {}, {}, (cfire_str_view){{ {}, {}u }}, &_iv, _err) != CFIRE_OK) return 1;\n",
                    ii.lo_lit, ii.hi_lit, c_escape_string(lbl), lbl.size());
                pb << std::format("    *_out = ({})_iv;\n", ct);
            }
            pb << "    return CFIRE_OK;\n";
        } else if (td.kind == frontend::TypeKind::Slice) {
            frontend::TypeId el = td.elem_type.is_valid() ? td.elem_type : frontend::TypeId::Int64();
            std::string ec = c_type_name(el);
            std::string epfn = ensure_json_parse_helper(el, strict);
            std::string edrop = type_needs_drop(el) ? ensure_type_helpers(el) : std::string{};
            pb << "    if (!cfire_json_is_array(_jv)) {\n";
            pb << "        cfire_c11_fmt_buf _eb = cfire_c11_fmt_buf_init();\n";
            pb << "        if (_jkey.ptr && _jkey.len > 0) {\n";
            pb << "            cfire_c11_fmt_buf_append_bytes(&_eb, \"missing or invalid array field '\", 30u);\n";
            pb << "            cfire_c11_fmt_buf_append_bytes(&_eb, _jkey.ptr, _jkey.len);\n";
            pb << "            cfire_c11_fmt_buf_append_bytes(&_eb, \"'\", 1u);\n";
            pb << "        } else {\n";
            pb << "            cfire_c11_fmt_buf_append_bytes(&_eb, \"expected json array\", 19u);\n";
            pb << "        }\n";
            pb << "        cfire_owned_str _emsg = cfire_c11_fmt_buf_finish(&_eb);\n";
            pb << "        cfire_json_set_err(_err, cfire_c11_str_view_of(_emsg));\n";
            pb << "        cfire_owned_str_free(&_emsg);\n";
            pb << "        return 1;\n";
            pb << "    }\n";
            pb << "    size_t _n = cfire_json_size(_jv);\n";
            pb << "    if (_n == 0u) {\n";
            if (!drop_fn.empty()) pb << std::format("        {}(_out);\n", drop_fn);
            pb << "        memset(_out, 0, sizeof(*_out));\n";
            pb << "        return CFIRE_OK;\n";
            pb << "    }\n";
            pb << std::format("    {}* _buf = ({}*)cfire_alloc(_n * sizeof({}), _Alignof({}));\n", ec, ec, ec, ec);
            pb << "    if (!_buf) { cfire_json_set_err(_err, (cfire_str_view){ \"out of memory\", 13u }); return 1; }\n";
            pb << std::format("    memset(_buf, 0, _n * sizeof({}));\n", ec);
            pb << "    for (size_t _i = 0u; _i < _n; ++_i) {\n";
            pb << "        cfire_json_value _el = cfire_json_index_at_borrowed(_jv, _i);\n";
            pb << std::format("        if ({}(_el, _jkey, &_buf[_i], _err) != CFIRE_OK) {{\n", epfn);
            if (!edrop.empty()) {
                pb << std::format("            for (size_t _di = 0u; _di <= _i; ++_di) {{ {}(&_buf[_di]); }}\n", edrop);
            }
            pb << std::format("            cfire_free(_buf, _n * sizeof({}), _Alignof({}));\n", ec, ec);
            pb << "            return 1;\n";
            pb << "        }\n";
            pb << "    }\n";
            if (!drop_fn.empty()) pb << std::format("    {}(_out);\n", drop_fn);
            pb << "    _out->ptr = _buf;\n";
            pb << "    _out->len = _n;\n";
            pb << "    _out->cap = _n;\n";
            pb << "    return CFIRE_OK;\n";
        } else if (const auto* em = resolve_enum_meta(tid)) {
            std::string_view en = !em->name.empty()
                ? std::string_view(em->name)
                : (td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name));
            pb << "    if (!cfire_json_is_string(_jv)) {\n";
            pb << "        cfire_json_set_err(_err, (cfire_str_view){ \"expected json string for enum\", 29u });\n";
            pb << "        return 1;\n";
            pb << "    }\n";
            pb << "    cfire_str_view _esv = cfire_json_as_str_view(_jv);\n";
            if (!em->is_tagged_union) {
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const std::string& vn = em->variants[vi].name;
                    pb << std::format("    if (_esv.len == {}u && (_esv.len == 0u || memcmp(_esv.ptr, {}, {}u) == 0)) {{ *_out = {}; return CFIRE_OK; }}\n",
                        vn.size(), c_escape_string(vn), vn.size(), vi);
                }
            }
            pb << "    cfire_c11_fmt_buf _eb = cfire_c11_fmt_buf_init();\n";
            pb << "    cfire_c11_fmt_buf_append_bytes(&_eb, \"invalid enum variant '\", 22u);\n";
            pb << "    cfire_c11_fmt_buf_append_bytes(&_eb, _esv.ptr, _esv.len);\n";
            pb << std::format("    cfire_c11_fmt_buf_append_bytes(&_eb, {} , {}u);\n",
                c_escape_string("' for enum '" + std::string(en) + "'"), en.size() + 13u);
            pb << "    cfire_owned_str _emsg = cfire_c11_fmt_buf_finish(&_eb);\n";
            pb << "    cfire_json_set_err(_err, cfire_c11_str_view_of(_emsg));\n";
            pb << "    cfire_owned_str_free(&_emsg);\n";
            pb << "    return 1;\n";
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            const auto* sm = find_concrete_struct(mir_, qn, td.type_args);
            pb << "    if (!cfire_json_is_object(_jv)) {\n";
            pb << "        cfire_c11_fmt_buf _eb = cfire_c11_fmt_buf_init();\n";
            pb << "        if (_jkey.ptr && _jkey.len > 0) {\n";
            pb << "            cfire_c11_fmt_buf_append_bytes(&_eb, \"missing or invalid object field '\", 31u);\n";
            pb << "            cfire_c11_fmt_buf_append_bytes(&_eb, _jkey.ptr, _jkey.len);\n";
            pb << "            cfire_c11_fmt_buf_append_bytes(&_eb, \"'\", 1u);\n";
            pb << "        } else {\n";
            pb << "            cfire_c11_fmt_buf_append_bytes(&_eb, \"expected json object\", 20u);\n";
            pb << "        }\n";
            pb << "        cfire_owned_str _emsg = cfire_c11_fmt_buf_finish(&_eb);\n";
            pb << "        cfire_json_set_err(_err, cfire_c11_str_view_of(_emsg));\n";
            pb << "        cfire_owned_str_free(&_emsg);\n";
            pb << "        return 1;\n";
            pb << "    }\n";
            pb << std::format("    {} _s = {{0}};\n", ct);
            if (sm && strict) {
                std::vector<std::string> jkeys;
                for (const auto& f : sm->fields) {
                    std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                    if (!jkey.empty()) jkeys.push_back(std::move(jkey));
                }
                if (jkeys.empty()) {
                    pb << std::format("    if (cfire_json_check_known_keys(_jv, NULL, 0u, (cfire_str_view){{ {}, {}u }}, _err) != CFIRE_OK) return 1;\n",
                        c_escape_string(qn), qn.size());
                } else {
                    pb << "    {\n        static const cfire_str_view _jkeys[] = {";
                    for (std::size_t ki = 0; ki < jkeys.size(); ++ki) {
                        if (ki > 0) pb << ", ";
                        pb << std::format("{{ {}, {}u }}", c_escape_string(jkeys[ki]), jkeys[ki].size());
                    }
                    pb << " };\n";
                    pb << std::format("        if (cfire_json_check_known_keys(_jv, _jkeys, {}u, (cfire_str_view){{ {}, {}u }}, _err) != CFIRE_OK) return 1;\n    }}\n",
                        jkeys.size(), c_escape_string(qn), qn.size());
                }
            }
            if (sm) {
                for (const auto& f : sm->fields) {
                    std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                    std::string fnm = c_ident(f.name);
                    const auto& ftd = tt_.get(f.type);
                    const bool is_opt = (ftd.kind == frontend::TypeKind::Optional);
                    frontend::TypeId base_t = is_opt ? ftd.elem_type : f.type;
                    const auto& btd = tt_.get(base_t);
                    if (!f.default_val.empty()) {
                        std::string def_assign;
                        if (base_t == frontend::TypeId::Str()) {
                            def_assign = std::format("cfire_c11_str_materialize(cfire_c11_str_lit({}, {}u))",
                                c_escape_string(f.default_val), f.default_val.size());
                        } else if (base_t == frontend::TypeId::Bool()) {
                            def_assign = (f.default_val == "true" || f.default_val == "1") ? "true" : "false";
                        } else if (btd.kind == frontend::TypeKind::Int8 || btd.kind == frontend::TypeKind::Int16 ||
                                   btd.kind == frontend::TypeKind::Int32 || btd.kind == frontend::TypeKind::Int64 ||
                                   btd.kind == frontend::TypeKind::Isize || btd.kind == frontend::TypeKind::Uint8 ||
                                   btd.kind == frontend::TypeKind::Byte || btd.kind == frontend::TypeKind::Uint16 ||
                                   btd.kind == frontend::TypeKind::Uint32 || btd.kind == frontend::TypeKind::Uint64 ||
                                   btd.kind == frontend::TypeKind::Usize || btd.kind == frontend::TypeKind::Float32 ||
                                   btd.kind == frontend::TypeKind::Float64) {
                            def_assign = std::format("({})({})", c_type_name(base_t), f.default_val);
                        }
                        if (!def_assign.empty()) {
                            if (is_opt) {
                                pb << std::format("    _s.{}.has_val = 1; _s.{}.value = {};\n", fnm, fnm, def_assign);
                            } else {
                                pb << std::format("    _s.{} = {};\n", fnm, def_assign);
                            }
                        }
                    }
                    if (jkey.empty()) continue;
                    std::string fpfn = ensure_json_parse_helper(f.type, strict);
                    pb << "    {\n";
                    pb << "        cfire_json_value _fv = { NULL };\n";
                    pb << std::format("        bool _found = cfire_json_obj_lookup_borrowed(_jv, (cfire_str_view){{ {}, {}u }}, &_fv);\n",
                        c_escape_string(jkey), jkey.size());
                    pb << "        if (_found && !cfire_json_is_null(_fv)) {\n";
                    pb << std::format("            if ({}(_fv, (cfire_str_view){{ {}, {}u }}, &_s.{}, _err) != CFIRE_OK) goto _err_cleanup;\n",
                        fpfn, c_escape_string(jkey), jkey.size(), fnm);
                    pb << "        }\n";
                    if (is_opt) {
                        pb << "        else if (_found && cfire_json_is_null(_fv)) {\n";
                        if (type_needs_drop(f.type)) {
                            pb << std::format("            {}(&_s.{});\n", ensure_type_helpers(f.type), fnm);
                        }
                        pb << std::format("            memset(&_s.{}, 0, sizeof(_s.{}));\n", fnm, fnm);
                        pb << "        }\n";
                    }
                    pb << "    }\n";
                    if (f.validation.has_rules) {
                        const auto& v = f.validation;
                        std::string vexpr = is_opt ? std::format("_s.{}.value", fnm) : std::format("_s.{}", fnm);
                        std::string vc_t = c_type_name(base_t);
                        if (is_opt) pb << std::format("    if (_s.{}.has_val) {{\n", fnm);
                        if (v.has_min) {
                            std::string msg = std::format("validation failed for field '{}': value below min {}", jkey, v.min_raw);
                            pb << std::format("    if ({} < ({})({})) {{ cfire_json_set_err(_err, (cfire_str_view){{ {}, {}u }}); goto _err_cleanup; }}\n",
                                vexpr, vc_t, v.min_raw, c_escape_string(msg), msg.size());
                        }
                        if (v.has_max) {
                            std::string msg = std::format("validation failed for field '{}': value exceeds max {}", jkey, v.max_raw);
                            pb << std::format("    if ({} > ({})({})) {{ cfire_json_set_err(_err, (cfire_str_view){{ {}, {}u }}); goto _err_cleanup; }}\n",
                                vexpr, vc_t, v.max_raw, c_escape_string(msg), msg.size());
                        }
                        if (v.non_empty) {
                            std::string msg = std::format("validation failed for field '{}': must not be empty", jkey);
                            pb << std::format("    if (({}).len == 0u) {{ cfire_json_set_err(_err, (cfire_str_view){{ {}, {}u }}); goto _err_cleanup; }}\n",
                                vexpr, c_escape_string(msg), msg.size());
                        }
                        if (v.has_min_len) {
                            std::string msg = std::format("validation failed for field '{}': length below min_len {}", jkey, v.min_len);
                            pb << std::format("    if (({}).len < {}u) {{ cfire_json_set_err(_err, (cfire_str_view){{ {}, {}u }}); goto _err_cleanup; }}\n",
                                vexpr, v.min_len, c_escape_string(msg), msg.size());
                        }
                        if (v.has_max_len) {
                            std::string msg = std::format("validation failed for field '{}': length exceeds max_len {}", jkey, v.max_len);
                            pb << std::format("    if (({}).len > {}u) {{ cfire_json_set_err(_err, (cfire_str_view){{ {}, {}u }}); goto _err_cleanup; }}\n",
                                vexpr, v.max_len, c_escape_string(msg), msg.size());
                        }
                        if (!v.oneof.empty()) {
                            std::string cond;
                            std::string allowed;
                            for (std::size_t oi = 0; oi < v.oneof.size(); ++oi) {
                                if (oi > 0) { cond += " || "; allowed += "|"; }
                                const std::string& ov = v.oneof[oi];
                                allowed += ov;
                                if (ov.empty()) {
                                    cond += std::format("(({}).len == 0u)", vexpr);
                                } else {
                                    cond += std::format("(({}).len == {}u && ({}).ptr != NULL && memcmp(({}).ptr, {}, {}u) == 0)",
                                        vexpr, ov.size(), vexpr, vexpr, c_escape_string(ov), ov.size());
                                }
                            }
                            std::string msg = std::format("validation failed for field '{}': value is not one of [{}]", jkey, allowed);
                            pb << std::format("    if (!({})) {{ cfire_json_set_err(_err, (cfire_str_view){{ {}, {}u }}); goto _err_cleanup; }}\n",
                                cond, c_escape_string(msg), msg.size());
                        }
                        if (is_opt) pb << "    }\n";
                    }
                }
            }
            if (!drop_fn.empty()) pb << std::format("    {}(_out);\n", drop_fn);
            pb << "    *_out = _s;\n";
            pb << "    return CFIRE_OK;\n";
            pb << "_err_cleanup:\n";
            if (!drop_fn.empty()) pb << std::format("    {}(&_s);\n", drop_fn);
            pb << "    memset(&_s, 0, sizeof(_s));\n";
            pb << "    return 1;\n";
        } else {
            pb << "    cfire_json_set_err(_err, (cfire_str_view){ \"unsupported JSON type\", 21u });\n";
            pb << "    return 1;\n";
        }
        pb << "}\n\n";
        deferred_helpers_ << pb.str();
        return fname;
    }

    [[nodiscard]] auto ensure_json_stringify_helper(frontend::TypeId tid) -> std::string {
        if (!tid.is_valid() || tid.is_unknown()) tid = frontend::TypeId::Int64();
        std::string fname = "cfire_json_stringify_h" + fnv1a64_hex12(tt_.to_string(tid));
        if (!json_stringify_emitted_.insert(tid.index).second) return fname;

        std::string ct = c_type_name(tid);
        deferred_helpers_ << std::format("static void {}(cfire_c11_fmt_buf* _b, {} _v);\n", fname, ct);

        std::ostringstream sb;
        sb << std::format("static void {}(cfire_c11_fmt_buf* _b, {} _v) {{\n", fname, ct);
        sb << "    (void)_v;\n";
        const std::string def_spec = "((cfire_fmt_spec){ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 })";
        const auto& td = tt_.get(tid);
        if (is_json_value_type(tt_, tid)) {
            sb << "    cfire_c11_fmt_buf_append_owned(_b, cfire_json_stringify_dynamic(_v, 0));\n";
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId inner = (td.elem_type.is_valid() && !td.elem_type.is_void()) ? td.elem_type : frontend::TypeId::Int64();
            std::string isfn = ensure_json_stringify_helper(inner);
            sb << "    if (!_v.has_val) { cfire_c11_fmt_buf_append_bytes(_b, \"null\", 4u); }\n";
            sb << std::format("    else {{ {}(_b, _v.value); }}\n", isfn);
        } else if (tid == frontend::TypeId::Str() ||
                   (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str())) {
            std::string sv = (td.kind == frontend::TypeKind::Borrow) ? "_v" : "cfire_c11_str_view_of(_v)";
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"\\\"\", 1u);\n";
            sb << std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_json_escape_string({}));\n", sv);
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"\\\"\", 1u);\n";
        } else if (tid == frontend::TypeId::Bool()) {
            sb << "    if (_v) cfire_c11_fmt_buf_append_bytes(_b, \"true\", 4u);\n";
            sb << "    else cfire_c11_fmt_buf_append_bytes(_b, \"false\", 5u);\n";
        } else if (td.kind == frontend::TypeKind::Float32) {
            sb << std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_f32((float)_v, {}));\n", def_spec);
        } else if (td.kind == frontend::TypeKind::Float64) {
            sb << std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_f64((double)_v, {}));\n", def_spec);
        } else if (td.kind == frontend::TypeKind::Uint8 || td.kind == frontend::TypeKind::Byte ||
                   td.kind == frontend::TypeKind::Uint16 || td.kind == frontend::TypeKind::Uint32 ||
                   td.kind == frontend::TypeKind::Uint64 || td.kind == frontend::TypeKind::Usize) {
            sb << std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_u64((uint64_t)_v, {}));\n", def_spec);
        } else if (td.kind == frontend::TypeKind::Int8 || td.kind == frontend::TypeKind::Int16 ||
                   td.kind == frontend::TypeKind::Int32 || td.kind == frontend::TypeKind::Int64 ||
                   td.kind == frontend::TypeKind::Isize) {
            sb << std::format("    cfire_c11_fmt_buf_append_owned(_b, cfire_fmt_i64((int64_t)_v, {}));\n", def_spec);
        } else if (const auto* em = resolve_enum_meta(tid)) {
            sb << "    const char* _enm = \"?\";\n";
            sb << "    switch ((int32_t)_v) {\n";
            if (!em->is_tagged_union) {
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    sb << std::format("        case {}: _enm = {}; break;\n", vi, c_escape_string(em->variants[vi].name));
                }
            }
            sb << "        default: break;\n    }\n";
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"\\\"\", 1u);\n";
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, _enm, strlen(_enm));\n";
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"\\\"\", 1u);\n";
        } else if (td.kind == frontend::TypeKind::Slice ||
                   (td.kind == frontend::TypeKind::Borrow && td.elem_type.is_valid() && tt_.get(td.elem_type).kind == frontend::TypeKind::Slice)) {
            frontend::TypeId el = slice_elem_type(td.kind == frontend::TypeKind::Borrow ? td.elem_type : tid);
            std::string ec = c_type_name(el);
            std::string esfn = ensure_json_stringify_helper(el);
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"[\", 1u);\n";
            sb << std::format("    const {}* _els = (const {}*)_v.ptr;\n", ec, ec);
            sb << "    for (size_t _i = 0u; _i < _v.len; ++_i) {\n";
            sb << "        if (_i > 0u) cfire_c11_fmt_buf_append_bytes(_b, \",\", 1u);\n";
            sb << std::format("        {}(_b, _els[_i]);\n", esfn);
            sb << "    }\n";
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"]\", 1u);\n";
        } else if (td.kind == frontend::TypeKind::Array) {
            frontend::TypeId el = td.elem_type.is_valid() ? td.elem_type : frontend::TypeId::Int64();
            std::string esfn = ensure_json_stringify_helper(el);
            std::size_t n = std::max<std::size_t>(1, td.array_len);
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"[\", 1u);\n";
            sb << std::format("    for (size_t _i = 0u; _i < {}u; ++_i) {{\n", n);
            sb << "        if (_i > 0u) cfire_c11_fmt_buf_append_bytes(_b, \",\", 1u);\n";
            sb << std::format("        {}(_b, _v.data[_i]);\n", esfn);
            sb << "    }\n";
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"]\", 1u);\n";
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            const auto* sm = find_concrete_struct(mir_, qn, td.type_args);
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"{\", 1u);\n";
            if (sm) {
                bool first = true;
                for (const auto& f : sm->fields) {
                    std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                    if (jkey.empty()) continue;
                    std::string hdr = (first ? "" : ",") + std::string("\"") + c11_json_escape_str(jkey) + "\":";
                    first = false;
                    std::string fsfn = ensure_json_stringify_helper(f.type);
                    sb << std::format("    cfire_c11_fmt_buf_append_bytes(_b, {}, {}u);\n", c_escape_string(hdr), hdr.size());
                    sb << std::format("    {}(_b, _v.{});\n", fsfn, c_ident(f.name));
                }
            }
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"}\", 1u);\n";
        } else {
            sb << "    cfire_c11_fmt_buf_append_bytes(_b, \"null\", 4u);\n";
        }
        sb << "}\n\n";
        deferred_helpers_ << sb.str();
        return fname;
    }

    [[nodiscard]] auto build_json_schema_string(
        frontend::TypeId tid,
        std::unordered_set<std::uint32_t>& visiting
    ) const -> std::string {
        return mir_queries::build_json_schema_string(
            tt_,
            tid,
            visiting,
            [](frontend::TypeId t) { return t; },
            [this](frontend::TypeId t) { return is_json_value_type(tt_, t); },
            [this](frontend::TypeId t) { return resolve_enum_meta(t); },
            [this](frontend::TypeId t) -> const ir::MirStructMeta* {
                const auto& td = tt_.get(t);
                if (td.kind != frontend::TypeKind::NominalStruct && td.kind != frontend::TypeKind::GenericInst) {
                    return nullptr;
                }
                std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                return find_concrete_struct(mir_, qn, td.type_args);
            },
            false);
    }

    void emit_bm_join(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        frontend::TypeId it_t = operand_mir_type(fn, lmap, mc.args[0]);
        std::string it_s = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
        frontend::TypeId seq_t = it_t;
        bool is_arr_ptr = false;
        if (seq_t.is_valid()) {
            const auto& itd = tt_.get(seq_t);
            if (itd.kind == frontend::TypeKind::Borrow || itd.kind == frontend::TypeKind::MutBorrow) {
                if (itd.elem_type.is_valid() && tt_.get(itd.elem_type).kind == frontend::TypeKind::Array) {
                    is_arr_ptr = true;
                }
                seq_t = itd.elem_type;
            }
        }
        const auto& sd = tt_.get(seq_t);
        frontend::TypeId el_t = sd.elem_type.is_valid() ? sd.elem_type : frontend::TypeId::Str();
        std::string ec = c_type_name(el_t);

        std::string jb = fresh_tmp("_jb");
        std::string sep_sv = "((cfire_str_view){ \"\", 0u })";
        if (mc.args.size() >= 2) {
            frontend::TypeId st = operand_mir_type(fn, lmap, mc.args[1]);
            sep_sv = to_str_view_expr(emit_operand(fi, fn, mc.args[1], out, mc.span, false), st);
        }
        std::string spv = fresh_tmp("_jsp");
        out << std::format("        cfire_str_view {} = {};\n", spv, sep_sv);
        out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", jb);
        std::string len_expr;
        std::string elem_expr;
        if (sd.kind == frontend::TypeKind::Array) {
            std::size_t n = std::max<std::size_t>(1, sd.array_len);
            len_expr = std::format("{}u", n);
            std::string av = fresh_tmp("_ja");
            out << std::format("        {} {} = {};\n", c_type_name(it_t), av, it_s);
            elem_expr = is_arr_ptr ? std::format("({})->data[_ji]", av) : std::format("{}.data[_ji]", av);
        } else {
            std::string sv = fresh_tmp("_jsl");
            out << std::format("        cfire_owned_vec {} = {};\n", sv, it_s);
            len_expr = std::format("{}.len", sv);
            elem_expr = std::format("((const {}*){}.ptr)[_ji]", ec, sv);
        }
        out << std::format("        for (size_t _ji = 0u; _ji < {}; ++_ji) {{\n", len_expr);
        out << std::format("            if (_ji > 0u && {}.len > 0u) cfire_c11_fmt_buf_append_bytes(&{}, {}.ptr, {}.len);\n",
            spv, jb, spv, spv);
        const std::string def_spec = "((cfire_fmt_spec){ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 })";
        const auto& eld = tt_.get(el_t);
        if (el_t == frontend::TypeId::Str() ||
            (eld.kind == frontend::TypeKind::Borrow && eld.elem_type == frontend::TypeId::Str())) {
            std::string ev = fresh_tmp("_jel");
            out << std::format("            {} {} = {};\n", ec, ev, elem_expr);
            out << std::format("            cfire_c11_fmt_buf_append_bytes(&{}, {}.ptr, {}.len);\n", jb, ev, ev);
        } else if (el_t == frontend::TypeId::Char()) {
            out << std::format("            {{ uint8_t _ub[4]; size_t _un = cfire_c11_utf8_encode_cp((uint32_t)({}), _ub); "
                               "cfire_c11_fmt_buf_append_bytes(&{}, (const char*)_ub, _un); }}\n", elem_expr, jb);
        } else if (el_t == frontend::TypeId::Bool()) {
            out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_bool(({}) ? 1 : 0, {}));\n",
                jb, elem_expr, def_spec);
        } else if (eld.kind == frontend::TypeKind::Float32) {
            out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_f32((float)({}), {}));\n",
                jb, elem_expr, def_spec);
        } else if (eld.kind == frontend::TypeKind::Float64) {
            out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_f64((double)({}), {}));\n",
                jb, elem_expr, def_spec);
        } else if (eld.kind == frontend::TypeKind::Uint8 || eld.kind == frontend::TypeKind::Byte ||
                   eld.kind == frontend::TypeKind::Uint16 || eld.kind == frontend::TypeKind::Uint32 ||
                   eld.kind == frontend::TypeKind::Uint64 || eld.kind == frontend::TypeKind::Usize) {
            out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_u64((uint64_t)({}), {}));\n",
                jb, elem_expr, def_spec);
        } else if (is_json_value_type(tt_, el_t)) {
            out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, cfire_json_stringify_dynamic({}, 0));\n",
                jb, elem_expr);
        } else if (is_error_type(el_t)) {
            out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_str(cfire_c11_str_view_of(({}).message), {}));\n",
                jb, elem_expr, def_spec);
        } else if (const auto* tfn = find_to_string_fn(el_t)) {
            frontend::TypeId rvt = tfn->locals[*tfn->receiver_local].type;
            std::string arg_e = (tt_.get(rvt).kind == frontend::TypeKind::Borrow)
                ? std::format("&({})", elem_expr)
                : ((type_needs_drop(el_t) && !is_move_only_or_own_type(el_t))
                    ? std::format("cfire_clone_{}({})", type_helper_tag(el_t), elem_expr)
                    : elem_expr);
            out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, {}({}));\n",
                jb, fn_c_name_.at(tfn->sym), arg_e);
        } else if (const auto* em = resolve_enum_meta(el_t)) {
            out << std::format("            {{ const char* _ename = \"?\"; int32_t _etag = {};\n",
                em->is_tagged_union ? std::format("({}).tag", elem_expr) : elem_expr);
            out << "              switch (_etag) {\n";
            for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                out << std::format("                case {}: _ename = {}; break;\n", vi, c_escape_string(em->variants[vi].name));
            }
            out << "                default: break;\n              }\n";
            out << std::format("              cfire_c11_fmt_buf_append_bytes(&{}, _ename, strlen(_ename)); }}\n", jb);
        } else if (needs_fmt_helper_fn(el_t)) {
            out << std::format("            {}(&{}, {}, false);\n", ensure_fmt_helper(el_t), jb, elem_expr);
        } else {
            out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, cfire_fmt_i64((int64_t)({}), {}));\n",
                jb, elem_expr, def_spec);
        }
        out << "        }\n";
        std::string jres = fresh_tmp("_jres");
        out << std::format("        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&{});\n", jres, jb);
        if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
            out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, jres, out, mc.span);
        } else {
            out << std::format("        cfire_owned_str_free(&{});\n", jres);
        }
        out << "        goto bb" << mc.next_bb << ";\n";
    }

    [[nodiscard]] auto resolve_labeled_args(
        const std::vector<ir::MirOperand>& args,
        const std::vector<std::string>& labels,
        std::initializer_list<std::string_view> param_names
    ) const -> std::vector<const ir::MirOperand*> {
        std::vector<const ir::MirOperand*> slots(param_names.size(), nullptr);
        std::vector<std::string_view> names(param_names);
        std::vector<bool> used(args.size(), false);
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (i < labels.size() && !labels[i].empty()) {
                for (std::size_t pi = 0; pi < names.size(); ++pi) {
                    if (names[pi] == labels[i]) {
                        slots[pi] = &args[i];
                        used[i] = true;
                        break;
                    }
                }
            }
        }
        std::size_t next_slot = 0;
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (used[i]) continue;
            while (next_slot < slots.size() && slots[next_slot] != nullptr) ++next_slot;
            if (next_slot < slots.size()) {
                slots[next_slot] = &args[i];
                ++next_slot;
            }
        }
        return slots;
    }

    [[nodiscard]] auto ensure_http_mw_tramp(frontend::TypeId ret_t, bool req_by_ptr) -> std::string {
        const std::uint32_t key = (ret_t.index << 1) | (req_by_ptr ? 1u : 0u);
        std::string fn_nm = std::format("cfire_http_mw_tramp_h{}_{}", fnv1a64_hex12(tt_.to_string(ret_t)), req_by_ptr ? "p" : "v");
        if (!http_ws_mw_tramp_emitted_.insert(key).second) return fn_nm;
        std::string rct = c_type_name(ret_t);
        const bool is_opt = ret_t.is_valid() && tt_.get(ret_t).kind == frontend::TypeKind::Optional;
        std::string call_stmt = req_by_ptr
            ? std::format("    {} early = (({} (*)(void*, cfire_http_request_val*))fn_ptr)(ctx, &rv);\n"
                          "    cfire_http_req_wire_free(req);\n"
                          "    cfire_http_pack_req_val(&rv, req);\n"
                          "    cfire_http_request_val_free(&rv);\n",
                rct, rct)
            : std::format("    {} early = (({} (*)(void*, cfire_http_request_val))fn_ptr)(ctx, rv);\n"
                          "    cfire_http_request_val_free(&rv);\n",
                rct, rct);
        std::string ret_body = is_opt
            ? "    if (early.has_val) {\n"
              "        cfire_http_pack_resp_val(&early.value, out_early);\n"
              "        cfire_http_response_val_free(&early.value);\n"
              "        return 1;\n"
              "    }\n"
              "    return 0;\n"
            : "    if (early != 0) {\n"
              "        out_early->status_code = (int)early;\n"
              "        cfire_http_status_text((int)early, &out_early->status_text);\n"
              "        out_early->body = cfire_owned_str_copy(\n"
              "            out_early->status_text.ptr ? out_early->status_text.ptr : \"\",\n"
              "            out_early->status_text.len);\n"
              "        out_early->packed_headers = (cfire_owned_bytes){ NULL, 0u, 0u };\n"
              "        return 1;\n"
              "    }\n"
              "    return 0;\n";
        deferred_helpers_ << std::format(
            "static int {}(void (*fn_ptr)(void*), void* ctx, cfire_http_req_wire* req, cfire_http_resp_wire* out_early) {{\n"
            "    cfire_http_request_val rv = cfire_http_unpack_req_wire(req);\n"
            "{}"
            "{}"
            "}}\n\n",
            fn_nm, call_stmt, ret_body);
        return fn_nm;
    }

    void emit_http_ws_make_struct(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirStmtAssign& asg,
        const ir::MirRvMakeStruct& ms,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string sc = c_type_name(dst_t);
        std::unordered_map<std::string, std::string> given;
        for (const auto& [fnm, fv] : ms.fields) {
            frontend::TypeId st = operand_mir_type(fn, lmap, fv);
            std::string v = emit_operand(fi, fn, fv, out, asg.span);
            frontend::TypeId ft = resolve_http_ws_field_type(dst_t, fnm);
            if (ft.is_valid() && !ft.is_unknown()) {
                v = coerce_operand_to_type(fv, v, st, ft);
            }
            given[fnm] = std::move(v);
        }
        auto str_or = [&](const char* nm, const char* def) -> std::string {
            auto it = given.find(nm);
            if (it != given.end()) return it->second;
            std::size_t dl = std::strlen(def);
            return std::format("cfire_c11_str_lit({}, {}u)", c_escape_string(def), dl);
        };
        auto val_or = [&](const char* nm, std::string def) -> std::string {
            auto it = given.find(nm);
            return (it != given.end()) ? it->second : def;
        };
        std::string lit;
        if (is_http_request_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .remote_addr = {}, .method = {}, .path = {}, .raw_query = {}, "
                ".query_params = {}, .headers = {}, .params = {}, .body = {} }})",
                sc, str_or("remote_addr", ""), str_or("method", "GET"),
                str_or("path", "/"), str_or("raw_query", ""),
                val_or("query_params", "cfire_http_str_map_new()"),
                val_or("headers", "cfire_http_str_map_new()"),
                val_or("params", "cfire_http_str_map_new()"),
                str_or("body", ""));
        } else if (is_http_response_type(tt_, dst_t, mir_.cf_types)) {
            std::string st_v = given.contains("status") ? given.at("status")
                : (given.contains("status_code") ? given.at("status_code") : std::string("200"));
            std::string sc_v = given.contains("status_code") ? given.at("status_code")
                : (given.contains("status") ? given.at("status") : std::string("200"));
            lit = std::format(
                "(({}){{ .status = (int32_t)({}), .status_code = (int32_t)({}), .status_text = {}, .headers = {}, .body = {} }})",
                sc, st_v, sc_v, str_or("status_text", "OK"),
                val_or("headers", "cfire_http_str_map_new()"),
                str_or("body", ""));
        } else if (is_http_sse_event_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .event = {}, .data = {}, .id = {} }})",
                sc, str_or("event", ""), str_or("data", ""), str_or("id", ""));
        } else if (is_http_server_limits_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .header_timeout_ms = (int32_t)({}), .body_timeout_ms = (int32_t)({}), "
                ".max_body_bytes = (size_t)({}), .workers = (size_t)({}), .max_pending = (size_t)({}), "
                ".keepalive_timeout_ms = (int32_t)({}), .max_requests_per_conn = (size_t)({}), "
                ".max_websockets = (size_t)({}), .max_connections = (size_t)({}) }})",
                sc,
                val_or("header_timeout_ms", "10000"),
                val_or("body_timeout_ms", "30000"),
                val_or("max_body_bytes", "10485760u"),
                val_or("workers", "0u"),
                val_or("max_pending", "128u"),
                val_or("keepalive_timeout_ms", "5000"),
                val_or("max_requests_per_conn", "1000u"),
                val_or("max_websockets", "1024u"),
                val_or("max_connections", "10000u"));
        } else if (is_http_ws_tls_config_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .cert_file = {}, .key_file = {}, .cert_pem = {}, .key_pem = {} }})",
                sc, str_or("cert_file", ""), str_or("key_file", ""),
                str_or("cert_pem", ""), str_or("key_pem", ""));
        } else {
            lit = std::format(
                "(({}){{ .max_websockets = (size_t)({}), .header_timeout_ms = (int32_t)({}), .max_frame_size = (size_t)({}) }})",
                sc, val_or("max_websockets", "1024u"),
                val_or("header_timeout_ms", "10000"),
                val_or("max_frame_size", "16777216u"));
        }
        out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit, out, asg.span);
    }

    void emit_http_ws_server_bind_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirOperand* port_op,
        const ir::MirOperand* tls_op,
        const ir::MirOperand* host_op,
        bool is_ws,
        const std::string& ok_ptr_expr,
        const std::string& ok_flag_lval,
        const std::string& err_ptr_expr,
        const ir::IrSpan& span,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string port_s = port_op
            ? std::format("(uint16_t)({})", emit_operand(fi, fn, *port_op, out, span, false))
            : std::string("0u");
        std::string host_sv = "(cfire_str_view){ \"0.0.0.0\", 7u }";
        if (host_op) {
            frontend::TypeId ht = operand_mir_type(fn, lmap, *host_op);
            host_sv = to_str_view_expr(emit_operand(fi, fn, *host_op, out, span, false), ht);
        }
        std::string hv = fresh_tmp("_bh");
        std::string tlsv = fresh_tmp("_btls");
        out << std::format("        cfire_str_view {} = {};\n", hv, host_sv);
        if (tls_op) {
            std::string te = emit_operand(fi, fn, *tls_op, out, span, false);
            out << std::format("        cfire_http_tls_config_val {} = {};\n", tlsv, te);
        } else {
            out << std::format("        cfire_http_tls_config_val {} = {{0}};\n", tlsv);
        }
        const char* bind_fn = is_ws ? "cfire_ws_server_bind" : "cfire_http_server_bind";
        out << std::format(
            "        if ({}({}, {}.ptr, {}.len, {}.cert_file.ptr, {}.cert_file.len, "
            "{}.key_file.ptr, {}.key_file.len, {}.cert_pem.ptr, {}.cert_pem.len, "
            "{}.key_pem.ptr, {}.key_pem.len, {}, {})) {{ {} = 1; }}\n",
            bind_fn, port_s, hv, hv, tlsv, tlsv, tlsv, tlsv, tlsv, tlsv, tlsv, tlsv,
            ok_ptr_expr, err_ptr_expr, ok_flag_lval);
    }

    void emit_http_ws_server_bind_assign(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirPlace& place,
        const std::vector<ir::MirOperand>& args,
        const std::vector<std::string>& labels,
        bool is_ws,
        frontend::TypeId dst_t,
        const ir::IrSpan& span,
        std::ostringstream& out
    ) {
        auto slots = resolve_labeled_args(args, labels, {"port", "tls", "host"});
        std::string rc = c_type_name(dst_t);
        std::string rv = fresh_tmp("_srv");
        out << std::format("        {} {} = {{0}};\n", rc, rv);
        emit_http_ws_server_bind_call(
            fi, fn, slots[0], slots[1], slots[2], is_ws,
            std::format("&{}.data.ok", rv), std::format("{}.is_ok", rv), std::format("&{}.data.err", rv),
            span, out);
        out << emit_assign_to_place(fi, fn, place, dst_t, rv, out, span);
    }

    void emit_http_ws_direct_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view sym_name,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string ns; std::string_view lf;
        (void)split_http_ws_direct_sym(mir_.cf_types, sym_name, ns, lf);
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) {
                std::size_t dl = std::strlen(def);
                return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), dl);
            }
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, mc.span, false), ot);
        };

        if (ns == "http" && (lf == "Router::make" || lf == "Router.make")) {
            store_res("cfire_http_router_create()");
            return;
        }
        if ((ns == "http" && (lf == "HttpServer::make" || lf == "HttpServer.make" || lf == "Server::make" || lf == "Server.make")) ||
            (ns == "websocket" && (lf == "Server::make" || lf == "Server.make"))) {
            const bool is_ws = (ns == "websocket");
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"port", "tls", "host"});
            std::string rc = c_type_name(dst_t);
            std::string rv = fresh_tmp("_srv");
            out << std::format("        {} {} = {{0}};\n", rc, rv);
            emit_http_ws_server_bind_call(
                fi, fn, slots[0], slots[1], slots[2], is_ws,
                std::format("&{}.data.ok", rv), std::format("{}.is_ok", rv), std::format("&{}.data.err", rv),
                mc.span, out);
            store_res(rv);
            return;
        }
        if (ns == "http" && (lf == "Response::text" || lf == "Response.text" ||
                           lf == "Response::json" || lf == "Response.json" ||
                           lf == "Response::html" || lf == "Response.html")) {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"code", "payload"});
            std::string code_s = slots[0] ? emit_operand(fi, fn, *slots[0], out, mc.span, false) : "200";
            std::string body_sv = emit_sv(slots[1], "");
            std::string ctype_lit = (lf.ends_with("json"))
                ? "(cfire_str_view){ \"application/json\", 16u }"
                : (lf.ends_with("html")
                    ? "(cfire_str_view){ \"text/html; charset=utf-8\", 24u }"
                    : "(cfire_str_view){ \"text/plain; charset=utf-8\", 25u }");
            store_res(std::format("cfire_http_make_response((int32_t)({}), {}, {})", code_s, ctype_lit, body_sv));
            return;
        }
        if (ns == "http" && (lf == "Response::bytes" || lf == "Response.bytes")) {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"code", "payload", "content_type"});
            std::string code_s = slots[0] ? emit_operand(fi, fn, *slots[0], out, mc.span, false) : "200";
            std::string bv = slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "((cfire_owned_vec){ NULL, 0u, 0u })";
            std::string btmp = fresh_tmp("_hbp");
            out << std::format("        cfire_owned_vec {} = {};\n", btmp, bv);
            std::string ctype_sv = slots[2] ? emit_sv(slots[2], "application/octet-stream")
                : "(cfire_str_view){ \"application/octet-stream\", 24u }";
            store_res(std::format("cfire_http_make_response((int32_t)({}), {}, (cfire_str_view){{ (const char*){}.ptr, {}.len }})",
                code_s, ctype_sv, btmp, btmp));
            return;
        }
        if (ns == "http" && (lf == "Response::redirect" || lf == "Response.redirect")) {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"location", "code"});
            std::string loc_sv = emit_sv(slots[0], "/");
            std::string code_s = slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "302";
            store_res(std::format("cfire_http_make_redirect({}, (int32_t)({}))", loc_sv, code_s));
            return;
        }
        if (ns == "http" && lf == "parse_request") {
            std::string raw_sv = emit_sv(mc.args.empty() ? nullptr : &mc.args[0], "");
            std::string rv = fresh_tmp("_hpr");
            std::string rw = fresh_tmp("_hrqw");
            std::string rsv = fresh_tmp("_hrsv");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            out << std::format("        cfire_str_view {} = {};\n", rsv, raw_sv);
            out << std::format("        cfire_http_req_wire {} = {{0}};\n", rw);
            out << std::format("        if (cfire_http_parse_request({}.ptr, {}.len, &{}, &{}.data.err)) {{\n", rsv, rsv, rw, rv);
            out << std::format("            {}.is_ok = 1;\n", rv);
            out << std::format("            {}.data.ok = cfire_http_unpack_req_wire_take(&{});\n", rv, rw);
            out << "        } else {\n";
            out << std::format("            cfire_http_req_wire_free(&{});\n", rw);
            out << "        }\n";
            store_res(rv);
            return;
        }
        if (ns == "http" && (lf == "get" || lf == "post" || lf == "put" || lf == "delete_" || lf == "patch" || lf == "request")) {
            const ir::MirOperand* method_op = nullptr;
            const ir::MirOperand* url_op = nullptr;
            const ir::MirOperand* body_op = nullptr;
            const ir::MirOperand* ct_op = nullptr;
            const ir::MirOperand* hdrs_op = nullptr;
            const ir::MirOperand* verify_op = nullptr;
            const ir::MirOperand* ca_op = nullptr;
            const ir::MirOperand* timeout_op = nullptr;
            const ir::MirOperand* max_b_op = nullptr;
            std::string fixed_method = "GET";
            std::string default_ct;
            if (lf == "get") {
                auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"url", "headers", "verify_peer", "timeout_ms", "max_response_bytes"});
                url_op = slots[0]; hdrs_op = slots[1]; verify_op = slots[2]; timeout_op = slots[3]; max_b_op = slots[4];
            } else if (lf == "post" || lf == "put" || lf == "delete_" || lf == "patch") {
                fixed_method = (lf == "post") ? "POST" : (lf == "put" ? "PUT" : (lf == "delete_" ? "DELETE" : "PATCH"));
                if (lf == "post" || lf == "put") default_ct = "application/json";
                auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"url", "body", "content_type", "headers", "verify_peer", "timeout_ms", "max_response_bytes"});
                url_op = slots[0]; body_op = slots[1]; ct_op = slots[2]; hdrs_op = slots[3]; verify_op = slots[4]; timeout_op = slots[5]; max_b_op = slots[6];
            } else {
                auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"method", "url", "body", "content_type", "headers", "verify_peer", "ca_file", "timeout_ms", "max_response_bytes"});
                method_op = slots[0]; url_op = slots[1]; body_op = slots[2]; ct_op = slots[3]; hdrs_op = slots[4];
                verify_op = slots[5]; ca_op = slots[6]; timeout_op = slots[7]; max_b_op = slots[8];
            }
            std::string m_sv = emit_sv(method_op, fixed_method.c_str());
            std::string u_sv = emit_sv(url_op, "");
            std::string b_sv = emit_sv(body_op, "");
            std::string ct_sv = emit_sv(ct_op, default_ct.c_str());
            std::string ca_sv = emit_sv(ca_op, "");
            std::string ver_s = verify_op ? emit_operand(fi, fn, *verify_op, out, mc.span, false) : "true";
            std::string tmo_s = timeout_op ? emit_operand(fi, fn, *timeout_op, out, mc.span, false) : "30000LL";
            std::string max_s = max_b_op ? emit_operand(fi, fn, *max_b_op, out, mc.span, false) : "0u";
            std::string hdr_bytes = fresh_tmp("_hhb");
            if (hdrs_op) {
                std::string hm = emit_operand(fi, fn, *hdrs_op, out, mc.span, false);
                out << std::format("        cfire_owned_bytes {} = cfire_http_pack_kv({});\n", hdr_bytes, hm);
            } else {
                out << std::format("        cfire_owned_bytes {} = {{ NULL, 0u, 0u }};\n", hdr_bytes);
            }
            std::string ms = fresh_tmp("_hms"), us = fresh_tmp("_hus"), bs = fresh_tmp("_hbs"), cts = fresh_tmp("_hct"), cas = fresh_tmp("_hca");
            std::string rv = fresh_tmp("_hresp"), rw = fresh_tmp("_hrspw");
            out << std::format("        cfire_str_view {} = {}; cfire_str_view {} = {}; cfire_str_view {} = {}; cfire_str_view {} = {}; cfire_str_view {} = {};\n",
                ms, m_sv, us, u_sv, bs, b_sv, cts, ct_sv, cas, ca_sv);
            out << std::format("        {} {} = {{0}}; cfire_http_resp_wire {} = {{0}};\n", c_type_name(dst_t), rv, rw);
            out << std::format(
                "        if (cfire_http_request({}.ptr, {}.len, {}.ptr, {}.len, {}.ptr, {}.len, {}.ptr, {}.len, "
                "{}.ptr, {}.len, ({}) ? 1 : 0, {}.ptr, {}.len, (int64_t)({}), (size_t)({}), &{}, &{}.data.err)) {{\n",
                ms, ms, us, us, bs, bs, cts, cts, hdr_bytes, hdr_bytes, ver_s, cas, cas, tmo_s, max_s, rw, rv);
            out << std::format("            {}.is_ok = 1;\n            {}.data.ok = cfire_http_unpack_resp_wire_take(&{});\n", rv, rv, rw);
            out << "        } else {\n";
            out << std::format("            cfire_http_resp_wire_free(&{});\n        }}\n", rw);
            out << std::format("        cfire_owned_bytes_free(&{});\n", hdr_bytes);
            store_res(rv);
            return;
        }
        if (ns == "http" && lf == "post_sse") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"url", "body", "headers", "on_event", "verify_peer", "ca_file", "timeout_ms"});
            if (slots[2] && !slots[3]) {
                frontend::TypeId s2t = operand_mir_type(fn, lmap, *slots[2]);
                if (s2t.is_valid() && tt_.get(s2t).kind == frontend::TypeKind::Function) {
                    slots[3] = slots[2];
                    slots[2] = nullptr;
                }
            }
            std::string u_sv = emit_sv(slots[0], "");
            std::string b_sv = emit_sv(slots[1], "");
            std::string ca_sv = emit_sv(slots[5], "");
            std::string ver_s = slots[4] ? emit_operand(fi, fn, *slots[4], out, mc.span, false) : "true";
            std::string tmo_s = slots[6] ? emit_operand(fi, fn, *slots[6], out, mc.span, false) : "30000LL";
            std::string hdr_bytes = fresh_tmp("_hhb");
            if (slots[2]) {
                std::string hm = emit_operand(fi, fn, *slots[2], out, mc.span, false);
                out << std::format("        cfire_owned_bytes {} = cfire_http_pack_kv({});\n", hdr_bytes, hm);
            } else {
                out << std::format("        cfire_owned_bytes {} = {{ NULL, 0u, 0u }};\n", hdr_bytes);
            }
            std::string sse_cl = fresh_tmp("_ssecl");
            if (slots[3]) {
                out << std::format("        cfire_closure_void {} = {};\n", sse_cl, emit_operand(fi, fn, *slots[3], out, mc.span, false));
            } else {
                out << std::format("        cfire_closure_void {} = {{ NULL, NULL, NULL }};\n", sse_cl);
            }
            std::string us = fresh_tmp("_sus"), bs = fresh_tmp("_sbs"), cas = fresh_tmp("_sca");
            std::string rv = fresh_tmp("_sresp"), rw = fresh_tmp("_srspw");
            out << std::format("        cfire_str_view {} = {}; cfire_str_view {} = {}; cfire_str_view {} = {};\n", us, u_sv, bs, b_sv, cas, ca_sv);
            out << std::format("        {} {} = {{0}}; cfire_http_resp_wire {} = {{0}};\n", c_type_name(dst_t), rv, rw);
            out << std::format(
                "        if (cfire_http_post_sse({}.ptr, {}.len, {}.ptr, {}.len, {}.ptr, {}.len, ({}) ? 1 : 0, "
                "{}.ptr, {}.len, (int64_t)({}), cfire_http_sse_cb_tramp, &{}, &{}, &{}.data.err)) {{\n",
                us, us, bs, bs, hdr_bytes, hdr_bytes, ver_s, cas, cas, tmo_s, sse_cl, rw, rv);
            out << std::format("            {}.is_ok = 1;\n            {}.data.ok = cfire_http_unpack_resp_wire_take(&{});\n", rv, rv, rw);
            out << "        } else {\n";
            out << std::format("            cfire_http_resp_wire_free(&{});\n        }}\n", rw);
            out << std::format("        cfire_owned_bytes_free(&{});\n", hdr_bytes);
            store_res(rv);
            return;
        }
        if (ns == "http" && lf == "serve_in_background") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"port", "handler", "tls", "host"});
            std::string rc = c_type_name(dst_t);
            std::string rv = fresh_tmp("_hsbg");
            out << std::format("        {} {} = {{0}};\n", rc, rv);
            emit_http_ws_server_bind_call(
                fi, fn, slots[0], slots[2], slots[3], false,
                std::format("&{}.data.ok", rv), std::format("{}.is_ok", rv), std::format("&{}.data.err", rv),
                mc.span, out);
            if (slots[1]) {
                frontend::TypeId ht = operand_mir_type(fn, lmap, *slots[1]);
                std::string hv = emit_operand(fi, fn, *slots[1], out, mc.span, false);
                out << std::format("        if ({}.is_ok) {{\n", rv);
                if (is_http_router_type(tt_, ht, mir_.cf_types)) {
                    out << std::format("            cfire_http_server_serve_in_background({}.data.ok, cfire_http_router_to_handler({}));\n", rv, hv);
                } else {
                    std::string clv = fresh_tmp("_hbgcl");
                    out << std::format("            cfire_closure_void {} = {};\n", clv, hv);
                    out << std::format("            if ({}.ctx && {}.drop) cfire_arc_retain((uint64_t*){}.ctx);\n", clv, clv, clv);
                    out << std::format("            cfire_http_server_serve_in_background({}.data.ok, cfire_http_closure_to_handler(cfire_http_route_tramp_fn, {}));\n", rv, clv);
                }
                out << "        }\n";
            }
            store_res(rv);
            return;
        }
        if (ns == "websocket" && lf == "pair") {
            std::string rv = fresh_tmp("_wsp");
            std::string c0 = fresh_tmp("_wsc0"), c1 = fresh_tmp("_wsc1");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            out << std::format("        cfire_ws_conn_t {} = NULL; cfire_ws_conn_t {} = NULL;\n", c0, c1);
            out << std::format("        if (cfire_ws_conn_pair(&{}, &{}, &{}.data.err)) {{\n", c0, c1, rv);
            out << std::format("            {}.is_ok = 1;\n            {}.data.ok._0 = {};\n            {}.data.ok._1 = {};\n", rv, rv, c0, rv, c1);
            out << "        }\n";
            store_res(rv);
            return;
        }
        if (ns == "websocket" && lf == "connect") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"url", "verify_peer"});
            std::string u_sv = emit_sv(slots[0], "");
            std::string ver_s = slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "true";
            std::string us = fresh_tmp("_wcu"), rv = fresh_tmp("_wcc");
            out << std::format("        cfire_str_view {} = {}; {} {} = {{0}};\n", us, u_sv, c_type_name(dst_t), rv);
            out << std::format("        if (cfire_ws_conn_connect({}.ptr, {}.len, NULL, 0u, ({}) ? 1 : 0, \"\", 0u, 30000LL, &{}.data.ok, &{}.data.err)) {{ {}.is_ok = 1; }}\n",
                us, us, ver_s, rv, rv, rv);
            store_res(rv);
            return;
        }
        if (ns == "websocket" && lf == "upgrade") {
            std::string rv = fresh_tmp("_wsu");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            if (mc.args.size() >= 2) {
                std::string req_v = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                std::string conn_v = emit_operand(fi, fn, mc.args[1], out, mc.span, true);
                std::string rw = fresh_tmp("_wsur");
                out << std::format("        cfire_http_req_wire {} = {{0}}; cfire_http_pack_req_val(&({}), &{});\n", rw, req_v, rw);
                out << std::format("        if (cfire_ws_conn_upgrade_tcp(&{}, (cfire_tcp_conn_t)({}), &{}.data.ok, &{}.data.err)) {{ {}.is_ok = 1; }}\n",
                    rw, conn_v, rv, rv, rv);
                out << std::format("        cfire_http_req_wire_free(&{});\n", rw);
            }
            store_res(rv);
            return;
        }
        store_res("0");
    }

    void emit_http_ws_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view mname,
        const std::optional<ir::MirOperand>& recv,
        const std::vector<ir::MirOperand>& args,
        frontend::TypeId owner_t,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto finish_void = [&]() {
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto recv_mut_addr = [&]() -> std::string {
            if (!recv) return "NULL";
            if (const auto* cp = std::get_if<ir::MirOpCopy>(&*recv)) return local_addr_expr(fi, cp->local);
            if (const auto* mv = std::get_if<ir::MirOpMove>(&*recv)) return local_addr_expr(fi, mv->local);
            if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&*recv)) return local_addr_expr(fi, mb->local);
            if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&*recv)) return "&" + global_c_name(gs->sym);
            if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*recv)) return "&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")";
            return "NULL";
        };
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) {
                std::size_t dl = std::strlen(def);
                return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), dl);
            }
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, mc.span, false), ot);
        };
        std::string rval = recv ? emit_operand(fi, fn, *recv, out, mc.span, false) : "0";

        if (is_http_request_type(tt_, owner_t, mir_.cf_types)) {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"key", "fallback"});
            std::string k_sv = emit_sv(slots[0], "");
            std::string fb_sv = emit_sv(slots[1], "");
            if (mname == "param") {
                store_res(std::format("cfire_http_map_lookup_or(({}).params, {}, {})", rval, k_sv, fb_sv));
                return;
            }
            if (mname == "query") {
                store_res(std::format("cfire_http_map_lookup_or(({}).query_params, {}, {})", rval, k_sv, fb_sv));
                return;
            }
            if (mname == "header") {
                store_res(std::format("cfire_http_header_lookup(({}).headers, {}, {})", rval, k_sv, fb_sv));
                return;
            }
        }
        if (is_http_response_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "text" || mname == "json" || mname == "html") {
                auto slots = resolve_labeled_args(args, mc.arg_labels, {"code", "payload"});
                std::string code_s = slots[0] ? emit_operand(fi, fn, *slots[0], out, mc.span, false) : "200";
                std::string body_sv = emit_sv(slots[1], "");
                std::string ctype_lit = (mname == "json")
                    ? "(cfire_str_view){ \"application/json\", 16u }"
                    : (mname == "html"
                        ? "(cfire_str_view){ \"text/html; charset=utf-8\", 24u }"
                        : "(cfire_str_view){ \"text/plain; charset=utf-8\", 25u }");
                store_res(std::format("cfire_http_make_response((int32_t)({}), {}, {})", code_s, ctype_lit, body_sv));
                return;
            }
            if (mname == "redirect") {
                auto slots = resolve_labeled_args(args, mc.arg_labels, {"location", "code"});
                std::string loc_sv = emit_sv(slots[0], "/");
                std::string code_s = slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "302";
                store_res(std::format("cfire_http_make_redirect({}, (int32_t)({}))", loc_sv, code_s));
                return;
            }
            if (mname == "set_header" && args.size() >= 2) {
                std::string ra = recv_mut_addr();
                std::string k_sv = emit_sv(&args[0], "");
                std::string v_sv = emit_sv(&args[1], "");
                out << std::format("        cfire_http_resp_set_header({}, {}, {});\n", ra, k_sv, v_sv);
                finish_void();
                return;
            }
        }
        if (is_http_router_type(tt_, owner_t, mir_.cf_types)) {
            std::string rv = fresh_tmp("_hrtr");
            out << std::format("        cfire_http_router_t {} = {};\n", rv, rval);
            if (mname == "get" || mname == "post" || mname == "put" || mname == "delete_" || mname == "patch" || mname == "all") {
                std::string m_lit = (mname == "get") ? "GET"
                    : (mname == "post" ? "POST"
                    : (mname == "put" ? "PUT"
                    : (mname == "delete_" ? "DELETE"
                    : (mname == "patch" ? "PATCH" : "*"))));
                std::string psv = fresh_tmp("_rpat");
                out << std::format("        cfire_str_view {} = {};\n", psv, emit_sv(args.empty() ? nullptr : &args[0], "/"));
                std::string cl_s = (args.size() >= 2) ? emit_operand(fi, fn, args[1], out, mc.span, true) : "((cfire_closure_void){NULL,NULL,NULL})";
                out << std::format(
                    "        cfire_http_router_add_route({}, {}, {}u, {}.ptr, {}.len, cfire_http_route_tramp_fn, {});\n",
                    rv, c_escape_string(m_lit), m_lit.size(), psv, psv, cl_s);
                if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                    store_res(std::format("cfire_http_router_retain({})", rv));
                } else {
                    finish_void();
                }
                return;
            }
            if (mname == "ws" && args.size() >= 2) {
                std::string psv = fresh_tmp("_wpat");
                out << std::format("        cfire_str_view {} = {};\n", psv, emit_sv(&args[0], "/"));
                std::string cl_s = emit_operand(fi, fn, args[1], out, mc.span, true);
                out << std::format(
                    "        cfire_http_router_add_ws_route({}, {}.ptr, {}.len, cfire_http_ws_tramp_fn, {});\n",
                    rv, psv, psv, cl_s);
                if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                    store_res(std::format("cfire_http_router_retain({})", rv));
                } else {
                    finish_void();
                }
                return;
            }
            if (mname == "not_found" && !args.empty()) {
                std::string cl_s = emit_operand(fi, fn, args[0], out, mc.span, true);
                out << std::format("        cfire_http_router_set_not_found({}, cfire_http_route_tramp_fn, {});\n", rv, cl_s);
                if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                    store_res(std::format("cfire_http_router_retain({})", rv));
                } else {
                    finish_void();
                }
                return;
            }
            if (mname == "use" && !args.empty()) {
                ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, args[0]);
                bool req_by_ptr = (!csig.param_is_mut.empty() && csig.param_is_mut[0]) ||
                    (!csig.params.empty() && csig.params[0].is_valid() &&
                     tt_.get(csig.params[0]).kind == frontend::TypeKind::MutBorrow);
                frontend::TypeId mw_ret_t = csig.ret;
                bool is_int_ret = false;
                if (mw_ret_t.is_valid() && !mw_ret_t.is_unknown()) {
                    const auto rk = tt_.get(mw_ret_t).kind;
                    is_int_ret = (rk == frontend::TypeKind::Int8 || rk == frontend::TypeKind::Int16 ||
                                  rk == frontend::TypeKind::Int32 || rk == frontend::TypeKind::Int64 ||
                                  rk == frontend::TypeKind::Isize || rk == frontend::TypeKind::Uint8 ||
                                  rk == frontend::TypeKind::Uint16 || rk == frontend::TypeKind::Uint32 ||
                                  rk == frontend::TypeKind::Uint64 || rk == frontend::TypeKind::Usize);
                }
                if (!is_int_ret && (!mw_ret_t.is_valid() || mw_ret_t.is_unknown() ||
                    tt_.get(mw_ret_t).kind != frontend::TypeKind::Optional)) {
                    for (const auto& lay : mir_.layouts) {
                        if (tt_.get(lay.type).kind == frontend::TypeKind::Optional &&
                            is_http_response_type(tt_, tt_.get(lay.type).elem_type, mir_.cf_types)) {
                            mw_ret_t = lay.type;
                            break;
                        }
                    }
                }
                std::string tramp = ensure_http_mw_tramp(mw_ret_t, req_by_ptr);
                std::string cl_s = emit_operand(fi, fn, args[0], out, mc.span, true);
                out << std::format("        cfire_http_router_add_middleware({}, {}, {});\n", rv, tramp, cl_s);
                if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                    store_res(std::format("cfire_http_router_retain({})", rv));
                } else {
                    finish_void();
                }
                return;
            }
            if (mname == "dispatch" && !args.empty()) {
                std::string req_e = emit_operand(fi, fn, args[0], out, mc.span, false);
                std::string rqw = fresh_tmp("_drqw"), rsw = fresh_tmp("_drsw");
                out << std::format("        cfire_http_req_wire {} = {{0}}; cfire_http_resp_wire {} = {{0}};\n", rqw, rsw);
                out << std::format("        cfire_http_pack_req_val(&({}), &{});\n", req_e, rqw);
                out << std::format("        cfire_http_router_dispatch({}, &{}, &{});\n", rv, rqw, rsw);
                out << std::format("        cfire_http_req_wire_free(&{});\n", rqw);
                store_res(std::format("cfire_http_unpack_resp_wire_take(&{})", rsw));
                return;
            }
        }
        if (is_http_server_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "port") {
                store_res(std::format("cfire_http_server_port({})", rval));
                return;
            }
            if (mname == "is_tls") {
                store_res(std::format("(cfire_http_server_is_tls({}) != 0)", rval));
                return;
            }
            if (mname == "websocket_sessions") {
                store_res(std::format("(({})cfire_http_server_websocket_sessions({}))", c_type_name(dst_t), rval));
                return;
            }
            if (mname == "stop") {
                out << std::format("        cfire_http_server_stop({});\n", rval);
                finish_void();
                return;
            }
            if (mname == "set_limits" && !args.empty()) {
                std::string le = emit_operand(fi, fn, args[0], out, mc.span, false);
                std::string hl = fresh_tmp("_hlm");
                out << std::format("        cfire_http_server_limits {} = cfire_http_pack_server_limits({});\n", hl, le);
                out << std::format("        cfire_http_server_set_limits({}, &{});\n", rval, hl);
                finish_void();
                return;
            }
            if ((mname == "enable_tls_files" || mname == "enable_tls_pem") && args.size() >= 2) {
                std::string a0 = fresh_tmp("_ta0"), a1 = fresh_tmp("_ta1");
                std::string rv = fresh_tmp("_htls");
                out << std::format("        cfire_str_view {} = {}; cfire_str_view {} = {};\n", a0, emit_sv(&args[0], ""), a1, emit_sv(&args[1], ""));
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        if (cfire_http_server_{}({}, {}.ptr, {}.len, {}.ptr, {}.len, &{}.data.err)) {{ {}.is_ok = 1; }}\n",
                    mname, rval, a0, a0, a1, a1, rv, rv);
                store_res(rv);
                return;
            }
            if ((mname == "serve_once" || mname == "listen_and_serve" || mname == "serve_in_background") && !args.empty()) {
                frontend::TypeId ht = operand_mir_type(fn, lmap, args[0]);
                std::string hv = emit_operand(fi, fn, args[0], out, mc.span, false);
                if (is_http_router_type(tt_, ht, mir_.cf_types)) {
                    out << std::format("        cfire_http_server_{}({}, cfire_http_router_to_handler({}));\n", mname, rval, hv);
                } else {
                    std::string clv = fresh_tmp("_hscl");
                    out << std::format("        cfire_closure_void {} = {};\n", clv, hv);
                    out << std::format("        if ({}.ctx && {}.drop) cfire_arc_retain((uint64_t*){}.ctx);\n", clv, clv, clv);
                    out << std::format("        cfire_http_server_{}({}, cfire_http_closure_to_handler(cfire_http_route_tramp_fn, {}));\n", mname, rval, clv);
                }
                finish_void();
                return;
            }
        }
        if (is_ws_conn_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "send_text" && !args.empty()) {
                std::string msv = fresh_tmp("_wtx"), rv = fresh_tmp("_wsr");
                out << std::format("        cfire_str_view {} = {}; {} {} = {{0}};\n", msv, emit_sv(&args[0], ""), c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ws_conn_send_text({}, {}.ptr, {}.len, &{}.data.err)) {{ {}.is_ok = 1; }}\n", rval, msv, msv, rv, rv);
                store_res(rv);
                return;
            }
            if (mname == "send_binary" && !args.empty()) {
                std::string bv = fresh_tmp("_wb"), rv = fresh_tmp("_wsr");
                out << std::format("        cfire_owned_vec {} = {}; {} {} = {{0}};\n", bv, emit_operand(fi, fn, args[0], out, mc.span, false), c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ws_conn_send_binary({}, (const uint8_t*){}.ptr, {}.len, &{}.data.err)) {{ {}.is_ok = 1; }}\n", rval, bv, bv, rv, rv);
                store_res(rv);
                return;
            }
            if (mname == "recv_text") {
                std::string rv = fresh_tmp("_wsrt");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ws_conn_recv_text({}, &{}.data.ok, &{}.data.err)) {{ {}.is_ok = 1; }}\n", rval, rv, rv, rv);
                store_res(rv);
                return;
            }
            if (mname == "recv_binary") {
                std::string rv = fresh_tmp("_wsrb"), ob = fresh_tmp("_wob");
                out << std::format("        {} {} = {{0}}; cfire_owned_bytes {} = {{0}};\n", c_type_name(dst_t), rv, ob);
                out << std::format("        if (cfire_ws_conn_recv_binary({}, &{}, &{}.data.err)) {{\n", rval, ob, rv);
                out << std::format("            {}.is_ok = 1;\n            {}.data.ok = (cfire_owned_vec){{ {}.ptr, {}.len, {}.cap }};\n", rv, rv, ob, ob, ob);
                out << "        } else {\n";
                out << std::format("            cfire_owned_bytes_free(&{});\n        }}\n", ob);
                store_res(rv);
                return;
            }
            if (mname == "ping" || mname == "pong") {
                std::string psv = fresh_tmp("_wpp"), rv = fresh_tmp("_wsrp");
                out << std::format("        cfire_str_view {} = {}; {} {} = {{0}};\n", psv, emit_sv(args.empty() ? nullptr : &args[0], ""), c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ws_conn_{}({}, {}.ptr, {}.len, &{}.data.err)) {{ {}.is_ok = 1; }}\n", mname, rval, psv, psv, rv, rv);
                store_res(rv);
                return;
            }
            if (mname == "set_timeout_ms" && !args.empty()) {
                std::string ms = emit_operand(fi, fn, args[0], out, mc.span, false);
                out << std::format("        cfire_ws_conn_set_timeout_ms({}, (int)({}));\n", rval, ms);
                finish_void();
                return;
            }
            if (mname == "set_max_frame_size" && !args.empty()) {
                std::string cs = emit_operand(fi, fn, args[0], out, mc.span, false);
                out << std::format("        cfire_ws_conn_set_max_frame_size({}, (size_t)({}));\n", rval, cs);
                finish_void();
                return;
            }
            if (mname == "close") {
                auto slots = resolve_labeled_args(args, mc.arg_labels, {"code", "reason"});
                std::string cd_s = slots[0] ? emit_operand(fi, fn, *slots[0], out, mc.span, false) : "1000u";
                std::string rsv = fresh_tmp("_wcr");
                out << std::format("        cfire_str_view {} = {};\n", rsv, emit_sv(slots[1], ""));
                out << std::format("        cfire_ws_conn_close({}, (uint16_t)({}), {}.ptr, {}.len);\n", rval, cd_s, rsv, rsv);
                finish_void();
                return;
            }
            if (mname == "is_open") {
                store_res(std::format("(cfire_ws_conn_is_open({}) != 0)", rval));
                return;
            }
            if (mname == "is_tls") {
                store_res(std::format("(cfire_ws_conn_is_tls({}) != 0)", rval));
                return;
            }
        }
        if (is_ws_server_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "accept") {
                std::string rv = fresh_tmp("_wsa");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ws_server_accept({}, &{}.data.ok, &{}.data.err)) {{ {}.is_ok = 1; }}\n", rval, rv, rv, rv);
                store_res(rv);
                return;
            }
            if (mname == "port") {
                store_res(std::format("cfire_ws_server_port({})", rval));
                return;
            }
            if (mname == "is_tls") {
                store_res(std::format("(cfire_ws_server_is_tls({}) != 0)", rval));
                return;
            }
            if (mname == "sessions") {
                store_res(std::format("(({})cfire_ws_server_sessions({}))", c_type_name(dst_t), rval));
                return;
            }
            if (mname == "stop") {
                out << std::format("        cfire_ws_server_stop({});\n", rval);
                finish_void();
                return;
            }
            if (mname == "set_limits" && !args.empty()) {
                std::string le = emit_operand(fi, fn, args[0], out, mc.span, false);
                std::string wl = fresh_tmp("_wlm");
                out << std::format("        cfire_ws_server_limits {} = cfire_http_pack_ws_limits({});\n", wl, le);
                out << std::format("        cfire_ws_server_set_limits({}, &{});\n", rval, wl);
                finish_void();
                return;
            }
            if ((mname == "enable_tls_files" || mname == "enable_tls_pem") && args.size() >= 2) {
                std::string a0 = fresh_tmp("_wta0"), a1 = fresh_tmp("_wta1"), rv = fresh_tmp("_wtls");
                out << std::format("        cfire_str_view {} = {}; cfire_str_view {} = {};\n", a0, emit_sv(&args[0], ""), a1, emit_sv(&args[1], ""));
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ws_server_{}({}, {}.ptr, {}.len, {}.ptr, {}.len, &{}.data.err)) {{ {}.is_ok = 1; }}\n",
                    mname, rval, a0, a0, a1, a1, rv, rv);
                store_res(rv);
                return;
            }
            if ((mname == "serve_once" || mname == "listen_and_serve" || mname == "serve_in_background") && !args.empty()) {
                std::string clv = fresh_tmp("_wscl");
                out << std::format("        cfire_closure_void {} = {};\n", clv, emit_operand(fi, fn, args[0], out, mc.span, false));
                out << std::format("        if ({}.ctx && {}.drop) cfire_arc_retain((uint64_t*){}.ctx);\n", clv, clv, clv);
                out << std::format("        cfire_ws_server_{}({}, cfire_ws_closure_to_handler(cfire_ws_session_tramp_fn, {}));\n", mname, rval, clv);
                finish_void();
                return;
            }
        }
        finish_void();
    }


    [[nodiscard]] auto emit_webui_app_new_expr(
        std::size_t fi,
        const ir::MirFn& fn,
        const std::vector<ir::MirOperand>& args,
        const std::vector<std::string>& labels,
        const ir::IrSpan& span,
        std::ostringstream& out
    ) -> std::string {
        const auto& lmap = fn_locals_[fi];
        auto slots = resolve_labeled_args(args, labels, {"title", "width", "height"});
        std::string title_sv = "(cfire_str_view){ \"cfire WebUI\", 11u }";
        if (slots[0]) {
            frontend::TypeId tt0 = operand_mir_type(fn, lmap, *slots[0]);
            title_sv = to_str_view_expr(emit_operand(fi, fn, *slots[0], out, span, false), tt0);
        }
        std::string w_s = slots[1] ? emit_operand(fi, fn, *slots[1], out, span, false) : "960";
        std::string h_s = slots[2] ? emit_operand(fi, fn, *slots[2], out, span, false) : "640";
        return std::format("cfire_webui_app_new({}, (int32_t)({}), (int32_t)({}))", title_sv, w_s, h_s);
    }

    void emit_webui_make_app_assign(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirPlace& place,
        const std::vector<ir::MirOperand>& args,
        const std::vector<std::string>& labels,
        frontend::TypeId dst_t,
        const ir::IrSpan& span,
        std::ostringstream& out
    ) {
        std::string expr = emit_webui_app_new_expr(fi, fn, args, labels, span, out);
        out << emit_assign_to_place(fi, fn, place, dst_t, expr, out, span);
    }

    void append_webui_ret_marshal_sync(
        std::ostringstream& tb,
        frontend::TypeId ret_t,
        const std::string& call_expr,
        bool raw_str
    ) {
        if (!ret_t.is_valid() || ret_t.is_unknown() || ret_t.is_void()) {
            tb << "    " << call_expr << ";\n";
            tb << "    if (out_json) *out_json = cfire_owned_str_copy(\"null\", 4u);\n";
            tb << "    return CFIRE_OK;\n";
            return;
        }
        const auto& rtd = tt_.get(ret_t);
        std::string rc = c_type_name(ret_t);
        tb << std::format("    {} _res = {};\n", rc, call_expr);
        if (rtd.kind == frontend::TypeKind::Fallible) {
            tb << "    if (!_res.is_ok) {\n";
            tb << "        int32_t _st = (_res.data.err.code != 0) ? _res.data.err.code : 1;\n";
            tb << "        if (out_err) {\n";
            tb << "            *out_err = _res.data.err;\n";
            tb << "            memset(&_res.data.err, 0, sizeof(_res.data.err));\n";
            tb << "        } else {\n";
            tb << "            cfire_error_free(&_res.data.err);\n";
            tb << "        }\n";
            tb << "        return _st;\n";
            tb << "    }\n";
            frontend::TypeId ok_t = tt_.unwrap_fallible(ret_t);
            if (!ok_t.is_valid() || ok_t.is_unknown() || ok_t.is_void()) {
                tb << "    if (out_json) *out_json = cfire_owned_str_copy(\"null\", 4u);\n";
            } else if (raw_str && ok_t == frontend::TypeId::Str()) {
                tb << "    if (out_json) *out_json = cfire_c11_str_copy_if_owned(_res.data.ok);\n";
            } else {
                std::string sfn = ensure_json_stringify_helper(ok_t);
                tb << "    if (out_json) {\n";
                tb << "        cfire_c11_fmt_buf _jb = cfire_c11_fmt_buf_init();\n";
                tb << std::format("        {}(&_jb, _res.data.ok);\n", sfn);
                tb << "        *out_json = cfire_c11_fmt_buf_finish(&_jb);\n";
                tb << "    }\n";
            }
            if (type_needs_drop(ret_t)) {
                tb << std::format("    {}(&_res);\n", ensure_type_helpers(ret_t));
            }
            tb << "    return CFIRE_OK;\n";
            return;
        }
        if (raw_str && ret_t == frontend::TypeId::Str()) {
            tb << "    if (out_json) *out_json = cfire_c11_str_copy_if_owned(_res);\n";
        } else if (raw_str && rtd.kind == frontend::TypeKind::Borrow && rtd.elem_type == frontend::TypeId::Str()) {
            tb << "    if (out_json) *out_json = cfire_owned_str_copy(_res.ptr ? _res.ptr : \"\", _res.len);\n";
        } else {
            std::string sfn = ensure_json_stringify_helper(ret_t);
            tb << "    if (out_json) {\n";
            tb << "        cfire_c11_fmt_buf _jb = cfire_c11_fmt_buf_init();\n";
            tb << std::format("        {}(&_jb, _res);\n", sfn);
            tb << "        *out_json = cfire_c11_fmt_buf_finish(&_jb);\n";
            tb << "    }\n";
        }
        if (type_needs_drop(ret_t)) {
            tb << std::format("    {}(&_res);\n", ensure_type_helpers(ret_t));
        }
        tb << "    return CFIRE_OK;\n";
    }

    void append_webui_ret_marshal_async(
        std::ostringstream& tb,
        frontend::TypeId ret_t,
        const std::string& call_expr
    ) {
        if (!ret_t.is_valid() || ret_t.is_unknown() || ret_t.is_void()) {
            tb << "    " << call_expr << ";\n";
            tb << "    reply_cb(reply_ctx, CFIRE_OK, (cfire_str_view){ \"null\", 4u }, NULL);\n";
            return;
        }
        const auto& rtd = tt_.get(ret_t);
        std::string rc = c_type_name(ret_t);
        tb << std::format("    {} _res = {};\n", rc, call_expr);
        if (rtd.kind == frontend::TypeKind::Fallible) {
            tb << "    if (!_res.is_ok) {\n";
            tb << "        int32_t _st = (_res.data.err.code != 0) ? _res.data.err.code : 1;\n";
            tb << "        reply_cb(reply_ctx, _st, (cfire_str_view){ \"\", 0u }, &_res.data.err);\n";
            tb << "        cfire_error_free(&_res.data.err);\n";
            tb << "        return;\n";
            tb << "    }\n";
            frontend::TypeId ok_t = tt_.unwrap_fallible(ret_t);
            if (!ok_t.is_valid() || ok_t.is_unknown() || ok_t.is_void()) {
                tb << "    reply_cb(reply_ctx, CFIRE_OK, (cfire_str_view){ \"null\", 4u }, NULL);\n";
            } else {
                std::string sfn = ensure_json_stringify_helper(ok_t);
                tb << "    cfire_c11_fmt_buf _jb = cfire_c11_fmt_buf_init();\n";
                tb << std::format("    {}(&_jb, _res.data.ok);\n", sfn);
                tb << "    cfire_owned_str _js = cfire_c11_fmt_buf_finish(&_jb);\n";
                tb << "    reply_cb(reply_ctx, CFIRE_OK, cfire_c11_str_view_of(_js), NULL);\n";
                tb << "    cfire_owned_str_free(&_js);\n";
            }
            if (type_needs_drop(ret_t)) {
                tb << std::format("    {}(&_res);\n", ensure_type_helpers(ret_t));
            }
            return;
        }
        std::string sfn = ensure_json_stringify_helper(ret_t);
        tb << "    cfire_c11_fmt_buf _jb = cfire_c11_fmt_buf_init();\n";
        tb << std::format("    {}(&_jb, _res);\n", sfn);
        tb << "    cfire_owned_str _js = cfire_c11_fmt_buf_finish(&_jb);\n";
        tb << "    reply_cb(reply_ctx, CFIRE_OK, cfire_c11_str_view_of(_js), NULL);\n";
        tb << "    cfire_owned_str_free(&_js);\n";
        if (type_needs_drop(ret_t)) {
            tb << std::format("    {}(&_res);\n", ensure_type_helpers(ret_t));
        }
    }

    [[nodiscard]] auto ensure_webui_rpc_tramp(
        std::string_view kind_tag,
        frontend::TypeId req_t,
        frontend::TypeId ret_t,
        bool has_arg,
        bool is_async,
        bool is_raw
    ) -> std::string {
        std::uint32_t req_idx = (has_arg && req_t.is_valid()) ? req_t.index : 0u;
        std::uint32_t ret_idx = ret_t.is_valid() ? ret_t.index : 0u;
        std::string key = std::format("{}:{}:{}:{}:{}", kind_tag, req_idx, ret_idx, has_arg ? 1 : 0, is_async ? 1 : 0);
        std::string fn_nm = std::format("cfire_webui_tramp_{}_{}_{}_{}_{}",
            c_ident(kind_tag), is_async ? "async" : "sync", has_arg ? 1 : 0, req_idx, ret_idx);
        if (!webui_tramp_emitted_.insert(key).second) return fn_nm;

        std::ostringstream tb;
        std::string ret_c = (!ret_t.is_valid() || ret_t.is_unknown() || ret_t.is_void()) ? "void" : c_type_name(ret_t);
        if (is_async) {
            tb << std::format(
                "static void {}(void* ctx, cfire_str_view params_json, cfire_webui_async_reply_fn reply_cb, void* reply_ctx) {{\n"
                "    const cfire_closure_void* _cl = (const cfire_closure_void*)ctx;\n"
                "    cfire_str_view _pj = (params_json.ptr && params_json.len > 0u) ? params_json : (cfire_str_view){{ \"{{}}\", 2u }};\n",
                fn_nm);
        } else {
            tb << std::format(
                "static cfire_status_t {}(void* ctx, cfire_str_view params_json, cfire_owned_str* out_json, cfire_error* out_err) {{\n"
                "    const cfire_closure_void* _cl = (const cfire_closure_void*)ctx;\n"
                "    cfire_str_view _pj = (params_json.ptr && params_json.len > 0u) ? params_json : (cfire_str_view){{ \"{{}}\", 2u }};\n",
                fn_nm);
        }

        if (!has_arg) {
            std::string call = std::format("(({} (*)(void*))_cl->fn)(_cl->ctx)", ret_c);
            if (is_async) append_webui_ret_marshal_async(tb, ret_t, call);
            else append_webui_ret_marshal_sync(tb, ret_t, call, false);
        } else if (is_raw || kind_tag == "action_str") {
            const bool param_borrow = req_t.is_valid() && tt_.get(req_t).kind == frontend::TypeKind::Borrow &&
                                      tt_.get(req_t).elem_type == frontend::TypeId::Str();
            if (param_borrow) {
                std::string call = std::format("(({} (*)(void*, cfire_str_view))_cl->fn)(_cl->ctx, _pj)", ret_c);
                if (is_async) append_webui_ret_marshal_async(tb, ret_t, call);
                else append_webui_ret_marshal_sync(tb, ret_t, call, is_raw);
            } else {
                tb << "    cfire_owned_str _raw = cfire_owned_str_copy(_pj.ptr, _pj.len);\n";
                std::string call = std::format("(({} (*)(void*, cfire_owned_str))_cl->fn)(_cl->ctx, _raw)", ret_c);
                if (!ret_t.is_valid() || ret_t.is_unknown() || ret_t.is_void()) {
                    tb << "    " << call << ";\n";
                    tb << "    cfire_owned_str_free(&_raw);\n";
                    if (is_async) tb << "    reply_cb(reply_ctx, CFIRE_OK, (cfire_str_view){ \"null\", 4u }, NULL);\n";
                    else tb << "    if (out_json) *out_json = cfire_owned_str_copy(\"null\", 4u);\n    return CFIRE_OK;\n";
                } else {
                    tb << std::format("    {} _rval = {};\n", ret_c, call);
                    tb << "    cfire_owned_str_free(&_raw);\n";
                    if (is_async) append_webui_ret_marshal_async(tb, ret_t, "_rval");
                    else append_webui_ret_marshal_sync(tb, ret_t, "_rval", is_raw);
                }
            }
        } else {
            std::string req_c = c_type_name(req_t);
            std::string pfn = ensure_json_parse_helper(req_t);
            std::string d_req = type_needs_drop(req_t) ? ensure_type_helpers(req_t) : std::string{};
            tb << "    cfire_json_value _jv = { NULL };\n";
            if (is_async) {
                tb << "    cfire_error _pe = {0};\n";
                tb << "    if (cfire_json_parse_dynamic(_pj, &_jv, &_pe) != CFIRE_OK) {\n";
                tb << "        int32_t _st = (_pe.code != 0) ? _pe.code : 1;\n";
                tb << "        reply_cb(reply_ctx, _st, (cfire_str_view){ \"\", 0u }, &_pe);\n";
                tb << "        cfire_error_free(&_pe);\n        return;\n    }\n";
                tb << std::format("    {} _req = {{0}};\n", req_c);
                tb << std::format("    if ({}(_jv, (cfire_str_view){{ NULL, 0u }}, &_req, &_pe) != CFIRE_OK) {{\n", pfn);
                tb << "        cfire_json_release(&_jv);\n";
                if (!d_req.empty()) tb << std::format("        {}(&_req);\n", d_req);
                tb << "        int32_t _st = (_pe.code != 0) ? _pe.code : 1;\n";
                tb << "        reply_cb(reply_ctx, _st, (cfire_str_view){ \"\", 0u }, &_pe);\n";
                tb << "        cfire_error_free(&_pe);\n        return;\n    }\n";
            } else {
                tb << "    if (cfire_json_parse_dynamic(_pj, &_jv, out_err) != CFIRE_OK) {\n";
                tb << "        return (out_err && out_err->code != 0) ? out_err->code : 1;\n    }\n";
                tb << std::format("    {} _req = {{0}};\n", req_c);
                tb << std::format("    if ({}(_jv, (cfire_str_view){{ NULL, 0u }}, &_req, out_err) != CFIRE_OK) {{\n", pfn);
                tb << "        cfire_json_release(&_jv);\n";
                if (!d_req.empty()) tb << std::format("        {}(&_req);\n", d_req);
                tb << "        return (out_err && out_err->code != 0) ? out_err->code : 1;\n    }\n";
            }
            tb << "    cfire_json_release(&_jv);\n";
            std::string call = std::format("(({} (*)(void*, {}))_cl->fn)(_cl->ctx, _req)", ret_c, req_c);
            if (!ret_t.is_valid() || ret_t.is_unknown() || ret_t.is_void()) {
                tb << "    " << call << ";\n";
                if (!d_req.empty()) tb << std::format("    {}(&_req);\n", d_req);
                if (is_async) tb << "    reply_cb(reply_ctx, CFIRE_OK, (cfire_str_view){ \"null\", 4u }, NULL);\n";
                else tb << "    if (out_json) *out_json = cfire_owned_str_copy(\"null\", 4u);\n    return CFIRE_OK;\n";
            } else {
                tb << std::format("    {} _rval = {};\n", ret_c, call);
                if (!d_req.empty()) tb << std::format("    {}(&_req);\n", d_req);
                if (is_async) append_webui_ret_marshal_async(tb, ret_t, "_rval");
                else append_webui_ret_marshal_sync(tb, ret_t, "_rval", false);
            }
        }
        tb << "}\n\n";
        deferred_helpers_ << tb.str();
        return fn_nm;
    }

    [[nodiscard]] auto ensure_webui_event_tramp(const ClosureSigTypes& csig) -> std::string {
        int mode = 0; // 0 = 0-arg, 1 = str, 2 = &str
        if (!csig.params.empty()) {
            frontend::TypeId p0 = csig.params[0];
            if (p0.is_valid() && tt_.get(p0).kind == frontend::TypeKind::Borrow) mode = 2;
            else mode = 1;
        }
        std::string key = std::format("ev:{}", mode);
        std::string fn_nm = std::format("cfire_webui_ev_tramp_{}", mode);
        if (!webui_tramp_emitted_.insert(key).second) return fn_nm;
        std::ostringstream tb;
        tb << std::format("static void {}(void* ctx, cfire_str_view payload_json) {{\n", fn_nm);
        tb << "    const cfire_closure_void* _cl = (const cfire_closure_void*)ctx;\n";
        if (mode == 0) {
            tb << "    (void)payload_json;\n";
            tb << "    ((void (*)(void*))_cl->fn)(_cl->ctx);\n";
        } else if (mode == 2) {
            tb << "    ((void (*)(void*, cfire_str_view))_cl->fn)(_cl->ctx, payload_json);\n";
        } else {
            tb << "    cfire_owned_str _p = cfire_owned_str_copy(payload_json.ptr ? payload_json.ptr : \"\", payload_json.len);\n";
            tb << "    ((void (*)(void*, cfire_owned_str))_cl->fn)(_cl->ctx, _p);\n";
            tb << "    cfire_owned_str_free(&_p);\n";
        }
        tb << "}\n\n";
        deferred_helpers_ << tb.str();
        return fn_nm;
    }

    void emit_webui_direct_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view sym_name,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string_view lf;
        (void)split_webui_direct_sym(mir_.cf_types, sym_name, lf);
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto finish_void = [&]() { out << "        goto bb" << mc.next_bb << ";\n"; };
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) {
                std::size_t dl = std::strlen(def);
                return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), dl);
            }
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, mc.span, false), ot);
        };

        if (lf == "new_app" || lf == "App::make" || lf == "App.make") {
            store_res(emit_webui_app_new_expr(fi, fn, mc.args, mc.arg_labels, mc.span, out));
            return;
        }
        if (lf == "clipboard_get") {
            store_res("cfire_webui_free_clipboard_get()");
            return;
        }
        if (lf == "clipboard_set") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"text", "concealed", "clear_after_ms"});
            std::string tsv = emit_sv(slots[0], "");
            std::string conc = slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "false";
            std::string cms = slots[2] ? emit_operand(fi, fn, *slots[2], out, mc.span, false) : "0LL";
            out << std::format("        cfire_webui_free_clipboard_set({}, ({}), (int64_t)({}));\n", tsv, conc, cms);
            finish_void();
            return;
        }
        if (lf == "clipboard_set_secret") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"text", "clear_after_ms"});
            std::string tsv = emit_sv(slots[0], "");
            std::string cms = slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "30000LL";
            out << std::format("        cfire_webui_free_clipboard_set({}, true, (int64_t)({}));\n", tsv, cms);
            finish_void();
            return;
        }
        if (lf == "monospace_fonts") {
            store_res("cfire_webui_free_monospace_fonts()");
            return;
        }
        if (lf == "runtime_version") {
            std::string ov = fresh_tmp("_wver");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), ov);
            out << std::format("        if (cfire_webui_runtime_version(&{}.value)) {{ {}.has_val = 1; }}\n", ov, ov);
            store_res(ov);
            return;
        }
        finish_void();
    }


    void emit_webui_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view mname,
        const std::optional<ir::MirOperand>& recv,
        const std::vector<ir::MirOperand>& args,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto finish_void = [&]() { out << "        goto bb" << mc.next_bb << ";\n"; };
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) {
                std::size_t dl = std::strlen(def);
                return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), dl);
            }
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, mc.span, false), ot);
        };
        if (mname == "make") {
            store_res(emit_webui_app_new_expr(fi, fn, args, mc.arg_labels, mc.span, out));
            return;
        }
        std::string rval = recv ? emit_operand(fi, fn, *recv, out, mc.span, false) : "NULL";

        if ((mname == "bind" || mname == "bind_async" ||
             mname == "bind_action" || mname == "bind_action_async" ||
             mname == "bind_raw") && args.size() >= 2) {
            const bool is_async = (mname == "bind_async" || mname == "bind_action_async");
            const bool is_action = (mname == "bind_action" || mname == "bind_action_async");
            const bool is_raw = (mname == "bind_raw");
            ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, args[1]);
            frontend::TypeId req_t = !csig.params.empty() ? csig.params[0] : frontend::TypeId::Unknown();
            if (!req_t.is_valid() || req_t.is_unknown()) {
                if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc.callee); cm && !cm->type_args.empty()) {
                    req_t = cm->type_args[0];
                }
            }
            bool has_arg = !is_action ? true : !csig.params.empty();
            std::string_view ktag = is_raw ? "raw" : (is_action ? (has_arg ? "action_str" : "action0") : "rpc");
            std::string tramp = ensure_webui_rpc_tramp(ktag, req_t, csig.ret, has_arg, is_async, is_raw);
            std::string nsv = fresh_tmp("_wbn");
            std::string clv = fresh_tmp("_wbcl");
            out << std::format("        cfire_str_view {} = {};\n", nsv, emit_sv(&args[0], ""));
            out << std::format("        cfire_closure_void {} = {};\n", clv, emit_operand(fi, fn, args[1], out, mc.span, true));
            const char* reg_fn = is_async ? "cfire_webui_bind_async_rpc" : "cfire_webui_bind_rpc";
            out << std::format("        {}({}, {}, {}, cfire_webui_closure_box_alloc({}), cfire_webui_closure_box_drop);\n",
                reg_fn, rval, nsv, tramp, clv);
            finish_void();
            return;
        }
        if (mname == "on" && args.size() >= 2) {
            ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, args[1]);
            std::string tramp = ensure_webui_event_tramp(csig);
            std::string esv = fresh_tmp("_wev");
            std::string clv = fresh_tmp("_wecl");
            out << std::format("        cfire_str_view {} = {};\n", esv, emit_sv(&args[0], ""));
            out << std::format("        cfire_closure_void {} = {};\n", clv, emit_operand(fi, fn, args[1], out, mc.span, true));
            out << std::format("        cfire_webui_on_event({}, {}, {}, cfire_webui_closure_box_alloc({}), cfire_webui_closure_box_drop);\n",
                rval, esv, tramp, clv);
            finish_void();
            return;
        }
        if (mname == "emit" && args.size() >= 2) {
            frontend::TypeId pt = operand_mir_type(fn, lmap, args[1]);
            std::string sfn = ensure_json_stringify_helper(pt);
            std::string esv = emit_sv(&args[0], "");
            std::string pv = emit_operand(fi, fn, args[1], out, mc.span, false);
            std::string jb = fresh_tmp("_wjb"), js = fresh_tmp("_wjs");
            out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", jb);
            out << std::format("        {}(&{}, {});\n", sfn, jb, pv);
            out << std::format("        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&{});\n", js, jb);
            out << std::format("        cfire_webui_emit_raw_json({}, {}, cfire_c11_str_view_of({}));\n", rval, esv, js);
            out << std::format("        cfire_owned_str_free(&{});\n", js);
            finish_void();
            return;
        }
        if (mname == "emit_bytes" && args.size() >= 2) {
            std::string esv = emit_sv(&args[0], "");
            std::string bv = fresh_tmp("_wbb");
            out << std::format("        cfire_owned_vec {} = {};\n", bv, emit_operand(fi, fn, args[1], out, mc.span, false));
            out << std::format("        cfire_webui_emit_bytes({}, {}, (cfire_bytes_view){{ (const uint8_t*){}.ptr, {}.len }});\n",
                rval, esv, bv, bv);
            finish_void();
            return;
        }
        if (mname == "clear_history") { out << std::format("        cfire_webui_clear_history({});\n", rval); finish_void(); return; }
        if (mname == "set_max_history" && !args.empty()) {
            out << std::format("        cfire_webui_set_max_history({}, (size_t)({}));\n", rval, emit_operand(fi, fn, args[0], out, mc.span, false));
            finish_void(); return;
        }
        if (mname == "clipboard_set" && !args.empty()) {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"text", "concealed", "clear_after_ms"});
            out << std::format("        cfire_webui_clipboard_set({}, {}, ({}), (int64_t)({}));\n",
                rval, emit_sv(slots[0], ""),
                slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "false",
                slots[2] ? emit_operand(fi, fn, *slots[2], out, mc.span, false) : "0LL");
            finish_void(); return;
        }
        if (mname == "clipboard_set_secret" && !args.empty()) {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"text", "clear_after_ms"});
            out << std::format("        cfire_webui_clipboard_set({}, {}, true, (int64_t)({}));\n",
                rval, emit_sv(slots[0], ""),
                slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "30000LL");
            finish_void(); return;
        }
        if (mname == "is_clipboard_concealed") { store_res(std::format("cfire_webui_is_clipboard_concealed({})", rval)); return; }
        if (mname == "clipboard_get") { store_res(std::format("cfire_webui_clipboard_get({})", rval)); return; }
        if (mname == "monospace_fonts") {
            std::string itv = fresh_tmp("_wfi"), cntv = fresh_tmp("_wfc");
            out << std::format("        cfire_owned_str* {} = NULL; size_t {} = 0u;\n", itv, cntv);
            out << std::format("        cfire_webui_monospace_fonts({}, &{}, &{});\n", rval, itv, cntv);
            store_res(std::format("cfire_webui_take_str_list({}, {})", itv, cntv));
            return;
        }
        if (mname == "set_icon" && !args.empty()) { out << std::format("        cfire_webui_set_icon({}, {});\n", rval, emit_sv(&args[0], "")); finish_void(); return; }
        if (mname == "icon") { store_res(std::format("cfire_webui_icon({})", rval)); return; }
        if (mname == "set_tray" && !args.empty()) {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"icon_path", "tooltip"});
            out << std::format("        cfire_webui_set_tray({}, {}, {});\n", rval, emit_sv(slots[0], ""), emit_sv(slots[1], ""));
            finish_void(); return;
        }
        if (mname == "add_tray_item" && args.size() >= 2) {
            out << std::format("        cfire_webui_add_tray_item({}, {}, {});\n", rval, emit_sv(&args[0], ""), emit_sv(&args[1], ""));
            finish_void(); return;
        }
        if (mname == "tray_shown") { store_res(std::format("cfire_webui_tray_shown({})", rval)); return; }
        if (mname == "has_tray") { store_res(std::format("cfire_webui_has_tray({})", rval)); return; }
        if (mname == "tray_tooltip") { store_res(std::format("cfire_webui_tray_tooltip({})", rval)); return; }
        if (mname == "tray_items_count") { store_res(std::format("(({})cfire_webui_tray_items_count({}))", c_type_name(dst_t), rval)); return; }
        if (mname == "set_tray_item_title" && args.size() >= 2) {
            out << std::format("        cfire_webui_set_tray_item_title({}, {}, {});\n", rval, emit_sv(&args[0], ""), emit_sv(&args[1], ""));
            finish_void(); return;
        }
        if (mname == "hide_window") { out << std::format("        cfire_webui_hide_window({});\n", rval); finish_void(); return; }
        if (mname == "show_window") { out << std::format("        cfire_webui_show_window({});\n", rval); finish_void(); return; }
        if (mname == "is_window_hidden") { store_res(std::format("cfire_webui_is_window_hidden({})", rval)); return; }
        if (mname == "set_hide_on_close" && !args.empty()) {
            out << std::format("        cfire_webui_set_hide_on_close({}, ({}));\n", rval, emit_operand(fi, fn, args[0], out, mc.span, false));
            finish_void(); return;
        }
        if (mname == "hide_on_close") { store_res(std::format("cfire_webui_hide_on_close({})", rval)); return; }
        if (mname == "add_menu_item" && args.size() >= 4) {
            out << std::format("        cfire_webui_add_menu_item({}, {}, {}, {}, {});\n",
                rval, emit_sv(&args[0], ""), emit_sv(&args[1], ""), emit_sv(&args[2], ""), emit_sv(&args[3], ""));
            finish_void(); return;
        }
        if (mname == "menu_items_count") { store_res(std::format("(({})cfire_webui_menu_items_count({}))", c_type_name(dst_t), rval)); return; }
        if (mname == "set_state" && args.size() >= 2) {
            out << std::format("        cfire_webui_set_state({}, {}, {});\n", rval, emit_sv(&args[0], ""), emit_sv(&args[1], ""));
            finish_void(); return;
        }
        if (mname == "get_state" && !args.empty()) { store_res(std::format("cfire_webui_get_state({}, {})", rval, emit_sv(&args[0], ""))); return; }
        if (mname == "set_html" && !args.empty()) { out << std::format("        cfire_webui_set_html({}, {});\n", rval, emit_sv(&args[0], "")); finish_void(); return; }
        if (mname == "embed_asset" && args.size() >= 2) {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"path", "content", "mime"});
            out << std::format("        cfire_webui_embed_asset({}, {}, {}, {});\n", rval, emit_sv(slots[0], ""), emit_sv(slots[1], ""), emit_sv(slots[2], ""));
            finish_void(); return;
        }
        if (mname == "serve_dir" && !args.empty()) { out << std::format("        cfire_webui_serve_dir({}, {});\n", rval, emit_sv(&args[0], "")); finish_void(); return; }
        if (mname == "eval" && !args.empty()) { out << std::format("        cfire_webui_eval({}, {});\n", rval, emit_sv(&args[0], "")); finish_void(); return; }
        if (mname == "set_title" && !args.empty()) { out << std::format("        cfire_webui_set_title({}, {});\n", rval, emit_sv(&args[0], "")); finish_void(); return; }
        if (mname == "title") { store_res(std::format("cfire_webui_title({})", rval)); return; }
        if (mname == "set_size" && args.size() >= 2) {
            out << std::format("        cfire_webui_set_size({}, (int32_t)({}), (int32_t)({}));\n",
                rval, emit_operand(fi, fn, args[0], out, mc.span, false), emit_operand(fi, fn, args[1], out, mc.span, false));
            finish_void(); return;
        }
        if (mname == "set_min_size" && args.size() >= 2) {
            out << std::format("        cfire_webui_set_min_size({}, (int32_t)({}), (int32_t)({}));\n",
                rval, emit_operand(fi, fn, args[0], out, mc.span, false), emit_operand(fi, fn, args[1], out, mc.span, false));
            finish_void(); return;
        }
        if (mname == "set_max_size" && args.size() >= 2) {
            out << std::format("        cfire_webui_set_max_size({}, (int32_t)({}), (int32_t)({}));\n",
                rval, emit_operand(fi, fn, args[0], out, mc.span, false), emit_operand(fi, fn, args[1], out, mc.span, false));
            finish_void(); return;
        }
        if ((mname == "set_frameless" || mname == "set_transparent" || mname == "set_dark_mode" ||
             mname == "set_always_on_top" || mname == "set_devtools" || mname == "set_context_menu" ||
             mname == "set_browser_keys" || mname == "set_autofill" || mname == "set_fullscreen") && !args.empty()) {
            out << std::format("        cfire_webui_{}({}, ({}));\n", mname, rval, emit_operand(fi, fn, args[0], out, mc.span, false));
            finish_void(); return;
        }
        if (mname == "devtools_enabled" || mname == "context_menu_enabled" ||
            mname == "browser_keys_enabled" || mname == "autofill_enabled" || mname == "is_fullscreen") {
            store_res(std::format("cfire_webui_{}({})", mname, rval)); return;
        }
        if (mname == "fullscreen" || mname == "minimize" || mname == "maximize" ||
            mname == "center" || mname == "run" || mname == "quit" || mname == "close") {
            out << std::format("        cfire_webui_{}({});\n", mname, rval);
            finish_void(); return;
        }
        if (mname == "open_file_dialog") {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"title"});
            store_res(std::format("cfire_webui_open_file_dialog({}, {})", rval, emit_sv(slots[0], "Open File")));
            return;
        }
        if (mname == "save_file_dialog") {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"title", "default_name"});
            store_res(std::format("cfire_webui_save_file_dialog({}, {}, {})", rval, emit_sv(slots[0], "Save File"), emit_sv(slots[1], "")));
            return;
        }
        if (mname == "allow_navigation_origin" && !args.empty()) {
            out << std::format("        cfire_webui_allow_navigation_origin({}, {});\n", rval, emit_sv(&args[0], ""));
            finish_void(); return;
        }
        if (mname == "initial_url") {
            std::string ov = fresh_tmp("_wiu");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), ov);
            out << std::format("        if (cfire_webui_initial_url({}, &{}.value)) {{ {}.has_val = 1; }}\n", rval, ov, ov);
            store_res(ov); return;
        }
        if (mname == "call_rpc" && !args.empty()) {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"method", "params_json"});
            std::string rv = fresh_tmp("_wcr");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            out << std::format("        if (cfire_webui_call_rpc({}, {}, {}, &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                rval, emit_sv(slots[0], ""), emit_sv(slots[1], "{}"), rv, rv, rv);
            store_res(rv); return;
        }
        if (mname == "dispatch_event" && !args.empty()) {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"event", "data_json"});
            out << std::format("        cfire_webui_dispatch_event({}, {}, {});\n",
                rval, emit_sv(slots[0], ""), emit_sv(slots[1], "{}"));
            finish_void(); return;
        }
        if (mname == "handle_ipc" && !args.empty()) {
            out << std::format("        cfire_webui_handle_ipc({}, {});\n", rval, emit_sv(&args[0], "{}"));
            finish_void(); return;
        }
        if ((mname == "resolve_asset_mime" || mname == "resolve_asset_content") && !args.empty()) {
            store_res(std::format("cfire_webui_{}({}, {})", mname, rval, emit_sv(&args[0], "")));
            return;
        }
        if (mname == "emitted_events_count") {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"event"});
            store_res(std::format("(({})cfire_webui_emitted_events_count({}, {}))", c_type_name(dst_t), rval, emit_sv(slots[0], "")));
            return;
        }
        if (mname == "last_emitted_payload" && !args.empty()) {
            store_res(std::format("cfire_webui_last_emitted_payload({}, {})", rval, emit_sv(&args[0], "")));
            return;
        }
        if (mname == "last_emitted_topic") {
            store_res(std::format("cfire_webui_last_emitted_topic({})", rval));
            return;
        }
        if (mname == "run_webview_test") {
            auto slots = resolve_labeled_args(args, mc.arg_labels, {"timeout_ms"});
            std::string rv = fresh_tmp("_wwt");
            std::string tm_s = slots[0] ? emit_operand(fi, fn, *slots[0], out, mc.span, false) : "3000";
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            out << std::format("        if (cfire_webui_run_webview_test({}, (int32_t)({}), &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                rval, tm_s, rv, rv, rv);
            store_res(rv); return;
        }
        if (mname == "native_window_handle" || mname == "native_webview_handle" ||
            mname == "native_controller_handle" || mname == "native_view_controller_handle") {
            store_res(std::format("(({})cfire_webui_{}({}))", c_type_name(dst_t), mname, rval));
            return;
        }
        finish_void();
    }

    [[nodiscard]] auto resolve_ai_field_type(frontend::TypeId st, std::string_view fnm) const -> frontend::TypeId {
        auto& mut_tt = const_cast<frontend::TypeTable&>(tt_);
        auto find_ai_elem = [&](std::string_view leaf) -> frontend::TypeId {
            for (frontend::TypeId tid : ordered_types_) {
                std::string_view lf;
                if (canonical_ai(tt_, tid, mir_.cf_types, lf) && lf == leaf) return tid;
            }
            for (const auto& fn : mir_.functions) {
                if (fn.is_generic_template) continue;
                for (const auto& loc : fn.locals) {
                    const auto& d = tt_.get(loc.type);
                    frontend::TypeId cand = (d.kind == frontend::TypeKind::Slice) ? d.elem_type : loc.type;
                    std::string_view lf;
                    if (cand.is_valid() && canonical_ai(tt_, cand, mir_.cf_types, lf) && lf == leaf) return cand;
                }
            }
            frontend::TypeId t = tt_.from_name(std::format("ai.{}", leaf));
            return t.is_valid() ? t : frontend::TypeId::Byte();
        };
        if (is_ai_attachment_type(tt_, st, mir_.cf_types)) {
            if (fnm == "data") return mut_tt.make_slice(frontend::TypeId::Byte());
            return frontend::TypeId::Str();
        }
        if (is_ai_tool_call_type(tt_, st, mir_.cf_types) || is_ai_tool_type(tt_, st, mir_.cf_types) ||
            is_ai_zip_entry_type(tt_, st, mir_.cf_types)) {
            return frontend::TypeId::Str();
        }
        if (is_ai_doc_section_type(tt_, st, mir_.cf_types)) {
            return (fnm == "index") ? frontend::TypeId::Int32() : frontend::TypeId::Str();
        }
        if (is_ai_document_type(tt_, st, mir_.cf_types)) {
            if (fnm == "sections") {
                return mut_tt.make_slice(find_ai_elem("DocumentSection"));
            }
            return frontend::TypeId::Str();
        }
        if (is_ai_chat_response_type(tt_, st, mir_.cf_types)) {
            if (fnm == "input_tokens" || fnm == "output_tokens") return frontend::TypeId::Int64();
            if (fnm == "tool_calls") {
                return mut_tt.make_slice(find_ai_elem("ToolCall"));
            }
            return frontend::TypeId::Str();
        }
        if (is_ai_message_type(tt_, st, mir_.cf_types)) {
            if (fnm == "is_error") return frontend::TypeId::Bool();
            if (fnm == "attachments") {
                return mut_tt.make_slice(find_ai_elem("Attachment"));
            }
            if (fnm == "tool_calls") {
                return mut_tt.make_slice(find_ai_elem("ToolCall"));
            }
            return frontend::TypeId::Str();
        }
        return frontend::TypeId::Unknown();
    }

    void emit_ai_make_struct(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirStmtAssign& asg,
        const ir::MirRvMakeStruct& ms,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string sc = c_type_name(dst_t);
        std::unordered_map<std::string, std::string> given;
        for (const auto& [fnm, fv] : ms.fields) {
            frontend::TypeId st = operand_mir_type(fn, lmap, fv);
            std::string v = emit_operand(fi, fn, fv, out, asg.span);
            frontend::TypeId ft = resolve_ai_field_type(dst_t, fnm);
            if (ft.is_valid() && !ft.is_unknown()) {
                v = coerce_operand_to_type(fv, v, st, ft);
            }
            given[fnm] = std::move(v);
        }
        auto str_or = [&](const char* nm, const char* def) -> std::string {
            auto it = given.find(nm);
            if (it != given.end()) return it->second;
            std::size_t dl = std::strlen(def);
            return std::format("cfire_c11_str_lit({}, {}u)", c_escape_string(def), dl);
        };
        auto val_or = [&](const char* nm, std::string def) -> std::string {
            auto it = given.find(nm);
            return (it != given.end()) ? it->second : def;
        };
        std::string lit;
        if (is_ai_attachment_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .filename = {}, .mime_type = {}, .extracted_text = {}, .data = {} }})",
                sc, str_or("filename", ""), str_or("mime_type", ""), str_or("extracted_text", ""),
                val_or("data", "((cfire_owned_vec){ NULL, 0u, 0u })"));
        } else if (is_ai_tool_call_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .id = {}, .name = {}, .arguments_json = {} }})",
                sc, str_or("id", ""), str_or("name", ""), str_or("arguments_json", ""));
        } else if (is_ai_message_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .role = {}, .content = {}, .attachments = {}, .tool_calls = {}, .tool_call_id = {}, .tool_name = {}, .is_error = {} }})",
                sc, str_or("role", "user"), str_or("content", ""),
                val_or("attachments", "((cfire_owned_vec){ NULL, 0u, 0u })"),
                val_or("tool_calls", "((cfire_owned_vec){ NULL, 0u, 0u })"),
                str_or("tool_call_id", ""), str_or("tool_name", ""),
                val_or("is_error", "false"));
        } else if (is_ai_tool_type(tt_, dst_t, mir_.cf_types)) {
            const char* def_sch = R"({"type":"object","properties":{},"additionalProperties":false})";
            lit = std::format(
                "(({}){{ .name = {}, .description = {}, .schema_json = {}, .parameters_schema = {} }})",
                sc, str_or("name", ""), str_or("description", ""),
                str_or("schema_json", def_sch), str_or("parameters_schema", ""));
        } else if (is_ai_chat_response_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .text = {}, .model = {}, .tool_calls = {}, .input_tokens = (int64_t)({}), .output_tokens = (int64_t)({}) }})",
                sc, str_or("text", ""), str_or("model", ""),
                val_or("tool_calls", "((cfire_owned_vec){ NULL, 0u, 0u })"),
                val_or("input_tokens", "0LL"), val_or("output_tokens", "0LL"));
        } else if (is_ai_doc_section_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .index = (int32_t)({}), .title = {}, .text = {} }})",
                sc, val_or("index", "1"), str_or("title", ""), str_or("text", ""));
        } else if (is_ai_document_type(tt_, dst_t, mir_.cf_types)) {
            lit = std::format(
                "(({}){{ .path = {}, .mime_type = {}, .format = {}, .text = {}, .sections = {} }})",
                sc, str_or("path", ""), str_or("mime_type", ""), str_or("format", ""),
                str_or("text", ""), val_or("sections", "((cfire_owned_vec){ NULL, 0u, 0u })"));
        } else {
            lit = std::format("(cfire_ai_zip_entry_val){{ .name = {}, .content = {} }}",
                str_or("name", ""), str_or("content", ""));
        }
        out << emit_assign_to_place(fi, fn, asg.place, dst_t, lit, out, asg.span);
    }

    [[nodiscard]] auto emit_ai_agent_make_expr(
        std::size_t fi,
        const ir::MirFn& fn,
        const std::vector<ir::MirOperand>& args,
        const std::vector<std::string>& labels,
        const ir::IrSpan& span,
        std::ostringstream& out
    ) -> std::string {
        const auto& lmap = fn_locals_[fi];
        auto slots = resolve_labeled_args(args, labels, {"client", "model", "system_prompt"});
        std::string cl_s = slots[0] ? emit_operand(fi, fn, *slots[0], out, span, false) : "NULL";
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) {
                std::size_t dl = std::strlen(def);
                return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), dl);
            }
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, span, false), ot);
        };
        return std::format("cfire_ai_agent_new({}, {}, {})",
            cl_s, emit_sv(slots[1], ""), emit_sv(slots[2], ""));
    }

    [[nodiscard]] auto emit_ai_mcp_make_expr(
        std::size_t fi,
        const ir::MirFn& fn,
        const std::vector<ir::MirOperand>& args,
        const std::vector<std::string>& labels,
        const ir::IrSpan& span,
        std::ostringstream& out
    ) -> std::string {
        const auto& lmap = fn_locals_[fi];
        auto slots = resolve_labeled_args(args, labels, {"name", "version"});
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) {
                std::size_t dl = std::strlen(def);
                return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), dl);
            }
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, span, false), ot);
        };
        return std::format("cfire_ai_mcp_new({}, {})",
            emit_sv(slots[0], "cfire-mcp"), emit_sv(slots[1], "1.0.0"));
    }

    [[nodiscard]] auto ensure_ai_mock_tramp(frontend::TypeId ret_t) -> std::string {
        std::uint32_t ridx = ret_t.is_valid() ? ret_t.index : 0u;
        std::string key = std::format("mock:{}", ridx);
        std::string fn_nm = std::format("cfire_ai_tramp_mock_{}", ridx);
        if (!ai_tramp_emitted_.insert(key).second) return fn_nm;

        std::string ret_c = (!ret_t.is_valid() || ret_t.is_unknown() || ret_t.is_void())
            ? "cfire_ai_chat_response_val" : c_type_name(ret_t);
        std::ostringstream tb;
        tb << std::format(
            "static bool {}(void* ctx, cfire_owned_vec messages, cfire_owned_vec tools, cfire_ai_chat_response_val* out_resp, cfire_error* out_err) {{\n"
            "    const cfire_closure_void* _cl = (const cfire_closure_void*)ctx;\n"
            "    cfire_owned_vec _mv = {{ NULL, 0u, 0u }};\n"
            "    if (messages.len > 0u && messages.ptr) {{\n"
            "        _mv = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val), messages.len, messages.len);\n"
            "        const cfire_ai_message_val* _ms = (const cfire_ai_message_val*)messages.ptr;\n"
            "        cfire_ai_message_val* _md = (cfire_ai_message_val*)_mv.ptr;\n"
            "        for (size_t _i = 0u; _i < messages.len; ++_i) _md[_i] = cfire_ai_message_val_clone(_ms[_i]);\n"
            "    }}\n"
            "    cfire_owned_vec _tv = {{ NULL, 0u, 0u }};\n"
            "    if (tools.len > 0u && tools.ptr) {{\n"
            "        _tv = cfire_c11_vec_alloc_exact(sizeof(cfire_ai_tool_val), _Alignof(cfire_ai_tool_val), tools.len, tools.len);\n"
            "        const cfire_ai_tool_val* _ts = (const cfire_ai_tool_val*)tools.ptr;\n"
            "        cfire_ai_tool_val* _td = (cfire_ai_tool_val*)_tv.ptr;\n"
            "        for (size_t _i = 0u; _i < tools.len; ++_i) _td[_i] = cfire_ai_tool_val_clone(_ts[_i]);\n"
            "    }}\n"
            "    {} _r = (({} (*)(void*, cfire_owned_vec, cfire_owned_vec))_cl->fn)(_cl->ctx, _mv, _tv);\n",
            fn_nm, ret_c, ret_c);
        tb << "    if (_mv.ptr) { cfire_ai_message_val* _md = (cfire_ai_message_val*)_mv.ptr; for (size_t _i = 0u; _i < _mv.len; ++_i) cfire_ai_message_val_free(&_md[_i]); cfire_c11_vec_free_elems(&_mv, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val)); }\n"
              "    if (_tv.ptr) { cfire_ai_tool_val* _td = (cfire_ai_tool_val*)_tv.ptr; for (size_t _i = 0u; _i < _tv.len; ++_i) cfire_ai_tool_val_free(&_td[_i]); cfire_c11_vec_free_elems(&_tv, sizeof(cfire_ai_tool_val), _Alignof(cfire_ai_tool_val)); }\n";
        if (ret_t.is_valid() && tt_.get(ret_t).kind == frontend::TypeKind::Fallible) {
            tb << "    if (!_r.is_ok) { *out_err = _r.data.err; return false; }\n"
                  "    *out_resp = _r.data.ok;\n    return true;\n";
        } else {
            tb << "    *out_resp = _r;\n    return true;\n";
        }
        tb << "}\n\n";
        deferred_helpers_ << tb.str();
        return fn_nm;
    }

    [[nodiscard]] auto ensure_ai_stream_tramp(frontend::TypeId param_t) -> std::string {
        const bool is_borrow = param_t.is_valid() && tt_.get(param_t).kind == frontend::TypeKind::Borrow;
        std::string key = is_borrow ? "stream:borrow" : "stream:owned";
        std::string fn_nm = is_borrow ? "cfire_ai_tramp_stream_view" : "cfire_ai_tramp_stream_owned";
        if (!ai_tramp_emitted_.insert(key).second) return fn_nm;

        std::ostringstream tb;
        tb << std::format("static void {}(cfire_str_view delta, void* ud) {{\n", fn_nm);
        tb << "    const cfire_closure_void* _cl = (const cfire_closure_void*)ud;\n";
        if (is_borrow) {
            tb << "    ((void (*)(void*, cfire_str_view))_cl->fn)(_cl->ctx, delta);\n";
        } else {
            tb << "    cfire_owned_str _ds = cfire_owned_str_copy(delta.ptr ? delta.ptr : \"\", delta.len);\n";
            tb << "    ((void (*)(void*, cfire_owned_str))_cl->fn)(_cl->ctx, _ds);\n";
            tb << "    cfire_owned_str_free(&_ds);\n";
        }
        tb << "}\n\n";
        deferred_helpers_ << tb.str();
        return fn_nm;
    }

    [[nodiscard]] auto ensure_ai_tool_tramp(
        frontend::TypeId args_t,
        frontend::TypeId ret_t,
        bool has_arg
    ) -> std::string {
        std::uint32_t aidx = (has_arg && args_t.is_valid()) ? args_t.index : 0u;
        std::uint32_t ridx = ret_t.is_valid() ? ret_t.index : 0u;
        std::string key = std::format("tool:{}:{}:{}", has_arg ? 1 : 0, aidx, ridx);
        std::string fn_nm = std::format("cfire_ai_tramp_tool_{}_{}_{}", has_arg ? 1 : 0, aidx, ridx);
        if (!ai_tramp_emitted_.insert(key).second) return fn_nm;

        std::string ret_c = (!ret_t.is_valid() || ret_t.is_unknown() || ret_t.is_void()) ? "void" : c_type_name(ret_t);
        std::ostringstream tb;
        tb << std::format(
            "static cfire_status_t {}(void* ctx, cfire_str_view tool_name, cfire_str_view args_json, cfire_owned_str* out_text, cfire_error* out_err) {{\n"
            "    (void)tool_name;\n"
            "    const cfire_closure_void* _cl = (const cfire_closure_void*)ctx;\n",
            fn_nm);
        std::string call_expr;
        std::string cleanup_arg;
        if (!has_arg) {
            tb << "    (void)args_json;\n";
            call_expr = std::format("(({} (*)(void*))_cl->fn)(_cl->ctx)", ret_c);
        } else {
            std::string ac = c_type_name(args_t);
            std::string pfn = ensure_json_parse_helper(args_t);
            std::string d_arg = type_needs_drop(args_t) ? ensure_type_helpers(args_t) : std::string{};
            tb << "    cfire_str_view _aj = (args_json.ptr && args_json.len > 0u) ? args_json : (cfire_str_view){ \"{}\", 2u };\n";
            tb << "    cfire_json_value _jv = { NULL };\n";
            tb << "    if (cfire_json_parse_dynamic(_aj, &_jv, out_err) != CFIRE_OK) return CFIRE_AI_ERR;\n";
            tb << std::format("    {} _arg = {{0}};\n", ac);
            tb << std::format("    if ({}(_jv, (cfire_str_view){{ NULL, 0u }}, &_arg, out_err) != CFIRE_OK) {{\n", pfn);
            tb << "        cfire_json_release(&_jv);\n";
            if (!d_arg.empty()) tb << std::format("        {}(&_arg);\n", d_arg);
            tb << "        return CFIRE_AI_ERR;\n    }\n";
            tb << "    cfire_json_release(&_jv);\n";
            call_expr = std::format("(({} (*)(void*, {}))_cl->fn)(_cl->ctx, _arg)", ret_c, ac);
            if (!d_arg.empty()) cleanup_arg = std::format("    {}(&_arg);\n", d_arg);
        }

        auto emit_serialize_ok = [&](const std::string& val_expr, frontend::TypeId vt, bool free_after) {
            const auto& vtd = tt_.get(vt);
            if (!vt.is_valid() || vt.is_unknown() || vt.is_void()) {
                tb << "    if (out_text) *out_text = cfire_c11_str_lit(\"ok\", 2u);\n";
            } else if (vt == frontend::TypeId::Str()) {
                tb << std::format("    if (out_text) *out_text = cfire_c11_str_copy_if_owned({});\n", val_expr);
            } else if (vtd.kind == frontend::TypeKind::Borrow && vtd.elem_type == frontend::TypeId::Str()) {
                tb << std::format("    if (out_text) *out_text = cfire_owned_str_copy(({}).ptr ? ({}).ptr : \"\", ({}).len);\n",
                    val_expr, val_expr, val_expr);
            } else {
                std::string sfn = ensure_json_stringify_helper(vt);
                tb << "    cfire_c11_fmt_buf _jb = cfire_c11_fmt_buf_init();\n";
                tb << std::format("    {}(&_jb, {});\n", sfn, val_expr);
                tb << "    if (out_text) *out_text = cfire_c11_fmt_buf_finish(&_jb);\n";
                tb << "    else { cfire_owned_str _tmp = cfire_c11_fmt_buf_finish(&_jb); cfire_owned_str_free(&_tmp); }\n";
            }
            if (free_after && type_needs_drop(vt)) {
                tb << std::format("    {}(&{});\n", ensure_type_helpers(vt), val_expr);
            }
            tb << "    return CFIRE_OK;\n";
        };

        if (!ret_t.is_valid() || ret_t.is_unknown() || ret_t.is_void()) {
            tb << "    " << call_expr << ";\n";
            tb << cleanup_arg;
            tb << "    if (out_text) *out_text = cfire_c11_str_lit(\"ok\", 2u);\n    return CFIRE_OK;\n";
        } else {
            tb << std::format("    {} _rval = {};\n", ret_c, call_expr);
            tb << cleanup_arg;
            if (tt_.get(ret_t).kind == frontend::TypeKind::Fallible) {
                tb << "    if (!_rval.is_ok) { if (out_err) *out_err = _rval.data.err; else cfire_error_free(&_rval.data.err); return CFIRE_AI_ERR; }\n";
                frontend::TypeId ok_t = tt_.unwrap_fallible(ret_t);
                emit_serialize_ok("_rval.data.ok", ok_t, ok_t.is_valid() && !ok_t.is_void());
            } else {
                emit_serialize_ok("_rval", ret_t, true);
            }
        }
        tb << "}\n\n";
        deferred_helpers_ << tb.str();
        return fn_nm;
    }

    [[nodiscard]] auto ensure_ai_generate_struct_helper(frontend::TypeId out_t, bool from_file) -> std::string {
        std::uint32_t oidx = out_t.is_valid() ? out_t.index : 0u;
        std::string key = std::format("genstruct:{}:{}", from_file ? 1 : 0, oidx);
        std::string fn_nm = std::format("cfire_ai_genstruct_{}_{}", from_file ? "file" : "text", oidx);
        if (!ai_tramp_emitted_.insert(key).second) return fn_nm;

        std::unordered_set<std::uint32_t> vis;
        std::string schema = build_json_schema_string(out_t, vis);
        std::string out_c = c_type_name(out_t);
        std::string pfn = ensure_json_parse_helper(out_t);
        std::string d_out = type_needs_drop(out_t) ? ensure_type_helpers(out_t) : std::string{};
        frontend::TypeId fall_t = const_cast<frontend::TypeTable&>(tt_).make_fallible(out_t);
        std::string fall_c = c_type_name(fall_t);

        std::ostringstream hb;
        hb << std::format(
            "static {} {}(cfire_ai_client_t client, cfire_str_view model, cfire_str_view prompt, {}cfire_str_view sys_prompt, int32_t max_retries) {{\n"
            "    {} _ret = {{0}};\n"
            "    cfire_owned_vec _msgs = {{ NULL, 0u, 0u }};\n",
            fall_c, fn_nm, from_file ? "cfire_str_view file_path, " : "", fall_c);
        if (from_file) {
            hb << "    cfire_ai_attachment _raw_att = {0};\n"
                  "    cfire_error _att_e = {0};\n"
                  "    if (cfire_ai_load_attachment(file_path, &_raw_att, &_att_e) != CFIRE_OK) {\n"
                  "        cfire_ai_attachment_free(&_raw_att);\n"
                  "        _ret.is_ok = 0; _ret.data.err = _att_e;\n"
                  "        return _ret;\n"
                  "    }\n"
                  "    cfire_ai_message_val _m0 = cfire_ai_user_val(prompt);\n"
                  "    cfire_ai_attachment_val _av = cfire_ai_unpack_att(_raw_att);\n"
                  "    cfire_c11_vec_push(&_m0.attachments, &_av, sizeof(cfire_ai_attachment_val), _Alignof(cfire_ai_attachment_val));\n"
                  "    cfire_c11_vec_push(&_msgs, &_m0, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n";
        } else {
            hb << "    cfire_ai_message_val _m0 = cfire_ai_user_val(prompt);\n"
                  "    cfire_c11_vec_push(&_msgs, &_m0, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n";
        }
        hb << std::format("    cfire_str_view _schema = (cfire_str_view){{ {}, {}u }};\n", c_escape_string(schema), schema.size());
        hb << "    int32_t _lim = max_retries > 0 ? max_retries : 0;\n"
              "    for (int32_t _att = 0; _att <= _lim; ++_att) {\n"
              "        cfire_ai_chat_response_val _cr = {0};\n"
              "        cfire_error _ce = {0};\n"
              "        if (!cfire_ai_client_chat_val(client, model, _msgs, (cfire_owned_vec){ NULL, 0u, 0u }, sys_prompt, _schema, &_cr, &_ce)) {\n"
              "            _ret.is_ok = 0; _ret.data.err = _ce;\n"
              "            break;\n"
              "        }\n"
              "        cfire_owned_str _clean = cfire_ai_strip_code_fence(cfire_c11_str_view_of(_cr.text));\n"
              "        if (_clean.len == 0u && _cr.tool_calls.len > 0u && _cr.tool_calls.ptr) {\n"
              "            cfire_owned_str_free(&_clean);\n"
              "            _clean = cfire_c11_str_copy_if_owned(((const cfire_ai_tool_call_val*)_cr.tool_calls.ptr)[0].arguments_json);\n"
              "        }\n"
              "        cfire_json_value _jv = { NULL };\n"
              "        cfire_error _pe = {0};\n"
              "        if (cfire_json_parse_dynamic(cfire_c11_str_view_of(_clean), &_jv, &_pe) == CFIRE_OK) {\n"
              + std::format("            {} _val = {{0}};\n", out_c)
              + std::format("            if ({}(_jv, (cfire_str_view){{ NULL, 0u }}, &_val, &_pe) == CFIRE_OK) {{\n", pfn) +
              "                cfire_json_release(&_jv);\n"
              "                cfire_owned_str_free(&_clean);\n"
              "                cfire_ai_chat_response_val_free(&_cr);\n"
              "                _ret.is_ok = 1;\n"
              "                _ret.data.ok = _val;\n"
              "                break;\n"
              "            }\n"
              + (!d_out.empty() ? std::format("            {}(&_val);\n", d_out) : std::string{}) +
              "            cfire_json_release(&_jv);\n"
              "        }\n"
              "        if (_att < _lim) {\n"
              "            cfire_str_view _amsg_sv = _cr.text.len > 0u ? cfire_c11_str_view_of(_cr.text) : cfire_c11_str_view_of(_clean);\n"
              "            cfire_ai_message_val _am = cfire_ai_assistant_val(_amsg_sv);\n"
              "            cfire_c11_vec_push(&_msgs, &_am, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n"
              "            cfire_c11_fmt_buf _fb = cfire_c11_fmt_buf_init();\n"
              "            cfire_c11_fmt_buf_append_bytes(&_fb, \"Validation failed: \", 19u);\n"
              "            cfire_str_view _pmsg = cfire_c11_str_view_of(_pe.message);\n"
              "            cfire_c11_fmt_buf_append_bytes(&_fb, _pmsg.ptr, _pmsg.len);\n"
              "            cfire_c11_fmt_buf_append_bytes(&_fb, \". Please respond with valid JSON matching the required schema.\", 60u);\n"
              "            cfire_owned_str _um = cfire_c11_fmt_buf_finish(&_fb);\n"
              "            cfire_ai_message_val _umv = cfire_ai_user_val(cfire_c11_str_view_of(_um));\n"
              "            cfire_c11_vec_push(&_msgs, &_umv, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n"
              "            cfire_owned_str_free(&_um);\n"
              "            cfire_error_free(&_pe);\n"
              "            cfire_owned_str_free(&_clean);\n"
              "            cfire_ai_chat_response_val_free(&_cr);\n"
              "            continue;\n"
              "        }\n"
              "        cfire_owned_str_free(&_clean);\n"
              "        cfire_ai_chat_response_val_free(&_cr);\n"
              "        _ret.is_ok = 0; _ret.data.err = _pe;\n"
              "        break;\n"
              "    }\n"
              "    if (_msgs.ptr) {\n"
              "        cfire_ai_message_val* _ms = (cfire_ai_message_val*)_msgs.ptr;\n"
              "        for (size_t _i = 0u; _i < _msgs.len; ++_i) cfire_ai_message_val_free(&_ms[_i]);\n"
              "        cfire_c11_vec_free_elems(&_msgs, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n"
              "    }\n"
              "    return _ret;\n"
              "}\n\n";
        deferred_helpers_ << hb.str();
        return fn_nm;
    }

    [[nodiscard]] auto ensure_ai_agent_run_struct_helper(
        frontend::TypeId out_t,
        bool has_validator,
        frontend::TypeId val_ret_t
    ) -> std::string {
        std::uint32_t oidx = out_t.is_valid() ? out_t.index : 0u;
        std::uint32_t vridx = (has_validator && val_ret_t.is_valid()) ? val_ret_t.index : 0u;
        std::string key = std::format("agentrunstruct:{}:{}:{}", has_validator ? 1 : 0, oidx, vridx);
        std::string fn_nm = std::format("cfire_ai_agent_runstruct_{}_{}_{}", has_validator ? 1 : 0, oidx, vridx);
        if (!ai_tramp_emitted_.insert(key).second) return fn_nm;

        std::unordered_set<std::uint32_t> vis;
        std::string schema = build_json_schema_string(out_t, vis);
        std::string out_c = c_type_name(out_t);
        std::string pfn = ensure_json_parse_helper(out_t);
        std::string d_out = type_needs_drop(out_t) ? ensure_type_helpers(out_t) : std::string{};
        frontend::TypeId fall_t = const_cast<frontend::TypeTable&>(tt_).make_fallible(out_t);
        std::string fall_c = c_type_name(fall_t);

        std::ostringstream hb;
        hb << std::format(
            "static {} {}(cfire_ai_agent_t agent, cfire_str_view prompt{}) {{\n"
            "    {} _ret = {{0}};\n"
            "    cfire_c11_fmt_buf _pb = cfire_c11_fmt_buf_init();\n"
            "    cfire_c11_fmt_buf_append_bytes(&_pb, prompt.ptr, prompt.len);\n"
            "    cfire_c11_fmt_buf_append_bytes(&_pb, \"\\n\\nRespond ONLY with a valid JSON object matching this JSON Schema:\\n\", 64u);\n",
            fall_c, fn_nm, has_validator ? ", cfire_closure_void validator" : "", fall_c);
        hb << std::format("    cfire_c11_fmt_buf_append_bytes(&_pb, {}, {}u);\n", c_escape_string(schema), schema.size());
        hb << "    cfire_owned_str _fp = cfire_c11_fmt_buf_finish(&_pb);\n"
              "    cfire_owned_vec _msgs = { NULL, 0u, 0u };\n"
              "    cfire_ai_message_val _m0 = cfire_ai_user_val(cfire_c11_str_view_of(_fp));\n"
              "    cfire_owned_str_free(&_fp);\n"
              "    cfire_c11_vec_push(&_msgs, &_m0, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n"
              "    cfire_ai_chat_response_val _cr = {0};\n"
              "    cfire_error _ce = {0};\n"
              "    bool _ok = cfire_ai_agent_run_messages_val(agent, _msgs, &_cr, &_ce);\n"
              "    if (_msgs.ptr) { cfire_ai_message_val* _ms = (cfire_ai_message_val*)_msgs.ptr; for (size_t _i = 0u; _i < _msgs.len; ++_i) cfire_ai_message_val_free(&_ms[_i]); cfire_c11_vec_free_elems(&_msgs, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val)); }\n"
              "    if (!_ok) {\n";
        if (has_validator) hb << "        if (validator.drop && validator.ctx) validator.drop(validator.ctx);\n";
        hb << "        _ret.is_ok = 0; _ret.data.err = _ce; return _ret;\n    }\n"
              "    int32_t _mr = agent ? agent->max_retries : 2;\n"
              "    for (int32_t _att = 0; _att <= _mr; ++_att) {\n"
              "        cfire_owned_str _clean = cfire_ai_strip_code_fence(cfire_c11_str_view_of(_cr.text));\n"
              "        cfire_json_value _jv = { NULL };\n"
              "        cfire_error _pe = {0};\n"
              "        bool _parsed_ok = false;\n"
              + std::format("        {} _val = {{0}};\n", out_c) +
              "        if (cfire_json_parse_dynamic(cfire_c11_str_view_of(_clean), &_jv, &_pe) == CFIRE_OK) {\n"
              + std::format("            if ({}(_jv, (cfire_str_view){{ NULL, 0u }}, &_val, &_pe) == CFIRE_OK) _parsed_ok = true;\n", pfn) +
              "            cfire_json_release(&_jv);\n"
              "        }\n"
              "        cfire_owned_str_free(&_clean);\n"
              "        if (!_parsed_ok) {\n"
              + (!d_out.empty() ? std::format("            {}(&_val);\n", d_out) : std::string{}) +
              "            if (_att == _mr) {\n"
              "                cfire_ai_chat_response_val_free(&_cr);\n";
        if (has_validator) hb << "                if (validator.drop && validator.ctx) validator.drop(validator.ctx);\n";
        hb << "                _ret.is_ok = 0; _ret.data.err = _pe; return _ret;\n"
              "            }\n"
              "            cfire_c11_fmt_buf _rb = cfire_c11_fmt_buf_init();\n"
              "            cfire_c11_fmt_buf_append_bytes(&_rb, \"Output validation failed: \", 26u);\n"
              "            cfire_str_view _pm = cfire_c11_str_view_of(_pe.message);\n"
              "            cfire_c11_fmt_buf_append_bytes(&_rb, _pm.ptr, _pm.len);\n"
              "            cfire_c11_fmt_buf_append_bytes(&_rb, \". Respond ONLY with valid JSON matching the schema.\", 51u);\n"
              "            cfire_owned_str _rm = cfire_c11_fmt_buf_finish(&_rb);\n"
              "            cfire_error_free(&_pe);\n"
              "            cfire_ai_chat_response_val_free(&_cr);\n"
              "            cfire_owned_vec _rmsgs = { NULL, 0u, 0u };\n"
              "            cfire_ai_message_val _rmv = cfire_ai_user_val(cfire_c11_str_view_of(_rm));\n"
              "            cfire_owned_str_free(&_rm);\n"
              "            cfire_c11_vec_push(&_rmsgs, &_rmv, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n"
              "            bool _nok = cfire_ai_agent_run_messages_val(agent, _rmsgs, &_cr, &_ce);\n"
              "            if (_rmsgs.ptr) { cfire_ai_message_val* _ms = (cfire_ai_message_val*)_rmsgs.ptr; for (size_t _i = 0u; _i < _rmsgs.len; ++_i) cfire_ai_message_val_free(&_ms[_i]); cfire_c11_vec_free_elems(&_rmsgs, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val)); }\n"
              "            if (!_nok) {\n";
        if (has_validator) hb << "                if (validator.drop && validator.ctx) validator.drop(validator.ctx);\n";
        hb << "                _ret.is_ok = 0; _ret.data.err = _ce; return _ret;\n            }\n"
              "            continue;\n"
              "        }\n";
        if (has_validator) {
            std::string vc = (val_ret_t.is_valid() && !val_ret_t.is_void()) ? c_type_name(val_ret_t) : "void";
            if (val_ret_t.is_valid() && tt_.get(val_ret_t).kind == frontend::TypeKind::Fallible) {
                hb << std::format("        {} _vr = (({} (*)(void*, {}))validator.fn)(validator.ctx, _val);\n", vc, vc, out_c);
                hb << "        if (!_vr.is_ok) {\n"
                      + (!d_out.empty() ? std::format("            {}(&_val);\n", d_out) : std::string{}) +
                      "            if (_att == _mr) {\n"
                      "                cfire_ai_chat_response_val_free(&_cr);\n"
                      "                if (validator.drop && validator.ctx) validator.drop(validator.ctx);\n"
                      "                _ret.is_ok = 0; _ret.data.err = _vr.data.err; return _ret;\n"
                      "            }\n"
                      "            cfire_c11_fmt_buf _rb = cfire_c11_fmt_buf_init();\n"
                      "            cfire_c11_fmt_buf_append_bytes(&_rb, \"Output validation failed: \", 26u);\n"
                      "            cfire_str_view _vm = cfire_c11_str_view_of(_vr.data.err.message);\n"
                      "            cfire_c11_fmt_buf_append_bytes(&_rb, _vm.ptr, _vm.len);\n"
                      "            cfire_c11_fmt_buf_append_bytes(&_rb, \". Respond ONLY with valid JSON matching the schema.\", 51u);\n"
                      "            cfire_owned_str _rm = cfire_c11_fmt_buf_finish(&_rb);\n"
                      "            cfire_error_free(&_vr.data.err);\n"
                      "            cfire_ai_chat_response_val_free(&_cr);\n"
                      "            cfire_owned_vec _rmsgs = { NULL, 0u, 0u };\n"
                      "            cfire_ai_message_val _rmv = cfire_ai_user_val(cfire_c11_str_view_of(_rm));\n"
                      "            cfire_owned_str_free(&_rm);\n"
                      "            cfire_c11_vec_push(&_rmsgs, &_rmv, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n"
                      "            bool _nok = cfire_ai_agent_run_messages_val(agent, _rmsgs, &_cr, &_ce);\n"
                      "            if (_rmsgs.ptr) { cfire_ai_message_val* _ms = (cfire_ai_message_val*)_rmsgs.ptr; for (size_t _i = 0u; _i < _rmsgs.len; ++_i) cfire_ai_message_val_free(&_ms[_i]); cfire_c11_vec_free_elems(&_rmsgs, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val)); }\n"
                      "            if (!_nok) {\n"
                      "                if (validator.drop && validator.ctx) validator.drop(validator.ctx);\n"
                      "                _ret.is_ok = 0; _ret.data.err = _ce; return _ret;\n            }\n"
                      "            continue;\n"
                      "        }\n";
            } else {
                hb << std::format("        ((void (*)(void*, {}))validator.fn)(validator.ctx, _val);\n", out_c);
            }
            hb << "        if (validator.drop && validator.ctx) validator.drop(validator.ctx);\n";
        }
        hb << "        cfire_ai_chat_response_val_free(&_cr);\n"
              "        _ret.is_ok = 1; _ret.data.ok = _val; return _ret;\n"
              "    }\n"
              "    cfire_ai_chat_response_val_free(&_cr);\n";
        if (has_validator) hb << "    if (validator.drop && validator.ctx) validator.drop(validator.ctx);\n";
        hb << "    cfire_owned_str _fms = cfire_c11_str_lit(\"ai.Agent: structured output validation failed\", 45u);\n"
              "    _ret.is_ok = 0; _ret.data.err = cfire_error_make(1, cfire_c11_str_view_of(_fms));\n"
              "    return _ret;\n}\n\n";
        deferred_helpers_ << hb.str();
        return fn_nm;
    }

    void emit_ai_direct_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view sym,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        std::string_view lf;
        if (!split_ai_direct_sym(mir_.cf_types, sym, lf)) return;
        const auto& lmap = fn_locals_[fi];
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto finish_void = [&]() { out << "        goto bb" << mc.next_bb << ";\n"; };
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) {
                std::size_t dl = std::strlen(def);
                return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), dl);
            }
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, mc.span, false), ot);
        };
        auto emit_bv = [&](const ir::MirOperand* op) -> std::string {
            if (!op) return "((cfire_bytes_view){ NULL, 0u })";
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            std::string av = emit_operand(fi, fn, *op, out, mc.span, false);
            const auto& otd = tt_.get(ot);
            if (ot == frontend::TypeId::Str() || (otd.kind == frontend::TypeKind::Borrow && otd.elem_type == frontend::TypeId::Str())) {
                std::string sv = fresh_tmp("_bsv");
                out << std::format("        cfire_str_view {} = {};\n", sv, to_str_view_expr(av, ot));
                return std::format("((cfire_bytes_view){{ (const uint8_t*)(({}).ptr), ({}).len }})", sv, sv);
            }
            return std::format("((cfire_bytes_view){{ (const uint8_t*)(({}).ptr), ({}).len }})", av, av);
        };

        if (lf == "local") {
            store_res("cfire_ai_client_new(5, ((cfire_owned_str){ NULL, 0u, 0u }), (cfire_str_view){ \"local://on-device\", 17u }, (cfire_str_view){ \"local\", 5u }, NULL)");
            return;
        }
        if (lf == "apple") {
            store_res("cfire_ai_client_new(7, ((cfire_owned_str){ NULL, 0u, 0u }), (cfire_str_view){ \"apple://foundation-models\", 25u }, (cfire_str_view){ \"apple-foundation-models\", 23u }, NULL)");
            return;
        }
        if (lf == "apple_available") { store_res("(cfire_ai_apple_available() != 0)"); return; }
        if (lf == "apple_prewarm") {
            out << std::format("        cfire_ai_apple_prewarm({});\n", emit_sv(mc.args.empty() ? nullptr : &mc.args[0], ""));
            finish_void(); return;
        }
        if (lf == "openai" || lf == "anthropic" || lf == "gemini") {
            int32_t prov = (lf == "openai") ? 0 : (lf == "anthropic" ? 1 : 2);
            const char* env_k = (lf == "openai") ? "OPENAI_API_KEY" : (lf == "anthropic" ? "ANTHROPIC_API_KEY" : "GEMINI_API_KEY");
            const char* url = (lf == "openai") ? "https://api.openai.com" : (lf == "anthropic" ? "https://api.anthropic.com" : "https://generativelanguage.googleapis.com");
            const char* def_m = (lf == "openai") ? "gpt-4o-mini" : (lf == "anthropic" ? "claude-3-5-sonnet-latest" : "gemini-2.5-flash");
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"api_key", "model"});
            store_res(std::format("cfire_ai_client_new_env_key({}, {}, {}, {}, {})",
                prov, emit_sv(slots[0], ""), c_escape_string(env_k), c_escape_string(url), emit_sv(slots[1], def_m)));
            return;
        }
        if (lf == "ollama") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"host", "model"});
            store_res(std::format("cfire_ai_client_new_trimmed_url(3, ((cfire_str_view){{ \"\", 0u }}), {}, {})",
                emit_sv(slots[0], "http://127.0.0.1:11434"), emit_sv(slots[1], "llama3.2")));
            return;
        }
        if (lf == "openai_compatible") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"base_url", "api_key", "model"});
            store_res(std::format("cfire_ai_client_new_trimmed_url(4, {}, {}, {})",
                emit_sv(slots[1], ""), emit_sv(slots[0], ""), emit_sv(slots[2], "default")));
            return;
        }
        if (lf == "mock" && !mc.args.empty()) {
            ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, mc.args[0]);
            std::string tramp = ensure_ai_mock_tramp(csig.ret);
            std::string clv = emit_operand(fi, fn, mc.args[0], out, mc.span, true);
            std::string mb = fresh_tmp("_amb");
            out << std::format("        cfire_ai_mock_box* {} = cfire_ai_mock_handler_new({}, {});\n", mb, tramp, clv);
            store_res(std::format("cfire_ai_client_new(6, ((cfire_owned_str){{ NULL, 0u, 0u }}), (cfire_str_view){{ \"mock://local\", 12u }}, (cfire_str_view){{ \"mock\", 4u }}, {})", mb));
            return;
        }
        if (lf == "mock_sequence" && !mc.args.empty()) {
            std::string sv = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
            std::string mb = fresh_tmp("_ams");
            out << std::format("        cfire_ai_mock_box* {} = cfire_ai_mock_sequence_new({});\n", mb, sv);
            store_res(std::format("cfire_ai_client_new(6, ((cfire_owned_str){{ NULL, 0u, 0u }}), (cfire_str_view){{ \"mock://local\", 12u }}, (cfire_str_view){{ \"mock\", 4u }}, {})", mb));
            return;
        }
        if (lf == "make_agent") {
            store_res(emit_ai_agent_make_expr(fi, fn, mc.args, mc.arg_labels, mc.span, out)); return;
        }
        if (lf == "make_mcp_server") {
            store_res(emit_ai_mcp_make_expr(fi, fn, mc.args, mc.arg_labels, mc.span, out)); return;
        }
        if (lf == "user") { store_res(std::format("cfire_ai_user_val({})", emit_sv(mc.args.empty() ? nullptr : &mc.args[0], ""))); return; }
        if (lf == "system") { store_res(std::format("cfire_ai_system_val({})", emit_sv(mc.args.empty() ? nullptr : &mc.args[0], ""))); return; }
        if (lf == "assistant") { store_res(std::format("cfire_ai_assistant_val({})", emit_sv(mc.args.empty() ? nullptr : &mc.args[0], ""))); return; }
        if (lf == "assistant_tool_calls" && !mc.args.empty()) {
            std::string calls = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
            store_res(std::format("cfire_ai_assistant_tool_calls_val({}, {})", calls, emit_sv(mc.args.size() > 1 ? &mc.args[1] : nullptr, "")));
            return;
        }
        if (lf == "user_with_attachment" && mc.args.size() >= 2) {
            std::string m = fresh_tmp("_aum");
            std::string av = emit_operand(fi, fn, mc.args[1], out, mc.span, false);
            std::string ac = fresh_tmp("_aua");
            out << std::format("        cfire_ai_message_val {} = cfire_ai_user_val({});\n", m, emit_sv(&mc.args[0], ""));
            out << std::format("        cfire_ai_attachment_val {} = cfire_ai_attachment_val_clone({});\n", ac, av);
            out << std::format("        cfire_c11_vec_push(&{}.attachments, &{}, sizeof(cfire_ai_attachment_val), _Alignof(cfire_ai_attachment_val));\n", m, ac);
            store_res(m); return;
        }
        if (lf == "tool_result") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"tool_call_id", "tool_name", "content", "is_error"});
            std::string ies = slots[3] ? emit_operand(fi, fn, *slots[3], out, mc.span, false) : "false";
            store_res(std::format("cfire_ai_tool_result_val({}, {}, {}, ({}))",
                emit_sv(slots[0], ""), emit_sv(slots[1], ""), emit_sv(slots[2], ""), ies));
            return;
        }
        if (lf == "tool_def") {
            frontend::TypeId t_type = frontend::TypeId::Unknown();
            if (const auto* cd = std::get_if<ir::MirCallDirect>(&mc.callee); cd && !cd->type_args.empty()) {
                t_type = cd->type_args[0];
            }
            std::unordered_set<std::uint32_t> vis;
            std::string sch = build_json_schema_string(t_type, vis);
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"name", "description"});
            std::string tv = fresh_tmp("_atd");
            out << std::format("        cfire_ai_tool_val {} = {{0}};\n", tv);
            out << std::format("        {}.name = cfire_c11_str_materialize_view({});\n", tv, emit_sv(slots[0], ""));
            out << std::format("        {}.description = cfire_c11_str_materialize_view({});\n", tv, emit_sv(slots[1], ""));
            out << std::format("        {}.schema_json = cfire_c11_str_lit({}, {}u);\n", tv, c_escape_string(sch), sch.size());
            out << std::format("        {}.parameters_schema = cfire_c11_str_copy_if_owned({}.schema_json);\n", tv, tv);
            store_res(tv); return;
        }
        if (lf == "detect_mime_type") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"path_or_name", "data"});
            store_res(std::format("cfire_ai_detect_mime_type({}, {})", emit_sv(slots[0], ""), emit_bv(slots[1])));
            return;
        }
        if (lf == "make_attachment") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"filename", "data", "mime_type"});
            std::string raw = fresh_tmp("_ara");
            out << std::format("        cfire_ai_attachment {} = {{0}};\n", raw);
            out << std::format("        cfire_ai_make_attachment({}, {}, {}, &{});\n",
                emit_sv(slots[0], ""), emit_bv(slots[1]), emit_sv(slots[2], ""), raw);
            store_res(std::format("cfire_ai_unpack_att({})", raw)); return;
        }
        if (lf == "load_attachment" && !mc.args.empty()) {
            std::string rv = fresh_tmp("_ala");
            std::string raw = fresh_tmp("_aral");
            out << std::format("        {} {} = {{0}};\n        cfire_ai_attachment {} = {{0}};\n", c_type_name(dst_t), rv, raw);
            out << std::format("        if (cfire_ai_load_attachment({}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok = cfire_ai_unpack_att({}); }} else {{ cfire_ai_attachment_free(&{}); }}\n",
                emit_sv(&mc.args[0], ""), raw, rv, rv, rv, raw, raw);
            store_res(rv); return;
        }
        if (lf == "user_with_file" && mc.args.size() >= 2) {
            std::string rv = fresh_tmp("_auf");
            std::string raw = fresh_tmp("_aur");
            std::string msgv = emit_sv(&mc.args[0], "");
            std::string pthv = emit_sv(&mc.args[1], "");
            out << std::format("        {} {} = {{0}};\n        cfire_ai_attachment {} = {{0}};\n", c_type_name(dst_t), rv, raw);
            out << std::format("        if (cfire_ai_load_attachment({}, &{}, &{}.data.err) == CFIRE_OK) {{\n", pthv, raw, rv);
            out << std::format("            {}.is_ok = 1;\n            {}.data.ok = cfire_ai_user_val({});\n", rv, rv, msgv);
            out << std::format("            cfire_ai_attachment_val _ua = cfire_ai_unpack_att({});\n", raw);
            out << std::format("            cfire_c11_vec_push(&{}.data.ok.attachments, &_ua, sizeof(cfire_ai_attachment_val), _Alignof(cfire_ai_attachment_val));\n", rv);
            out << std::format("        }} else {{ cfire_ai_attachment_free(&{}); }}\n", raw);
            store_res(rv); return;
        }
        if (lf == "parse_document") {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"data", "filename"});
            std::string rv = fresh_tmp("_apd");
            std::string raw = fresh_tmp("_apdr");
            out << std::format("        {} {} = {{0}};\n        cfire_ai_document {} = {{0}};\n", c_type_name(dst_t), rv, raw);
            out << std::format("        if (cfire_ai_parse_document({}, {}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok = cfire_ai_unpack_doc({}); }} else {{ cfire_ai_document_free(&{}); }}\n",
                emit_bv(slots[0]), emit_sv(slots[1], "document.txt"), raw, rv, rv, rv, raw, raw);
            store_res(rv); return;
        }
        if (lf == "load_document" && !mc.args.empty()) {
            std::string rv = fresh_tmp("_ald");
            std::string raw = fresh_tmp("_aldr");
            out << std::format("        {} {} = {{0}};\n        cfire_ai_document {} = {{0}};\n", c_type_name(dst_t), rv, raw);
            out << std::format("        if (cfire_ai_load_document({}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok = cfire_ai_unpack_doc({}); }} else {{ cfire_ai_document_free(&{}); }}\n",
                emit_sv(&mc.args[0], ""), raw, rv, rv, rv, raw, raw);
            store_res(rv); return;
        }
        if (lf == "chunk_document" && !mc.args.empty()) {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"doc", "max_chars", "overlap"});
            std::string d = emit_operand(fi, fn, *slots[0], out, mc.span, false);
            std::string mc_s = slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "512";
            std::string ov_s = slots[2] ? emit_operand(fi, fn, *slots[2], out, mc.span, false) : "64";
            store_res(std::format("cfire_ai_chunk_document_val({}, (int32_t)({}), (int32_t)({}))", d, mc_s, ov_s));
            return;
        }
        if (lf == "chunk_text" && !mc.args.empty()) {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"text", "max_chars", "overlap"});
            std::string mc_s = slots[1] ? emit_operand(fi, fn, *slots[1], out, mc.span, false) : "512";
            std::string ov_s = slots[2] ? emit_operand(fi, fn, *slots[2], out, mc.span, false) : "64";
            store_res(std::format("cfire_ai_chunk_text_val({}, (int32_t)({}), (int32_t)({}))", emit_sv(slots[0], ""), mc_s, ov_s));
            return;
        }
        if (lf == "create_zip" && !mc.args.empty()) {
            store_res(std::format("cfire_ai_create_zip_val({})", emit_operand(fi, fn, mc.args[0], out, mc.span, false)));
            return;
        }
        if ((lf == "cosine_similarity" || lf == "l2_distance" || lf == "dot_product") && mc.args.size() >= 2) {
            std::string a = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
            std::string b = emit_operand(fi, fn, mc.args[1], out, mc.span, false);
            store_res(std::format("cfire_ai_{}((const float*)(({}).ptr), ({}).len, (const float*)(({}).ptr), ({}).len)",
                lf, a, a, b, b));
            return;
        }
        if (lf == "normalize" && !mc.args.empty()) {
            store_res(std::format("cfire_ai_normalize_val({})", emit_operand(fi, fn, mc.args[0], out, mc.span, false)));
            return;
        }
        if (lf == "detect_language" && !mc.args.empty()) {
            store_res(std::format("cfire_ai_detect_language({})", emit_sv(&mc.args[0], ""))); return;
        }
        if (lf == "ocr_bytes" && !mc.args.empty()) {
            std::string rv = fresh_tmp("_aob");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            out << std::format("        if (cfire_ai_ocr_bytes({}, &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                emit_bv(&mc.args[0]), rv, rv, rv);
            store_res(rv); return;
        }
        if (lf == "ocr" && !mc.args.empty()) {
            std::string rv = fresh_tmp("_ao");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            out << std::format("        if (cfire_ai_ocr_file({}, &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                emit_sv(&mc.args[0], ""), rv, rv, rv);
            store_res(rv); return;
        }
        if (lf == "embed" && mc.args.size() >= 2) {
            std::string rv = fresh_tmp("_aem");
            std::string fp = fresh_tmp("_afp");
            std::string fl = fresh_tmp("_afl");
            out << std::format("        {} {} = {{0}};\n        float* {} = NULL; size_t {} = 0u;\n", c_type_name(dst_t), rv, fp, fl);
            out << std::format("        if (cfire_ai_embed_by_model({}, {}, &{}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok = cfire_ai_take_float_vec({}, {}); }} else {{ cfire_ai_free_float_vec({}, {}); }}\n",
                emit_sv(&mc.args[0], ""), emit_sv(&mc.args[1], ""), fp, fl, rv, rv, rv, fp, fl, fp, fl);
            store_res(rv); return;
        }
        if (lf == "embed_image" && mc.args.size() >= 2) {
            std::string rv = fresh_tmp("_aei");
            std::string fp = fresh_tmp("_aif");
            std::string fl = fresh_tmp("_ail");
            out << std::format("        {} {} = {{0}};\n        float* {} = NULL; size_t {} = 0u;\n", c_type_name(dst_t), rv, fp, fl);
            out << std::format("        if (cfire_ai_embed_image_file({}, {}, &{}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok = cfire_ai_take_float_vec({}, {}); }} else {{ cfire_ai_free_float_vec({}, {}); }}\n",
                emit_sv(&mc.args[0], ""), emit_sv(&mc.args[1], ""), fp, fl, rv, rv, rv, fp, fl, fp, fl);
            store_res(rv); return;
        }
        if (lf == "embed_image_bytes" && mc.args.size() >= 2) {
            auto slots = resolve_labeled_args(mc.args, mc.arg_labels, {"model", "bytes", "mime_type"});
            std::string rv = fresh_tmp("_aeib");
            std::string fp = fresh_tmp("_aibf");
            std::string fl = fresh_tmp("_aibl");
            out << std::format("        {} {} = {{0}};\n        float* {} = NULL; size_t {} = 0u;\n", c_type_name(dst_t), rv, fp, fl);
            out << std::format("        if (cfire_ai_embed_image_bytes({}, {}, {}, &{}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok = cfire_ai_take_float_vec({}, {}); }} else {{ cfire_ai_free_float_vec({}, {}); }}\n",
                emit_sv(slots[0], ""), emit_bv(slots[1]), emit_sv(slots[2], "image/png"), fp, fl, rv, rv, rv, fp, fl, fp, fl);
            store_res(rv); return;
        }
        finish_void();
    }

    void emit_ai_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view mname,
        const std::optional<ir::MirOperand>& recv,
        const std::vector<ir::MirOperand>& args,
        frontend::TypeId owner_t,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto finish_void = [&]() { out << "        goto bb" << mc.next_bb << ";\n"; };
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) {
                std::size_t dl = std::strlen(def);
                return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), dl);
            }
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, mc.span, false), ot);
        };
        auto is_str_op = [&](const ir::MirOperand& op) -> bool {
            frontend::TypeId ot = operand_mir_type(fn, lmap, op);
            return ot == frontend::TypeId::Str() ||
                   (ot.is_valid() && tt_.get(ot).kind == frontend::TypeKind::Borrow && tt_.get(ot).elem_type == frontend::TypeId::Str());
        };
        if (mname == "make") {
            if (is_ai_agent_type(tt_, owner_t, mir_.cf_types)) {
                store_res(emit_ai_agent_make_expr(fi, fn, args, mc.arg_labels, mc.span, out)); return;
            }
            if (is_ai_mcp_type(tt_, owner_t, mir_.cf_types)) {
                store_res(emit_ai_mcp_make_expr(fi, fn, args, mc.arg_labels, mc.span, out)); return;
            }
        }
        std::string rval = recv ? emit_operand(fi, fn, *recv, out, mc.span, false) : "NULL";

        if (is_ai_client_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "set_model" && !args.empty()) {
                out << std::format("        cfire_ai_client_set_model({}, {});\n", rval, emit_sv(&args[0], ""));
                finish_void(); return;
            }
            if (mname == "model") {
                store_res(std::format("cfire_ai_client_model_str({})", rval)); return;
            }
            if (mname == "detect_language" && !args.empty()) {
                store_res(std::format("cfire_ai_detect_language({})", emit_sv(&args[0], ""))); return;
            }
            if (mname == "ocr" && !args.empty()) {
                std::string rv = fresh_tmp("_acocr");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ai_client_ocr_file(({})->provider, cfire_c11_str_view_of(({})->api_key), cfire_c11_str_view_of(({})->base_url), cfire_c11_str_view_of(({})->default_model), {}, &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                    rval, rval, rval, rval, emit_sv(&args[0], ""), rv, rv, rv);
                store_res(rv); return;
            }
            if (mname == "embed" && !args.empty()) {
                std::string m_sv = (args.size() >= 2) ? emit_sv(&args[0], "") : std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                std::string t_sv = (args.size() >= 2) ? emit_sv(&args[1], "") : emit_sv(&args[0], "");
                std::string rv = fresh_tmp("_acem");
                std::string fp = fresh_tmp("_afp");
                std::string fl = fresh_tmp("_afl");
                out << std::format("        {} {} = {{0}};\n        float* {} = NULL; size_t {} = 0u;\n", c_type_name(dst_t), rv, fp, fl);
                out << std::format("        if (cfire_ai_client_embed(({})->provider, cfire_c11_str_view_of(({})->api_key), cfire_c11_str_view_of(({})->base_url), {}, {}, &{}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok = cfire_ai_take_float_vec({}, {}); }} else {{ cfire_ai_free_float_vec({}, {}); }}\n",
                    rval, rval, rval, m_sv, t_sv, fp, fl, rv, rv, rv, fp, fl, fp, fl);
                store_res(rv); return;
            }
            if (mname == "embed_image" && !args.empty()) {
                std::string m_sv = (args.size() >= 2) ? emit_sv(&args[0], "") : std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                std::string p_sv = (args.size() >= 2) ? emit_sv(&args[1], "") : emit_sv(&args[0], "");
                std::string rv = fresh_tmp("_acei");
                std::string fp = fresh_tmp("_afip");
                std::string fl = fresh_tmp("_afil");
                out << std::format("        {} {} = {{0}};\n        float* {} = NULL; size_t {} = 0u;\n", c_type_name(dst_t), rv, fp, fl);
                out << std::format("        if (cfire_ai_embed_image_file({}, {}, &{}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok = cfire_ai_take_float_vec({}, {}); }} else {{ cfire_ai_free_float_vec({}, {}); }}\n",
                    m_sv, p_sv, fp, fl, rv, rv, rv, fp, fl, fp, fl);
                store_res(rv); return;
            }
            if (mname == "ask" && !args.empty()) {
                std::string m_sv = (args.size() >= 2) ? emit_sv(&args[0], "") : std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                std::string p_sv = (args.size() >= 2) ? emit_sv(&args[1], "") : emit_sv(&args[0], "");
                std::string sys_sv = (args.size() >= 3) ? emit_sv(&args[2], "") : "((cfire_str_view){ \"\", 0u })";
                std::string mv = fresh_tmp("_akm");
                std::string cr = fresh_tmp("_akcr");
                std::string rv = fresh_tmp("_akr");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        cfire_owned_vec {} = {{ NULL, 0u, 0u }};\n", mv);
                out << std::format("        cfire_ai_message_val _amu = cfire_ai_user_val({});\n", p_sv);
                out << std::format("        cfire_c11_vec_push(&{}, &_amu, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n", mv);
                out << std::format("        cfire_ai_chat_response_val {} = {{0}};\n", cr);
                out << std::format("        if (cfire_ai_client_chat_val({}, {}, {}, ((cfire_owned_vec){{ NULL, 0u, 0u }}), {}, ((cfire_str_view){{ \"\", 0u }}), &{}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = cfire_c11_str_copy_if_owned({}.text); }}\n",
                    rval, m_sv, mv, sys_sv, cr, rv, rv, rv, cr);
                out << std::format("        cfire_ai_chat_response_val_free(&{});\n", cr);
                out << std::format("        {{ cfire_ai_message_val* _ms = (cfire_ai_message_val*){}.ptr; for (size_t _i = 0u; _i < {}.len; ++_i) cfire_ai_message_val_free(&_ms[_i]); cfire_c11_vec_free_elems(&{}, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val)); }}\n",
                    mv, mv, mv);
                store_res(rv); return;
            }
            if (mname == "ask_with_file" && args.size() >= 2) {
                std::string m_sv = (args.size() >= 3) ? emit_sv(&args[0], "") : std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                std::string p_sv = (args.size() >= 3) ? emit_sv(&args[1], "") : emit_sv(&args[0], "");
                std::string f_sv = (args.size() >= 3) ? emit_sv(&args[2], "") : emit_sv(&args[1], "");
                std::string sys_sv = (args.size() >= 4) ? emit_sv(&args[3], "") : "((cfire_str_view){ \"\", 0u })";
                std::string raw = fresh_tmp("_awfr");
                std::string mv = fresh_tmp("_awfm");
                std::string cr = fresh_tmp("_awfcr");
                std::string rv = fresh_tmp("_awf");
                out << std::format("        {} {} = {{0}};\n        cfire_ai_attachment {} = {{0}};\n", c_type_name(dst_t), rv, raw);
                out << std::format("        if (cfire_ai_load_attachment({}, &{}, &{}.data.err) == CFIRE_OK) {{\n", f_sv, raw, rv);
                out << std::format("            cfire_owned_vec {} = {{ NULL, 0u, 0u }};\n", mv);
                out << std::format("            cfire_ai_message_val _amu = cfire_ai_user_val({});\n", p_sv);
                out << std::format("            cfire_ai_attachment_val _auv = cfire_ai_unpack_att({});\n", raw);
                out << std::format("            cfire_c11_vec_push(&_amu.attachments, &_auv, sizeof(cfire_ai_attachment_val), _Alignof(cfire_ai_attachment_val));\n");
                out << std::format("            cfire_c11_vec_push(&{}, &_amu, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n", mv);
                out << std::format("            cfire_ai_chat_response_val {} = {{0}};\n", cr);
                out << std::format("            if (cfire_ai_client_chat_val({}, {}, {}, ((cfire_owned_vec){{ NULL, 0u, 0u }}), {}, ((cfire_str_view){{ \"\", 0u }}), &{}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = cfire_c11_str_copy_if_owned({}.text); }}\n",
                    rval, m_sv, mv, sys_sv, cr, rv, rv, rv, cr);
                out << std::format("            cfire_ai_chat_response_val_free(&{});\n", cr);
                out << std::format("            {{ cfire_ai_message_val* _ms = (cfire_ai_message_val*){}.ptr; for (size_t _i = 0u; _i < {}.len; ++_i) cfire_ai_message_val_free(&_ms[_i]); cfire_c11_vec_free_elems(&{}, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val)); }}\n",
                    mv, mv, mv);
                out << std::format("        }} else {{ cfire_ai_attachment_free(&{}); }}\n", raw);
                store_res(rv); return;
            }
            if ((mname == "chat" || mname == "chat_with_tools") && !args.empty()) {
                const bool has_tools = (mname == "chat_with_tools");
                const bool with_model = is_str_op(args[0]);
                std::string m_sv = with_model ? emit_sv(&args[0], "") : std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                std::string msgs_e = emit_operand(fi, fn, with_model ? args[1] : args[0], out, mc.span, false);
                std::string tools_e = has_tools
                    ? emit_operand(fi, fn, with_model ? args[2] : args[1], out, mc.span, false)
                    : "((cfire_owned_vec){ NULL, 0u, 0u })";
                std::size_t sys_idx = (has_tools ? 2u : 1u) + (with_model ? 1u : 0u);
                std::string sys_sv = (args.size() > sys_idx) ? emit_sv(&args[sys_idx], "") : "((cfire_str_view){ \"\", 0u })";
                std::string rv = fresh_tmp("_ach");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ai_client_chat_val({}, {}, {}, {}, {}, ((cfire_str_view){{ \"\", 0u }}), &{}.data.ok, &{}.data.err)) {{ {}.is_ok = 1; }}\n",
                    rval, m_sv, msgs_e, tools_e, sys_sv, rv, rv, rv);
                store_res(rv); return;
            }
            if (mname == "stream" && args.size() >= 2) {
                const bool three_args = (args.size() >= 3);
                std::string m_sv = three_args ? emit_sv(&args[0], "") : std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                const ir::MirOperand& src_op = three_args ? args[1] : args[0];
                const ir::MirOperand& cl_op = three_args ? args[2] : args[1];
                ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, cl_op);
                frontend::TypeId p0 = !csig.params.empty() ? csig.params[0] : frontend::TypeId::Str();
                std::string tramp = ensure_ai_stream_tramp(p0);
                std::string clv = emit_operand(fi, fn, cl_op, out, mc.span, false);
                std::string rv = fresh_tmp("_ast");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                if (is_str_op(src_op)) {
                    std::string psv = emit_sv(&src_op, "");
                    std::string mv = fresh_tmp("_asmv");
                    std::string asu = fresh_tmp("_asu");
                    std::string ascl = fresh_tmp("_ascl");
                    out << std::format("        cfire_owned_vec {} = {{ NULL, 0u, 0u }};\n", mv);
                    out << std::format("        cfire_ai_message_val {} = cfire_ai_user_val({});\n", asu, psv);
                    out << std::format("        cfire_c11_vec_push(&{}, &{}, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n", mv, asu);
                    out << std::format("        cfire_closure_void {} = {};\n", ascl, clv);
                    out << std::format("        if (cfire_ai_client_stream_val({}, {}, {}, {}, &{}, &{}.data.ok, &{}.data.err)) {{ {}.is_ok = 1; }}\n",
                        rval, m_sv, mv, tramp, ascl, rv, rv, rv);
                    out << std::format("        {{ cfire_ai_message_val* _ms = (cfire_ai_message_val*){}.ptr; for (size_t _i = 0u; _i < {}.len; ++_i) cfire_ai_message_val_free(&_ms[_i]); cfire_c11_vec_free_elems(&{}, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val)); }}\n",
                        mv, mv, mv);
                } else {
                    std::string msgs_e = emit_operand(fi, fn, src_op, out, mc.span, false);
                    std::string ascl = fresh_tmp("_ascl");
                    out << std::format("        cfire_closure_void {} = {};\n", ascl, clv);
                    out << std::format("        if (cfire_ai_client_stream_val({}, {}, {}, {}, &{}, &{}.data.ok, &{}.data.err)) {{ {}.is_ok = 1; }}\n",
                        rval, m_sv, msgs_e, tramp, ascl, rv, rv, rv);
                }
                store_res(rv); return;
            }
            if ((mname == "generate_struct" || mname == "generate_struct_once" || mname == "generate_struct_from_file") && !args.empty()) {
                frontend::TypeId out_t = frontend::TypeId::Unknown();
                if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc.callee); cm && !cm->type_args.empty()) {
                    out_t = cm->type_args[0];
                }
                if ((!out_t.is_valid() || out_t.is_unknown()) && dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) {
                    out_t = tt_.unwrap_fallible(dst_t);
                }
                const bool from_file = (mname == "generate_struct_from_file");
                std::string gfn = ensure_ai_generate_struct_helper(out_t, from_file);
                if (mname == "generate_struct_once") {
                    std::string m_sv = std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                    std::string p_sv = emit_sv(&args[0], "");
                    std::string s_sv = (args.size() >= 2) ? emit_sv(&args[1], "") : "((cfire_str_view){ \"\", 0u })";
                    store_res(std::format("{}({}, {}, {}, {}, 0)", gfn, rval, m_sv, p_sv, s_sv));
                } else if (!from_file) {
                    const bool with_model = (args.size() >= 2);
                    std::string m_sv = with_model ? emit_sv(&args[0], "") : std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                    std::string p_sv = with_model ? emit_sv(&args[1], "") : emit_sv(&args[0], "");
                    std::string s_sv = (args.size() >= 3) ? emit_sv(&args[2], "") : "((cfire_str_view){ \"\", 0u })";
                    std::string mr_s = (args.size() >= 4) ? emit_operand(fi, fn, args[3], out, mc.span, false) : "1";
                    store_res(std::format("{}({}, {}, {}, {}, (int32_t)({}))", gfn, rval, m_sv, p_sv, s_sv, mr_s));
                } else {
                    const bool with_model = (args.size() >= 3);
                    std::string m_sv = with_model ? emit_sv(&args[0], "") : std::format("cfire_c11_str_view_of(({})->default_model)", rval);
                    std::string p_sv = with_model ? emit_sv(&args[1], "") : emit_sv(&args[0], "");
                    std::string f_sv = with_model ? emit_sv(&args[2], "") : emit_sv(&args[1], "");
                    std::string s_sv = (args.size() >= 4) ? emit_sv(&args[3], "") : "((cfire_str_view){ \"\", 0u })";
                    std::string mr_s = (args.size() >= 5) ? emit_operand(fi, fn, args[4], out, mc.span, false) : "1";
                    store_res(std::format("{}({}, {}, {}, {}, {}, (int32_t)({}))", gfn, rval, m_sv, p_sv, f_sv, s_sv, mr_s));
                }
                return;
            }
            finish_void(); return;
        }

        if (is_ai_mcp_type(tt_, owner_t, mir_.cf_types) || is_ai_agent_type(tt_, owner_t, mir_.cf_types)) {
            const bool is_mcp = is_ai_mcp_type(tt_, owner_t, mir_.cf_types);
            if ((mname == "register_tool" || mname == "register_tool_action") && args.size() >= 3) {
                const bool has_arg = (mname == "register_tool");
                ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, args[2]);
                frontend::TypeId args_t = !csig.params.empty() ? csig.params[0] : frontend::TypeId::Unknown();
                if (has_arg && (!args_t.is_valid() || args_t.is_unknown())) {
                    if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc.callee); cm && !cm->type_args.empty()) {
                        args_t = cm->type_args[0];
                    }
                }
                std::string sch = R"({"type":"object","properties":{},"additionalProperties":false})";
                if (has_arg && args_t.is_valid() && !args_t.is_unknown()) {
                    std::unordered_set<std::uint32_t> vis;
                    sch = build_json_schema_string(args_t, vis);
                }
                std::string tramp = ensure_ai_tool_tramp(args_t, csig.ret, has_arg);
                std::string nsv = fresh_tmp("_atn");
                std::string dsv = fresh_tmp("_atd");
                std::string clv = fresh_tmp("_atcl");
                out << std::format("        cfire_str_view {} = {};\n", nsv, emit_sv(&args[0], ""));
                out << std::format("        cfire_str_view {} = {};\n", dsv, emit_sv(&args[1], ""));
                out << std::format("        cfire_closure_void {} = {};\n", clv, emit_operand(fi, fn, args[2], out, mc.span, true));
                out << std::format("        {}({}, {}, {}, (cfire_str_view){{ {}, {}u }}, {}, {});\n",
                    is_mcp ? "cfire_ai_mcp_add_tool" : "cfire_ai_agent_add_tool",
                    rval, nsv, dsv, c_escape_string(sch), sch.size(), tramp, clv);
                finish_void(); return;
            }
            if (is_mcp) {
                if (mname == "handle_jsonrpc" && !args.empty()) {
                    store_res(std::format("cfire_ai_mcp_handle_jsonrpc_val({}, {})", rval, emit_sv(&args[0], ""))); return;
                }
                if (mname == "serve_stdio") {
                    store_res(std::format("(({})cfire_ai_mcp_serve_stdio_val({}))", c_type_name(dst_t), rval)); return;
                }
                finish_void(); return;
            }
            if (mname == "use_mcp" && !args.empty()) {
                out << std::format("        cfire_ai_agent_use_mcp({}, {});\n", rval, emit_operand(fi, fn, args[0], out, mc.span, false));
                finish_void(); return;
            }
            if (mname == "set_max_steps" && !args.empty()) {
                std::string sv = emit_operand(fi, fn, args[0], out, mc.span, false);
                out << std::format("        if ({}) {{ int32_t _s = (int32_t)({}); ({})->max_steps = _s > 0 ? _s : 1; }}\n", rval, sv, rval);
                finish_void(); return;
            }
            if (mname == "set_max_retries" && !args.empty()) {
                std::string sv = emit_operand(fi, fn, args[0], out, mc.span, false);
                out << std::format("        if ({}) {{ int32_t _r = (int32_t)({}); ({})->max_retries = _r >= 0 ? _r : 0; }}\n", rval, sv, rval);
                finish_void(); return;
            }
            if (mname == "max_steps") {
                store_res(std::format("((int64_t)(({}) ? ({})->max_steps : 8))", rval, rval)); return;
            }
            if (mname == "max_retries") {
                store_res(std::format("((int64_t)(({}) ? ({})->max_retries : 2))", rval, rval)); return;
            }
            if (mname == "history") {
                store_res(std::format("cfire_ai_agent_history_val({})", rval)); return;
            }
            if (mname == "clear_history") {
                out << std::format("        cfire_ai_agent_clear_history({});\n", rval);
                finish_void(); return;
            }
            if (mname == "run_messages" && !args.empty()) {
                std::string rv = fresh_tmp("_agm");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        if (cfire_ai_agent_run_messages_val({}, {}, &{}.data.ok, &{}.data.err)) {{ {}.is_ok = 1; }}\n",
                    rval, emit_operand(fi, fn, args[0], out, mc.span, false), rv, rv, rv);
                store_res(rv); return;
            }
            if (mname == "run" && !args.empty()) {
                std::string rv = fresh_tmp("_agr");
                std::string mv = fresh_tmp("_agmv");
                std::string cr = fresh_tmp("_agcr");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        cfire_owned_vec {} = {{ NULL, 0u, 0u }};\n", mv);
                out << std::format("        cfire_ai_message_val _agu = cfire_ai_user_val({});\n", emit_sv(&args[0], ""));
                out << std::format("        cfire_c11_vec_push(&{}, &_agu, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val));\n", mv);
                out << std::format("        cfire_ai_chat_response_val {} = {{0}};\n", cr);
                out << std::format("        if (cfire_ai_agent_run_messages_val({}, {}, &{}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = cfire_c11_str_copy_if_owned({}.text); }}\n",
                    rval, mv, cr, rv, rv, rv, cr);
                out << std::format("        cfire_ai_chat_response_val_free(&{});\n", cr);
                out << std::format("        {{ cfire_ai_message_val* _ms = (cfire_ai_message_val*){}.ptr; for (size_t _i = 0u; _i < {}.len; ++_i) cfire_ai_message_val_free(&_ms[_i]); cfire_c11_vec_free_elems(&{}, sizeof(cfire_ai_message_val), _Alignof(cfire_ai_message_val)); }}\n",
                    mv, mv, mv);
                store_res(rv); return;
            }
            if ((mname == "run_struct" || mname == "run_struct_validated") && !args.empty()) {
                const bool has_val = (mname == "run_struct_validated" && args.size() >= 2);
                frontend::TypeId out_t = frontend::TypeId::Unknown();
                if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc.callee); cm && !cm->type_args.empty()) {
                    out_t = cm->type_args[0];
                }
                if ((!out_t.is_valid() || out_t.is_unknown()) && dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) {
                    out_t = tt_.unwrap_fallible(dst_t);
                }
                ClosureSigTypes vsig = has_val ? inspect_closure_op_sig(fi, fn, args[1]) : ClosureSigTypes{};
                std::string hfn = ensure_ai_agent_run_struct_helper(out_t, has_val, vsig.ret);
                if (has_val) {
                    std::string vcl = emit_operand(fi, fn, args[1], out, mc.span, true);
                    store_res(std::format("{}({}, {}, {})", hfn, rval, emit_sv(&args[0], ""), vcl));
                } else {
                    store_res(std::format("{}({}, {})", hfn, rval, emit_sv(&args[0], "")));
                }
                return;
            }
        }
        finish_void();
    }

    void emit_sqlite_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        const ir::MirCallMethod& cm,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto recv_mut_addr = [&]() -> std::string {
            if (!cm.receiver) return "NULL";
            if (const auto* cp = std::get_if<ir::MirOpCopy>(&*cm.receiver)) return local_addr_expr(fi, cp->local);
            if (const auto* mv = std::get_if<ir::MirOpMove>(&*cm.receiver)) return local_addr_expr(fi, mv->local);
            if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&*cm.receiver)) return "&" + global_c_name(gs->sym);
            if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*cm.receiver)) return "&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")";
            return "NULL";
        };
        std::string rval = cm.receiver ? emit_operand(fi, fn, *cm.receiver, out, mc.span, false) : "(cfire_sqlite_conn){0}";
        std::string dbp = std::format("(({}).db)", rval);
        std::string m = cm.name;

        if (m == "close") {
            std::string ra = recv_mut_addr();
            if (ra != "NULL") {
                out << std::format("        if (({})->db) {{ cfire_sqlite_close(({})->db); ({})->db = NULL; }}\n", ra, ra, ra);
            } else {
                out << std::format("        if ({}) cfire_sqlite_close({});\n", dbp, dbp);
            }
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (m == "has_cipher_support") {
            store_res(std::format("cfire_sqlite_has_cipher_support({})", dbp));
            return;
        }
        std::string rc = c_type_name(dst_t);
        std::string rv = fresh_tmp("_sq");
        out << std::format("        {} {} = {{0}};\n", rc, rv);

        if (m == "exec_script" && !mc.args.empty()) {
            frontend::TypeId sqlt = operand_mir_type(fn, lmap, mc.args[0]);
            std::string sqlv = to_str_view_expr(emit_operand(fi, fn, mc.args[0], out, mc.span, false), sqlt);
            out << std::format("        {}.is_ok = (cfire_sqlite_exec_script({}, {}, &{}.data.err) == CFIRE_OK) ? 1 : 0;\n",
                rv, dbp, sqlv, rv);
            store_res(rv);
            return;
        }
        if (m == "exec" && !mc.args.empty()) {
            frontend::TypeId sqlt = operand_mir_type(fn, lmap, mc.args[0]);
            std::string sqlv = to_str_view_expr(emit_operand(fi, fn, mc.args[0], out, mc.span, false), sqlt);
            if (mc.args.size() == 1) {
                out << std::format("        {}.is_ok = (cfire_sqlite_exec_raw({}, {}, &{}.data.err) == CFIRE_OK) ? 1 : 0;\n",
                    rv, dbp, sqlv, rv);
            } else {
                std::string stv = fresh_tmp("_sqst");
                std::string cdv = fresh_tmp("_sqcd");
                out << std::format("        {{\n            void* {} = NULL;\n", stv);
                out << std::format("            if (cfire_sqlite_prepare({}, {}, &{}, &{}.data.err) == CFIRE_OK) {{\n",
                    dbp, sqlv, stv, rv);
                emit_sqlite_bind_args(fi, fn, mc.args, 1, stv, mc.span, out);
                out << std::format("                int32_t {} = -1;\n", cdv);
                out << std::format("                if (cfire_sqlite_step({}, {}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                    dbp, stv, cdv, rv, rv);
                out << std::format("                cfire_sqlite_finalize({});\n", stv);
                out << "            }\n        }\n";
            }
            store_res(rv);
            return;
        }
        if (m == "query" && !mc.args.empty()) {
            frontend::TypeId ok_slice = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible)
                ? tt_.unwrap_fallible(dst_t) : frontend::TypeId::Unknown();
            frontend::TypeId row_t = !cm.type_args.empty() ? cm.type_args[0] : slice_elem_type(ok_slice);
            std::string row_c = c_type_name(row_t);
            const auto& rtd = tt_.get(row_t);
            std::string_view qn = rtd.base_name.empty() ? std::string_view(rtd.name) : std::string_view(rtd.base_name);
            const ir::MirStructMeta* sm = find_concrete_struct(mir_, qn, rtd.type_args);
            std::string stv = fresh_tmp("_sqst");
            std::string rowsv = fresh_tmp("_sqrows");
            std::string cdv = fresh_tmp("_sqcd");
            std::string okv = fresh_tmp("_sqok");
            std::string row_var = fresh_tmp("_qrow");
            std::string drop_rows_fn = (ok_slice.is_valid() && type_needs_drop(ok_slice)) ? ensure_type_helpers(ok_slice) : "";
            out << std::format("        {{\n            void* {} = NULL;\n", stv);
            frontend::TypeId sqlt = operand_mir_type(fn, lmap, mc.args[0]);
            std::string sqlv = to_str_view_expr(emit_operand(fi, fn, mc.args[0], out, mc.span, false), sqlt);
            out << std::format("            if (cfire_sqlite_prepare({}, {}, &{}, &{}.data.err) == CFIRE_OK) {{\n",
                dbp, sqlv, stv, rv);
            emit_sqlite_bind_args(fi, fn, mc.args, 1, stv, mc.span, out);
            out << std::format("                cfire_owned_vec {} = {{ NULL, 0u, 0u }};\n", rowsv);
            out << std::format("                bool {} = true;\n", okv);
            out << "                while (1) {\n";
            out << std::format("                    int32_t {} = -1;\n", cdv);
            out << std::format("                    if (cfire_sqlite_step({}, {}, &{}, &{}.data.err) != CFIRE_OK) {{ {} = false; break; }}\n",
                dbp, stv, cdv, rv, okv);
            out << std::format("                    if ({} != 1) break;\n", cdv);
            emit_sqlite_map_row(row_t, sm, stv, row_var, out);
            out << std::format("                    cfire_c11_vec_push(&{}, &{}, sizeof({}), _Alignof({}));\n",
                rowsv, row_var, row_c, row_c);
            out << "                }\n";
            out << std::format("                cfire_sqlite_finalize({});\n", stv);
            if (!drop_rows_fn.empty()) {
                out << std::format("                if ({}) {{ {}.is_ok = 1; {}.data.ok = {}; }} else {{ {}(&{}); }}\n",
                    okv, rv, rv, rowsv, drop_rows_fn, rowsv);
            } else {
                out << std::format("                if ({}) {{ {}.is_ok = 1; {}.data.ok = {}; }}\n", okv, rv, rv, rowsv);
            }
            out << "            }\n        }\n";
            store_res(rv);
            return;
        }
        if ((m == "query_scalar_i64" || m == "query_scalar_f64" || m == "query_scalar_str") && !mc.args.empty()) {
            frontend::TypeId sqlt = operand_mir_type(fn, lmap, mc.args[0]);
            std::string sqlv = to_str_view_expr(emit_operand(fi, fn, mc.args[0], out, mc.span, false), sqlt);
            std::string stv = fresh_tmp("_sqst");
            std::string cdv = fresh_tmp("_sqcd");
            out << std::format("        if (!{}) {{ {}.data.err = cfire_error_make(1, cfire_c11_str_view_of(cfire_c11_str_lit(\"sqlite connection is closed\", 27u))); }}\n        else {{\n",
                dbp, rv);
            out << std::format("            void* {} = NULL;\n", stv);
            out << std::format("            if (cfire_sqlite_prepare({}, {}, &{}, &{}.data.err) == CFIRE_OK) {{\n",
                dbp, sqlv, stv, rv);
            emit_sqlite_bind_args(fi, fn, mc.args, 1, stv, mc.span, out);
            out << std::format("                int32_t {} = -1;\n", cdv);
            out << std::format("                if (cfire_sqlite_step({}, {}, &{}, &{}.data.err) == CFIRE_OK) {{\n",
                dbp, stv, cdv, rv);
            out << std::format("                    {}.is_ok = 1;\n", rv);
            out << std::format("                    if ({} == 1 && !cfire_sqlite_column_is_null({}, 0)) {{\n", cdv, stv);
            out << std::format("                        {}.data.ok.has_val = 1;\n", rv);
            if (m == "query_scalar_i64") {
                out << std::format("                        {}.data.ok.value = cfire_sqlite_column_i64({}, 0);\n", rv, stv);
            } else if (m == "query_scalar_f64") {
                out << std::format("                        {}.data.ok.value = cfire_sqlite_column_f64({}, 0);\n", rv, stv);
            } else {
                out << std::format("                        {}.data.ok.value = cfire_sqlite_column_text_len({}, 0);\n", rv, stv);
            }
            out << "                    }\n                }\n";
            out << std::format("                cfire_sqlite_finalize({});\n", stv);
            out << "            }\n        }\n";
            store_res(rv);
            return;
        }
        if (m == "user_version") {
            std::string stv = fresh_tmp("_sqst");
            std::string cdv = fresh_tmp("_sqcd");
            out << std::format("        if (!{}) {{ {}.data.err = cfire_error_make(1, cfire_c11_str_view_of(cfire_c11_str_lit(\"sqlite connection is closed\", 27u))); }}\n        else {{\n",
                dbp, rv);
            out << std::format("            void* {} = NULL;\n", stv);
            out << std::format("            if (cfire_sqlite_prepare({}, (cfire_str_view){{ \"PRAGMA user_version;\", 20u }}, &{}, &{}.data.err) == CFIRE_OK) {{\n",
                dbp, stv, rv);
            out << std::format("                int32_t {} = -1;\n", cdv);
            out << std::format("                if (cfire_sqlite_step({}, {}, &{}, &{}.data.err) == CFIRE_OK) {{\n",
                dbp, stv, cdv, rv);
            out << std::format("                    {}.is_ok = 1;\n", rv);
            out << std::format("                    {}.data.ok = ({} == 1 && !cfire_sqlite_column_is_null({}, 0)) ? cfire_sqlite_column_i64({}, 0) : 0;\n",
                rv, cdv, stv, stv);
            out << "                }\n";
            out << std::format("                cfire_sqlite_finalize({});\n", stv);
            out << "            }\n        }\n";
            store_res(rv);
            return;
        }
        if (m == "set_user_version" && !mc.args.empty()) {
            std::string vv = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
            std::string pbuf = fresh_tmp("_uvb");
            std::string plen = fresh_tmp("_uvl");
            out << std::format("        char {}[64]; int {} = snprintf({}, sizeof({}), \"PRAGMA user_version = %\" PRId64 \";\", (int64_t)({}));\n",
                pbuf, plen, pbuf, pbuf, vv);
            out << std::format("        {}.is_ok = (cfire_sqlite_exec_raw({}, (cfire_str_view){{ {}, ({} > 0 && (size_t){} < sizeof({})) ? (size_t){} : 0u }}, &{}.data.err) == CFIRE_OK) ? 1 : 0;\n",
                rv, dbp, pbuf, plen, plen, pbuf, plen, rv);
            store_res(rv);
            return;
        }
        if (m == "load_extension" && !mc.args.empty()) {
            frontend::TypeId pt = operand_mir_type(fn, lmap, mc.args[0]);
            std::string pv = to_str_view_expr(emit_operand(fi, fn, mc.args[0], out, mc.span, false), pt);
            std::string ev = (mc.args.size() > 1)
                ? to_str_view_expr(emit_operand(fi, fn, mc.args[1], out, mc.span, false), operand_mir_type(fn, lmap, mc.args[1]))
                : "((cfire_str_view){ \"\", 0u })";
            out << std::format("        {}.is_ok = (cfire_sqlite_load_extension({}, {}, {}, &{}.data.err) == CFIRE_OK) ? 1 : 0;\n",
                rv, dbp, pv, ev, rv);
            store_res(rv);
            return;
        }
        if ((m == "apply_key" || m == "rekey") && !mc.args.empty()) {
            frontend::TypeId kt = operand_mir_type(fn, lmap, mc.args[0]);
            std::string kv = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
            const auto& ktd = tt_.get(kt);
            const bool is_str_key = (kt == frontend::TypeId::Str() ||
                (ktd.kind == frontend::TypeKind::Borrow && ktd.elem_type == frontend::TypeId::Str()));
            std::string bv = fresh_tmp("_kbv");
            if (is_str_key) {
                std::string ksv = to_str_view_expr(kv, kt);
                out << std::format("        cfire_bytes_view {} = {{ (const uint8_t*)(({}).ptr), ({}).len }};\n", bv, ksv, ksv);
            } else {
                out << std::format("        cfire_bytes_view {} = {{ (const uint8_t*)(({}).ptr), ({}).len }};\n", bv, kv, kv);
            }
            out << std::format("        {}.is_ok = (cfire_sqlite_apply_key({}, {}, {}, {}, &{}.data.err) == CFIRE_OK) ? 1 : 0;\n",
                rv, dbp, bv, is_str_key ? "false" : "true", (m == "rekey") ? "true" : "false", rv);
            store_res(rv);
            return;
        }
        out << "        goto bb" << mc.next_bb << ";\n";
    }

    [[nodiscard]] auto resolve_tako_field_type(frontend::TypeId st, std::string_view fnm) const -> frontend::TypeId {
        auto& mut_tt = const_cast<frontend::TypeTable&>(tt_);
        if (is_tako_s3_object_type(tt_, st, mir_.cf_types) ||
            is_tako_sqs_msg_type(tt_, st, mir_.cf_types) ||
            is_tako_html_type(tt_, st, mir_.cf_types) ||
            is_tako_blob_type(tt_, st, mir_.cf_types)) {
            return frontend::TypeId::Str();
        }
        if (is_tako_http_req_type(tt_, st, mir_.cf_types) ||
            is_tako_webhook_req_type(tt_, st, mir_.cf_types)) {
            return (fnm == "ctx_id") ? frontend::TypeId::Uint64() : frontend::TypeId::Str();
        }
        if (is_tako_http_res_type(tt_, st, mir_.cf_types)) {
            return (fnm == "status") ? frontend::TypeId::Int32() : frontend::TypeId::Str();
        }
        if (is_tako_bucket_event_type(tt_, st, mir_.cf_types)) {
            return (fnm == "size") ? frontend::TypeId::Int64() : frontend::TypeId::Str();
        }
        if (is_tako_user_type(tt_, st, mir_.cf_types)) {
            return (fnm == "roles") ? mut_tt.make_slice(frontend::TypeId::Str()) : frontend::TypeId::Str();
        }
        if (is_tako_ctx_type(tt_, st, mir_.cf_types)) {
            if (fnm == "id") return frontend::TypeId::Uint64();
            return frontend::TypeId::Str();
        }
        if (is_tako_route_opts_type(tt_, st, mir_.cf_types)) {
            if (fnm == "sign_in" || fnm == "private_route" || fnm == "idempotent") return frontend::TypeId::Bool();
            if (fnm == "max_age") return frontend::TypeId::Int32();
            return frontend::TypeId::Str();
        }
        if (is_tako_auth_opts_type(tt_, st, mir_.cf_types)) return frontend::TypeId::Bool();
        if (is_tako_cron_opts_type(tt_, st, mir_.cf_types)) return (fnm == "singleflight") ? frontend::TypeId::Bool() : frontend::TypeId::Str();
        if (is_tako_queue_opts_type(tt_, st, mir_.cf_types)) return frontend::TypeId::Int32();
        if (is_tako_site_opts_type(tt_, st, mir_.cf_types)) return (fnm == "spa") ? frontend::TypeId::Bool() : frontend::TypeId::Str();
        if (is_tako_mount_opts_type(tt_, st, mir_.cf_types)) {
            if (fnm == "require_auth") return frontend::TypeId::Bool();
            if (fnm == "cache_sec") return frontend::TypeId::Int32();
            return frontend::TypeId::Str();
        }
        if (is_tako_serve_opts_type(tt_, st, mir_.cf_types)) {
            if (fnm == "has_auth" || fnm == "has_bucket" || fnm == "has_cron") return frontend::TypeId::Bool();
            return frontend::TypeId::Str();
        }
        if (is_tako_disk_opts_type(tt_, st, mir_.cf_types)) {
            if (fnm == "read_only" || fnm == "ephemeral") return frontend::TypeId::Bool();
            return frontend::TypeId::Str();
        }
        if (is_tako_service_opts_type(tt_, st, mir_.cf_types)) {
            if (fnm == "domains") return mut_tt.make_slice(frontend::TypeId::Str());
            return frontend::TypeId::Str();
        }
        return frontend::TypeId::Unknown();
    }

    void emit_tako_make_struct(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirStmtAssign& asg,
        const ir::MirRvMakeStruct& ms,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string sc = c_type_name(dst_t);
        std::string tv = fresh_tmp("_tkst");
        out << std::format("        {} {} = {{0}};\n", sc, tv);
        if (is_tako_http_res_type(tt_, dst_t, mir_.cf_types)) {
            out << std::format("        {}.status = 200;\n", tv);
            out << std::format("        {}.content_type = cfire_owned_str_copy(\"application/json\", 16u);\n", tv);
        } else if (is_tako_blob_type(tt_, dst_t, mir_.cf_types)) {
            out << std::format("        {}.content_type = cfire_owned_str_copy(\"application/octet-stream\", 24u);\n", tv);
        } else if (is_tako_queue_opts_type(tt_, dst_t, mir_.cf_types)) {
            out << std::format("        {}.max_attempts = 5;\n", tv);
        }
        for (const auto& [fnm, fv] : ms.fields) {
            frontend::TypeId ft = resolve_tako_field_type(dst_t, fnm);
            frontend::TypeId vt = operand_mir_type(fn, lmap, fv);
            std::string val = emit_operand(fi, fn, fv, out, asg.span, true);
            std::string fname = c_ident(fnm);
            if (ft == frontend::TypeId::Str()) {
                val = coerce_operand_to_type(fv, val, vt, frontend::TypeId::Str());
                out << std::format("        cfire_owned_str_free(&{}.{}); {}.{} = {};\n", tv, fname, tv, fname, val);
            } else if (ft.is_valid() && !ft.is_unknown()) {
                val = coerce_operand_to_type(fv, val, vt, ft);
                out << std::format("        {}.{} = {};\n", tv, fname, val);
            } else {
                out << std::format("        {}.{} = {};\n", tv, fname, val);
            }
        }
        out << emit_assign_to_place(fi, fn, asg.place, dst_t, tv, out, asg.span);
    }

    [[nodiscard]] auto tako_extract_cb_fn(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirOperand& op,
        const ir::MirFn*& out_target
    ) -> std::string {
        (void)fn;
        out_target = nullptr;
        if (const auto* fs = std::get_if<ir::MirOpFnSym>(&op)) {
            out_target = find_fn_by_sym(mir_, fs->sym);
            return out_target ? fn_c_name_.at(out_target->sym) : std::string(mir_.sym_name(fs->sym));
        }
        std::optional<ir::LocalId> cl_lid;
        if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) cl_lid = cp->local;
        else if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) cl_lid = mv->local;
        if (cl_lid && fi < fn_closure_local_id_.size() && fn_closure_local_id_[fi].contains(*cl_lid)) {
            ir::ClosureId cid = fn_closure_local_id_[fi].at(*cl_lid);
            const auto& env = mir_.closure_envs[cid];
            out_target = find_fn_by_sym(mir_, env.fn_sym);
            if (out_target) return fn_c_name_.at(out_target->sym);
        }
        return {};
    }

    [[nodiscard]] auto ensure_tako_http_tramp(const ir::MirFn* target_fn, bool is_webhook) -> std::string {
        if (target_fn && !target_fn->param_locals.empty()) {
            frontend::TypeId p0t = target_fn->locals[target_fn->param_locals[0]].type;
            if (is_tako_webhook_req_type(tt_, p0t, mir_.cf_types)) is_webhook = true;
            else if (is_tako_http_req_type(tt_, p0t, mir_.cf_types)) is_webhook = false;
        }
        std::string tname = std::format("cfire_tako_http_tramp_{}_{}", target_fn ? target_fn->sym : 0, is_webhook ? "wh" : "h");
        if (!tako_tramp_emitted_.insert(tname).second) return tname;
        std::string fnc = target_fn ? fn_c_name_.at(target_fn->sym) : "NULL";
        std::ostringstream tb;
        tb << std::format("static tako_buf_t {}(tako_http_req_t req, void* user_data) {{\n", tname);
        tb << "    cfire_tako_cb_box* box = (cfire_tako_cb_box*)user_data;\n";
        tb << "    (void)box;\n";
        if (!target_fn) {
            tb << "    (void)req;\n    return (tako_buf_t){ .data = NULL, .len = 0, .status = 200, .err = NULL };\n}\n";
            deferred_helpers_ << tb.str();
            return tname;
        }
        if (is_webhook) {
            tb << "    cfire_tako_webhook_req hr = {0};\n";
            tb << "    hr.body = (req.body && req.body_len > 0) ? cfire_owned_str_copy(req.body, (size_t)req.body_len) : (cfire_owned_str){ NULL, 0u, 0u };\n";
            tb << "    hr.raw_query = req.raw_query ? cfire_owned_str_copy(req.raw_query, strlen(req.raw_query)) : (cfire_owned_str){ NULL, 0u, 0u };\n";
            tb << "    hr.ctx_id = req.ctx_id;\n";
        } else {
            tb << "    cfire_tako_http_req hr = {0};\n";
            tb << "    hr.method = req.method ? cfire_owned_str_copy(req.method, strlen(req.method)) : (cfire_owned_str){ NULL, 0u, 0u };\n";
            tb << "    hr.path = req.path ? cfire_owned_str_copy(req.path, strlen(req.path)) : (cfire_owned_str){ NULL, 0u, 0u };\n";
            tb << "    hr.raw_query = req.raw_query ? cfire_owned_str_copy(req.raw_query, strlen(req.raw_query)) : (cfire_owned_str){ NULL, 0u, 0u };\n";
            tb << "    hr.body = (req.body && req.body_len > 0) ? cfire_owned_str_copy(req.body, (size_t)req.body_len) : (cfire_owned_str){ NULL, 0u, 0u };\n";
            tb << "    hr.ctx_id = req.ctx_id;\n";
        }
        std::string call_e = target_fn->is_lifted_closure
            ? std::format("{}(box ? box->cl.ctx : NULL, hr)", fnc)
            : std::format("{}(hr)", fnc);
        const auto& rtd = tt_.get(target_fn->return_type);
        std::string rc = c_type_name(target_fn->return_type);
        if (rtd.kind == frontend::TypeKind::Fallible) {
            tb << std::format("    {} res = {};\n", rc, call_e);
            tb << (is_webhook ? "    cfire_tako_webhook_req_free(&hr);\n" : "    cfire_tako_http_req_free(&hr);\n");
            tb << "    if (!res.is_ok) return cfire_tako_make_cb_err_buf(&res.data.err, true);\n";
            tb << "    cfire_tako_http_res hres = res.data.ok;\n";
        } else {
            tb << std::format("    cfire_tako_http_res hres = {};\n", call_e);
            tb << (is_webhook ? "    cfire_tako_webhook_req_free(&hr);\n" : "    cfire_tako_http_req_free(&hr);\n");
        }
        tb << "    char* cd = NULL;\n"
              "    if (hres.body.ptr && hres.body.len > 0u) {\n"
              "        cd = (char*)malloc(hres.body.len);\n"
              "        if (cd) memcpy(cd, hres.body.ptr, hres.body.len);\n"
              "    }\n"
              "    tako_buf_t out = { .data = cd, .len = (int32_t)hres.body.len, .status = hres.status, .err = NULL };\n"
              "    cfire_tako_http_res_free(&hres);\n"
              "    return out;\n}\n";
        deferred_helpers_ << tb.str();
        return tname;
    }

    [[nodiscard]] auto ensure_tako_async_tramp(const ir::MirFn* target_fn, bool is_worker) -> std::string {
        std::string tname = std::format("cfire_tako_async_tramp_{}_{}", target_fn ? target_fn->sym : 0, is_worker ? "wk" : "cr");
        if (!tako_tramp_emitted_.insert(tname).second) return tname;
        std::string fnc = target_fn ? fn_c_name_.at(target_fn->sym) : "NULL";
        std::ostringstream tb;
        if (is_worker) {
            tb << std::format("static tako_buf_t {}(uint64_t ctx_id, const char* payload, int32_t payload_len, void* user_data) {{\n", tname);
        } else {
            tb << std::format("static tako_buf_t {}(uint64_t ctx_id, void* user_data) {{\n", tname);
        }
        tb << "    cfire_tako_cb_box* box = (cfire_tako_cb_box*)user_data;\n    (void)box;\n";
        if (!target_fn) {
            tb << "    (void)ctx_id;\n    return (tako_buf_t){ .data = NULL, .len = 0, .status = 0, .err = NULL };\n}\n";
            deferred_helpers_ << tb.str();
            return tname;
        }
        tb << "    cfire_tako_ctx ctx = {0}; ctx.id = ctx_id;\n";
        std::string call_e;
        if (is_worker) {
            tb << "    cfire_owned_str pay = (payload && payload_len > 0) ? cfire_owned_str_copy(payload, (size_t)payload_len) : (cfire_owned_str){ NULL, 0u, 0u };\n";
            call_e = target_fn->is_lifted_closure
                ? std::format("{}(box ? box->cl.ctx : NULL, ctx, pay)", fnc)
                : std::format("{}(ctx, pay)", fnc);
        } else {
            call_e = target_fn->is_lifted_closure
                ? std::format("{}(box ? box->cl.ctx : NULL, ctx)", fnc)
                : std::format("{}(ctx)", fnc);
        }
        const auto& rtd = tt_.get(target_fn->return_type);
        std::string rc = c_type_name(target_fn->return_type);
        if (rtd.kind == frontend::TypeKind::Fallible) {
            tb << std::format("    {} res = {};\n", rc, call_e);
            if (is_worker) tb << "    cfire_owned_str_free(&pay);\n";
            tb << "    if (!res.is_ok) return cfire_tako_make_cb_err_buf(&res.data.err, false);\n";
        } else {
            tb << std::format("    {};\n", call_e);
            if (is_worker) tb << "    cfire_owned_str_free(&pay);\n";
        }
        tb << "    return (tako_buf_t){ .data = NULL, .len = 0, .status = 0, .err = NULL };\n}\n";
        deferred_helpers_ << tb.str();
        return tname;
    }

    [[nodiscard]] auto ensure_tako_tx_tramp(const ir::MirFn* target_fn) -> std::string {
        std::string tname = std::format("cfire_tako_tx_tramp_{}", target_fn ? target_fn->sym : 0);
        if (!tako_tramp_emitted_.insert(tname).second) return tname;
        std::string fnc = target_fn ? fn_c_name_.at(target_fn->sym) : "NULL";
        std::ostringstream tb;
        tb << std::format("typedef struct {}_ctx {{ cfire_closure_void cl; cfire_str_view entity_name; }} {}_ctx;\n", tname, tname);
        tb << std::format("static tako_buf_t {}(uint64_t tx_id, void* user_data) {{\n", tname);
        tb << std::format("    {}_ctx* xc = ({}_ctx*)user_data;\n", tname, tname);
        if (!target_fn) {
            tb << "    (void)tx_id; (void)xc;\n    return (tako_buf_t){ .data = NULL, .len = 0, .status = 0, .err = NULL };\n}\n";
            deferred_helpers_ << tb.str();
            return tname;
        }
        tb << "    cfire_tako_tx tx = { .tx_id = tx_id, .entity_name = cfire_owned_str_copy(xc->entity_name.ptr ? xc->entity_name.ptr : \"\", xc->entity_name.len) };\n";
        std::string call_e = target_fn->is_lifted_closure
            ? std::format("{}(xc->cl.ctx, tx)", fnc)
            : std::format("{}(tx)", fnc);
        const auto& rtd = tt_.get(target_fn->return_type);
        if (rtd.kind == frontend::TypeKind::Fallible) {
            std::string rc = c_type_name(target_fn->return_type);
            tb << std::format("    {} res = {};\n", rc, call_e);
            tb << "    cfire_owned_str_free(&tx.entity_name);\n";
            tb << "    if (!res.is_ok) return cfire_tako_make_cb_err_buf(&res.data.err, false);\n";
        } else {
            tb << std::format("    {};\n", call_e);
            tb << "    cfire_owned_str_free(&tx.entity_name);\n";
        }
        tb << "    return (tako_buf_t){ .data = NULL, .len = 0, .status = 0, .err = NULL };\n}\n";
        deferred_helpers_ << tb.str();
        return tname;
    }

    [[nodiscard]] auto ensure_tako_lock_tramp(const ir::MirFn* target_fn) -> std::string {
        std::string tname = std::format("cfire_tako_lock_tramp_{}", target_fn ? target_fn->sym : 0);
        if (!tako_tramp_emitted_.insert(tname).second) return tname;
        std::string fnc = target_fn ? fn_c_name_.at(target_fn->sym) : "NULL";
        std::ostringstream tb;
        tb << std::format("static tako_buf_t {}(uint64_t ctx_id, void* user_data) {{\n", tname);
        tb << "    (void)ctx_id;\n    cfire_closure_void* cl = (cfire_closure_void*)user_data;\n";
        if (!target_fn) {
            tb << "    (void)cl;\n    return (tako_buf_t){ .data = NULL, .len = 0, .status = 0, .err = NULL };\n}\n";
            deferred_helpers_ << tb.str();
            return tname;
        }
        std::string call_e = target_fn->is_lifted_closure
            ? std::format("{}(cl->ctx)", fnc)
            : std::format("{}()", fnc);
        const auto& rtd = tt_.get(target_fn->return_type);
        if (rtd.kind == frontend::TypeKind::Fallible) {
            std::string rc = c_type_name(target_fn->return_type);
            tb << std::format("    {} res = {};\n", rc, call_e);
            tb << "    if (!res.is_ok) return cfire_tako_make_cb_err_buf(&res.data.err, false);\n";
        } else {
            tb << std::format("    {};\n", call_e);
        }
        tb << "    return (tako_buf_t){ .data = NULL, .len = 0, .status = 0, .err = NULL };\n}\n";
        deferred_helpers_ << tb.str();
        return tname;
    }

    void emit_tako_direct_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view sym,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        std::string_view lf;
        if (!split_tako_direct_sym(mir_.cf_types, sym, lf)) return;
        const auto& lmap = fn_locals_[fi];
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto finish_void = [&]() { out << "        goto bb" << mc.next_bb << ";\n"; };
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), std::strlen(def));
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, mc.span, false), ot);
        };
        auto emit_owned_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            std::string sv = emit_sv(op, def);
            return std::format("cfire_owned_str_copy(({}).ptr ? ({}).ptr : \"\", ({}).len)", sv, sv, sv);
        };
        auto emit_cstr = [&](const ir::MirOperand* op, const char* def) -> std::string {
            std::string sv = emit_sv(op, def);
            std::string cv = fresh_tmp("_tcs");
            out << std::format("        char* {} = cfire_tako_dup_cstr({});\n", cv, sv);
            return cv;
        };

        if (lf == "new_s3_client" || lf == "NewS3Service") { store_res("cfire_tako_s3_new()"); return; }
        if (lf == "new_sqs_client" || lf == "NewSQSService") { store_res("cfire_tako_sqs_new()"); return; }
        if (lf == "new_test_app" || lf == "test_app") { store_res("cfire_tako_testapp_new()"); return; }
        if (lf == "warmup") { out << "        tako_c_warmup();\n"; finish_void(); return; }
        if (lf == "boot") { out << "        tako_c_boot();\n"; finish_void(); return; }
        if (lf == "reset_local") { out << "        tako_c_local_reset();\n"; finish_void(); return; }
        if (lf == "set_secret") {
            std::string k = emit_cstr(mc.args.size() > 0 ? &mc.args[0] : nullptr, "");
            std::string v = emit_cstr(mc.args.size() > 1 ? &mc.args[1] : nullptr, "");
            out << std::format("        tako_c_local_set_secret({} ? {} : \"\", {} ? {} : \"\");\n        free({}); free({});\n", k, k, v, v, k, v);
            finish_void(); return;
        }
        if (lf == "entity" || lf == "new_entity" || lf == "bucket" || lf == "queue" ||
            lf == "topic" || lf == "job" || lf == "cache" || lf == "lock" ||
            lf == "secret" || lf == "counter" || lf == "histogram") {
            std::string ns = emit_owned_sv(mc.args.empty() ? nullptr : &mc.args[0], "");
            store_res(std::format("((cfire_tako_named_handle){{ .name = {} }})", ns));
            return;
        }
        if (lf == "disk") {
            std::string ns = emit_owned_sv(mc.args.empty() ? nullptr : &mc.args[0], "");
            if (mc.args.size() > 1) {
                std::string ov = emit_operand(fi, fn, mc.args[1], out, mc.span, true);
                store_res(std::format("((cfire_tako_disk){{ .name = {}, .opts = {} }})", ns, ov));
            } else {
                store_res(std::format("((cfire_tako_disk){{ .name = {}, .opts = {{0}} }})", ns));
            }
            return;
        }
        if (lf == "site") {
            std::string ds = emit_owned_sv(mc.args.empty() ? nullptr : &mc.args[0], "");
            if (mc.args.size() > 1) {
                std::string ov = emit_operand(fi, fn, mc.args[1], out, mc.span, true);
                store_res(std::format("((cfire_tako_site){{ .dir = {}, .opts = {} }})", ds, ov));
            } else {
                store_res(std::format("((cfire_tako_site){{ .dir = {}, .opts = {{0}} }})", ds));
            }
            return;
        }
        if (lf == "service") {
            if (mc.args.size() > 1) {
                store_res(emit_operand(fi, fn, mc.args[1], out, mc.span, true));
            } else if (mc.args.size() == 1 && is_tako_service_opts_type(tt_, operand_mir_type(fn, lmap, mc.args[0]), mir_.cf_types)) {
                store_res(emit_operand(fi, fn, mc.args[0], out, mc.span, true));
            } else {
                store_res("((cfire_tako_service_opts){0})");
            }
            return;
        }
        if (lf == "role" || lf == "require_role") {
            store_res(emit_owned_sv(mc.args.empty() ? nullptr : &mc.args[0], ""));
            return;
        }
        if (lf == "auth") { store_res("cfire_owned_str_copy(\"auth\", 4u)"); return; }
        if (lf == "alert_email") { store_res("cfire_owned_str_copy(\"email\", 5u)"); return; }
        if (lf == "alert_webhook") { store_res("cfire_owned_str_copy(\"webhook\", 7u)"); return; }
        if (lf == "alert_topic") { store_res("cfire_owned_str_copy(\"topic\", 5u)"); return; }
        if (lf == "alert") { store_res("cfire_owned_str_copy(\"alert\", 5u)"); return; }
        if (lf == "api" || lf == "page" || lf == "webhook" || lf == "worker" || lf == "subscribe" ||
            lf == "subscribe_bucket" || lf == "cron" || lf == "runner" || lf == "singleton") {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                if (tt_.get(dst_t).name == "any") {
                    store_res("NULL");
                    return;
                }
                if ((lf == "api" || lf == "page" || lf == "webhook" || lf == "worker" || lf == "subscribe" ||
                     lf == "subscribe_bucket" || lf == "cron" || lf == "runner") && mc.args.size() >= 2) {
                    store_res(emit_operand(fi, fn, mc.args[1], out, mc.span, true));
                    return;
                }
                if (lf == "singleton" && !mc.args.empty()) {
                    store_res(emit_operand(fi, fn, mc.args[0], out, mc.span, true));
                    return;
                }
                store_res(std::format("(({}){{0}})", c_type_name(dst_t)));
                return;
            }
            finish_void();
            return;
        }
        if (lf == "ctx_from_req") {
            std::string rv = mc.args.empty() ? "((cfire_tako_http_req){0})" : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
            store_res(std::format("((cfire_tako_ctx){{ .id = ({}).ctx_id, .has_user = false, .current_user = {{0}}, .request_host = {{ NULL, 0u, 0u }} }})", rv));
            return;
        }
        if (lf == "blob_res") {
            std::string bv = mc.args.empty() ? "((cfire_tako_blob){0})" : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
            std::string tv = fresh_tmp("_tkbr");
            std::string ct = fresh_tmp("_tkbct");
            std::string bd = fresh_tmp("_tkbbd");
            std::string bd2 = fresh_tmp("_tkbbd2");
            out << std::format("        cfire_tako_blob {} = {};\n", tv, bv);
            out << std::format("        cfire_owned_str {} = ({}.content_type.len > 0u) ? cfire_c11_str_copy_if_owned({}.content_type) : cfire_owned_str_copy(\"application/octet-stream\", 24u);\n", ct, tv, tv);
            out << std::format("        cfire_owned_str {} = cfire_tako_str_concat_parts((cfire_str_view){{ \"__tako_blob:\", 12u }}, cfire_c11_str_view_of({}), (cfire_str_view){{ \"\\n\", 1u }});\n", bd, ct);
            out << std::format("        cfire_owned_str {} = cfire_tako_str_concat_parts(cfire_c11_str_view_of({}), cfire_c11_str_view_of({}.data), (cfire_str_view){{ \"\", 0u }});\n", bd2, bd, tv);
            out << std::format("        cfire_owned_str_free(&{});\n", bd);
            store_res(std::format("((cfire_tako_http_res){{ .status = 200, .body = {}, .content_type = {} }})", bd2, ct));
            return;
        }
        if (lf == "json_res") {
            std::string st = mc.args.size() > 0 ? emit_operand(fi, fn, mc.args[0], out, mc.span, false) : "200";
            std::string bd = emit_owned_sv(mc.args.size() > 1 ? &mc.args[1] : nullptr, "");
            store_res(std::format("((cfire_tako_http_res){{ .status = (int32_t)({}), .body = {}, .content_type = cfire_owned_str_copy(\"application/json\", 16u) }})", st, bd));
            return;
        }
        if (lf == "page_res") {
            std::string st = mc.args.size() > 0 ? emit_operand(fi, fn, mc.args[0], out, mc.span, false) : "200";
            if (mc.args.size() > 1) {
                frontend::TypeId vt = operand_mir_type(fn, lmap, mc.args[1]);
                const auto& vtd = tt_.get(vt);
                if (vt == frontend::TypeId::Str() || (vtd.kind == frontend::TypeKind::Borrow && vtd.elem_type == frontend::TypeId::Str())) {
                    std::string bd = emit_owned_sv(&mc.args[1], "");
                    std::string bv = fresh_tmp("_tkpb");
                    std::string ct = fresh_tmp("_tkpc");
                    out << std::format("        cfire_owned_str {} = {};\n", bv, bd);
                    out << std::format("        cfire_owned_str {} = ({}.len >= 16u && memcmp({}.ptr, \"__tako_redirect:\", 16u) == 0) ? cfire_owned_str_copy(\"text/plain; charset=utf-8\", 25u) : (({}.len >= 5u && memcmp({}.ptr, \"<?xml\", 5u) == 0) ? cfire_owned_str_copy(\"application/xml; charset=utf-8\", 30u) : cfire_owned_str_copy(\"text/html; charset=utf-8\", 24u));\n", ct, bv, bv, bv, bv);
                    store_res(std::format("((cfire_tako_http_res){{ .status = (int32_t)({}), .body = {}, .content_type = {} }})", st, bv, ct));
                    return;
                }
                std::string sfn = ensure_json_stringify_helper(vt);
                std::string val = emit_operand(fi, fn, mc.args[1], out, mc.span, false);
                std::string jb = fresh_tmp("_tkjb");
                out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n        {}(&{}, {});\n", jb, sfn, jb, val);
                store_res(std::format("((cfire_tako_http_res){{ .status = (int32_t)({}), .body = cfire_c11_fmt_buf_finish(&{}), .content_type = cfire_owned_str_copy(\"application/json\", 16u) }})", st, jb));
                return;
            }
            store_res(std::format("((cfire_tako_http_res){{ .status = (int32_t)({}), .body = {{ NULL, 0u, 0u }}, .content_type = cfire_owned_str_copy(\"text/html; charset=utf-8\", 24u) }})", st));
            return;
        }
        if (lf == "redirect") {
            std::string code = mc.args.size() > 0 ? emit_operand(fi, fn, mc.args[0], out, mc.span, false) : "302";
            std::string loc = emit_sv(mc.args.size() > 1 ? &mc.args[1] : nullptr, "/");
            std::string pb = fresh_tmp("_tkrd");
            out << std::format("        char {}[48]; int {}_n = snprintf({}, sizeof({}), \"__tako_redirect:%d:\", (int)({}));\n", pb, pb, pb, pb, code);
            store_res(std::format("cfire_tako_str_concat_parts((cfire_str_view){{ {}, {}_n > 0 ? (size_t){}_n : 0u }}, {}, (cfire_str_view){{ \"\", 0u }})", pb, pb, pb, loc));
            return;
        }
        if (lf == "bad_request" || lf == "unauthorized" || lf == "forbidden" || lf == "not_found" || lf == "conflict") {
            const char* pfx = (lf == "bad_request") ? "__tako_status:400:" :
                              (lf == "unauthorized") ? "__tako_status:401:" :
                              (lf == "forbidden") ? "__tako_status:403:" :
                              (lf == "not_found") ? "__tako_status:404:" : "__tako_status:409:";
            int32_t code = (lf == "bad_request") ? 400 : (lf == "unauthorized") ? 401 : (lf == "forbidden") ? 403 : (lf == "not_found") ? 404 : 409;
            std::string ms = emit_sv(mc.args.empty() ? nullptr : &mc.args[0], "");
            std::string full = fresh_tmp("_tkem");
            out << std::format("        cfire_owned_str {} = cfire_tako_status_msg(\"{}\", {});\n", full, pfx, ms);
            if (dst_t == frontend::TypeId::Str()) {
                store_res(full);
                return;
            }
            std::string errv = fresh_tmp("_tke");
            out << std::format("        cfire_error {} = cfire_error_make({}, cfire_c11_str_view_of({}));\n        cfire_owned_str_free(&{});\n", errv, code, full, full);
            store_res(errv);
            return;
        }
        if (lf == "register_entity") {
            std::string n = emit_cstr(mc.args.size() > 0 ? &mc.args[0] : nullptr, "");
            std::string idf = emit_cstr(mc.args.size() > 1 ? &mc.args[1] : nullptr, "id");
            std::string idx = emit_cstr(mc.args.size() > 2 ? &mc.args[2] : nullptr, "");
            std::string cmp = emit_cstr(mc.args.size() > 3 ? &mc.args[3] : nullptr, "[]");
            out << std::format("        tako_c_entity_register({} ? {} : \"\", {} ? {} : \"id\", {} ? {} : \"\", {} ? {} : \"[]\");\n        free({}); free({}); free({}); free({});\n", n, n, idf, idf, idx, idx, cmp, cmp, n, idf, idx, cmp);
            finish_void(); return;
        }
        if (lf == "register_roles") {
            std::string r = emit_cstr(mc.args.empty() ? nullptr : &mc.args[0], "");
            out << std::format("        tako_c_register_roles({} ? {} : \"\"); free({});\n", r, r, r);
            finish_void(); return;
        }
        if (lf == "mount_site") {
            std::string d = emit_cstr(mc.args.size() > 0 ? &mc.args[0] : nullptr, "");
            std::string oj = emit_cstr(mc.args.size() > 1 ? &mc.args[1] : nullptr, "{}");
            out << std::format("        tako_c_mount_site({} ? {} : \"\", {} ? {} : \"{{}}\"); free({}); free({});\n", d, d, oj, oj, d, oj);
            finish_void(); return;
        }
        if (lf == "mount_oauth") {
            std::string p = emit_cstr(mc.args.empty() ? nullptr : &mc.args[0], "");
            out << std::format("        tako_c_mount_oauth({} ? {} : \"\"); free({});\n", p, p, p);
            finish_void(); return;
        }
        if (lf == "mount_json" || lf == "mount_json_opts" || lf == "mount_webhook" || lf == "mount_page" || lf == "mount_blob") {
            std::string pat = emit_cstr(mc.args.size() > 0 ? &mc.args[0] : nullptr, "/");
            const ir::MirFn* tfn = nullptr;
            std::string cl_v = "((cfire_closure_void){0})";
            if (mc.args.size() > 1) {
                (void)tako_extract_cb_fn(fi, fn, mc.args[1], tfn);
                cl_v = emit_operand(fi, fn, mc.args[1], out, mc.span, true);
            }
            std::string tramp = ensure_tako_http_tramp(tfn, lf == "mount_webhook");
            std::string cb_box = fresh_tmp("_tkcb");
            out << std::format("        void* {} = cfire_tako_retain_cb({});\n", cb_box, cl_v);
            if (lf == "mount_json") {
                if (mc.args.size() > 2) {
                    std::string mo = emit_operand(fi, fn, mc.args[2], out, mc.span, false);
                    std::string mv = fresh_tmp("_tkmo");
                    out << std::format("        cfire_tako_mount_opts {} = {};\n", mv, mo);
                    out << std::format("        tako_c_mount_json({} ? {} : \"\", {}, {}, {}.require_auth ? 1 : 0, {}.policy.len > 0u ? {}.policy.ptr : NULL, {}.cache_sec);\n", pat, pat, tramp, cb_box, mv, mv, mv, mv);
                } else {
                    out << std::format("        tako_c_mount_json({} ? {} : \"\", {}, {}, 0, NULL, 0);\n", pat, pat, tramp, cb_box);
                }
            } else {
                std::string oj = emit_cstr(mc.args.size() > 2 ? &mc.args[2] : nullptr, "{}");
                const char* cfn = (lf == "mount_json_opts") ? "tako_c_mount_json_opts" :
                                  (lf == "mount_webhook") ? "tako_c_mount_webhook" :
                                  (lf == "mount_page") ? "tako_c_mount_page" : "tako_c_mount_blob";
                out << std::format("        {}({} ? {} : \"\", {}, {}, {} ? {} : \"{{}}\"); free({});\n", cfn, pat, pat, tramp, cb_box, oj, oj, oj);
            }
            out << std::format("        free({});\n", pat);
            finish_void(); return;
        }
        if (lf == "register_worker") {
            std::string vn = emit_cstr(mc.args.size() > 0 ? &mc.args[0] : nullptr, "");
            std::string qn = emit_cstr(mc.args.size() > 1 ? &mc.args[1] : nullptr, "");
            const ir::MirFn* tfn = nullptr;
            std::string cl_v = "((cfire_closure_void){0})";
            if (mc.args.size() > 2) {
                (void)tako_extract_cb_fn(fi, fn, mc.args[2], tfn);
                cl_v = emit_operand(fi, fn, mc.args[2], out, mc.span, true);
            }
            std::string tramp = ensure_tako_async_tramp(tfn, true);
            std::string cb_box = fresh_tmp("_tkcb");
            out << std::format("        void* {} = cfire_tako_retain_cb({});\n", cb_box, cl_v);
            out << std::format("        tako_c_register_worker({} ? {} : \"\", {} ? {} : \"\", {}, {}); free({}); free({});\n", vn, vn, qn, qn, tramp, cb_box, vn, qn);
            finish_void(); return;
        }
        if (lf == "register_cron") {
            std::string vn = emit_cstr(mc.args.size() > 0 ? &mc.args[0] : nullptr, "");
            std::string sc = emit_cstr(mc.args.size() > 1 ? &mc.args[1] : nullptr, "");
            std::string sf = mc.args.size() > 2 ? emit_operand(fi, fn, mc.args[2], out, mc.span, false) : "false";
            const ir::MirFn* tfn = nullptr;
            std::string cl_v = "((cfire_closure_void){0})";
            if (mc.args.size() > 3) {
                (void)tako_extract_cb_fn(fi, fn, mc.args[3], tfn);
                cl_v = emit_operand(fi, fn, mc.args[3], out, mc.span, true);
            }
            std::string tramp = ensure_tako_async_tramp(tfn, false);
            std::string cb_box = fresh_tmp("_tkcb");
            out << std::format("        void* {} = cfire_tako_retain_cb({});\n", cb_box, cl_v);
            out << std::format("        tako_c_register_cron({} ? {} : \"\", {} ? {} : \"\", ({}) ? 1 : 0, {}, {}); free({}); free({});\n", vn, vn, sc, sc, sf, tramp, cb_box, vn, sc);
            finish_void(); return;
        }
        if (lf == "prepare_site_set") {
            std::string sk = emit_cstr(mc.args.size() > 0 ? &mc.args[0] : nullptr, "");
            std::string bd = emit_cstr(mc.args.size() > 1 ? &mc.args[1] : nullptr, "");
            std::string ov = emit_cstr(mc.args.size() > 2 ? &mc.args[2] : nullptr, "{}");
            std::string rv = fresh_tmp("_tkr");
            std::string bv = fresh_tmp("_tkb");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            out << std::format("        cfire_owned_str {} = cfire_tako_buf_to_str(tako_c_site_prepare_set({} ? {} : \"\", {} ? {} : \"\", {} ? {} : \"{{}}\"));\n", bv, sk, sk, bd, bd, ov, ov);
            out << std::format("        free({}); free({}); free({});\n", sk, bd, ov);
            out << std::format("        if ({}.ptr && strstr({}.ptr, \"\\\"ok\\\":false\") != NULL) {{ {}.is_ok = 0; {}.data.err = cfire_error_make(1, cfire_c11_str_view_of({})); }} else {{ {}.is_ok = 1; }}\n", bv, bv, rv, rv, bv, rv);
            out << std::format("        cfire_owned_str_free(&{});\n", bv);
            store_res(rv); return;
        }
        if (lf == "render_site_set") {
            std::string ctx = mc.args.size() > 0 ? emit_operand(fi, fn, mc.args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
            std::string sk = emit_cstr(mc.args.size() > 1 ? &mc.args[1] : nullptr, "");
            std::string tn = emit_cstr(mc.args.size() > 2 ? &mc.args[2] : nullptr, "");
            std::string wl = mc.args.size() > 3 ? emit_operand(fi, fn, mc.args[3], out, mc.span, false) : "false";
            std::string vm = emit_cstr(mc.args.size() > 4 ? &mc.args[4] : nullptr, "{}");
            std::string rv = fresh_tmp("_tkr");
            std::string tb = fresh_tmp("_tktb");
            out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
            out << std::format("        tako_buf_t {} = tako_c_site_render_set(({}).id, {} ? {} : \"\", {} ? {} : \"\", ({}) ? 1 : 0, {} ? {} : \"{{}}\");\n", tb, ctx, sk, sk, tn, tn, wl, vm, vm);
            out << std::format("        free({}); free({}); free({});\n", sk, tn, vm);
            out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"render failed\"); }} else {{ {}.is_ok = 1; {}.data.ok = cfire_tako_buf_to_str({}); }}\n", tb, rv, rv, tb, rv, rv, tb);
            store_res(rv); return;
        }
        if (lf == "serve") {
            if (!mc.args.empty()) {
                std::string so = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                std::string sv = fresh_tmp("_tksv");
                out << std::format("        cfire_tako_serve_opts {} = {};\n", sv, so);
                store_res(std::format("tako_c_serve({}.has_auth ? 1 : 0, {}.auth_providers.ptr ? {}.auth_providers.ptr : \"\", {}.has_bucket ? 1 : 0, {}.has_cron ? 1 : 0, {}.site_dir.ptr ? {}.site_dir.ptr : \"\", NULL)", sv, sv, sv, sv, sv, sv, sv));
            } else {
                store_res("tako_c_serve(0, \"\", 0, 0, \"\", NULL)");
            }
            return;
        }
        finish_void();
    }

    void emit_tako_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view mname,
        const std::optional<ir::MirOperand>& recv,
        const std::vector<ir::MirOperand>& args,
        frontend::TypeId owner_t,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto finish_void = [&]() { out << "        goto bb" << mc.next_bb << ";\n"; };
        auto emit_sv = [&](const ir::MirOperand* op, const char* def) -> std::string {
            if (!op) return std::format("((cfire_str_view){{ {}, {}u }})", c_escape_string(def), std::strlen(def));
            frontend::TypeId ot = operand_mir_type(fn, lmap, *op);
            return to_str_view_expr(emit_operand(fi, fn, *op, out, mc.span, false), ot);
        };
        auto emit_cstr = [&](const ir::MirOperand* op, const char* def) -> std::string {
            std::string sv = emit_sv(op, def);
            std::string cv = fresh_tmp("_tcs");
            out << std::format("        char* {} = cfire_tako_dup_cstr({});\n", cv, sv);
            return cv;
        };
        std::string rval = recv ? emit_operand(fi, fn, *recv, out, mc.span, false) : "0";
        auto recv_cstr = [&](const std::string& owned_expr) -> std::string {
            std::string cv = fresh_tmp("_trcs");
            out << std::format("        char* {} = cfire_tako_dup_cstr(cfire_c11_str_view_of({}));\n", cv, owned_expr);
            return cv;
        };
        auto emit_void_buf_res = [&](const std::string& tb_expr, const char* fallback) {
            std::string rv = fresh_tmp("_tkr");
            std::string tb = fresh_tmp("_tktb");
            out << std::format("        {} {} = {{0}};\n        tako_buf_t {} = {};\n", c_type_name(dst_t), rv, tb, tb_expr);
            out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"{}\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, fallback, tb, rv);
            store_res(rv);
        };
        auto elem_t_of = [&](frontend::TypeId tid) -> frontend::TypeId {
            const auto& td = tt_.get(tid);
            if (!td.type_args.empty() && td.type_args[0].is_valid()) return td.type_args[0];
            if (td.elem_type.is_valid() && !td.elem_type.is_unknown()) return td.elem_type;
            return frontend::TypeId::Str();
        };

        // S3Service
        if (is_tako_s3_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "CreateBucket") {
                std::string bn = emit_sv(args.empty() ? nullptr : &args[0], "");
                out << std::format("        cfire_tako_s3_create_bucket({}, {});\n", rval, bn);
                store_res(std::format("(({}){{ .is_ok = 1 }})", c_type_name(dst_t))); return;
            }
            if (mname == "PutObject") {
                std::string bn = emit_sv(args.size() > 0 ? &args[0] : nullptr, "");
                std::string ky = emit_sv(args.size() > 1 ? &args[1] : nullptr, "");
                std::string dt = emit_sv(args.size() > 2 ? &args[2] : nullptr, "");
                std::string ct = emit_sv(args.size() > 3 ? &args[3] : nullptr, "application/octet-stream");
                std::string rv = fresh_tmp("_tkr");
                out << std::format("        {} {} = {{0}}; {}.is_ok = 1; {}.data.ok = cfire_tako_s3_put_object({}, {}, {}, {}, {});\n", c_type_name(dst_t), rv, rv, rv, rval, bn, ky, dt, ct);
                store_res(rv); return;
            }
            if (mname == "GetObject") {
                std::string bn = emit_sv(args.size() > 0 ? &args[0] : nullptr, "");
                std::string ky = emit_sv(args.size() > 1 ? &args[1] : nullptr, "");
                std::string rv = fresh_tmp("_tkr");
                out << std::format("        {} {} = {{0}}; {}.is_ok = cfire_tako_s3_get_object({}, {}, {}, &{}.data.ok, &{}.data.err) ? 1 : 0;\n", c_type_name(dst_t), rv, rv, rval, bn, ky, rv, rv);
                store_res(rv); return;
            }
        }
        // SQSService
        if (is_tako_sqs_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "CreateQueue") {
                std::string qn = emit_sv(args.empty() ? nullptr : &args[0], "");
                std::string rv = fresh_tmp("_tkr");
                out << std::format("        {} {} = {{0}}; {}.is_ok = 1; {}.data.ok = cfire_tako_sqs_create_queue({}, {});\n", c_type_name(dst_t), rv, rv, rv, rval, qn);
                store_res(rv); return;
            }
            if (mname == "SendMessage") {
                std::string u = emit_sv(args.size() > 0 ? &args[0] : nullptr, "");
                std::string b = emit_sv(args.size() > 1 ? &args[1] : nullptr, "");
                std::string rv = fresh_tmp("_tkr");
                out << std::format("        {} {} = {{0}}; {}.is_ok = 1; {}.data.ok = cfire_tako_sqs_send_message({}, {}, {});\n", c_type_name(dst_t), rv, rv, rv, rval, u, b);
                store_res(rv); return;
            }
            if (mname == "ReceiveMessages") {
                std::string u = emit_sv(args.size() > 0 ? &args[0] : nullptr, "");
                std::string mx = args.size() > 1 ? emit_operand(fi, fn, args[1], out, mc.span, false) : "1";
                std::string rv = fresh_tmp("_tkr");
                out << std::format("        {} {} = {{0}}; {}.is_ok = 1; {}.data.ok = cfire_tako_sqs_receive({}, {}, (int32_t)({}));\n", c_type_name(dst_t), rv, rv, rv, rval, u, mx);
                store_res(rv); return;
            }
        }
        // TestApp
        if (is_tako_testapp_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "close") { out << std::format("        cfire_tako_testapp_close({});\n", rval); finish_void(); return; }
            if (mname == "ctx") {
                if (!args.empty()) {
                    std::string u = emit_operand(fi, fn, args[0], out, mc.span, true);
                    store_res(std::format("((cfire_tako_ctx){{ .id = 0u, .has_user = true, .current_user = {}, .request_host = {{ NULL, 0u, 0u }} }})", u));
                } else {
                    store_res("((cfire_tako_ctx){0})");
                }
                return;
            }
            if (mname == "sign_in") {
                std::string ns = emit_sv(args.empty() ? nullptr : &args[0], "");
                std::string nv = fresh_tmp("_tku");
                out << std::format("        cfire_str_view {} = {};\n", nv, ns);
                store_res(std::format("((cfire_tako_user){{ .id = cfire_owned_str_copy({}.ptr ? {}.ptr : \"\", {}.len), .email = cfire_tako_str_concat_parts({}, (cfire_str_view){{ \"@example.test\", 13u }}, (cfire_str_view){{ \"\", 0u }}), .name = cfire_owned_str_copy({}.ptr ? {}.ptr : \"\", {}.len), .provider = cfire_owned_str_copy(\"test\", 4u), .roles = {{ NULL, 0u, 0u }} }})", nv, nv, nv, nv, nv, nv, nv));
                return;
            }
            if (mname == "set_secret") {
                std::string k = emit_cstr(args.size() > 0 ? &args[0] : nullptr, "");
                std::string v = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                out << std::format("#ifndef CFIRE_HAS_LIBTAKO\n        tako_c_local_set_secret({} ? {} : \"\", {} ? {} : \"\");\n#endif\n        free({}); free({});\n", k, k, v, v, k, v);
                finish_void(); return;
            }
            if (mname == "set_host") {
                std::string h = emit_cstr(args.empty() ? nullptr : &args[0], "");
                out << std::format("        if (({}) && ({})->app_id != 0u) tako_c_testapp_set_host(({})->app_id, {} ? {} : \"\"); free({});\n", rval, rval, rval, h, h, h);
                finish_void(); return;
            }
            if (mname == "advance") {
                std::string ms = args.empty() ? "0" : emit_operand(fi, fn, args[0], out, mc.span, false);
                out << std::format("        if (({}) && ({})->app_id != 0u) tako_c_testapp_advance_clock(({})->app_id, (int64_t)({}));\n", rval, rval, rval, ms);
                finish_void(); return;
            }
            if (mname == "fail_next") {
                std::string bk = emit_cstr(args.size() > 0 ? &args[0] : nullptr, "");
                std::string n = args.size() > 1 ? emit_operand(fi, fn, args[1], out, mc.span, false) : "1";
                out << std::format("        if (({}) && ({})->app_id != 0u) tako_c_testapp_fail_next(({})->app_id, {} ? {} : \"\", (int32_t)({})); free({});\n", rval, rval, rval, bk, bk, n, bk);
                finish_void(); return;
            }
            if (mname == "clear_faults") {
                out << std::format("        if (({}) && ({})->app_id != 0u) tako_c_testapp_clear_faults(({})->app_id);\n", rval, rval, rval);
                finish_void(); return;
            }
            if (mname == "drain" || mname == "drain_queues") {
                emit_void_buf_res(std::format("(({}) && ({})->app_id != 0u) ? tako_c_testapp_drain(({})->app_id) : (tako_buf_t){{0}}", rval, rval, rval), "drain failed");
                return;
            }
            if (mname == "advance_cron") {
                std::string nm = emit_cstr(args.empty() ? nullptr : &args[0], "");
                std::string rv = fresh_tmp("_tkr");
                out << std::format("        {} {} = {{0}}; if (({}) && ({})->app_id != 0u) {{ tako_buf_t _tb = tako_c_testapp_advance_cron(({})->app_id, {} ? {} : \"\"); if (_tb.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err(_tb, \"advance_cron failed\"); }} else {{ tako_c_free(_tb); {}.is_ok = 1; }} }} else {{ {}.is_ok = 1; }} free({});\n", c_type_name(dst_t), rv, rval, rval, rval, nm, nm, rv, rv, rv, rv, nm);
                store_res(rv); return;
            }
        }
        // Ctx
        if (is_tako_ctx_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "host") {
                std::string rv = fresh_tmp("_tkh");
                out << std::format("        cfire_owned_str {} = (({}).request_host.len > 0u) ? cfire_c11_str_copy_if_owned(({}).request_host) : cfire_tako_buf_to_str(tako_c_ctx_host(({}).id));\n", rv, rval, rval, rval);
                store_res(rv); return;
            }
            if (mname == "header" || mname == "req_header") {
                std::string nm = emit_sv(args.empty() ? nullptr : &args[0], "");
                store_res(std::format("cfire_tako_req_param_str(({}).id, \"header\", {})", rval, nm)); return;
            }
            if (mname == "user") {
                std::string rv = fresh_tmp("_tkou");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        if (({}).has_user) {{ {}.has_val = 1; {}.value = cfire_tako_user_clone(({}).current_user); }} else {{ tako_buf_t _ub = tako_c_ctx_user_json(({}).id); if (_ub.status == 0 && _ub.data) {{ {}.has_val = 1; {}.value.id = cfire_tako_buf_to_str(_ub); }} else {{ tako_c_free(_ub); }} }}\n", rval, rv, rv, rval, rval, rv, rv);
                store_res(rv); return;
            }
            if (mname == "now_unix") { store_res(std::format("tako_c_ctx_now_unix(({}).id)", rval)); return; }
            if (mname == "log_info") {
                std::string ms = emit_cstr(args.empty() ? nullptr : &args[0], "");
                out << std::format("        tako_c_ctx_log(({}).id, \"INFO\", {} ? {} : \"\", NULL); free({});\n", rval, ms, ms, ms);
                finish_void(); return;
            }
        }
        // HttpReq
        if (is_tako_http_req_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "path_string") { store_res(std::format("cfire_tako_req_param_str(({}).ctx_id, \"path\", {})", rval, emit_sv(args.empty() ? nullptr : &args[0], ""))); return; }
            if (mname == "header_string") { store_res(std::format("cfire_tako_req_param_str(({}).ctx_id, \"header\", {})", rval, emit_sv(args.empty() ? nullptr : &args[0], ""))); return; }
            if (mname == "form_string") {
                std::string nm = emit_sv(args.empty() ? nullptr : &args[0], "");
                std::string s = fresh_tmp("_tkfs");
                std::string nv = fresh_tmp("_tkfn");
                out << std::format("        cfire_str_view {} = {};\n        cfire_owned_str {} = cfire_tako_req_param_str(({}).ctx_id, \"form\", {});\n        if ({}.len == 0u) {{ cfire_owned_str_free(&{}); {} = cfire_tako_parse_query_param(cfire_c11_str_view_of(({}).body), {}); }}\n", nv, nm, s, rval, nv, s, s, s, rval, nv);
                store_res(s); return;
            }
            if (mname == "query_string" || mname == "query_bool" || mname == "query_i64" || mname == "query_f64") {
                std::string nm = emit_sv(args.empty() ? nullptr : &args[0], "");
                std::string s = fresh_tmp("_tkqs");
                std::string nv = fresh_tmp("_tkqn");
                out << std::format("        cfire_str_view {} = {};\n        cfire_owned_str {} = cfire_tako_req_param_str(({}).ctx_id, \"query\", {});\n        if ({}.len == 0u) {{ cfire_owned_str_free(&{}); {} = cfire_tako_parse_query_param(cfire_c11_str_view_of(({}).raw_query), {}); }}\n", nv, nm, s, rval, nv, s, s, s, rval, nv);
                if (mname == "query_string") { store_res(s); return; }
                std::string rv = fresh_tmp("_tkqv");
                if (mname == "query_bool") {
                    out << std::format("        bool {} = ({}.ptr && (strcmp({}.ptr, \"true\") == 0 || strcmp({}.ptr, \"1\") == 0 || strcmp({}.ptr, \"yes\") == 0)); cfire_owned_str_free(&{});\n", rv, s, s, s, s, s);
                } else if (mname == "query_i64") {
                    out << std::format("        int64_t {} = ({}.ptr && {}.len > 0u) ? (int64_t)strtoll({}.ptr, NULL, 10) : 0; cfire_owned_str_free(&{});\n", rv, s, s, s, s);
                } else {
                    out << std::format("        double {} = ({}.ptr && {}.len > 0u) ? strtod({}.ptr, NULL) : 0.0; cfire_owned_str_free(&{});\n", rv, s, s, s, s);
                }
                store_res(rv); return;
            }
        }
        // WebhookReq
        if (is_tako_webhook_req_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "header_string") {
                std::string nm = emit_cstr(args.empty() ? nullptr : &args[0], "");
                std::string rv = fresh_tmp("_tkwh");
                out << std::format("        cfire_owned_str {} = (({}).ctx_id != 0u) ? cfire_tako_buf_to_str(tako_c_req_header(({}).ctx_id, {} ? {} : \"\")) : (cfire_owned_str){{ NULL, 0u, 0u }}; free({});\n", rv, rval, rval, nm, nm, nm);
                store_res(rv); return;
            }
            if (mname == "path_string") { store_res(std::format("cfire_tako_req_param_str(({}).ctx_id, \"path\", {})", rval, emit_sv(args.empty() ? nullptr : &args[0], ""))); return; }
            if (mname == "query_string") { store_res(std::format("cfire_tako_parse_query_param(cfire_c11_str_view_of(({}).raw_query), {})", rval, emit_sv(args.empty() ? nullptr : &args[0], ""))); return; }
        }
        // Entity[T]
        if (is_tako_entity_type(tt_, owner_t, mir_.cf_types)) {
            frontend::TypeId et = elem_t_of(owner_t);
            if (mname == "query") {
                store_res(std::format("((cfire_tako_query){{ .kind = cfire_c11_str_copy_if_owned(({}).name), .limit = 0, .order = {{ NULL, 0u, 0u }}, .filters = {{ NULL, 0u, 0u }} }})", rval));
                return;
            }
            if (mname == "get") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string id = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string en = recv_cstr(std::format("({}).name", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb"), js = fresh_tmp("_tkjs"), jv = fresh_tmp("_tkjv");
                std::string pfn = ensure_json_parse_helper(et);
                out << std::format("        {} {} = {{0}};\n        tako_buf_t {} = tako_c_entity_get(({}).id, {} ? {} : \"\", {} ? {} : \"\"); free({}); free({});\n", c_type_name(dst_t), rv, tb, ctx, en, en, id, id, en, id);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"not found\"); }} else {{ cfire_owned_str {} = cfire_tako_buf_to_str({}); cfire_json_value {} = {{ NULL }}; if (cfire_json_parse_dynamic(cfire_c11_str_view_of({}), &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = ({}({}, (cfire_str_view){{ \"\", 0u }}, &{}.data.ok, &{}.data.err) == CFIRE_OK) ? 1 : 0; cfire_json_release(&{}); }} cfire_owned_str_free(&{}); }}\n",
                    tb, rv, rv, tb, js, tb, jv, js, jv, rv, rv, pfn, jv, rv, rv, jv, js);
                store_res(rv); return;
            }
            if (mname == "put") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                bool has_id = args.size() >= 3;
                const ir::MirOperand* val_op = has_id ? &args[2] : (args.size() > 1 ? &args[1] : nullptr);
                frontend::TypeId vt = val_op ? operand_mir_type(fn, lmap, *val_op) : et;
                std::string sfn = ensure_json_stringify_helper(vt);
                std::string val = val_op ? emit_operand(fi, fn, *val_op, out, mc.span, false) : "0";
                std::string jb = fresh_tmp("_tkjb"), js = fresh_tmp("_tkjs"), id = fresh_tmp("_tkid"), en = recv_cstr(std::format("({}).name", rval));
                out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n        {}(&{}, {});\n        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&{});\n", jb, sfn, jb, val, js, jb);
                if (has_id) {
                    std::string id_sv = emit_sv(&args[1], "");
                    out << std::format("        char* {} = cfire_tako_dup_cstr({});\n", id, id_sv);
                } else {
                    std::string ido = fresh_tmp("_tkido");
                    out << std::format("        cfire_owned_str {} = cfire_tako_extract_entity_id(cfire_c11_str_view_of({}));\n        char* {} = cfire_tako_dup_cstr(cfire_c11_str_view_of({})); cfire_owned_str_free(&{});\n", ido, js, id, ido, ido);
                }
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_entity_put(({}).id, {} ? {} : \"\", {} ? {} : \"\", {}.ptr ? {}.ptr : \"\", (int32_t){}.len); free({}); free({}); cfire_owned_str_free(&{});\n", c_type_name(dst_t), rv, tb, ctx, en, en, id, id, js, js, js, en, id, js);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
            if (mname == "remove" || mname == "del" || mname == "delete_entity") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string id = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string en = recv_cstr(std::format("({}).name", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_entity_delete(({}).id, {} ? {} : \"\", {} ? {} : \"\"); free({}); free({});\n", c_type_name(dst_t), rv, tb, ctx, en, en, id, id, en, id);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
            if (mname == "tx") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                const ir::MirFn* tfn = nullptr;
                std::string cl_v = "((cfire_closure_void){0})";
                if (args.size() > 1) {
                    (void)tako_extract_cb_fn(fi, fn, args[1], tfn);
                    cl_v = emit_operand(fi, fn, args[1], out, mc.span, false);
                }
                std::string tramp = ensure_tako_tx_tramp(tfn);
                std::string en = recv_cstr(std::format("({}).name", rval));
                std::string xc = fresh_tmp("_tkxc");
                out << std::format("        {}_ctx {} = {{ .cl = {}, .entity_name = cfire_c11_str_view_of(({}).name) }};\n", tramp, xc, cl_v, rval);
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_entity_tx(({}).id, {} ? {} : \"\", {}, &{}); free({});\n", c_type_name(dst_t), rv, tb, ctx, en, en, tramp, xc, en);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
        }
        // Tx[T]
        if (is_tako_tx_type(tt_, owner_t, mir_.cf_types)) {
            frontend::TypeId et = elem_t_of(owner_t);
            if (mname == "get") {
                std::string id = emit_cstr(args.empty() ? nullptr : &args[0], "");
                std::string en = recv_cstr(std::format("({}).entity_name", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb"), js = fresh_tmp("_tkjs"), jv = fresh_tmp("_tkjv");
                std::string pfn = ensure_json_parse_helper(et);
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_tx_get(({}).tx_id, {} ? {} : \"\", {} ? {} : \"\"); free({}); free({});\n", c_type_name(dst_t), rv, tb, rval, en, en, id, id, en, id);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ cfire_owned_str {} = cfire_tako_buf_to_str({}); cfire_json_value {} = {{ NULL }}; if (cfire_json_parse_dynamic(cfire_c11_str_view_of({}), &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = ({}({}, (cfire_str_view){{ \"\", 0u }}, &{}.data.ok, &{}.data.err) == CFIRE_OK) ? 1 : 0; cfire_json_release(&{}); }} cfire_owned_str_free(&{}); }}\n",
                    tb, rv, rv, tb, js, tb, jv, js, jv, rv, rv, pfn, jv, rv, rv, jv, js);
                store_res(rv); return;
            }
            if (mname == "put") {
                bool has_id = args.size() >= 2;
                const ir::MirOperand* val_op = has_id ? &args[1] : (args.empty() ? nullptr : &args[0]);
                frontend::TypeId vt = val_op ? operand_mir_type(fn, lmap, *val_op) : et;
                std::string sfn = ensure_json_stringify_helper(vt);
                std::string val = val_op ? emit_operand(fi, fn, *val_op, out, mc.span, false) : "0";
                std::string jb = fresh_tmp("_tkjb"), js = fresh_tmp("_tkjs"), id = fresh_tmp("_tkid"), en = recv_cstr(std::format("({}).entity_name", rval));
                out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n        {}(&{}, {});\n        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&{});\n", jb, sfn, jb, val, js, jb);
                if (has_id) {
                    std::string id_sv = emit_sv(&args[0], "");
                    out << std::format("        char* {} = cfire_tako_dup_cstr({});\n", id, id_sv);
                } else {
                    std::string ido = fresh_tmp("_tkido");
                    out << std::format("        cfire_owned_str {} = cfire_tako_extract_entity_id(cfire_c11_str_view_of({}));\n        char* {} = cfire_tako_dup_cstr(cfire_c11_str_view_of({})); cfire_owned_str_free(&{});\n", ido, js, id, ido, ido);
                }
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_tx_put(({}).tx_id, {} ? {} : \"\", {} ? {} : \"\", {}.ptr ? {}.ptr : \"\", (int32_t){}.len); free({}); free({}); cfire_owned_str_free(&{});\n", c_type_name(dst_t), rv, tb, rval, en, en, id, id, js, js, js, en, id, js);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
            if (mname == "remove" || mname == "del" || mname == "delete_entity") {
                std::string id = emit_cstr(args.empty() ? nullptr : &args[0], "");
                std::string en = recv_cstr(std::format("({}).entity_name", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_tx_delete(({}).tx_id, {} ? {} : \"\", {} ? {} : \"\"); free({}); free({});\n", c_type_name(dst_t), rv, tb, rval, en, en, id, id, en, id);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
        }
        // Query[T]
        if (is_tako_query_type(tt_, owner_t, mir_.cf_types)) {
            frontend::TypeId et = elem_t_of(owner_t);
            if (mname == "where") {
                std::string qv = fresh_tmp("_tkq");
                out << std::format("        cfire_tako_query {} = cfire_tako_query_clone({});\n", qv, rval);
                std::string f = emit_sv(args.size() > 0 ? &args[0] : nullptr, "");
                std::string op = emit_sv(args.size() > 1 ? &args[1] : nullptr, "==");
                if (args.size() > 2) {
                    frontend::TypeId vt = operand_mir_type(fn, lmap, args[2]);
                    std::string sfn = ensure_json_stringify_helper(vt);
                    std::string val = emit_operand(fi, fn, args[2], out, mc.span, false);
                    std::string jb = fresh_tmp("_tkjb");
                    out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n        {}(&{}, {});\n", jb, sfn, jb, val);
                    out << std::format("        cfire_tako_query_add_filter(&{}, {}, {}, cfire_c11_fmt_buf_finish(&{}));\n", qv, f, op, jb);
                }
                store_res(qv); return;
            }
            if (mname == "order_by") {
                std::string qv = fresh_tmp("_tkq");
                std::string f = emit_sv(args.empty() ? nullptr : &args[0], "");
                out << std::format("        cfire_tako_query {} = cfire_tako_query_clone({});\n        cfire_owned_str_free(&{}.order);\n        cfire_str_view _osv = {}; {}.order = cfire_owned_str_copy(_osv.ptr ? _osv.ptr : \"\", _osv.len);\n", qv, rval, qv, f, qv);
                store_res(qv); return;
            }
            if (mname == "limit") {
                std::string qv = fresh_tmp("_tkq");
                std::string n = args.empty() ? "0" : emit_operand(fi, fn, args[0], out, mc.span, false);
                out << std::format("        cfire_tako_query {} = cfire_tako_query_clone({});\n        {}.limit = (int32_t)({});\n", qv, rval, qv, n);
                store_res(qv); return;
            }
            if (mname == "all") {
                std::string ctx = args.empty() ? "((cfire_tako_ctx){0})" : emit_operand(fi, fn, args[0], out, mc.span, false);
                std::string spec = fresh_tmp("_tksp"), kn = recv_cstr(std::format("({}).kind", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb"), js = fresh_tmp("_tkjs"), jv = fresh_tmp("_tkjv");
                frontend::TypeId slice_t = const_cast<frontend::TypeTable&>(tt_).make_slice(et);
                std::string pfn = ensure_json_parse_helper(slice_t);
                out << std::format("        cfire_owned_str {} = cfire_tako_query_build_spec(&({}));\n", spec, rval);
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_entity_query(({}).id, {} ? {} : \"\", {}.ptr ? {}.ptr : \"{{}}\"); free({}); cfire_owned_str_free(&{});\n", c_type_name(dst_t), rv, tb, ctx, kn, kn, spec, spec, kn, spec);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else if (!{}.data || {}.len <= 0) {{ tako_c_free({}); {}.is_ok = 1; }} else {{ cfire_owned_str {} = cfire_tako_buf_to_str({}); cfire_json_value {} = {{ NULL }}; if (cfire_json_parse_dynamic(cfire_c11_str_view_of({}), &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = ({}({}, (cfire_str_view){{ \"\", 0u }}, &{}.data.ok, &{}.data.err) == CFIRE_OK) ? 1 : 0; cfire_json_release(&{}); }} cfire_owned_str_free(&{}); }}\n",
                    tb, rv, rv, tb, tb, tb, tb, rv, js, tb, jv, js, jv, rv, rv, pfn, jv, rv, rv, jv, js);
                store_res(rv); return;
            }
        }
        // Bucket
        if (is_tako_bucket_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "put") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string ky = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string dt = emit_sv(args.size() > 2 ? &args[2] : nullptr, "");
                std::string ct = emit_cstr(args.size() > 3 ? &args[3] : nullptr, "application/octet-stream");
                std::string bn = recv_cstr(std::format("({}).name", rval));
                std::string dv = fresh_tmp("_tkbd");
                out << std::format("        cfire_str_view {} = {};\n", dv, dt);
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_bucket_put(({}).id, {} ? {} : \"\", {} ? {} : \"\", {}.ptr ? {}.ptr : \"\", (int32_t){}.len, {} ? {} : \"application/octet-stream\"); free({}); free({}); free({});\n", c_type_name(dst_t), rv, tb, ctx, bn, bn, ky, ky, dv, dv, dv, ct, ct, bn, ky, ct);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
            if (mname == "get") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string ky = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string bn = recv_cstr(std::format("({}).name", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_bucket_get(({}).id, {} ? {} : \"\", {} ? {} : \"\"); free({}); free({});\n", c_type_name(dst_t), rv, tb, ctx, bn, bn, ky, ky, bn, ky);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"not found\"); }} else {{ {}.is_ok = 1; {}.data.ok.data = cfire_tako_buf_to_str({}); {}.data.ok.content_type = cfire_owned_str_copy(\"application/octet-stream\", 24u); }}\n", tb, rv, rv, tb, rv, rv, tb, rv);
                store_res(rv); return;
            }
            if (mname == "remove") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string ky = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string bn = recv_cstr(std::format("({}).name", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_bucket_delete(({}).id, {} ? {} : \"\", {} ? {} : \"\"); free({}); free({});\n", c_type_name(dst_t), rv, tb, ctx, bn, bn, ky, ky, bn, ky);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
            if (mname == "signed_url") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string ky = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string md = emit_cstr(args.size() > 2 ? &args[2] : nullptr, "GET");
                std::string ttl = args.size() > 3 ? emit_operand(fi, fn, args[3], out, mc.span, false) : "900";
                std::string ct = emit_cstr(args.size() > 4 ? &args[4] : nullptr, "");
                std::string bn = recv_cstr(std::format("({}).name", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_bucket_signed_url(({}).id, {} ? {} : \"\", {} ? {} : \"\", {} ? {} : \"GET\", {} ? {} : \"\", (int32_t)({})); free({}); free({}); free({}); free({});\n", c_type_name(dst_t), rv, tb, ctx, bn, bn, ky, ky, md, md, ct, ct, ttl, bn, ky, md, ct);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ {}.is_ok = 1; {}.data.ok = cfire_tako_buf_to_str({}); }}\n", tb, rv, rv, tb, rv, rv, tb);
                store_res(rv); return;
            }
        }
        // Disk
        if (is_tako_disk_type(tt_, owner_t, mir_.cf_types)) {
            if (mname == "path") {
                std::string rel = emit_sv(args.size() > 1 ? &args[1] : nullptr, "");
                std::string p1 = fresh_tmp("_tkdp");
                out << std::format("        cfire_owned_str {} = cfire_tako_str_concat_parts((cfire_str_view){{ \"/mnt/tako/\", 10u }}, cfire_c11_str_view_of(({}).name), (cfire_str_view){{ \"/\", 1u }});\n", p1, rval);
                std::string p2 = fresh_tmp("_tkdp2");
                out << std::format("        cfire_owned_str {} = cfire_tako_str_concat_parts(cfire_c11_str_view_of({}), {}, (cfire_str_view){{ \"\", 0u }}); cfire_owned_str_free(&{});\n", p2, p1, rel, p1);
                store_res(p2); return;
            }
            if (mname == "read_file") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string rel = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string bn = fresh_tmp("_tkdb");
                out << std::format("        cfire_owned_str {} = cfire_tako_str_concat_parts((cfire_str_view){{ \"disk:\", 5u }}, cfire_c11_str_view_of(({}).name), (cfire_str_view){{ \"\", 0u }});\n", bn, rval);
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_bucket_get(({}).id, {}.ptr ? {}.ptr : \"\", {} ? {} : \"\"); free({}); cfire_owned_str_free(&{});\n", c_type_name(dst_t), rv, tb, ctx, bn, bn, rel, rel, rel, bn);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"not found\"); }} else {{ {}.is_ok = 1; {}.data.ok = cfire_tako_buf_to_str({}); }}\n", tb, rv, rv, tb, rv, rv, tb);
                store_res(rv); return;
            }
            if (mname == "write_file") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string rel = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string dt = emit_sv(args.size() > 2 ? &args[2] : nullptr, "");
                std::string bn = fresh_tmp("_tkdb"), dv = fresh_tmp("_tkdd");
                out << std::format("        cfire_str_view {} = {};\n        cfire_owned_str {} = cfire_tako_str_concat_parts((cfire_str_view){{ \"disk:\", 5u }}, cfire_c11_str_view_of(({}).name), (cfire_str_view){{ \"\", 0u }});\n", dv, dt, bn, rval);
                std::string rv = fresh_tmp("_tkr");
                out << std::format("        {} {} = {{0}}; if (({}).opts.read_only) {{ {}.is_ok = 0; {}.data.err = cfire_error_make(1, (cfire_str_view){{ \"write to read-only disk\", 23u }}); }} else {{ tako_buf_t _tb = tako_c_bucket_put(({}).id, {}.ptr ? {}.ptr : \"\", {} ? {} : \"\", {}.ptr ? {}.ptr : \"\", (int32_t){}.len, \"application/octet-stream\"); if (_tb.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err(_tb, \"error\"); }} else {{ tako_c_free(_tb); {}.is_ok = 1; }} }} free({}); cfire_owned_str_free(&{});\n",
                    c_type_name(dst_t), rv, rval, rv, rv, ctx, bn, bn, rel, rel, dv, dv, dv, rv, rv, rv, rel, bn);
                store_res(rv); return;
            }
            if (mname == "remove") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string rel = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string bn = fresh_tmp("_tkdb");
                out << std::format("        cfire_owned_str {} = cfire_tako_str_concat_parts((cfire_str_view){{ \"disk:\", 5u }}, cfire_c11_str_view_of(({}).name), (cfire_str_view){{ \"\", 0u }});\n", bn, rval);
                std::string rv = fresh_tmp("_tkr");
                out << std::format("        {} {} = {{0}}; if (({}).opts.read_only) {{ {}.is_ok = 0; {}.data.err = cfire_error_make(1, (cfire_str_view){{ \"write to read-only disk\", 23u }}); }} else {{ tako_buf_t _tb = tako_c_bucket_delete(({}).id, {}.ptr ? {}.ptr : \"\", {} ? {} : \"\"); if (_tb.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err(_tb, \"error\"); }} else {{ tako_c_free(_tb); {}.is_ok = 1; }} }} free({}); cfire_owned_str_free(&{});\n",
                    c_type_name(dst_t), rv, rval, rv, rv, ctx, bn, bn, rel, rel, rv, rv, rv, rel, bn);
                store_res(rv); return;
            }
        }
        // Queue[T] / Topic[T] / Job[T]
        if (is_tako_queue_type(tt_, owner_t, mir_.cf_types) ||
            is_tako_topic_type(tt_, owner_t, mir_.cf_types) ||
            is_tako_job_type(tt_, owner_t, mir_.cf_types)) {
            std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
            frontend::TypeId vt = args.size() > 1 ? operand_mir_type(fn, lmap, args[1]) : elem_t_of(owner_t);
            std::string sfn = ensure_json_stringify_helper(vt);
            std::string val = args.size() > 1 ? emit_operand(fi, fn, args[1], out, mc.span, false) : "0";
            std::string delay = args.size() > 2 ? emit_operand(fi, fn, args[2], out, mc.span, false) : "0";
            std::string jb = fresh_tmp("_tkjb"), js = fresh_tmp("_tkjs"), nm = recv_cstr(std::format("({}).name", rval));
            out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n        {}(&{}, {});\n        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&{});\n", jb, sfn, jb, val, js, jb);
            std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
            if (is_tako_topic_type(tt_, owner_t, mir_.cf_types)) {
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_topic_publish(({}).id, {} ? {} : \"\", {}.ptr ? {}.ptr : \"\", (int32_t){}.len); free({}); cfire_owned_str_free(&{});\n", c_type_name(dst_t), rv, tb, ctx, nm, nm, js, js, js, nm, js);
            } else {
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_queue_publish(({}).id, {} ? {} : \"\", {}.ptr ? {}.ptr : \"\", (int32_t){}.len, (int32_t)({})); free({}); cfire_owned_str_free(&{});\n", c_type_name(dst_t), rv, tb, ctx, nm, nm, js, js, js, delay, nm, js);
            }
            if (is_tako_job_type(tt_, owner_t, mir_.cf_types) && mname == "start") {
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; {}.data.ok = cfire_owned_str_copy(\"job_exec_1\", 10u); }}\n", tb, rv, rv, tb, tb, rv, rv);
            } else {
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
            }
            store_res(rv); return;
        }
        // Cache[T]
        if (is_tako_cache_type(tt_, owner_t, mir_.cf_types)) {
            frontend::TypeId et = elem_t_of(owner_t);
            if (mname == "get") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string ky = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string nm = recv_cstr(std::format("({}).name", rval));
                std::string rv = fresh_tmp("_tko"), tb = fresh_tmp("_tktb"), js = fresh_tmp("_tkjs"), jv = fresh_tmp("_tkjv"), ce = fresh_tmp("_tkce");
                std::string pfn = ensure_json_parse_helper(et);
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_cache_get(({}).id, {} ? {} : \"\", {} ? {} : \"\"); free({}); free({});\n", c_type_name(dst_t), rv, tb, ctx, nm, nm, ky, ky, nm, ky);
                out << std::format("        if ({}.status == 0 && {}.data) {{ cfire_owned_str {} = cfire_tako_buf_to_str({}); cfire_json_value {} = {{ NULL }}; cfire_error {} = {{0}}; if (cfire_json_parse_dynamic(cfire_c11_str_view_of({}), &{}, &{}) == CFIRE_OK) {{ if ({}({}, (cfire_str_view){{ \"\", 0u }}, &{}.value, &{}) == CFIRE_OK) {{ {}.has_val = 1; }} cfire_json_release(&{}); }} cfire_error_free(&{}); cfire_owned_str_free(&{}); }} else {{ tako_c_free({}); }}\n",
                    tb, tb, js, tb, jv, ce, js, jv, ce, pfn, jv, rv, ce, rv, jv, ce, js, tb);
                store_res(rv); return;
            }
            if (mname == "set") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string ky = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                frontend::TypeId vt = args.size() > 2 ? operand_mir_type(fn, lmap, args[2]) : et;
                std::string sfn = ensure_json_stringify_helper(vt);
                std::string val = args.size() > 2 ? emit_operand(fi, fn, args[2], out, mc.span, false) : "0";
                std::string ttl = args.size() > 3 ? emit_operand(fi, fn, args[3], out, mc.span, false) : "300";
                std::string jb = fresh_tmp("_tkjb"), js = fresh_tmp("_tkjs"), nm = recv_cstr(std::format("({}).name", rval));
                out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n        {}(&{}, {});\n        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&{});\n", jb, sfn, jb, val, js, jb);
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_cache_set(({}).id, {} ? {} : \"\", {} ? {} : \"\", {}.ptr ? {}.ptr : \"\", (int32_t){}.len, (int32_t)({})); free({}); free({}); cfire_owned_str_free(&{});\n", c_type_name(dst_t), rv, tb, ctx, nm, nm, ky, ky, js, js, js, ttl, nm, ky, js);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
            if (mname == "remove") {
                std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
                std::string ky = emit_cstr(args.size() > 1 ? &args[1] : nullptr, "");
                std::string nm = recv_cstr(std::format("({}).name", rval));
                std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
                out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_cache_delete(({}).id, {} ? {} : \"\", {} ? {} : \"\"); free({}); free({});\n", c_type_name(dst_t), rv, tb, ctx, nm, nm, ky, ky, nm, ky);
                out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
                store_res(rv); return;
            }
        }
        // Lock
        if (is_tako_lock_type(tt_, owner_t, mir_.cf_types) && mname == "with_lease") {
            std::string ctx = args.size() > 0 ? emit_operand(fi, fn, args[0], out, mc.span, false) : "((cfire_tako_ctx){0})";
            std::string ttl = args.size() > 1 ? emit_operand(fi, fn, args[1], out, mc.span, false) : "10";
            const ir::MirFn* tfn = nullptr;
            std::string cl_v = "((cfire_closure_void){0})";
            if (args.size() > 2) {
                (void)tako_extract_cb_fn(fi, fn, args[2], tfn);
                cl_v = emit_operand(fi, fn, args[2], out, mc.span, false);
            }
            std::string tramp = ensure_tako_lock_tramp(tfn);
            std::string cl_tmp = fresh_tmp("_tklc");
            std::string nm = recv_cstr(std::format("({}).name", rval));
            out << std::format("        cfire_closure_void {} = {};\n", cl_tmp, cl_v);
            std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
            out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_lock_with_lease(({}).id, {} ? {} : \"\", (int32_t)({}), {}, &{}); free({});\n", c_type_name(dst_t), rv, tb, ctx, nm, nm, ttl, tramp, cl_tmp, nm);
            out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"error\"); }} else {{ tako_c_free({}); {}.is_ok = 1; }}\n", tb, rv, rv, tb, tb, rv);
            store_res(rv); return;
        }
        // Secret
        if (is_tako_secret_type(tt_, owner_t, mir_.cf_types) && (mname == "get" || mname == "value")) {
            std::string ctx_id = (mname == "get" && !args.empty()) ? std::format("({}).id", emit_operand(fi, fn, args[0], out, mc.span, false)) : "0u";
            std::string nm = recv_cstr(std::format("({}).name", rval));
            std::string rv = fresh_tmp("_tkr"), tb = fresh_tmp("_tktb");
            out << std::format("        {} {} = {{0}}; tako_buf_t {} = tako_c_secret_get({}, {} ? {} : \"\"); free({});\n", c_type_name(dst_t), rv, tb, ctx_id, nm, nm, nm);
            out << std::format("        if ({}.status != 0) {{ {}.is_ok = 0; {}.data.err = cfire_tako_take_err({}, \"secret not set\"); }} else {{ {}.is_ok = 1; {}.data.ok = cfire_tako_buf_to_str({}); }}\n", tb, rv, rv, tb, rv, rv, tb);
            store_res(rv); return;
        }
        // Counter / Histogram
        if (is_tako_counter_type(tt_, owner_t, mir_.cf_types) && mname == "inc") {
            std::string ctx_id = "0u";
            std::string delta = "1";
            if (args.size() >= 2) {
                ctx_id = std::format("({}).id", emit_operand(fi, fn, args[0], out, mc.span, false));
                delta = emit_operand(fi, fn, args[1], out, mc.span, false);
            } else if (args.size() == 1) {
                if (is_tako_ctx_type(tt_, operand_mir_type(fn, lmap, args[0]), mir_.cf_types)) {
                    ctx_id = std::format("({}).id", emit_operand(fi, fn, args[0], out, mc.span, false));
                } else {
                    delta = emit_operand(fi, fn, args[0], out, mc.span, false);
                }
            }
            std::string nm = recv_cstr(std::format("({}).name", rval));
            out << std::format("        tako_c_metric_inc({}, {} ? {} : \"\", (int64_t)({})); free({});\n", ctx_id, nm, nm, delta, nm);
            finish_void(); return;
        }
        if (is_tako_histogram_type(tt_, owner_t, mir_.cf_types) && mname == "observe") {
            std::string ctx_id = "0u";
            std::string val = "0.0";
            if (args.size() >= 2) {
                ctx_id = std::format("({}).id", emit_operand(fi, fn, args[0], out, mc.span, false));
                val = emit_operand(fi, fn, args[1], out, mc.span, false);
            } else if (args.size() == 1) {
                val = emit_operand(fi, fn, args[0], out, mc.span, false);
            }
            std::string nm = recv_cstr(std::format("({}).name", rval));
            out << std::format("        tako_c_metric_observe({}, {} ? {} : \"\", (double)({})); free({});\n", ctx_id, nm, nm, val, nm);
            finish_void(); return;
        }
        finish_void();
    }

    void emit_call_term(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        frontend::TypeId dst_t = mc.dest ? place_mir_type(fn, lmap, *mc.dest) : frontend::TypeId::Void();
        std::string fesc = c_escape_string(mc.span.source_path);

        auto store_call_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                std::string coerced = expr;
                if (const auto* df = std::holds_alternative<ir::MirCallDirect>(mc.callee)
                        ? find_fn_by_sym(mir_, std::get<ir::MirCallDirect>(mc.callee).sym)
                        : nullptr) {
                    coerced = coerce_value_to_type(expr, df->return_type, dst_t);
                }
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, coerced, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };

        if (const auto* cd = std::get_if<ir::MirCallDirect>(&mc.callee)) {
            std::string_view sn = mir_.sym_name(cd->sym);
            if (is_supported_abi_intrinsic(sn)) {
                auto arg_s = [&](std::size_t idx) {
                    return idx < mc.args.size() ? emit_operand(fi, fn, mc.args[idx], out, mc.span, false) : std::string("0");
                };
                if (sn == "cfire::abi::empty_error" || sn == "cfire::abi::error") {
                    if (mc.args.empty()) store_call_res("((cfire_error){0})");
                    else {
                        std::string m = arg_s(0);
                        std::string c = (mc.args.size() > 1) ? arg_s(1) : "0";
                        store_call_res(std::format("cfire_error_make((cfire_status_t)({}), cfire_c11_str_view_of({}))", c, m));
                    }
                    return;
                }
                if (sn == "cfire::abi::ok") { store_call_res(std::format("((int32_t)({}) == CFIRE_OK)", arg_s(0))); return; }
                if (sn == "cfire::abi::view" || sn == "cfire::abi::str_view") {
                    store_call_res(std::format("cfire_c11_str_view_of({})", arg_s(0))); return;
                }
                if (sn == "cfire::abi::bytes_view") {
                    std::string v = arg_s(0);
                    frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                    if (at == frontend::TypeId::Str()) {
                        store_call_res(std::format("((cfire_bytes_view){{ (const uint8_t*)(({}).ptr), ({}).len }})", v, v));
                    } else if (tt_.get(at).kind == frontend::TypeKind::Borrow && tt_.get(at).elem_type == frontend::TypeId::Str()) {
                        store_call_res(std::format("((cfire_bytes_view){{ (const uint8_t*)(({}).ptr), ({}).len }})", v, v));
                    } else {
                        store_call_res(std::format("((cfire_bytes_view){{ (const uint8_t*)(({}).ptr), ({}).len }})", v, v));
                    }
                    return;
                }
                if (sn == "cfire::abi::bytes_mut_ptr") {
                    std::string v = arg_s(0);
                    store_call_res(std::format("((uint8_t*)(({}).ptr))", v)); return;
                }
                if (sn == "cfire::abi::owned_str_empty") { store_call_res("((cfire_owned_str){ (char*)\"\", 0u, 0u })"); return; }
                if (sn == "cfire::abi::owned_bytes_empty") { store_call_res("((cfire_owned_bytes){ NULL, 0u, 0u })"); return; }
                auto take_local_id = [](const ir::MirOperand& op) -> std::optional<ir::LocalId> {
                    if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) return cp->local;
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) return mv->local;
                    return std::nullopt;
                };
                if (sn == "cfire::abi::take_str" && !mc.args.empty()) {
                    if (auto lid = take_local_id(mc.args[0])) {
                        std::string a = local_addr_expr(fi, *lid);
                        std::string tv = fresh_tmp("_ts");
                        out << std::format("        cfire_owned_str {} = *{}; memset({}, 0, sizeof(*{}));\n", tv, a, a, a);
                        store_call_res(tv);
                    } else {
                        store_call_res(emit_operand(fi, fn, mc.args[0], out, mc.span, true));
                    }
                    return;
                }
                if (sn == "cfire::abi::take_bytes" && !mc.args.empty()) {
                    std::string tv = fresh_tmp("_ob");
                    if (auto lid = take_local_id(mc.args[0])) {
                        std::string a = local_addr_expr(fi, *lid);
                        out << std::format("        cfire_owned_bytes {} = *{}; memset({}, 0, sizeof(*{}));\n", tv, a, a, a);
                    } else {
                        std::string ob = emit_operand(fi, fn, mc.args[0], out, mc.span, true);
                        out << std::format("        cfire_owned_bytes {} = {};\n", tv, ob);
                    }
                    store_call_res(std::format("((cfire_owned_vec){{ (void*){}.ptr, {}.len, {}.cap }})", tv, tv, tv));
                    return;
                }
                if (sn == "cfire::abi::take_err" && !mc.args.empty()) {
                    if (auto lid = take_local_id(mc.args[0])) {
                        std::string a = local_addr_expr(fi, *lid);
                        std::string tv = fresh_tmp("_te");
                        out << std::format("        cfire_error {} = *{}; memset({}, 0, sizeof(*{}));\n", tv, a, a, a);
                        store_call_res(tv);
                    } else {
                        store_call_res(emit_operand(fi, fn, mc.args[0], out, mc.span, true));
                    }
                    return;
                }
                if (sn == "cfire::abi::null_handle") { store_call_res("((cfire_handle_t)NULL)"); return; }
                if (sn == "cfire::abi::is_null") { store_call_res(std::format("(({}) == NULL)", arg_s(0))); return; }
                if (sn == "cfire::abi::borrow_handle") { store_call_res(std::format("((cfire_handle_t)({}))", arg_s(0))); return; }
                if (sn == "cfire::abi::null_owned_str_ptr") { store_call_res("((cfire_owned_str*)NULL)"); return; }
                if (sn == "cfire::abi::to_str") { store_call_res(std::format("cfire_c11_str_materialize_view({})", arg_s(0))); return; }
                if (sn == "cfire::abi::to_sv") { store_call_res(std::format("cfire_c11_str_view_of({})", arg_s(0))); return; }
                if (sn == "cfire::abi::app_version") {
                    std::string v = plan_.version.empty() ? "0.0.0" : plan_.version;
                    store_call_res(std::format("cfire_c11_str_lit({}, {}u)", c_escape_string(v), v.size()));
                    return;
                }
                if (sn == "cfire::abi::app_build") {
                    std::string b = plan_.build_number.empty() ? "0" : plan_.build_number;
                    store_call_res(std::format("cfire_c11_str_lit({}, {}u)", c_escape_string(b), b.size()));
                    return;
                }
                if (sn == "cfire::abi::slice_data") { store_call_res(std::format("(({}).ptr)", arg_s(0))); return; }
                if (sn == "cfire::abi::slice_len") { store_call_res(std::format("((size_t)(({}).len))", arg_s(0))); return; }
                if (sn == "cfire::abi::str_slice") {
                    store_call_res(std::format("cfire_c11_str_slice_from_ptr({}, (size_t)({}))", arg_s(0), arg_s(1))); return;
                }
                if (sn == "cfire::abi::bytes_slice") {
                    store_call_res(std::format("cfire_c11_bytes_slice_from_ptr({}, (size_t)({}))", arg_s(0), arg_s(1))); return;
                }
                if (sn == "cfire::abi::str_views") {
                    store_call_res(std::format("cfire_c11_str_views_from_vec({})", arg_s(0))); return;
                }
                if (sn == "cfire::abi::str_views_ptr") {
                    store_call_res(std::format("((const cfire_str_view*)(({}).ptr))", arg_s(0))); return;
                }
                if (sn == "cfire::abi::f32_ptr") { store_call_res(std::format("((const float*)(({}).ptr))", arg_s(0))); return; }
                if (sn == "cfire::abi::f32_mut_ptr") { store_call_res(std::format("((float*)(({}).ptr))", arg_s(0))); return; }
                if (sn == "cfire::abi::take_f32_from_bytes" && !mc.args.empty()) {
                    std::string tv = fresh_tmp("_obf");
                    if (auto lid = take_local_id(mc.args[0])) {
                        std::string a = local_addr_expr(fi, *lid);
                        out << std::format("        cfire_owned_bytes {} = *{}; memset({}, 0, sizeof(*{}));\n", tv, a, a, a);
                    } else {
                        std::string ob = emit_operand(fi, fn, mc.args[0], out, mc.span, true);
                        out << std::format("        cfire_owned_bytes {} = {};\n", tv, ob);
                    }
                    store_call_res(std::format("cfire_c11_take_f32_from_bytes(&{})", tv));
                    return;
                }
                if (sn == "cfire::abi::unpack_str_list" && !mc.args.empty()) {
                    std::string tv = fresh_tmp("_obu");
                    if (auto lid = take_local_id(mc.args[0])) {
                        std::string a = local_addr_expr(fi, *lid);
                        out << std::format("        cfire_owned_bytes {} = *{}; memset({}, 0, sizeof(*{}));\n", tv, a, a, a);
                    } else {
                        std::string ob = emit_operand(fi, fn, mc.args[0], out, mc.span, true);
                        out << std::format("        cfire_owned_bytes {} = {};\n", tv, ob);
                    }
                    store_call_res(std::format("cfire_c11_unpack_str_list(&{})", tv));
                    return;
                }
                if (sn == "cfire::abi::os_exit") {
                    out << std::format("        exit((int)({}));\n", mc.args.empty() ? "0" : arg_s(0));
                    out << "        goto bb" << mc.next_bb << ";\n";
                    return;
                }
                if (sn == "cfire::abi::pipe_open" && mc.args.size() >= 3) {
                    std::string ord = arg_s(0), owr = arg_s(1), oerr = arg_s(2);
                    std::string fdv = fresh_tmp("_pfd");
                    std::string psv = fresh_tmp("_pst");
                    out << std::format("        int32_t {}[2] = {{-1, -1}};\n", fdv);
                    out << std::format("        cfire_status_t {} = cfire_os_pipe({}, {});\n", psv, fdv, oerr);
                    out << std::format("        if ({} == CFIRE_OK) {{ int32_t* _pr = (int32_t*)({}); if (_pr) *_pr = {}[0]; int32_t* _pw = (int32_t*)({}); if (_pw) *_pw = {}[1]; }}\n",
                        psv, ord, fdv, owr, fdv);
                    store_call_res(psv);
                    return;
                }
                if (sn == "cfire::abi::time_cal_field" && mc.args.size() >= 3) {
                    std::string us = arg_s(0), ofs = arg_s(1), wh = arg_s(2);
                    std::string calv = fresh_tmp("_cal");
                    std::string whv = fresh_tmp("_cwh");
                    std::string resv = fresh_tmp("_cres");
                    out << std::format("        cfire_time_calendar {} = cfire_time_calendar_from_utc((int64_t)({}), (int32_t)({}));\n", calv, us, ofs);
                    out << std::format("        int32_t {} = (int32_t)({});\n", whv, wh);
                    out << std::format("        int32_t {} = ({} == 0 ? {}.year : ({} == 1 ? {}.month : ({} == 2 ? {}.day : ({} == 3 ? {}.hour : ({} == 4 ? {}.minute : ({} == 5 ? {}.second : ({} == 6 ? {}.weekday : ({} == 7 ? {}.day_of_year : 0))))))));\n",
                        resv, whv, calv, whv, calv, whv, calv, whv, calv, whv, calv, whv, calv, whv, calv, whv, calv);
                    store_call_res(resv);
                    return;
                }
                if (sn == "cfire::abi::register_signal" && mc.args.size() >= 2) {
                    std::string sig_s = arg_s(0);
                    std::string cb_s = emit_operand(fi, fn, mc.args[1], out, mc.span, true);
                    std::string cbh = fresh_tmp("_scb");
                    out << std::format("        void* {} = cfire_c11_closure_heap_alloc({});\n", cbh, cb_s);
                    out << std::format("        if ({}) cfire_os_on_signal((int32_t)({}), cfire_c11_sig_trampoline, {}, cfire_c11_closure_heap_drop); "
                                       "else cfire_os_on_signal((int32_t)({}), NULL, NULL, NULL);\n",
                        cbh, sig_s, cbh, sig_s);
                    out << "        goto bb" << mc.next_bb << ";\n";
                    return;
                }
                if (sn == "cfire::abi::ctx_on_cancel" && mc.args.size() >= 2) {
                    std::string ctx_s = arg_s(0);
                    std::string cb_s = emit_operand(fi, fn, mc.args[1], out, mc.span, true);
                    store_call_res(std::format("cfire_ctx_on_cancel((cfire_handle_t)({}), {})", ctx_s, cb_s));
                    return;
                }
                if (sn == "cfire::abi::surface_run" && mc.args.size() >= 6) {
                    std::string ti = arg_s(0), wi = arg_s(1), hi = arg_s(2);
                    std::string f_cb = emit_operand(fi, fn, mc.args[3], out, mc.span, true);
                    std::string l_cb = emit_operand(fi, fn, mc.args[4], out, mc.span, true);
                    std::string oerr = arg_s(5);
                    std::string fh = fresh_tmp("_sfh"), lh = fresh_tmp("_slh");
                    out << std::format("        void* {} = cfire_c11_closure_heap_alloc({});\n", fh, f_cb);
                    out << std::format("        void* {} = cfire_c11_closure_heap_alloc({});\n", lh, l_cb);
                    store_call_res(std::format(
                        "cfire_surface_run({}, (int32_t)({}), (int32_t)({}), "
                        "{} ? cfire_c11_surface_frame_trampoline : NULL, {}, {} ? cfire_c11_closure_heap_drop : NULL, "
                        "{} ? cfire_c11_surface_life_trampoline : NULL, {}, {} ? cfire_c11_closure_heap_drop : NULL, {})",
                        ti, wi, hi, fh, fh, fh, lh, lh, lh, oerr));
                    return;
                }
                if (sn == "cfire::abi::write_f32_rgba" && mc.args.size() >= 5) {
                    out << std::format("        cfire_c11_write_f32_rgba({}, (float)({}), (float)({}), (float)({}), (float)({}));\n",
                        arg_s(0), arg_s(1), arg_s(2), arg_s(3), arg_s(4));
                    out << "        goto bb" << mc.next_bb << ";\n";
                    return;
                }
                if (sn == "cfire::abi::surface_set_custom_cpu_fallback" && mc.args.size() >= 2) {
                    std::string eid = arg_s(0);
                    std::string cb_s = emit_operand(fi, fn, mc.args[1], out, mc.span, true);
                    std::string eh = fresh_tmp("_seh");
                    out << std::format("        void* {} = cfire_c11_closure_heap_alloc({});\n", eh, cb_s);
                    out << std::format("        if ({}) cfire_surface_set_custom_cpu_fallback_scalars((int32_t)({}), cfire_c11_surface_eval_trampoline, {}, cfire_c11_closure_heap_drop); "
                                       "else cfire_surface_set_custom_cpu_fallback_scalars((int32_t)({}), NULL, NULL, NULL);\n",
                        eh, eid, eh, eid);
                    out << "        goto bb" << mc.next_bb << ";\n";
                    return;
                }
                if (sn == "cfire::abi::take_owned_str_array") {
                    store_call_res(std::format("cfire_c11_take_owned_str_array({}, (size_t)({}))", arg_s(0), arg_s(1)));
                    return;
                }
                if (sn == "cfire::abi::fs_stat_into" && mc.args.size() >= 7) {
                    std::string p = arg_s(0), osz = arg_s(1), omt = arg_s(2), omd = arg_s(3);
                    std::string odir = arg_s(4), osym = arg_s(5), oerr = arg_s(6);
                    std::string iv = fresh_tmp("_fsi");
                    std::string sv = fresh_tmp("_fss");
                    out << std::format("        cfire_fs_stat_info {} = {{0}};\n", iv);
                    out << std::format("        cfire_status_t {} = cfire_fs_stat({}, &{}, {});\n", sv, p, iv, oerr);
                    out << std::format("        if ({} == CFIRE_OK) {{\n", sv);
                    out << std::format("            uint64_t* _ps = (uint64_t*)({}); if (_ps) *_ps = {}.size;\n", osz, iv);
                    out << std::format("            int64_t* _pm = (int64_t*)({}); if (_pm) *_pm = {}.mtime_ms;\n", omt, iv);
                    out << std::format("            uint32_t* _po = (uint32_t*)({}); if (_po) *_po = {}.mode;\n", omd, iv);
                    out << std::format("            bool* _pd = (bool*)({}); if (_pd) *_pd = ({}.is_dir != 0);\n", odir, iv);
                    out << std::format("            bool* _py = (bool*)({}); if (_py) *_py = ({}.is_symlink != 0);\n", osym, iv);
                    out << "        }\n";
                    store_call_res(sv);
                    return;
                }
                if (sn == "cfire::str_from_bytes_unchecked") {
                    store_call_res(std::format("cfire_c11_str_from_bytes_unchecked({})", arg_s(0)));
                    return;
                }
                if (sn == "cfire::str_from_utf8_lossy") {
                    store_call_res(std::format("cfire_c11_str_from_utf8_lossy({})", arg_s(0)));
                    return;
                }
                if (sn == "cfire::str_from_utf8") {
                    std::string a0 = arg_s(0);
                    std::string rc = c_type_name(dst_t);
                    std::string v = fresh_tmp("_fu8");
                    out << std::format("        {} {} = {{0}};\n", rc, v);
                    out << std::format("        {}.is_ok = cfire_c11_str_from_utf8({}, &{}.data.ok, &{}.data.err) ? 1 : 0;\n", v, a0, v, v);
                    store_call_res(v);
                    return;
                }
            }
            if ((sn == "cfire::sqlite::open" || sn == "cfire::sqlite::open_encrypted") && !mc.args.empty()) {
                frontend::TypeId pt = operand_mir_type(fn, lmap, mc.args[0]);
                std::string pv = to_str_view_expr(emit_operand(fi, fn, mc.args[0], out, mc.span, false), pt);
                std::string rc = c_type_name(dst_t);
                std::string rv = fresh_tmp("_sqo");
                std::string rawv = fresh_tmp("_sqdb");
                out << std::format("        {} {} = {{0}};\n        void* {} = NULL;\n", rc, rv, rawv);
                if (sn == "cfire::sqlite::open") {
                    out << std::format("        if (cfire_sqlite_open({}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok.db = {}; }}\n",
                        pv, rawv, rv, rv, rv, rawv);
                } else {
                    frontend::TypeId kt = (mc.args.size() > 1) ? operand_mir_type(fn, lmap, mc.args[1]) : frontend::TypeId::Str();
                    std::string kv = (mc.args.size() > 1) ? emit_operand(fi, fn, mc.args[1], out, mc.span, false) : "((cfire_owned_str){ (char*)\"\", 0u, 0u })";
                    const auto& ktd = tt_.get(kt);
                    const bool is_str_key = (kt == frontend::TypeId::Str() ||
                        (ktd.kind == frontend::TypeKind::Borrow && ktd.elem_type == frontend::TypeId::Str()));
                    std::string bv = fresh_tmp("_okv");
                    if (is_str_key) {
                        std::string ksv = to_str_view_expr(kv, kt);
                        out << std::format("        cfire_bytes_view {} = {{ (const uint8_t*)(({}).ptr), ({}).len }};\n", bv, ksv, ksv);
                    } else {
                        out << std::format("        cfire_bytes_view {} = {{ (const uint8_t*)(({}).ptr), ({}).len }};\n", bv, kv, kv);
                    }
                    out << std::format("        if (cfire_sqlite_open_encrypted({}, {}, {}, &{}, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; {}.data.ok.db = {}; }}\n",
                        pv, bv, is_str_key ? "false" : "true", rawv, rv, rv, rv, rawv);
                }
                store_call_res(rv);
                return;
            }
            if (sn == "cfire::json::escape_string" && !mc.args.empty()) {
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                std::string av = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                store_call_res(std::format("cfire_json_escape_string({})", to_str_view_expr(av, at)));
                return;
            }
            if (sn == "cfire::json::parse_dynamic" && !mc.args.empty()) {
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                std::string av = to_str_view_expr(emit_operand(fi, fn, mc.args[0], out, mc.span, false), at);
                std::string rc = c_type_name(dst_t);
                std::string rv = fresh_tmp("_jpd");
                out << std::format("        {} {} = {{0}};\n", rc, rv);
                out << std::format("        if (cfire_json_parse_dynamic({}, &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                    av, rv, rv, rv);
                store_call_res(rv);
                return;
            }
            if (sn == "cfire::json::stringify_dynamic" && !mc.args.empty()) {
                std::string v0 = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                std::string ind = (mc.args.size() >= 2)
                    ? std::format("(int32_t)({})", emit_operand(fi, fn, mc.args[1], out, mc.span, false))
                    : "0";
                store_call_res(std::format("cfire_json_stringify_dynamic({}, {})", v0, ind));
                return;
            }
            if ((sn == "cfire::json::parse" || sn == "cfire::json::parse_strict") && !mc.args.empty()) {
                const bool is_strict_json = (sn == "cfire::json::parse_strict");
                frontend::TypeId t_type = (!cd->type_args.empty() && cd->type_args[0].is_valid())
                    ? cd->type_args[0]
                    : ((dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) ? tt_.unwrap_fallible(dst_t) : frontend::TypeId::Unknown());
                if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) {
                    frontend::TypeId dst_ok = tt_.unwrap_fallible(dst_t);
                    if (dst_ok.is_valid() && !dst_ok.is_unknown() &&
                        tt_.get(t_type).kind != frontend::TypeKind::Slice &&
                        tt_.get(t_type).kind != frontend::TypeKind::Optional &&
                        tt_.get(t_type).kind != frontend::TypeKind::Map) {
                        const auto& td0 = tt_.get(t_type);
                        std::string_view qn0 = td0.base_name.empty() ? std::string_view(td0.name) : std::string_view(td0.base_name);
                        const bool t0_known = (t_type == frontend::TypeId::Str() || t_type == frontend::TypeId::Bool() ||
                            is_json_value_type(tt_, t_type) ||
                            find_concrete_struct(mir_, qn0, td0.type_args) != nullptr ||
                            find_concrete_enum(mir_, qn0, td0.type_args) != nullptr);
                        if (!t0_known) t_type = dst_ok;
                    }
                }
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                std::string av = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                const auto& atd = tt_.get(at);
                std::string psv;
                if (atd.kind == frontend::TypeKind::Slice ||
                    (atd.kind == frontend::TypeKind::Borrow && atd.elem_type.is_valid() && tt_.get(atd.elem_type).kind == frontend::TypeKind::Slice)) {
                    std::string bv = fresh_tmp("_jpb");
                    out << std::format("        cfire_owned_vec {} = {};\n", bv, av);
                    psv = std::format("((cfire_str_view){{ (const char*){}.ptr, {}.len }})", bv, bv);
                } else {
                    psv = to_str_view_expr(av, at);
                }
                std::string rc = c_type_name(dst_t);
                std::string rv = fresh_tmp("_jpr");
                out << std::format("        {} {} = {{0}};\n", rc, rv);
                if (is_json_value_type(tt_, t_type)) {
                    out << std::format("        if (cfire_json_parse_dynamic({}, &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                        psv, rv, rv, rv);
                } else if (t_type == frontend::TypeId::Str()) {
                    std::string svv = fresh_tmp("_jps");
                    out << std::format("        cfire_str_view {} = {};\n", svv, psv);
                    out << std::format("        if ({}.len >= 2u && {}.ptr[0] == '\"' && {}.ptr[{}.len - 1u] == '\"') {{\n", svv, svv, svv, svv);
                    out << "            cfire_json_value _jr = { NULL }; cfire_error _je = {0};\n";
                    out << std::format("            if (cfire_json_parse_dynamic({}, &_jr, &_je) == CFIRE_OK && cfire_json_is_string(_jr)) {{\n", svv);
                    out << std::format("                {}.data.ok = cfire_json_as_str_owned(_jr); {}.is_ok = 1;\n", rv, rv);
                    out << "            } else {\n";
                    out << std::format("                {}.data.ok = cfire_owned_str_copy({}.ptr + 1u, {}.len - 2u); {}.is_ok = 1;\n", rv, svv, svv, rv);
                    out << "            }\n";
                    out << "            cfire_json_release(&_jr); cfire_error_free(&_je);\n";
                    out << "        } else {\n";
                    out << std::format("            {}.data.ok = cfire_owned_str_copy({}.ptr, {}.len); {}.is_ok = 1;\n", rv, svv, svv, rv);
                    out << "        }\n";
                } else {
                    std::string pfn = ensure_json_parse_helper(t_type, is_strict_json);
                    out << "        {\n            cfire_json_value _jroot = { NULL };\n";
                    out << std::format("            if (cfire_json_parse_dynamic({}, &_jroot, &{}.data.err) == CFIRE_OK) {{\n", psv, rv);
                    out << std::format("                if ({}(_jroot, (cfire_str_view){{ NULL, 0u }}, &{}.data.ok, &{}.data.err) == CFIRE_OK) {{ {}.is_ok = 1; }}\n",
                        pfn, rv, rv, rv);
                    out << "                cfire_json_release(&_jroot);\n";
                    out << "            }\n        }\n";
                }
                store_call_res(rv);
                return;
            }
            if (sn == "cfire::json::stringify" && !mc.args.empty()) {
                frontend::TypeId t_type = (!cd->type_args.empty() && cd->type_args[0].is_valid())
                    ? cd->type_args[0]
                    : operand_mir_type(fn, lmap, mc.args[0]);
                std::string sfn = ensure_json_stringify_helper(t_type);
                std::string av = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                std::string jbf = fresh_tmp("_jsb");
                out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", jbf);
                out << std::format("        {}(&{}, {});\n", sfn, jbf, av);
                store_call_res(std::format("cfire_c11_fmt_buf_finish(&{})", jbf));
                return;
            }
            if (sn == "cfire::json::schema") {
                frontend::TypeId t_type = (!cd->type_args.empty() && cd->type_args[0].is_valid())
                    ? cd->type_args[0]
                    : frontend::TypeId::Unknown();
                std::unordered_set<std::uint32_t> visiting;
                std::string sch = build_json_schema_string(t_type, visiting);
                store_call_res(std::format("cfire_c11_str_materialize(cfire_c11_str_lit({}, {}u))",
                    c_escape_string(sch), sch.size()));
                return;
            }
            if (sn == "cfire::bm::join" && !mc.args.empty()) {
                emit_bm_join(fi, fn, mc, dst_t, out);
                return;
            }
            if (is_http_ws_direct_fn(mir_.cf_types, sn)) {
                emit_http_ws_direct_call(fi, fn, mc, sn, dst_t, out);
                return;
            }
            if (is_webui_direct_fn(mir_.cf_types, sn)) {
                emit_webui_direct_call(fi, fn, mc, sn, dst_t, out);
                return;
            }
            if (is_ai_direct_fn(mir_.cf_types, sn)) {
                emit_ai_direct_call(fi, fn, mc, sn, dst_t, out);
                return;
            }
            if (sn == "cfire::char_from_u32" && !mc.args.empty()) {
                std::string uv = fresh_tmp("_cfu");
                std::string ov = fresh_tmp("_cfuo");
                std::string a0 = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                out << std::format("        uint32_t {} = (uint32_t)({});\n", uv, a0);
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), ov);
                out << std::format("        if ({} <= 0x10FFFFu && !({} >= 0xD800u && {} <= 0xDFFFu)) {{ {}.has_val = 1; {}.value = {}; }}\n",
                    uv, uv, uv, ov, ov, uv);
                store_call_res(ov);
                return;
            }
            if (sn == "cfire::str_from_utf8" && !mc.args.empty()) {
                std::string a0 = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                std::string rv = fresh_tmp("_sfu");
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), rv);
                out << std::format("        {}.is_ok = cfire_c11_str_from_utf8({}, &{}.data.ok, &{}.data.err) ? 1 : 0;\n",
                    rv, a0, rv, rv);
                store_call_res(rv);
                return;
            }
            if (sn == "cfire::str_from_bytes_unchecked" && !mc.args.empty()) {
                std::string a0 = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                store_call_res(std::format("cfire_c11_str_from_bytes_unchecked({})", a0));
                return;
            }
            if (sn == "cfire::str_from_utf8_lossy" && !mc.args.empty()) {
                std::string a0 = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                store_call_res(std::format("cfire_c11_str_from_utf8_lossy({})", a0));
                return;
            }
            if (is_tako_direct_fn(mir_.cf_types, sn)) {
                emit_tako_direct_call(fi, fn, mc, sn, dst_t, out);
                return;
            }

            const ir::MirFn* target_fn = find_fn_by_sym(mir_, cd->sym);
            if (!target_fn && is_scalar_ctor_name(sn) && !mc.args.empty()) {
                frontend::TypeId st = operand_mir_type(fn, lmap, mc.args[0]);
                frontend::TypeId dt = dst_t.is_valid() && !dst_t.is_unknown() ? dst_t : tt_.from_name(sn);
                std::string av = emit_operand(fi, fn, mc.args[0], out, mc.span);
                std::string op_nm = (sn == "byte") ? "byte_cast" : (sn == "char" ? "char_cast" : "cast");
                store_call_res(emit_checked_scalar_cast_expr(av, st, dt, op_nm, c_escape_string(mc.span.source_path), mc.span.line));
                return;
            }
            std::string callee_name = target_fn ? fn_c_name_.at(target_fn->sym) : std::string(sn);
            auto is_byte_slice_type = [&](frontend::TypeId t) {
                if (!t.is_valid()) return false;
                const auto& d = tt_.get(t);
                return d.kind == frontend::TypeKind::Slice &&
                       (d.elem_type == frontend::TypeId::Uint8() || d.elem_type == frontend::TypeId::Byte());
            };
            auto is_borrow_str = [&](frontend::TypeId t) {
                return t.is_valid() && tt_.get(t).kind == frontend::TypeKind::Borrow && tt_.get(t).elem_type == frontend::TypeId::Str();
            };
            std::vector<std::string> a_exprs;
            std::vector<frontend::TypeId> a_types;
            std::vector<bool> a_is_mut;
            std::vector<bool> a_temp_owned_str;
            bool has_temp_owned_str = false;
            for (std::size_t ai = 0; ai < mc.args.size(); ++ai) {
                bool param_is_mut = false;
                bool param_is_move = false;
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[ai]);
                frontend::TypeId pt = at;
                if (target_fn && ai < target_fn->param_locals.size()) {
                    const auto& pl = target_fn->locals[target_fn->param_locals[ai]];
                    param_is_mut = pl.is_mut;
                    param_is_move = (pl.ownership == ir::MirOwnershipKind::MoveOnly);
                    pt = pl.type;
                }
                if (param_is_mut) {
                    if (const auto* cp = std::get_if<ir::MirOpCopy>(&mc.args[ai])) {
                        a_exprs.push_back(local_addr_expr(fi, cp->local)); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                    }
                    if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&mc.args[ai])) {
                        a_exprs.push_back(local_addr_expr(fi, mb->local)); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                    }
                    if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&mc.args[ai])) {
                        a_exprs.push_back("&" + global_c_name(gs->sym)); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                    }
                    if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&mc.args[ai])) {
                        a_exprs.push_back("&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")");
                        a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                    }
                }
                bool src_is_str = (at == frontend::TypeId::Str() || is_borrow_str(at));
                bool need_own = param_is_move && !(src_is_str && is_byte_slice_type(pt));
                std::string ae = emit_operand(fi, fn, mc.args[ai], out, mc.span, need_own);
                ae = coerce_value_to_type(ae, at, pt);
                bool coerced_borrow_str = (!param_is_move && is_borrow_str(at) && pt == frontend::TypeId::Str());
                if (coerced_borrow_str) has_temp_owned_str = true;
                a_exprs.push_back(std::move(ae));
                a_types.push_back(pt);
                a_is_mut.push_back(false);
                a_temp_owned_str.push_back(coerced_borrow_str);
            }
            std::vector<std::string> free_str_temps;
            if (a_exprs.size() >= 2 || has_temp_owned_str) {
                for (std::size_t ai = 0; ai < a_exprs.size(); ++ai) {
                    if (a_exprs.size() < 2 && !a_temp_owned_str[ai]) continue;
                    std::string ct = a_is_mut[ai] ? (c_type_name(a_types[ai]) + "*") : c_type_name(a_types[ai]);
                    if (ct == "void") continue;
                    std::string tv = fresh_tmp("_ca");
                    out << std::format("        {} {} = {};\n", ct, tv, a_exprs[ai]);
                    if (a_temp_owned_str[ai]) free_str_temps.push_back(tv);
                    a_exprs[ai] = tv;
                }
            }
            std::ostringstream call_s;
            call_s << callee_name << "(";
            for (std::size_t i = 0; i < a_exprs.size(); ++i) {
                if (i > 0) call_s << ", ";
                call_s << a_exprs[i];
            }
            call_s << ")";
            if (!free_str_temps.empty()) {
                if (!target_fn || !target_fn->return_type.is_void()) {
                    frontend::TypeId rtid = target_fn ? target_fn->return_type : dst_t;
                    std::string rc = c_type_name(rtid);
                    if (rc != "void") {
                        std::string cr = fresh_tmp("_cr");
                        out << std::format("        {} {} = {};\n", rc, cr, call_s.str());
                        for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                        store_call_res(cr);
                    } else {
                        out << "        " << call_s.str() << ";\n";
                        for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                        out << "        goto bb" << mc.next_bb << ";\n";
                    }
                } else {
                    out << "        " << call_s.str() << ";\n";
                    for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                    out << "        goto bb" << mc.next_bb << ";\n";
                }
                return;
            }
            if (!target_fn || !target_fn->return_type.is_void()) {
                store_call_res(call_s.str());
            } else {
                out << "        " << call_s.str() << ";\n";
                out << "        goto bb" << mc.next_bb << ";\n";
            }
            return;
        }

        if (const auto* cm = std::get_if<ir::MirCallMethod>(&mc.callee)) {
            EligibilityChecker ec(hir_, mir_, plan_);
            const ir::MirFn* mfn = ec.resolve_method_fn(*cm);
            if (mfn) {
                std::vector<std::string> a_exprs;
                std::vector<frontend::TypeId> a_types;
                std::vector<bool> a_is_mut;
                std::vector<bool> a_temp_owned_str;
                bool has_temp_owned_str = false;
                auto is_borrow_str_m = [&](frontend::TypeId t) {
                    return t.is_valid() && tt_.get(t).kind == frontend::TypeKind::Borrow && tt_.get(t).elem_type == frontend::TypeId::Str();
                };
                if (cm->receiver) {
                    bool rmut = mfn->receiver_local && mfn->locals[*mfn->receiver_local].is_mut;
                    frontend::TypeId orig_rt = operand_mir_type(fn, lmap, *cm->receiver);
                    frontend::TypeId rvt = orig_rt;
                    if (mfn->receiver_local) rvt = mfn->locals[*mfn->receiver_local].type;
                    const auto orig_kind = orig_rt.is_valid() ? tt_.get(orig_rt).kind : frontend::TypeKind::Unknown;
                    const auto rvt_kind = rvt.is_valid() ? tt_.get(rvt).kind : frontend::TypeKind::Unknown;
                    if ((orig_kind == frontend::TypeKind::Own && rvt_kind != frontend::TypeKind::Own) ||
                        (orig_kind == frontend::TypeKind::Shared && rvt_kind != frontend::TypeKind::Shared)) {
                        std::string re = emit_operand(fi, fn, *cm->receiver, out, mc.span, false);
                        if (orig_kind == frontend::TypeKind::Own) {
                            a_exprs.push_back(rmut ? re : std::format("(*({}))", re));
                        } else {
                            a_exprs.push_back(rmut ? std::format("(&(({})->val))", re) : std::format("(({})->val)", re));
                        }
                        a_types.push_back(rvt); a_is_mut.push_back(rmut); a_temp_owned_str.push_back(false);
                    } else if (rmut) {
                        if (const auto* cp = std::get_if<ir::MirOpCopy>(&*cm->receiver)) a_exprs.push_back(local_addr_expr(fi, cp->local));
                        else if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&*cm->receiver)) a_exprs.push_back("&" + global_c_name(gs->sym));
                        else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*cm->receiver)) {
                            a_exprs.push_back("&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")");
                        } else a_exprs.push_back(emit_operand(fi, fn, *cm->receiver, out, mc.span));
                        a_types.push_back(rvt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false);
                    } else {
                        bool recv_is_move = mfn->receiver_local &&
                                            mfn->locals[*mfn->receiver_local].ownership == ir::MirOwnershipKind::MoveOnly;
                        a_exprs.push_back(emit_operand(fi, fn, *cm->receiver, out, mc.span, recv_is_move));
                        a_types.push_back(rvt); a_is_mut.push_back(false); a_temp_owned_str.push_back(false);
                    }
                }
                for (std::size_t ai = 0; ai < mc.args.size(); ++ai) {
                    bool pm = (ai < mfn->param_locals.size()) && mfn->locals[mfn->param_locals[ai]].is_mut;
                    frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[ai]);
                    frontend::TypeId pt = (ai < mfn->param_locals.size()) ? mfn->locals[mfn->param_locals[ai]].type : at;
                    if (pm) {
                        if (const auto* cp = std::get_if<ir::MirOpCopy>(&mc.args[ai])) { a_exprs.push_back(local_addr_expr(fi, cp->local)); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue; }
                        if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&mc.args[ai])) { a_exprs.push_back("&" + global_c_name(gs->sym)); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue; }
                        if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&mc.args[ai])) {
                            a_exprs.push_back("&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")"); a_types.push_back(pt); a_is_mut.push_back(true); a_temp_owned_str.push_back(false); continue;
                        }
                    }
                    bool arg_is_move = (ai < mfn->param_locals.size()) &&
                                       mfn->locals[mfn->param_locals[ai]].ownership == ir::MirOwnershipKind::MoveOnly;
                    std::string ae = emit_operand(fi, fn, mc.args[ai], out, mc.span, arg_is_move);
                    ae = coerce_value_to_type(ae, at, pt);
                    bool coerced_borrow_str = (!arg_is_move && is_borrow_str_m(at) && pt == frontend::TypeId::Str());
                    if (coerced_borrow_str) has_temp_owned_str = true;
                    a_exprs.push_back(std::move(ae));
                    a_types.push_back(pt);
                    a_is_mut.push_back(false);
                    a_temp_owned_str.push_back(coerced_borrow_str);
                }
                std::vector<std::string> free_str_temps;
                if (a_exprs.size() >= 2 || has_temp_owned_str) {
                    for (std::size_t ai = 0; ai < a_exprs.size(); ++ai) {
                        if (a_exprs.size() < 2 && !a_temp_owned_str[ai]) continue;
                        std::string ct = a_is_mut[ai] ? (c_type_name(a_types[ai]) + "*") : c_type_name(a_types[ai]);
                        if (ct == "void") continue;
                        std::string tv = fresh_tmp("_ca");
                        out << std::format("        {} {} = {};\n", ct, tv, a_exprs[ai]);
                        if (a_temp_owned_str[ai]) free_str_temps.push_back(tv);
                        a_exprs[ai] = tv;
                    }
                }
                std::ostringstream call_s;
                call_s << fn_c_name_.at(mfn->sym) << "(";
                for (std::size_t i = 0; i < a_exprs.size(); ++i) { if (i > 0) call_s << ", "; call_s << a_exprs[i]; }
                call_s << ")";
                if (!free_str_temps.empty()) {
                    if (mfn->return_type.is_void()) {
                        out << "        " << call_s.str() << ";\n";
                        for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                        out << "        goto bb" << mc.next_bb << ";\n";
                    } else {
                        std::string rc = c_type_name(mfn->return_type);
                        std::string cr = fresh_tmp("_cr");
                        out << std::format("        {} {} = {};\n", rc, cr, call_s.str());
                        for (const auto& ft : free_str_temps) out << std::format("        cfire_owned_str_free(&{});\n", ft);
                        store_call_res(coerce_value_to_type(cr, mfn->return_type, dst_t));
                    }
                } else if (mfn->return_type.is_void()) {
                    out << "        " << call_s.str() << ";\n        goto bb" << mc.next_bb << ";\n";
                } else {
                    store_call_res(coerce_value_to_type(call_s.str(), mfn->return_type, dst_t));
                }
                return;
            }
            frontend::TypeId cm_ot = cm->owner_type;
            if (!cm_ot.is_valid() && cm->receiver) cm_ot = operand_mir_type(fn, lmap, *cm->receiver);
            if (cm_ot.is_valid() && !cm_ot.is_unknown() && tt_.get(cm_ot).kind == frontend::TypeKind::Own && cm->name == "release" && cm->receiver) {
                std::string ra = "NULL";
                if (const auto* cp = std::get_if<ir::MirOpCopy>(&*cm->receiver)) ra = local_addr_expr(fi, cp->local);
                else if (const auto* mv = std::get_if<ir::MirOpMove>(&*cm->receiver)) ra = local_addr_expr(fi, mv->local);
                else if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&*cm->receiver)) ra = "&" + global_c_name(gs->sym);
                else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*cm->receiver)) ra = "&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")";
                std::string rc = c_type_name(dst_t);
                std::string pv = fresh_tmp("_relp");
                out << std::format("        {} {} = ({} != NULL) ? ({})(*{}) : NULL;\n", rc, pv, ra, rc, ra);
                out << std::format("        if ({} != NULL) *{} = NULL;\n", ra, ra);
                store_call_res(pv);
                return;
            }
            while (cm_ot.is_valid() && !cm_ot.is_unknown()) {
                const auto k = tt_.get(cm_ot).kind;
                if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                    k == frontend::TypeKind::Borrow || k == frontend::TypeKind::MutBorrow) {
                    cm_ot = tt_.get(cm_ot).elem_type;
                    continue;
                }
                break;
            }
            if (is_sqlite_conn_type(tt_, cm_ot)) {
                emit_sqlite_method_call(fi, fn, mc, *cm, dst_t, out);
                return;
            }
            if (is_json_value_type(tt_, cm_ot)) {
                emit_json_value_method_call(fi, fn, mc, *cm, dst_t, out);
                return;
            }
            if (is_sync_or_task_handle_type(tt_, cm_ot)) {
                emit_sync_or_task_method_call(fi, fn, mc, *cm, cm_ot, dst_t, out);
                return;
            }
            if (is_col_container_type(tt_, cm_ot)) {
                emit_col_method_call(fi, fn, mc, *cm, cm_ot, dst_t, out);
                return;
            }
            if (is_http_ws_type(tt_, cm_ot, mir_.cf_types)) {
                emit_http_ws_method_call(fi, fn, mc, cm->name, cm->receiver, mc.args, cm_ot, dst_t, out);
                return;
            }
            if (is_webui_app_type(tt_, cm_ot, mir_.cf_types)) {
                emit_webui_method_call(fi, fn, mc, cm->name, cm->receiver, mc.args, dst_t, out);
                return;
            }
            if (is_ai_handle_type(tt_, cm_ot, mir_.cf_types)) {
                emit_ai_method_call(fi, fn, mc, cm->name, cm->receiver, mc.args, cm_ot, dst_t, out);
                return;
            }
            if (is_tako_method_receiver_type(tt_, cm_ot, mir_.cf_types)) {
                emit_tako_method_call(fi, fn, mc, cm->name, cm->receiver, mc.args, cm_ot, dst_t, out);
                return;
            }
            emit_builtin_method_call(fi, fn, mc, cm->name, cm->receiver, mc.args, dst_t, out);
            return;
        }

        if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc.callee)) {
            emit_builtin_call(fi, fn, mc, *cb, dst_t, out);
            return;
        }

        if (const auto* cc = std::get_if<ir::MirCallClosure>(&mc.callee)) {
            frontend::TypeId ct = cc->callee_place
                ? place_mir_type(fn, lmap, *cc->callee_place)
                : lmap.at(cc->callee_local).mir_type;
            const auto& ctd = tt_.get(ct);
            std::string ret_c = (ctd.kind == frontend::TypeKind::Function && ctd.ret_type.is_valid())
                ? c_type_name(ctd.ret_type)
                : c_type_name(dst_t);
            std::ostringstream fpt;
            fpt << ret_c << " (*)(void*";
            for (std::size_t i = 0; i < mc.args.size(); ++i) {
                frontend::TypeId pt = (ctd.kind == frontend::TypeKind::Function && i < ctd.param_types.size())
                    ? ctd.param_types[i]
                    : operand_mir_type(fn, lmap, mc.args[i]);
                fpt << ", " << c_type_name(pt);
            }
            fpt << ")";
            std::vector<std::string> args;
            for (std::size_t i = 0; i < mc.args.size(); ++i) {
                std::string ae = emit_operand(fi, fn, mc.args[i], out, mc.span, false);
                if (mc.args.size() >= 2) {
                    frontend::TypeId pt = (ctd.kind == frontend::TypeKind::Function && i < ctd.param_types.size())
                        ? ctd.param_types[i]
                        : operand_mir_type(fn, lmap, mc.args[i]);
                    std::string ct = c_type_name(pt);
                    if (ct != "void") {
                        std::string tv = fresh_tmp("_ca");
                        out << std::format("        {} {} = {};\n", ct, tv, ae);
                        ae = tv;
                    }
                }
                args.push_back(std::move(ae));
            }
            std::string clv = cc->callee_place
                ? emit_place_expr(fi, fn, *cc->callee_place, false, out, mc.span)
                : local_expr(fi, cc->callee_local);
            std::ostringstream cs;
            cs << "((" << fpt.str() << ")((" << clv << ").fn))((" << clv << ").ctx";
            for (const auto& a : args) cs << ", " << a;
            cs << ")";
            if (ret_c == "void") {
                out << "        " << cs.str() << ";\n        goto bb" << mc.next_bb << ";\n";
            } else {
                store_call_res(cs.str());
            }
            return;
        }

        if (const auto* cf = std::get_if<ir::MirCallForeign>(&mc.callee)) {
            if (cf->is_c_import) {
                std::vector<std::string> call_args;
                std::vector<std::string> temp_str_frees;
                call_args.reserve(mc.args.size());
                for (std::size_t i = 0; i < mc.args.size(); ++i) {
                    frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[i]);
                    std::string pt = (i < cf->c_param_types.size()) ? cf->c_param_types[i] : std::string{};
                    std::string av = emit_operand(fi, fn, mc.args[i], out, mc.span, false);
                    const bool has_at = at.is_valid() && !at.is_unknown();
                    const auto ak = has_at ? tt_.get(at).kind : frontend::TypeKind::Unknown;
                    auto ptr_cast = [&](std::string_view expr) -> std::string {
                        if (pt.contains("uint8_t") && pt.contains("*")) {
                            return std::format("({}*)({})", pt.contains("const") ? "const uint8_t" : "uint8_t", expr);
                        }
                        if (pt.contains("unsigned char") && pt.contains("*")) {
                            return std::format("({}*)({})", pt.contains("const") ? "const unsigned char" : "unsigned char", expr);
                        }
                        if (pt.contains("void") && pt.contains("*")) {
                            return std::format("({}*)({})", pt.contains("const") ? "const void" : "void", expr);
                        }
                        if (pt.contains("char") && pt.contains("*")) {
                            return std::format("({}*)({})", pt.contains("const") ? "const char" : "char", expr);
                        }
                        return std::string(expr);
                    };
                    if (at == frontend::TypeId::Str()) {
                        std::string sv = fresh_tmp("_css");
                        std::string tv = fresh_tmp("_cstr");
                        out << std::format("        cfire_owned_str {} = {};\n", sv, av);
                        out << std::format("        cfire_owned_str {} = cfire_owned_str_copy({}.ptr ? {}.ptr : \"\", {}.len);\n", tv, sv, sv, sv);
                        temp_str_frees.push_back(tv);
                        call_args.push_back(ptr_cast(std::format("({}.ptr ? {}.ptr : \"\")", tv, tv)));
                    } else if (ak == frontend::TypeKind::Borrow && tt_.get(at).elem_type == frontend::TypeId::Str()) {
                        std::string tv = fresh_tmp("_cstr");
                        out << std::format("        cfire_owned_str {} = cfire_c11_str_materialize_view({});\n", tv, av);
                        temp_str_frees.push_back(tv);
                        call_args.push_back(ptr_cast(std::format("({}.ptr ? {}.ptr : \"\")", tv, tv)));
                    } else if (ak == frontend::TypeKind::Slice || ak == frontend::TypeKind::SeqView) {
                        call_args.push_back(ptr_cast(std::format("(({}).ptr)", av)));
                    } else if (ak == frontend::TypeKind::Array) {
                        call_args.push_back(ptr_cast(std::format("(({}).data)", av)));
                    } else if (ak == frontend::TypeKind::MutBorrow || ak == frontend::TypeKind::Borrow ||
                               ak == frontend::TypeKind::RawPtr || ak == frontend::TypeKind::MutPtr) {
                        call_args.push_back(ptr_cast(av));
                    } else if (pt.contains('*') && !pt.contains("(*") &&
                               (std::holds_alternative<ir::MirOpCopy>(mc.args[i]) ||
                                std::holds_alternative<ir::MirOpMove>(mc.args[i]) ||
                                std::holds_alternative<ir::MirOpPlaceRead>(mc.args[i]))) {
                        call_args.push_back(ptr_cast(std::format("&({})", av)));
                    } else {
                        call_args.push_back(std::move(av));
                    }
                }
                std::ostringstream cs;
                cs << cf->raw << "(";
                for (std::size_t i = 0; i < call_args.size(); ++i) {
                    if (i > 0) cs << ", ";
                    cs << call_args[i];
                }
                cs << ")";
                const bool returns_void = !mc.dest || !dst_t.is_valid() || dst_t.is_void() || dst_t.is_never() ||
                                          cf->c_return_type == "void";
                if (returns_void) {
                    out << "        " << cs.str() << ";\n";
                    for (const auto& tv : temp_str_frees) {
                        out << std::format("        cfire_owned_str_free(&{});\n", tv);
                    }
                    out << "        goto bb" << mc.next_bb << ";\n";
                } else {
                    std::string rv = fresh_tmp("_cfres");
                    std::string dc = c_type_name(dst_t);
                    if (dst_t == frontend::TypeId::Str()) {
                        out << std::format("        cfire_owned_str {} = cfire_c11_str_from_cstr((const char*)({}));\n", rv, cs.str());
                    } else {
                        out << std::format("        {} {} = (({})({}));\n", dc, rv, dc, cs.str());
                    }
                    for (const auto& tv : temp_str_frees) {
                        out << std::format("        cfire_owned_str_free(&{});\n", tv);
                    }
                    store_call_res(rv);
                }
                return;
            }
        }
    }

    void emit_builtin_method_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        std::string_view mname,
        const std::optional<ir::MirOperand>& recv,
        const std::vector<ir::MirOperand>& args,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        const auto& lmap = fn_locals_[fi];
        std::string fesc = c_escape_string(mc.span.source_path);
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        frontend::TypeId rt = recv ? operand_mir_type(fn, lmap, *recv) : frontend::TypeId::Unknown();
        frontend::TypeId rt_val = rt;
        if (rt_val.is_valid() && (tt_.get(rt_val).kind == frontend::TypeKind::Borrow ||
                                  tt_.get(rt_val).kind == frontend::TypeKind::MutBorrow)) {
            rt_val = tt_.get(rt_val).elem_type;
        }
        if (rt_val.is_valid() && is_col_container_type(tt_, rt_val)) {
            ir::MirCallMethod synth{};
            synth.name = std::string(mname);
            synth.receiver = recv;
            synth.owner_type = rt_val;
            emit_col_method_call(fi, fn, mc, synth, rt_val, dst_t, out);
            return;
        }
        if (rt_val.is_valid() && is_http_ws_type(tt_, rt_val, mir_.cf_types)) {
            emit_http_ws_method_call(fi, fn, mc, mname, recv, args, rt_val, dst_t, out);
            return;
        }
        if (rt_val.is_valid() && is_webui_app_type(tt_, rt_val, mir_.cf_types)) {
            emit_webui_method_call(fi, fn, mc, mname, recv, args, dst_t, out);
            return;
        }
        if (rt_val.is_valid() && is_ai_handle_type(tt_, rt_val, mir_.cf_types)) {
            emit_ai_method_call(fi, fn, mc, mname, recv, args, rt_val, dst_t, out);
            return;
        }
        if (rt_val.is_valid() && is_tako_method_receiver_type(tt_, rt_val, mir_.cf_types)) {
            emit_tako_method_call(fi, fn, mc, mname, recv, args, rt_val, dst_t, out);
            return;
        }
        const auto& rtd = tt_.get(rt);

        auto recv_mut_addr = [&]() -> std::string {
            if (!recv) return "NULL";
            if (const auto* cp = std::get_if<ir::MirOpCopy>(&*recv)) return local_addr_expr(fi, cp->local);
            if (const auto* mv = std::get_if<ir::MirOpMove>(&*recv)) return local_addr_expr(fi, mv->local);
            if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&*recv)) return "&" + global_c_name(gs->sym);
            if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*recv)) return "&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")";
            return "NULL";
        };
        std::string rval = recv ? emit_operand(fi, fn, *recv, out, mc.span, false) : "0";
        auto owned_str = [&](const std::string& s, frontend::TypeId t) {
            const auto& d = tt_.get(t);
            return (d.kind == frontend::TypeKind::Borrow && d.elem_type == frontend::TypeId::Str())
                ? std::format("cfire_c11_str_borrow_view({})", s)
                : s;
        };

        const bool is_str_recv = (rt == frontend::TypeId::Str() ||
            (rtd.kind == frontend::TypeKind::Borrow && rtd.elem_type == frontend::TypeId::Str()));
        const bool is_char_recv = (rt == frontend::TypeId::Char());
        const bool is_float_recv = (rtd.kind == frontend::TypeKind::Float32 || rtd.kind == frontend::TypeKind::Float64);
        frontend::TypeId seq_base_t = (rtd.kind == frontend::TypeKind::Borrow && rtd.elem_type.is_valid()) ? rtd.elem_type : rt;
        const auto& seq_td = tt_.get(seq_base_t);
        const bool is_arr_recv = (seq_td.kind == frontend::TypeKind::Array);
        const bool is_slice_recv = (seq_td.kind == frontend::TypeKind::Slice || seq_td.kind == frontend::TypeKind::SeqView);
        const bool is_seq_recv = is_arr_recv || is_slice_recv;

        auto seq_len_and_ptr = [&](const std::string& seq_expr, const std::string& ec, std::string& out_len_var, std::string& out_ptr_var) {
            out_len_var = fresh_tmp("_slen");
            out_ptr_var = fresh_tmp("_sptr");
            if (is_arr_recv) {
                std::string av = fresh_tmp("_sarr");
                if (rtd.kind == frontend::TypeKind::Borrow) {
                    out << std::format("        {} {} = *({});\n", c_type_name(seq_base_t), av, seq_expr);
                } else {
                    out << std::format("        {} {} = {};\n", c_type_name(seq_base_t), av, seq_expr);
                }
                out << std::format("        size_t {} = {}u;\n", out_len_var, seq_td.array_len);
                out << std::format("        const {}* {} = {}.data;\n", ec, out_ptr_var, av);
            } else {
                std::string sv = fresh_tmp("_ssl");
                out << std::format("        cfire_owned_vec {} = {};\n", sv, seq_expr);
                out << std::format("        size_t {} = {}.len;\n", out_len_var, sv);
                out << std::format("        const {}* {} = (const {}*)({}.ptr);\n", ec, out_ptr_var, ec, sv);
            }
        };

        if (mname == "length") {
            if (is_str_recv) {
                store_res(std::format("(({})cfire_c11_str_char_len({}))", c_type_name(dst_t), owned_str(rval, rt)));
            } else if (is_arr_recv) {
                store_res(std::format("(({}){}ULL)", c_type_name(dst_t), seq_td.array_len));
            } else {
                store_res(std::format("(({})(({}).len))", c_type_name(dst_t), rval));
            }
            return;
        }
        if (mname == "is_empty") {
            if (is_arr_recv) store_res(seq_td.array_len == 0 ? "true" : "false");
            else store_res(std::format("(({}).len == 0u)", rval));
            return;
        }
        if (mname == "bytes") {
            const bool dst_is_borrow = mc.dest && mc.dest->projections.empty() &&
                                       mc.dest->base < fn.locals.size() &&
                                       fn.locals[mc.dest->base].ownership == ir::MirOwnershipKind::Borrow;
            if (dst_is_borrow) {
                store_res(std::format("cfire_c11_bytes_view_from_str({})", owned_str(rval, rt)));
            } else {
                store_res(std::format("cfire_c11_str_bytes({})", owned_str(rval, rt)));
            }
            return;
        }
        if (mname == "contains" && !args.empty()) {
            frontend::TypeId a0t = operand_mir_type(fn, lmap, args[0]);
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            if (is_str_recv) {
                if (a0t == frontend::TypeId::Char()) {
                    std::string ch = fresh_tmp("_cch");
                    std::string res = fresh_tmp("_ccr");
                    out << std::format("        cfire_owned_str {} = cfire_c11_fmt_char_val((uint32_t)({}), ((cfire_fmt_spec){{ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 }}));\n", ch, a0);
                    out << std::format("        bool {} = cfire_c11_str_contains({}, {});\n", res, owned_str(rval, rt), ch);
                    out << std::format("        cfire_owned_str_free(&{});\n", ch);
                    store_res(res);
                } else {
                    store_res(std::format("cfire_c11_str_contains({}, {})", owned_str(rval, rt), owned_str(a0, a0t)));
                }
            } else if (is_seq_recv) {
                frontend::TypeId el_t = slice_elem_type(seq_base_t);
                std::string ec = c_type_name(el_t);
                std::string slv, spv;
                seq_len_and_ptr(rval, ec, slv, spv);
                std::string tv = fresh_tmp("_ctgt");
                std::string a0_c = (el_t == frontend::TypeId::Str() && a0t.is_valid() && tt_.get(a0t).kind == frontend::TypeKind::Borrow)
                    ? std::format("cfire_c11_str_borrow_view({})", a0)
                    : coerce_value_to_type(a0, a0t, el_t);
                out << std::format("        {} {} = {};\n", ec, tv, a0_c);
                std::string fv = fresh_tmp("_cfnd");
                std::string idxv = fresh_tmp("_ci");
                out << std::format("        bool {} = false;\n", fv);
                out << std::format("        if ({}) {{ for (size_t {} = 0u; {} < {}; ++{}) {{ if ({}) {{ {} = true; break; }} }} }}\n",
                    spv, idxv, idxv, slv, idxv, emit_eq_cmp_expr(el_t, std::format("{}[{}]", spv, idxv), tv), fv);
                store_res(fv);
            }
            return;
        }
        if (mname == "starts_with" && !args.empty()) {
            std::string a0 = owned_str(emit_operand(fi, fn, args[0], out, mc.span, false), operand_mir_type(fn, lmap, args[0]));
            store_res(std::format("cfire_c11_str_starts_with({}, {})", owned_str(rval, rt), a0)); return;
        }
        if (mname == "ends_with" && !args.empty()) {
            std::string a0 = owned_str(emit_operand(fi, fn, args[0], out, mc.span, false), operand_mir_type(fn, lmap, args[0]));
            store_res(std::format("cfire_c11_str_ends_with({}, {})", owned_str(rval, rt), a0)); return;
        }
        if (mname == "trim" || mname == "trim_start" || mname == "trim_end") {
            const bool dst_is_view = dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Borrow &&
                                     tt_.get(dst_t).elem_type == frontend::TypeId::Str();
            std::string fn_base = (mname == "trim") ? "cfire_c11_str_trim"
                : (mname == "trim_start" ? "cfire_c11_str_trim_start" : "cfire_c11_str_trim_end");
            store_res(std::format("{}{}({})", fn_base, dst_is_view ? "_view" : "", owned_str(rval, rt)));
            return;
        }
        if ((mname == "strip_prefix" || mname == "strip_suffix") && !args.empty()) {
            frontend::TypeId a0t = operand_mir_type(fn, lmap, args[0]);
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            frontend::TypeId inner_t = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional)
                ? tt_.unwrap_optional(dst_t) : dst_t;
            const bool inner_is_view = inner_t.is_valid() && tt_.get(inner_t).kind == frontend::TypeKind::Borrow &&
                                       tt_.get(inner_t).elem_type == frontend::TypeId::Str();
            std::string oc = c_type_name(dst_t);
            std::string ov = fresh_tmp("_stpo");
            std::string sv = fresh_tmp("_stpv");
            const char* fn_nm = (mname == "strip_prefix") ? "cfire_c11_str_strip_prefix_view" : "cfire_c11_str_strip_suffix_view";
            out << std::format("        {} {} = {{0}};\n        cfire_str_view {} = {{0}};\n", oc, ov, sv);
            out << std::format("        if ({}({}, {}, &{})) {{ {}.has_val = 1; {}.value = {}; }}\n",
                fn_nm, owned_str(rval, rt), owned_str(a0, a0t), sv, ov, ov,
                inner_is_view ? sv : std::format("cfire_c11_str_materialize_view({})", sv));
            store_res(ov);
            return;
        }
        if (mname == "split" && !args.empty()) {
            frontend::TypeId a0t = operand_mir_type(fn, lmap, args[0]);
            std::string a0 = owned_str(emit_operand(fi, fn, args[0], out, mc.span, false), a0t);
            store_res(std::format("cfire_c11_str_split({}, {})", owned_str(rval, rt), a0));
            return;
        }
        if (mname == "split_n" && args.size() >= 2) {
            frontend::TypeId a0t = operand_mir_type(fn, lmap, args[0]);
            std::string a0 = owned_str(emit_operand(fi, fn, args[0], out, mc.span, false), a0t);
            std::string n_s = emit_operand(fi, fn, args[1], out, mc.span);
            store_res(std::format("cfire_c11_str_split_n({}, {}, (int64_t)({}), {}, {})",
                owned_str(rval, rt), a0, n_s, fesc, mc.span.line));
            return;
        }
        if (mname == "lines") {
            store_res(std::format("cfire_c11_str_lines({})", owned_str(rval, rt)));
            return;
        }
        if ((mname == "replace" || mname == "replace_all") && args.size() >= 2) {
            frontend::TypeId a0t = operand_mir_type(fn, lmap, args[0]);
            frontend::TypeId a1t = operand_mir_type(fn, lmap, args[1]);
            std::string a0 = owned_str(emit_operand(fi, fn, args[0], out, mc.span, false), a0t);
            std::string a1 = owned_str(emit_operand(fi, fn, args[1], out, mc.span, false), a1t);
            const char* fn_nm = (mname == "replace") ? "cfire_c11_str_replace" : "cfire_c11_str_replace_all";
            store_res(std::format("{}({}, {}, {})", fn_nm, owned_str(rval, rt), a0, a1));
            return;
        }
        if (mname == "replace_range" && args.size() >= 3) {
            std::string st_s = emit_operand(fi, fn, args[0], out, mc.span);
            std::string en_s = emit_operand(fi, fn, args[1], out, mc.span);
            frontend::TypeId rpt = operand_mir_type(fn, lmap, args[2]);
            std::string rp_s = owned_str(emit_operand(fi, fn, args[2], out, mc.span, false), rpt);
            out << std::format("        cfire_c11_str_replace_range({}, (int64_t)({}), (int64_t)({}), {}, {}, {});\n",
                recv_mut_addr(), st_s, en_s, rp_s, fesc, mc.span.line);
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (mname == "repeat" && !args.empty()) {
            std::string n_s = emit_operand(fi, fn, args[0], out, mc.span);
            store_res(std::format("cfire_c11_str_repeat({}, (int64_t)({}), {}, {})",
                owned_str(rval, rt), n_s, fesc, mc.span.line));
            return;
        }
        if (mname == "to_upper" || mname == "to_lower") {
            if (is_char_recv) {
                store_res(std::format("{}((uint32_t)({}))",
                    (mname == "to_upper") ? "cfire_c11_char_to_upper" : "cfire_c11_char_to_lower", rval));
            } else {
                store_res(std::format("{}({})",
                    (mname == "to_upper") ? "cfire_c11_str_to_upper" : "cfire_c11_str_to_lower", owned_str(rval, rt)));
            }
            return;
        }
        if (mname == "chars") {
            store_res(std::format("cfire_c11_str_chars({})", owned_str(rval, rt)));
            return;
        }
        if (is_char_recv) {
            if (mname == "is_ascii")        { store_res(std::format("cfire_c11_char_is_ascii((uint32_t)({}))", rval)); return; }
            if (mname == "is_whitespace")   { store_res(std::format("cfire_c11_char_is_whitespace((uint32_t)({}))", rval)); return; }
            if (mname == "is_alphabetic")   { store_res(std::format("cfire_c11_char_is_alphabetic((uint32_t)({}))", rval)); return; }
            if (mname == "is_digit")        { store_res(std::format("cfire_c11_char_is_digit((uint32_t)({}))", rval)); return; }
            if (mname == "is_alphanumeric") { store_res(std::format("cfire_c11_char_is_alphanumeric((uint32_t)({}))", rval)); return; }
            if (mname == "len_utf8")        { store_res(std::format("(({})cfire_c11_char_len_utf8((uint32_t)({})))", c_type_name(dst_t), rval)); return; }
        }
        if ((mname == "index_of" || mname == "last_index_of") && !args.empty()) {
            frontend::TypeId a0t = operand_mir_type(fn, lmap, args[0]);
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            std::string oc = c_type_name(dst_t);
            std::string v = fresh_tmp("_idx");
            out << std::format("        {} {} = {{0}};\n", oc, v);
            if (is_str_recv) {
                if (mname == "index_of" && args.size() >= 2) {
                    std::string start_s = emit_operand(fi, fn, args[1], out, mc.span);
                    if (a0t == frontend::TypeId::Char()) {
                        std::string ch = fresh_tmp("_ich");
                        out << std::format("        {{ cfire_owned_str {} = cfire_c11_fmt_char_val((uint32_t)({}), ((cfire_fmt_spec){{ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 }})); "
                                           "{}.has_val = cfire_c11_str_index_of_from({}, {}, (int64_t)({}), &{}.value, {}, {}) ? 1 : 0; cfire_owned_str_free(&{}); }}\n",
                            ch, a0, v, owned_str(rval, rt), ch, start_s, v, fesc, mc.span.line, ch);
                    } else {
                        out << std::format("        {}.has_val = cfire_c11_str_index_of_from({}, {}, (int64_t)({}), &{}.value, {}, {}) ? 1 : 0;\n",
                            v, owned_str(rval, rt), owned_str(a0, a0t), start_s, v, fesc, mc.span.line);
                    }
                } else {
                    const char* fn_name = (mname == "index_of") ? "cfire_c11_str_index_of" : "cfire_c11_str_last_index_of";
                    if (a0t == frontend::TypeId::Char()) {
                        std::string ch = fresh_tmp("_ich");
                        out << std::format("        {{ cfire_owned_str {} = cfire_c11_fmt_char_val((uint32_t)({}), ((cfire_fmt_spec){{ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 }})); "
                                           "{}.has_val = {}({}, {}, &{}.value) ? 1 : 0; cfire_owned_str_free(&{}); }}\n",
                            ch, a0, v, fn_name, owned_str(rval, rt), ch, v, ch);
                    } else {
                        out << std::format("        {}.has_val = {}({}, {}, &{}.value) ? 1 : 0;\n",
                            v, fn_name, owned_str(rval, rt), owned_str(a0, a0t), v);
                    }
                }
            } else if (is_seq_recv) {
                frontend::TypeId el_t = slice_elem_type(seq_base_t);
                std::string ec = c_type_name(el_t);
                std::string slv, spv;
                seq_len_and_ptr(rval, ec, slv, spv);
                std::string tv = fresh_tmp("_itgt");
                std::string a0_c = (el_t == frontend::TypeId::Str() && a0t.is_valid() && tt_.get(a0t).kind == frontend::TypeKind::Borrow)
                    ? std::format("cfire_c11_str_borrow_view({})", a0)
                    : coerce_value_to_type(a0, a0t, el_t);
                out << std::format("        {} {} = {};\n", ec, tv, a0_c);
                std::string idxv = fresh_tmp("_ii");
                out << std::format("        if ({}) {{ for (size_t {} = 0u; {} < {}; ++{}) {{ if ({}) {{ {}.has_val = 1; {}.value = (int64_t){}; break; }} }} }}\n",
                    spv, idxv, idxv, slv, idxv, emit_eq_cmp_expr(el_t, std::format("{}[{}]", spv, idxv), tv), v, v, idxv);
            }
            store_res(v);
            return;
        }
        if (mname == "get" && !args.empty()) {
            std::string ix_s = emit_operand(fi, fn, args[0], out, mc.span);
            std::string oc = c_type_name(dst_t);
            std::string ov = fresh_tmp("_go");
            out << std::format("        {} {} = {{0}};\n", oc, ov);
            if (is_str_recv) {
                out << std::format("        if (cfire_c11_str_get({}, (int64_t)({}), &{}.value)) {{ {}.has_val = 1; }}\n",
                    owned_str(rval, rt), ix_s, ov, ov);
            } else if (is_seq_recv) {
                frontend::TypeId el_t = slice_elem_type(seq_base_t);
                std::string ec = c_type_name(el_t);
                std::string slv, spv;
                seq_len_and_ptr(rval, ec, slv, spv);
                std::string iv = fresh_tmp("_gix");
                out << std::format("        int64_t {} = (int64_t)({});\n", iv, ix_s);
                std::string raw_el = std::format("{}[(size_t){}]", spv, iv);
                std::string cloned_el = (el_t.is_valid() && type_needs_drop(el_t))
                    ? std::format("cfire_clone_{}({})", type_helper_tag(el_t), raw_el)
                    : raw_el;
                out << std::format("        if ({} >= 0 && (uint64_t){} < {} && {}) {{ {}.has_val = 1; {}.value = {}; }}\n",
                    iv, iv, slv, spv, ov, ov, cloned_el);
            }
            store_res(ov);
            return;
        }
        if (mname == "first" || mname == "last") {
            std::string oc = c_type_name(dst_t);
            std::string ov = fresh_tmp("_flo");
            out << std::format("        {} {} = {{0}};\n", oc, ov);
            if (is_seq_recv) {
                frontend::TypeId el_t = slice_elem_type(seq_base_t);
                std::string ec = c_type_name(el_t);
                std::string slv, spv;
                seq_len_and_ptr(rval, ec, slv, spv);
                std::string idx_expr = (mname == "first") ? "0u" : std::format("({} - 1u)", slv);
                std::string raw_el = std::format("{}[{}]", spv, idx_expr);
                std::string cloned_el = (el_t.is_valid() && type_needs_drop(el_t))
                    ? std::format("cfire_clone_{}({})", type_helper_tag(el_t), raw_el)
                    : raw_el;
                out << std::format("        if ({} > 0u && {}) {{ {}.has_val = 1; {}.value = {}; }}\n",
                    slv, spv, ov, ov, cloned_el);
            }
            store_res(ov);
            return;
        }
        if (mname == "char_at" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            store_res(std::format("cfire_c11_str_char_at({}, (int64_t)({}), {}, {})", owned_str(rval, rt), a0, fesc, mc.span.line));
            return;
        }
        if (mname == "from_utf8" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            std::string rc = c_type_name(dst_t);
            std::string v = fresh_tmp("_fu8");
            out << std::format("        {} {} = {{0}};\n", rc, v);
            out << std::format("        {}.is_ok = cfire_c11_str_from_utf8({}, &{}.data.ok, &{}.data.err) ? 1 : 0;\n", v, a0, v, v);
            store_res(v);
            return;
        }
        if (mname == "from_bytes_unchecked" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            store_res(std::format("cfire_c11_str_from_bytes_unchecked({})", a0)); return;
        }
        if (mname == "from_utf8_lossy" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span, false);
            store_res(std::format("cfire_c11_str_from_utf8_lossy({})", a0)); return;
        }
        if (mname == "push" && !args.empty()) {
            if (is_str_recv) {
                std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
                out << std::format("        cfire_c11_str_push_char({}, (uint32_t)({}));\n", recv_mut_addr(), a0);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            frontend::TypeId el_t = slice_elem_type(rt);
            std::string ec = c_type_name(el_t);
            std::string a0 = coerce_value_to_type(emit_operand(fi, fn, args[0], out, mc.span), operand_mir_type(fn, lmap, args[0]), el_t);
            std::string pe = fresh_tmp("_pe");
            out << std::format("        {{ {} {} = {}; cfire_c11_vec_push({}, &{}, sizeof({}), _Alignof({})); }}\n",
                ec, pe, a0, recv_mut_addr(), pe, ec, ec);
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (mname == "pop") {
            if (is_str_recv) {
                std::string oc = c_type_name(dst_t);
                std::string po = fresh_tmp("_cpo");
                out << std::format("        {} {} = {{0}};\n", oc, po);
                out << std::format("        if (cfire_c11_str_pop_char({}, &{}.value)) {{ {}.has_val = 1; }}\n", recv_mut_addr(), po, po);
                store_res(po);
                return;
            }
            frontend::TypeId el_t = slice_elem_type(rt);
            std::string ec = c_type_name(el_t);
            std::string oc = c_type_name(dst_t);
            std::string po = fresh_tmp("_po");
            out << std::format("        {} {} = {{0}};\n", oc, po);
            out << std::format("        {}.has_val = cfire_c11_vec_pop({}, &{}.value, sizeof({})) ? 1 : 0;\n", po, recv_mut_addr(), po, ec);
            store_res(po);
            return;
        }
        if (mname == "reverse") {
            std::string ra = recv_mut_addr();
            frontend::TypeId el_t = slice_elem_type(seq_base_t);
            std::string ec = c_type_name(el_t);
            if (is_arr_recv) {
                out << std::format("        cfire_c11_vec_reverse(({})->data, {}u, sizeof({}));\n", ra, seq_td.array_len, ec);
            } else {
                out << std::format("        if ({} && ({})->ptr) {{ if (({})->cap == 0u) *{} = cfire_c11_vec_materialize_owned(*{}, sizeof({}), _Alignof({})); cfire_c11_vec_reverse(({})->ptr, ({})->len, sizeof({})); }}\n",
                    ra, ra, ra, ra, ra, ec, ec, ra, ra, ec);
            }
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (mname == "reversed") {
            frontend::TypeId el_t = slice_elem_type(seq_base_t);
            std::string ec = c_type_name(el_t);
            std::string rv = fresh_tmp("_revs");
            if (is_arr_recv) {
                std::string slv, spv;
                seq_len_and_ptr(rval, ec, slv, spv);
                out << std::format("        cfire_owned_vec {} = cfire_c11_vec_alloc_exact(sizeof({}), _Alignof({}), {}, {});\n",
                    rv, ec, ec, slv, slv);
                if (el_t.is_valid() && type_needs_drop(el_t)) {
                    std::string idxv = fresh_tmp("_ri");
                    out << std::format("        for (size_t {} = 0u; {} < {}; ++{}) {{ (({}*)({}.ptr))[{}] = cfire_clone_{}({}[{}]); }}\n",
                        idxv, idxv, slv, idxv, ec, rv, idxv, type_helper_tag(el_t), spv, idxv);
                } else {
                    out << std::format("        if ({} > 0u) memcpy({}.ptr, {}, {} * sizeof({}));\n", slv, rv, spv, slv, ec);
                }
            } else {
                std::string cloned = type_needs_drop(seq_base_t)
                    ? std::format("cfire_clone_{}({})", type_helper_tag(seq_base_t), rval)
                    : std::format("cfire_c11_vec_clone({}, sizeof({}), _Alignof({}))", rval, ec, ec);
                out << std::format("        cfire_owned_vec {} = {};\n", rv, cloned);
            }
            out << std::format("        cfire_c11_vec_reverse({}.ptr, {}.len, sizeof({}));\n", rv, rv, ec);
            store_res(rv);
            return;
        }
        if (mname == "sort" || mname == "sorted" || mname == "sort_by" || mname == "sorted_by" ||
            mname == "sort_by_key" || mname == "sorted_by_key") {
            const bool is_in_place = (mname == "sort" || mname == "sort_by" || mname == "sort_by_key");
            frontend::TypeId el_t = slice_elem_type(seq_base_t);
            std::string ec = c_type_name(el_t);
            std::string less_fn;
            std::string fn_ptr = "NULL";
            std::string ctx_ptr = "NULL";
            if (mname == "sort_by" || mname == "sorted_by" || mname == "sort_by_key" || mname == "sorted_by_key") {
                std::optional<ir::MirOperand> cmp_op;
                if (!args.empty()) cmp_op = args[0];
                else if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc.callee); cb && cb->closure_arg) {
                    cmp_op = ir::MirOpCopy{*cb->closure_arg};
                }
                if (cmp_op) {
                    ClosureSigTypes csig = inspect_closure_op_sig(fi, fn, *cmp_op);
                    const char* ktag = (mname == "sort_by" || mname == "sorted_by") ? "less" : "by";
                    less_fn = ensure_closure_pred_tramp(ktag, el_t, csig);
                    std::string clv = fresh_tmp("_scl");
                    std::string cls = emit_operand(fi, fn, *cmp_op, out, mc.span, false);
                    out << std::format("        cfire_closure_void {} = {};\n", clv, cls);
                    fn_ptr = std::format("(void*)({}.fn)", clv);
                    ctx_ptr = std::format("{}.ctx", clv);
                } else {
                    less_fn = ensure_col_less_tramp(el_t);
                }
            } else {
                less_fn = ensure_col_less_tramp(el_t);
            }
            if (is_in_place) {
                std::string ra = recv_mut_addr();
                if (is_arr_recv) {
                    out << std::format("        cfire_c11_msort(({})->data, {}u, sizeof({}), {}, {}, {});\n",
                        ra, seq_td.array_len, ec, less_fn, fn_ptr, ctx_ptr);
                } else {
                    out << std::format("        if ({} && ({})->ptr && ({})->len > 1u) {{ if (({})->cap == 0u) *{} = cfire_c11_vec_materialize_owned(*{}, sizeof({}), _Alignof({})); cfire_c11_msort(({})->ptr, ({})->len, sizeof({}), {}, {}, {}); }}\n",
                        ra, ra, ra, ra, ra, ra, ec, ec, ra, ra, ec, less_fn, fn_ptr, ctx_ptr);
                }
                out << "        goto bb" << mc.next_bb << ";\n";
            } else {
                std::string sv = fresh_tmp("_srts");
                if (is_arr_recv) {
                    std::string slv, spv;
                    seq_len_and_ptr(rval, ec, slv, spv);
                    out << std::format("        cfire_owned_vec {} = cfire_c11_vec_alloc_exact(sizeof({}), _Alignof({}), {}, {});\n",
                        sv, ec, ec, slv, slv);
                    if (el_t.is_valid() && type_needs_drop(el_t)) {
                        std::string idxv = fresh_tmp("_sri");
                        out << std::format("        for (size_t {} = 0u; {} < {}; ++{}) {{ (({}*)({}.ptr))[{}] = cfire_clone_{}({}[{}]); }}\n",
                            idxv, idxv, slv, idxv, ec, sv, idxv, type_helper_tag(el_t), spv, idxv);
                    } else {
                        out << std::format("        if ({} > 0u) memcpy({}.ptr, {}, {} * sizeof({}));\n", slv, sv, spv, slv, ec);
                    }
                } else {
                    std::string cloned = type_needs_drop(seq_base_t)
                        ? std::format("cfire_clone_{}({})", type_helper_tag(seq_base_t), rval)
                        : std::format("cfire_c11_vec_clone({}, sizeof({}), _Alignof({}))", rval, ec, ec);
                    out << std::format("        cfire_owned_vec {} = {};\n", sv, cloned);
                }
                out << std::format("        cfire_c11_msort({}.ptr, {}.len, sizeof({}), {}, {}, {});\n",
                    sv, sv, ec, less_fn, fn_ptr, ctx_ptr);
                store_res(sv);
            }
            return;
        }
        if (mname == "to_string") {
            if (const auto* tfn = find_to_string_fn(rt)) {
                frontend::TypeId rvt = tfn->locals[*tfn->receiver_local].type;
                std::string arg_e = (tt_.get(rvt).kind == frontend::TypeKind::Borrow)
                    ? std::format("&({})", rval)
                    : ((type_needs_drop(rt) && !is_move_only_or_own_type(rt))
                        ? std::format("cfire_clone_{}({})", type_helper_tag(rt), rval)
                        : rval);
                store_res(std::format("{}({})", fn_c_name_.at(tfn->sym), arg_e));
                return;
            }
            if (const auto* em = resolve_enum_meta(rt)) {
                std::string en = fresh_tmp("_ens");
                out << std::format("        cfire_owned_str {} = cfire_c11_str_lit(\"?\", 1u);\n", en);
                out << std::format("        switch ({}) {{\n",
                    em->is_tagged_union ? std::format("({}).tag", rval) : std::format("(int32_t)({})", rval));
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& vname = em->variants[vi].name;
                    out << std::format("            case {}: {} = cfire_c11_str_lit({}, {}u); break;\n",
                        vi, en, c_escape_string(vname), vname.size());
                }
                out << "            default: break;\n        }\n";
                store_res(en);
                return;
            }
            if (needs_fmt_helper_fn(rt)) {
                std::string fb = fresh_tmp("_tsb");
                out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", fb);
                out << std::format("        {}(&{}, {}, {});\n",
                    ensure_fmt_helper(rt), fb, rval, fmt_elem_top_in_range(rt) ? "true" : "false");
                store_res(std::format("cfire_c11_fmt_buf_finish(&{})", fb));
                return;
            }
        }
        if (mname == "insert" && args.size() >= 2) {
            frontend::TypeId el_t = slice_elem_type(rt);
            std::string ec = c_type_name(el_t);
            std::string ix_s = emit_operand(fi, fn, args[0], out, mc.span);
            std::string v_s = coerce_value_to_type(emit_operand(fi, fn, args[1], out, mc.span), operand_mir_type(fn, lmap, args[1]), el_t);
            std::string ie = fresh_tmp("_ie");
            out << std::format("        {{ {} {} = {}; cfire_c11_vec_insert({}, (int64_t)({}), &{}, sizeof({}), _Alignof({}), {}, {}); }}\n",
                ec, ie, v_s, recv_mut_addr(), ix_s, ie, ec, ec, fesc, mc.span.line);
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if ((mname == "remove" || mname == "swap_remove") && !args.empty()) {
            frontend::TypeId el_t = slice_elem_type(rt);
            std::string ec = c_type_name(el_t);
            std::string ix_s = emit_operand(fi, fn, args[0], out, mc.span);
            std::string ro = fresh_tmp("_rmo");
            const char* fn_nm = (mname == "remove") ? "cfire_c11_vec_remove" : "cfire_c11_vec_swap_remove";
            out << std::format("        {} {} = {{0}};\n", ec, ro);
            out << std::format("        {}({}, (int64_t)({}), &{}, sizeof({}), {}, {});\n",
                fn_nm, recv_mut_addr(), ix_s, ro, ec, fesc, mc.span.line);
            store_res(ro);
            return;
        }
        if (mname == "truncate" && !args.empty()) {
            std::string ra = recv_mut_addr();
            std::string n_s = emit_operand(fi, fn, args[0], out, mc.span);
            std::string nv = fresh_tmp("_trn");
            std::string vp = fresh_tmp("_trv");
            out << std::format("        int64_t {} = (int64_t)({});\n", nv, n_s);
            out << std::format("        if ({} < 0) cfire_c11_panic_at(\"'truncate' called with a negative length\", {}, {});\n", nv, fesc, mc.span.line);
            out << std::format("        cfire_owned_vec* {} = {};\n", vp, ra);
            frontend::TypeId el_t = slice_elem_type(rt);
            out << std::format("        if ({} && (size_t){} < {}->len) {{\n", vp, nv, vp);
            if (el_t.is_valid() && type_needs_drop(el_t)) {
                std::string ec = c_type_name(el_t);
                std::string dfn = ensure_type_helpers(el_t);
                std::string idxv = fresh_tmp("_tri");
                out << std::format("            for (size_t {} = (size_t){}; {} < {}->len; ++{}) {{ {}((({}*)({}->ptr)) + {}); }}\n",
                    idxv, nv, idxv, vp, idxv, dfn, ec, vp, idxv);
            }
            out << std::format("            {}->len = (size_t){};\n        }}\n", vp, nv);
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (mname == "extend" && !args.empty()) {
            std::string ra = recv_mut_addr();
            frontend::TypeId el_t = slice_elem_type(rt);
            std::string ec = c_type_name(el_t);
            std::string ov = fresh_tmp("_exoth");
            std::string vp = fresh_tmp("_exv");
            std::string oth_s = emit_operand(fi, fn, args[0], out, mc.span, false);
            out << std::format("        cfire_owned_vec {} = {};\n", ov, oth_s);
            out << std::format("        cfire_owned_vec* {} = {};\n", vp, ra);
            out << std::format("        if ({} && {}.len > 0u && {}.ptr) {{\n", vp, ov, ov);
            out << std::format("            cfire_c11_vec_ensure_owned_cap({}, {}->len + {}.len, sizeof({}), _Alignof({}));\n", vp, vp, ov, ec, ec);
            if (el_t.is_valid() && type_needs_drop(el_t)) {
                std::string idxv = fresh_tmp("_exi");
                out << std::format("            for (size_t {} = 0u; {} < {}.len; ++{}) {{ (({}*)({}->ptr))[{}->len + {}] = cfire_clone_{}(((const {}*)({}.ptr))[{}]); }}\n",
                    idxv, idxv, ov, idxv, ec, vp, vp, idxv, type_helper_tag(el_t), ec, ov, idxv);
            } else {
                out << std::format("            memcpy((uint8_t*)({}->ptr) + ({}->len * sizeof({})), {}.ptr, {}.len * sizeof({}));\n",
                    vp, vp, ec, ov, ov, ec);
            }
            out << std::format("            {}->len += {}.len;\n        }}\n", vp, ov);
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (mname == "clear") {
            std::string ra = recv_mut_addr();
            frontend::TypeId el_t = slice_elem_type(rt);
            if (el_t.is_valid() && type_needs_drop(el_t)) {
                std::string ec = c_type_name(el_t);
                std::string dfn = ensure_type_helpers(el_t);
                std::string vptr = fresh_tmp("_cv");
                std::string idx = fresh_tmp("_ci");
                out << std::format("        {{ cfire_owned_vec* {} = {}; if ({} && {}->len > 0u) {{ for (size_t {} = 0; {} < {}->len; ++{}) {{ {}((({}*)({}->ptr)) + {}); }} {}->len = 0u; }} }}\n",
                    vptr, ra, vptr, vptr, idx, idx, vptr, idx, dfn, ec, vptr, idx, vptr);
            } else {
                out << std::format("        if (({})->len > 0) ({})->len = 0u;\n", ra, ra);
            }
            out << "        goto bb" << mc.next_bb << ";\n";
            return;
        }
        if (mname == "is_some") { store_res(std::format("((bool)({}).has_val)", rval)); return; }
        if (mname == "is_none") { store_res(std::format("(!(bool)({}).has_val)", rval)); return; }
        if (mname == "unwrap") {
            if (rtd.kind == frontend::TypeKind::Optional) {
                out << std::format("        if (!({}).has_val) cfire_c11_panic_at(\"unwrap called on none\", {}, {});\n", rval, fesc, mc.span.line);
                std::string ux = std::format("({}).value", rval);
                if (dst_t.is_valid() && type_needs_drop(dst_t)) ux = std::format("cfire_clone_{}({})", type_helper_tag(dst_t), ux);
                store_res(ux);
            } else {
                out << std::format("        if (!({}).is_ok) cfire_c11_panic_at(\"unwrap called on error\", {}, {});\n", rval, fesc, mc.span.line);
                std::string ux = std::format("({}).data.ok", rval);
                if (dst_t.is_valid() && type_needs_drop(dst_t)) ux = std::format("cfire_clone_{}({})", type_helper_tag(dst_t), ux);
                store_res(ux);
            }
            return;
        }
        if (mname == "unwrap_or" && !args.empty()) {
            std::string a0 = coerce_value_to_type(emit_operand(fi, fn, args[0], out, mc.span), operand_mir_type(fn, lmap, args[0]), dst_t);
            if (rtd.kind == frontend::TypeKind::Optional) {
                std::string okv = std::format("({}).value", rval);
                if (dst_t.is_valid() && type_needs_drop(dst_t)) okv = std::format("cfire_clone_{}({})", type_helper_tag(dst_t), okv);
                store_res(std::format("(({}).has_val ? ({}) : ({}))", rval, okv, a0));
            } else {
                std::string okv = std::format("({}).data.ok", rval);
                if (dst_t.is_valid() && type_needs_drop(dst_t)) okv = std::format("cfire_clone_{}({})", type_helper_tag(dst_t), okv);
                store_res(std::format("(({}).is_ok ? ({}) : ({}))", rval, okv, a0));
            }
            return;
        }
        if (mname == "is_ok") { store_res(std::format("((bool)({}).is_ok)", rval)); return; }
        if (mname == "is_err") { store_res(std::format("(!(bool)({}).is_ok)", rval)); return; }
        if (mname == "message") { store_res(std::format("cfire_c11_str_copy_if_owned(({}).message)", rval)); return; }
        if (mname == "code") { store_res(std::format("((int32_t)({}).code)", rval)); return; }
        if (mname == "string" && (rt_val.is_valid() && (tt_.get(rt_val).name == "path" || tt_.get(rt_val).name == "fs.Path" || tt_.get(rt_val).name == "fs::Path"))) {
            store_res(std::format("cfire_c11_str_copy_if_owned({})", rval));
            return;
        }
        if (mname == "file" || mname == "line" || mname == "trace") {
            std::string dst_c = c_type_name(dst_t);
            std::string ev = fresh_tmp("_evar");
            out << std::format("        cfire_error {} = {};\n", ev, rval);
            if (mname == "file") {
                store_res(std::format("cfire_error_file(&{})", ev));
            } else if (mname == "line") {
                store_res(std::format("(({})cfire_error_line(&{}))", dst_c, ev));
            } else {
                store_res(std::format("cfire_error_format_trace(&{})", ev));
            }
            return;
        }
        if (is_seq_recv && (mname == "binary_search" || mname == "is_sorted" ||
                            mname == "filter" || mname == "map" || mname == "collect" ||
                            mname == "sum" || mname == "fold" || mname == "count" ||
                            mname == "any" || mname == "all" ||
                            ((mname == "min" || mname == "max") && args.empty()))) {
            frontend::TypeId el_t = slice_elem_type(seq_base_t);
            std::string ec = c_type_name(el_t);
            std::string slv, spv;
            seq_len_and_ptr(rval, ec, slv, spv);
            auto get_cl_op = [&](const std::vector<ir::MirOperand>& a, std::size_t idx) -> std::optional<ir::MirOperand> {
                if (idx < a.size()) return a[idx];
                if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc.callee); cb && cb->closure_arg) {
                    return ir::MirOpCopy{*cb->closure_arg};
                }
                return std::nullopt;
            };
            if (mname == "count") {
                store_res(std::format("((int64_t)({}))", slv));
                return;
            }
            if (mname == "collect") {
                if (is_arr_recv) {
                    std::string rv = fresh_tmp("_scol");
                    out << std::format("        cfire_owned_vec {} = cfire_c11_vec_alloc_exact(sizeof({}), _Alignof({}), {}, {});\n", rv, ec, ec, slv, slv);
                    if (el_t.is_valid() && type_needs_drop(el_t)) {
                        std::string iv = fresh_tmp("_sci");
                        out << std::format("        for (size_t {} = 0u; {} < {}; ++{}) {{ (({}*){}.ptr)[{}] = cfire_clone_{}({}[{}]); }}\n",
                            iv, iv, slv, iv, ec, rv, iv, type_helper_tag(el_t), spv, iv);
                    } else {
                        out << std::format("        if ({} > 0u) memcpy({}.ptr, {}, {} * sizeof({}));\n", slv, rv, spv, slv, ec);
                    }
                    store_res(rv);
                } else {
                    store_res(type_needs_drop(seq_base_t)
                        ? std::format("cfire_clone_{}({})", type_helper_tag(seq_base_t), rval)
                        : std::format("cfire_c11_vec_clone({}, sizeof({}), _Alignof({}))", rval, ec, ec));
                }
                return;
            }
            if (mname == "is_sorted") {
                std::string less_fn = ensure_col_less_tramp(el_t);
                std::string rv = fresh_tmp("_isrt");
                std::string iv = fresh_tmp("_isi");
                out << std::format("        bool {} = true;\n        for (size_t {} = 1u; {} < {}; ++{}) {{ if ({}(&{}[{}], &{}[{} - 1u], NULL, NULL)) {{ {} = false; break; }} }}\n",
                    rv, iv, iv, slv, iv, less_fn, spv, iv, spv, iv, rv);
                store_res(rv);
                return;
            }
            if (mname == "binary_search" && !args.empty()) {
                std::string less_fn = ensure_col_less_tramp(el_t);
                std::string tv = fresh_tmp("_bst");
                frontend::TypeId at = operand_mir_type(fn, lmap, args[0]);
                std::string av = coerce_operand_to_type(args[0], emit_operand(fi, fn, args[0], out, mc.span, false), at, el_t);
                out << std::format("        {} {} = {};\n", ec, tv, av);
                std::string ov = fresh_tmp("_bso"), lo = fresh_tmp("_blo"), hi = fresh_tmp("_bhi"), md = fresh_tmp("_bmd");
                out << std::format("        {} {} = {{0}}; size_t {} = 0u, {} = {};\n", c_type_name(dst_t), ov, lo, hi, slv);
                out << std::format("        while ({} < {}) {{\n", lo, hi);
                out << std::format("            size_t {} = {} + ({} - {}) / 2u;\n", md, lo, hi, lo);
                out << std::format("            if ({}(&{}[{}], &{}, NULL, NULL)) {{ {} = {} + 1u; }}\n", less_fn, spv, md, tv, lo, md);
                out << std::format("            else if ({}(&{}, &{}[{}], NULL, NULL)) {{ {} = {}; }}\n", less_fn, tv, spv, md, hi, md);
                out << std::format("            else {{ {}.has_val = 1; {}.value = (int64_t){}; break; }}\n", ov, ov, md);
                out << "        }\n";
                store_res(ov);
                return;
            }
            if (mname == "sum") {
                std::string dst_c = c_type_name(dst_t);
                std::string rv = fresh_tmp("_ssum"), iv = fresh_tmp("_ssi");
                out << std::format("        {} {} = ({})0;\n        for (size_t {} = 0u; {} < {}; ++{}) {{ {} += ({}){}[{}]; }}\n",
                    dst_c, rv, dst_c, iv, iv, slv, iv, rv, dst_c, spv, iv);
                store_res(rv);
                return;
            }
            if ((mname == "min" || mname == "max") && args.empty()) {
                std::string less_fn = ensure_col_less_tramp(el_t);
                std::string ov = fresh_tmp("_smmo"), iv = fresh_tmp("_smmi");
                std::string cmp = (mname == "min")
                    ? std::format("{}(&{}[{}], &{}.value, NULL, NULL)", less_fn, spv, iv, ov)
                    : std::format("{}(&{}.value, &{}[{}], NULL, NULL)", less_fn, ov, spv, iv);
                out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), ov);
                out << std::format("        if ({} > 0u && {}) {{\n", slv, spv);
                out << std::format("            {}.has_val = 1; {}.value = {};\n", ov, ov,
                    (el_t.is_valid() && type_needs_drop(el_t)) ? std::format("cfire_clone_{}({}[0])", type_helper_tag(el_t), spv) : std::format("{}[0]", spv));
                out << std::format("            for (size_t {} = 1u; {} < {}; ++{}) {{\n", iv, iv, slv, iv);
                out << std::format("                if ({}) {{ ", cmp);
                if (el_t.is_valid() && type_needs_drop(el_t)) {
                    out << std::format("cfire_assign_{}(&{}.value, cfire_clone_{}({}[{}]));", type_helper_tag(el_t), ov, type_helper_tag(el_t), spv, iv);
                } else {
                    out << std::format("{}.value = {}[{}];", ov, spv, iv);
                }
                out << " }\n            }\n        }\n";
                store_res(ov);
                return;
            }
            if (mname == "any" || mname == "all") {
                const bool is_any = (mname == "any");
                std::string rv = fresh_tmp("_saa"), iv = fresh_tmp("_sai");
                out << std::format("        bool {} = {};\n", rv, is_any ? "false" : "true");
                if (auto cop = get_cl_op(args, 0)) {
                    std::string clv = fresh_tmp("_sacl");
                    std::string cls = emit_operand(fi, fn, *cop, out, mc.span, false);
                    out << std::format("        cfire_closure_void {} = {};\n", clv, cls);
                    out << std::format("        for (size_t {} = 0u; {} < {}; ++{}) {{\n", iv, iv, slv, iv);
                    out << std::format("            bool _pm = ((bool (*)(void*, {}))({}.fn))({}.ctx, {}[{}]);\n", ec, clv, clv, spv, iv);
                    if (is_any) out << std::format("            if (_pm) {{ {} = true; break; }}\n", rv);
                    else out << std::format("            if (!_pm) {{ {} = false; break; }}\n", rv);
                    out << "        }\n";
                }
                store_res(rv);
                return;
            }
            if (mname == "filter") {
                std::string rv = fresh_tmp("_sflt"), iv = fresh_tmp("_sfi");
                out << std::format("        cfire_owned_vec {} = {{ NULL, 0u, 0u }};\n", rv);
                if (auto cop = get_cl_op(args, 0)) {
                    std::string clv = fresh_tmp("_sfcl");
                    std::string cls = emit_operand(fi, fn, *cop, out, mc.span, false);
                    out << std::format("        cfire_closure_void {} = {};\n", clv, cls);
                    out << std::format("        for (size_t {} = 0u; {} < {}; ++{}) {{\n", iv, iv, slv, iv);
                    out << std::format("            if (((bool (*)(void*, {}))({}.fn))({}.ctx, {}[{}])) {{\n", ec, clv, clv, spv, iv);
                    std::string el_v = (el_t.is_valid() && type_needs_drop(el_t))
                        ? std::format("cfire_clone_{}({}[{}])", type_helper_tag(el_t), spv, iv)
                        : std::format("{}[{}]", spv, iv);
                    out << std::format("                if ({}.len >= {}.cap) {{ size_t _nc = {}.cap == 0u ? 8u : {}.cap * 2u; {}.ptr = cfire_realloc({}.ptr, {}.cap * sizeof({}), _nc * sizeof({}), _Alignof({})); {}.cap = _nc; }}\n",
                        rv, rv, rv, rv, rv, rv, rv, ec, ec, ec, rv);
                    out << std::format("                (({}*){}.ptr)[{}.len++] = {};\n", ec, rv, rv, el_v);
                    out << "            }\n        }\n";
                }
                store_res(rv);
                return;
            }
            if (mname == "map") {
                frontend::TypeId out_el = slice_elem_type(dst_t);
                std::string oec = c_type_name(out_el);
                std::string rv = fresh_tmp("_smap"), iv = fresh_tmp("_smi");
                out << std::format("        cfire_owned_vec {} = cfire_c11_vec_alloc_exact(sizeof({}), _Alignof({}), {}, {});\n", rv, oec, oec, slv, slv);
                if (auto cop = get_cl_op(args, 0)) {
                    std::string clv = fresh_tmp("_smcl");
                    std::string cls = emit_operand(fi, fn, *cop, out, mc.span, false);
                    out << std::format("        cfire_closure_void {} = {};\n", clv, cls);
                    out << std::format("        for (size_t {} = 0u; {} < {}; ++{}) {{\n", iv, iv, slv, iv);
                    out << std::format("            (({}*){}.ptr)[{}] = (({} (*)(void*, {}))({}.fn))({}.ctx, {}[{}]);\n",
                        oec, rv, iv, oec, ec, clv, clv, spv, iv);
                    out << "        }\n";
                }
                store_res(rv);
                return;
            }
            if (mname == "fold" && !args.empty()) {
                std::string acc_c = c_type_name(dst_t);
                std::string accv = fresh_tmp("_sfld"), iv = fresh_tmp("_sfldi");
                frontend::TypeId it_t = operand_mir_type(fn, lmap, args[0]);
                std::string init_s = coerce_operand_to_type(args[0], emit_operand(fi, fn, args[0], out, mc.span, true), it_t, dst_t);
                out << std::format("        {} {} = {};\n", acc_c, accv, init_s);
                if (auto cop = get_cl_op(args, 1)) {
                    std::string clv = fresh_tmp("_sfldcl");
                    std::string cls = emit_operand(fi, fn, *cop, out, mc.span, false);
                    out << std::format("        cfire_closure_void {} = {};\n", clv, cls);
                    out << std::format("        for (size_t {} = 0u; {} < {}; ++{}) {{\n", iv, iv, slv, iv);
                    out << std::format("            {} _nxt = (({} (*)(void*, {}, {}))({}.fn))({}.ctx, {}, {}[{}]);\n",
                        acc_c, acc_c, acc_c, ec, clv, clv, accv, spv, iv);
                    if (dst_t.is_valid() && type_needs_drop(dst_t)) {
                        out << std::format("            cfire_assign_{}(&{}, _nxt);\n", type_helper_tag(dst_t), accv);
                    } else {
                        out << std::format("            {} = _nxt;\n", accv);
                    }
                    out << "        }\n";
                }
                store_res(accv);
                return;
            }
        }

        if (is_float_recv) {
            const bool is_f32 = (rtd.kind == frontend::TypeKind::Float32);
            const char* fc = is_f32 ? "float" : "double";
            if (mname == "abs")      { store_res(std::format("{}(({})({}))", is_f32 ? "fabsf" : "fabs", fc, rval)); return; }
            if (mname == "floor")    { store_res(std::format("{}(({})({}))", is_f32 ? "floorf" : "floor", fc, rval)); return; }
            if (mname == "ceil")     { store_res(std::format("{}(({})({}))", is_f32 ? "ceilf" : "ceil", fc, rval)); return; }
            if (mname == "round")    { store_res(std::format("{}(({})({}))", is_f32 ? "roundf" : "round", fc, rval)); return; }
            if (mname == "trunc")    { store_res(std::format("{}(({})({}))", is_f32 ? "truncf" : "trunc", fc, rval)); return; }
            if (mname == "fract") {
                std::string fv = fresh_tmp("_fr");
                out << std::format("        {} {} = ({})({});\n", fc, fv, fc, rval);
                store_res(std::format("({} - {}({}))", fv, is_f32 ? "truncf" : "trunc", fv));
                return;
            }
            if (mname == "sqrt")     { store_res(std::format("{}(({})({}))", is_f32 ? "sqrtf" : "sqrt", fc, rval)); return; }
            if (mname == "cbrt")     { store_res(std::format("{}(({})({}))", is_f32 ? "cbrtf" : "cbrt", fc, rval)); return; }
            if (mname == "exp")      { store_res(std::format("{}(({})({}))", is_f32 ? "expf" : "exp", fc, rval)); return; }
            if (mname == "ln")       { store_res(std::format("{}(({})({}))", is_f32 ? "logf" : "log", fc, rval)); return; }
            if (mname == "log2")     { store_res(std::format("{}(({})({}))", is_f32 ? "log2f" : "log2", fc, rval)); return; }
            if (mname == "log10")    { store_res(std::format("{}(({})({}))", is_f32 ? "log10f" : "log10", fc, rval)); return; }
            if (mname == "sin")      { store_res(std::format("{}(({})({}))", is_f32 ? "sinf" : "sin", fc, rval)); return; }
            if (mname == "cos")      { store_res(std::format("{}(({})({}))", is_f32 ? "cosf" : "cos", fc, rval)); return; }
            if (mname == "tan")      { store_res(std::format("{}(({})({}))", is_f32 ? "tanf" : "tan", fc, rval)); return; }
            if (mname == "asin")     { store_res(std::format("{}(({})({}))", is_f32 ? "asinf" : "asin", fc, rval)); return; }
            if (mname == "acos")     { store_res(std::format("{}(({})({}))", is_f32 ? "acosf" : "acos", fc, rval)); return; }
            if (mname == "atan")     { store_res(std::format("{}(({})({}))", is_f32 ? "atanf" : "atan", fc, rval)); return; }
            if (mname == "sinh")     { store_res(std::format("{}(({})({}))", is_f32 ? "sinhf" : "sinh", fc, rval)); return; }
            if (mname == "cosh")     { store_res(std::format("{}(({})({}))", is_f32 ? "coshf" : "cosh", fc, rval)); return; }
            if (mname == "tanh")     { store_res(std::format("{}(({})({}))", is_f32 ? "tanhf" : "tanh", fc, rval)); return; }
            if (mname == "to_degrees") {
                store_res(std::format("((({})({})) * {})", fc, rval, is_f32 ? "(180.0f / 3.14159265358979323846f)" : "(180.0 / 3.14159265358979323846)"));
                return;
            }
            if (mname == "to_radians") {
                store_res(std::format("((({})({})) * {})", fc, rval, is_f32 ? "(3.14159265358979323846f / 180.0f)" : "(3.14159265358979323846 / 180.0)"));
                return;
            }
            if (mname == "is_nan")    { store_res(std::format("((bool)isnan(({})({})))", fc, rval)); return; }
            if (mname == "is_inf")    { store_res(std::format("((bool)isinf(({})({})))", fc, rval)); return; }
            if (mname == "is_finite") { store_res(std::format("((bool)isfinite(({})({})))", fc, rval)); return; }
            if ((mname == "pow" || mname == "powi") && !args.empty()) {
                std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
                store_res(std::format("{}((({})({})), (({})({})))", is_f32 ? "powf" : "pow", fc, rval, fc, a0));
                return;
            }
            if (mname == "rem_euclid" && !args.empty()) {
                std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
                store_res(std::format("{}((({})({})), (({})({})))",
                    is_f32 ? "cfire_c11_rem_euclid_f32" : "cfire_c11_rem_euclid_f64", fc, rval, fc, a0));
                return;
            }
            if (mname == "signum") {
                std::string fv = fresh_tmp("_sg");
                out << std::format("        {} {} = ({})({});\n", fc, fv, fc, rval);
                store_res(std::format("(isnan({}) ? {} : ({} > ({})0 ? ({})1 : ({} < ({})0 ? ({})-1 : {})))",
                    fv, fv, fv, fc, fc, fv, fc, fc, fv));
                return;
            }
        }

        const IntTypeInfo ii = get_int_type_info(rt);
        const std::string dst_c = c_type_name(dst_t);
        if (mname == "abs") {
            if (ii.is_unsigned) {
                store_res(std::format("(({})({}))", dst_c, rval));
            } else {
                std::string av = fresh_tmp("_ab");
                out << std::format("        int64_t {} = (int64_t)({});\n", av, rval);
                store_res(std::format("(({})({} < 0 ? cfire_c11_neg_i64({}, {}, {}) : {}))", dst_c, av, av, fesc, mc.span.line, av));
            }
            return;
        }
        if (mname == "min" && !args.empty()) {
            std::string av = fresh_tmp("_mnl");
            std::string bv = fresh_tmp("_mnr");
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            out << std::format("        {} {} = {}; {} {} = {};\n", dst_c, av, rval, dst_c, bv, a0);
            store_res(std::format("(({} < {}) ? {} : {})", av, bv, av, bv));
            return;
        }
        if (mname == "max" && !args.empty()) {
            std::string av = fresh_tmp("_mxl");
            std::string bv = fresh_tmp("_mxr");
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            out << std::format("        {} {} = {}; {} {} = {};\n", dst_c, av, rval, dst_c, bv, a0);
            store_res(std::format("(({} > {}) ? {} : {})", av, bv, av, bv));
            return;
        }
        if (mname == "clamp" && args.size() >= 2) {
            std::string xv = fresh_tmp("_clx");
            std::string lv = fresh_tmp("_cll");
            std::string hv = fresh_tmp("_clh");
            std::string lo = emit_operand(fi, fn, args[0], out, mc.span);
            std::string hi = emit_operand(fi, fn, args[1], out, mc.span);
            out << std::format("        {} {} = {}; {} {} = {}; {} {} = {};\n", dst_c, xv, rval, dst_c, lv, lo, dst_c, hv, hi);
            if (is_float_recv) {
                out << std::format("        if (isnan({}) || isnan({})) cfire_c11_panic_at(\"'clamp' bound is NaN\", {}, {});\n", lv, hv, fesc, mc.span.line);
            }
            out << std::format("        if ({} > {}) cfire_c11_panic_at(\"'clamp' called with lo > hi\", {}, {});\n", lv, hv, fesc, mc.span.line);
            if (is_float_recv) {
                store_res(std::format("(isnan({}) ? {} : (({} < {}) ? {} : (({} > {}) ? {} : {})))", xv, xv, xv, lv, lv, xv, hv, hv, xv));
            } else {
                store_res(std::format("(({} < {}) ? {} : (({} > {}) ? {} : {}))", xv, lv, lv, xv, hv, hv, xv));
            }
            return;
        }
        if (mname == "signum") {
            std::string sv = fresh_tmp("_sg");
            out << std::format("        {} {} = ({})({});\n", dst_c, sv, dst_c, rval);
            if (ii.is_unsigned) {
                store_res(std::format("(({})({} > 0u ? 1 : 0))", dst_c, sv));
            } else {
                store_res(std::format("(({})(({} > 0) ? 1 : (({} < 0) ? -1 : 0)))", dst_c, sv, sv));
            }
            return;
        }
        if (mname == "pow" && !args.empty()) {
            frontend::TypeId a0t = operand_mir_type(fn, lmap, args[0]);
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            if (ii.is_unsigned) {
                const bool exp_signed = !get_int_type_info(a0t).is_unsigned;
                store_res(std::format("(({})cfire_c11_pow_u64((uint64_t)({}), (int64_t)({}), {}, {}, {}, {}))",
                    dst_c, rval, a0, exp_signed ? "true" : "false", ii.hi_lit, fesc, mc.span.line));
            } else {
                store_res(std::format("(({})cfire_c11_pow_i64((int64_t)({}), (int64_t)({}), {}, {}, {}, {}))",
                    dst_c, rval, a0, ii.lo_lit, ii.hi_lit, fesc, mc.span.line));
            }
            return;
        }
        if (mname == "count_ones") {
            store_res(std::format("cfire_c11_count_ones((uint64_t)({}), {}u)", rval, ii.bits));
            return;
        }
        if (mname == "leading_zeros") {
            store_res(std::format("cfire_c11_leading_zeros((uint64_t)({}), {}u)", rval, ii.bits));
            return;
        }
        if (mname == "trailing_zeros") {
            store_res(std::format("cfire_c11_trailing_zeros((uint64_t)({}), {}u)", rval, ii.bits));
            return;
        }
        if (mname == "is_power_of_two") {
            if (ii.is_unsigned) {
                store_res(std::format("cfire_c11_is_power_of_two_u((uint64_t)({}), {}u)", rval, ii.bits));
            } else {
                std::string pv = fresh_tmp("_pot");
                out << std::format("        int64_t {} = (int64_t)({});\n", pv, rval);
                store_res(std::format("({} > 0 && cfire_c11_is_power_of_two_u((uint64_t){}, {}u))", pv, pv, ii.bits));
            }
            return;
        }
        if (mname == "div_euclid" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            if (ii.is_unsigned) {
                store_res(std::format("(({})cfire_c11_wrapping_div_u64((uint64_t)({}), (uint64_t)({}), {}, {}))",
                    dst_c, rval, a0, fesc, mc.span.line));
            } else {
                store_res(std::format("(({})cfire_c11_div_euclid_i64((int64_t)({}), (int64_t)({}), {}, {}, {}))",
                    dst_c, rval, a0, ii.lo_lit, fesc, mc.span.line));
            }
            return;
        }
        if (mname == "rem_euclid" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            if (ii.is_unsigned) {
                std::string av = fresh_tmp("_reu");
                std::string bv = fresh_tmp("_reb");
                out << std::format("        uint64_t {} = (uint64_t)({}); uint64_t {} = (uint64_t)({});\n", av, rval, bv, a0);
                out << std::format("        if ({} == 0u) cfire_c11_panic_at(\"division by zero in 'rem_euclid'\", {}, {});\n", bv, fesc, mc.span.line);
                store_res(std::format("(({})({} % {}))", dst_c, av, bv));
            } else {
                store_res(std::format("(({})cfire_c11_rem_euclid_i64((int64_t)({}), (int64_t)({}), {}, {}))",
                    dst_c, rval, a0, fesc, mc.span.line));
            }
            return;
        }
        if (mname == "wrapping_add" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            store_res(std::format("(({})(({})((uint64_t)({}) + (uint64_t)({}))))", dst_c, ii.u_ctype, rval, a0));
            return;
        }
        if (mname == "wrapping_sub" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            store_res(std::format("(({})(({})((uint64_t)({}) - (uint64_t)({}))))", dst_c, ii.u_ctype, rval, a0));
            return;
        }
        if (mname == "wrapping_mul" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            store_res(std::format("(({})(({})((uint64_t)({}) * (uint64_t)({}))))", dst_c, ii.u_ctype, rval, a0));
            return;
        }
        if (mname == "wrapping_div" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            if (ii.is_unsigned) {
                store_res(std::format("(({})cfire_c11_wrapping_div_u64((uint64_t)({}), (uint64_t)({}), {}, {}))",
                    dst_c, rval, a0, fesc, mc.span.line));
            } else {
                store_res(std::format("(({})cfire_c11_wrapping_div_i64((int64_t)({}), (int64_t)({}), {}, {}, {}))",
                    dst_c, rval, a0, ii.lo_lit, fesc, mc.span.line));
            }
            return;
        }
        if (mname == "wrapping_neg") {
            store_res(std::format("(({})(({})(0ULL - (uint64_t)({}))))", dst_c, ii.u_ctype, rval));
            return;
        }
        if (mname == "wrapping_abs") {
            if (ii.is_unsigned) {
                store_res(std::format("(({})({}))", dst_c, rval));
            } else {
                std::string wv = fresh_tmp("_wab");
                out << std::format("        int64_t {} = (int64_t)({});\n", wv, rval);
                store_res(std::format("(({})({} < 0 ? (({})(0ULL - (uint64_t){})) : ({}){}))", dst_c, wv, ii.u_ctype, wv, ii.u_ctype, wv));
            }
            return;
        }
        if ((mname == "saturating_add" || mname == "saturating_sub" || mname == "saturating_mul") && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            const char* tag = (mname == "saturating_add") ? "add" : (mname == "saturating_sub" ? "sub" : "mul");
            if (ii.is_unsigned) {
                if (mname == "saturating_sub") {
                    store_res(std::format("(({})cfire_c11_sat_sub_u64((uint64_t)({}), (uint64_t)({})))", dst_c, rval, a0));
                } else {
                    store_res(std::format("(({})cfire_c11_sat_{}_u64((uint64_t)({}), (uint64_t)({}), {}))", dst_c, tag, rval, a0, ii.hi_lit));
                }
            } else {
                store_res(std::format("(({})cfire_c11_sat_{}_i64((int64_t)({}), (int64_t)({}), {}, {}))", dst_c, tag, rval, a0, ii.lo_lit, ii.hi_lit));
            }
            return;
        }
        if (mname == "saturating_div" && !args.empty()) {
            std::string a0 = emit_operand(fi, fn, args[0], out, mc.span);
            if (ii.is_unsigned) {
                store_res(std::format("(({})cfire_c11_wrapping_div_u64((uint64_t)({}), (uint64_t)({}), {}, {}))",
                    dst_c, rval, a0, fesc, mc.span.line));
            } else {
                store_res(std::format("(({})cfire_c11_sat_div_i64((int64_t)({}), (int64_t)({}), {}, {}, {}, {}))",
                    dst_c, rval, a0, ii.lo_lit, ii.hi_lit, fesc, mc.span.line));
            }
            return;
        }
        if (mname == "saturating_neg") {
            if (ii.is_unsigned) {
                store_res(std::format("(({})0u)", dst_c));
            } else {
                store_res(std::format("(({})cfire_c11_sat_sub_i64(0LL, (int64_t)({}), {}, {}))", dst_c, rval, ii.lo_lit, ii.hi_lit));
            }
            return;
        }
        if (mname == "checked_neg") {
            frontend::TypeId it = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional)
                ? tt_.unwrap_optional(dst_t) : rt;
            std::string sv = fresh_tmp("_cn");
            out << std::format("        {} {} = {{0}};\n", dst_c, sv);
            if (ii.is_unsigned) {
                out << std::format("        if ((uint64_t)({}) == 0ULL) {{ {}.has_val = 1; {}.value = 0u; }}\n", rval, sv, sv);
            } else {
                std::string tv = fresh_tmp("_cnv");
                out << std::format("        int64_t {} = 0;\n        if (cfire_c11_checked_sub_i64(0LL, (int64_t)({}), {}, {}, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                    tv, rval, ii.lo_lit, ii.hi_lit, tv, sv, sv, c_type_name(it), tv);
            }
            store_res(sv);
            return;
        }
        if (mname == "checked_abs") {
            frontend::TypeId it = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional)
                ? tt_.unwrap_optional(dst_t) : rt;
            std::string sv = fresh_tmp("_ca");
            out << std::format("        {} {} = {{0}};\n", dst_c, sv);
            if (ii.is_unsigned) {
                out << std::format("        {}.has_val = 1; {}.value = {};\n", sv, sv, rval);
            } else {
                std::string tv = fresh_tmp("_cav");
                out << std::format("        int64_t {} = (int64_t)({});\n        if ({} != {}) {{ {}.has_val = 1; {}.value = ({})({} < 0 ? -{} : {}); }}\n",
                    tv, rval, tv, ii.lo_lit, sv, sv, c_type_name(it), tv, tv, tv);
            }
            store_res(sv);
            return;
        }
        if ((mname == "checked_add" || mname == "checked_sub" || mname == "checked_mul" || mname == "checked_div") && !args.empty()) {
            std::string rhs = emit_operand(fi, fn, args[0], out, mc.span);
            frontend::TypeId it = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional)
                ? tt_.unwrap_optional(dst_t) : rt;
            std::string sv = fresh_tmp("_ck");
            std::string tv = fresh_tmp("_ckv");
            out << std::format("        {} {} = {{0}};\n", dst_c, sv);
            const char* op_tag = (mname == "checked_add") ? "add"
                : ((mname == "checked_sub") ? "sub" : ((mname == "checked_mul") ? "mul" : "div"));
            if (ii.is_unsigned) {
                out << std::format("        uint64_t {} = 0;\n"
                                   "        if (cfire_c11_checked_{}_u64((uint64_t)({}), (uint64_t)({}), {}, &{})) "
                                   "{{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                    tv, op_tag, rval, rhs, ii.hi_lit, tv, sv, sv, c_type_name(it), tv);
            } else {
                out << std::format("        int64_t {} = 0;\n"
                                   "        if (cfire_c11_checked_{}_i64((int64_t)({}), (int64_t)({}), {}, {}, &{})) "
                                   "{{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                    tv, op_tag, rval, rhs, ii.lo_lit, ii.hi_lit, tv, sv, sv, c_type_name(it), tv);
            }
            store_res(sv);
            return;
        }
    }

    void emit_builtin_call(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirTermCall& mc,
        const ir::MirCallBuiltin& cb,
        frontend::TypeId dst_t,
        std::ostringstream& out
    ) {
        using Op = ir::IrBuiltinOp;
        const auto& lmap = fn_locals_[fi];
        std::string fesc = c_escape_string(mc.span.source_path);
        auto store_res = [&](const std::string& expr) {
            if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) {
                out << emit_assign_to_place(fi, fn, *mc.dest, dst_t, expr, out, mc.span);
            } else {
                out << "        (void)(" << expr << ");\n";
            }
            out << "        goto bb" << mc.next_bb << ";\n";
        };
        auto format_arg_to_owned_str = [&](const ir::MirOperand& op) -> std::string {
            frontend::TypeId t = operand_mir_type(fn, lmap, op);
            std::string v = emit_operand(fi, fn, op, out, mc.span, false);
            const auto& d = tt_.get(t);
            const std::string def_spec = "((cfire_fmt_spec){ .fill = ' ', .align = 0, .sign = 0, .type = 0, .alt = 0, .zero = 0, ._pad = 0, .width = -1, .prec = -1 })";
            if (t == frontend::TypeId::Str()) return std::format("cfire_c11_str_copy_if_owned({})", v);
            if (d.kind == frontend::TypeKind::Borrow && d.elem_type == frontend::TypeId::Str()) return std::format("cfire_c11_str_materialize_view({})", v);
            if (t == frontend::TypeId::Bool()) return std::format("cfire_fmt_bool(({}) ? 1 : 0, {})", v, def_spec);
            if (t == frontend::TypeId::Char()) return std::format("cfire_c11_fmt_char_val((uint32_t)({}), {})", v, def_spec);
            if (is_json_value_type(tt_, t)) return std::format("cfire_json_stringify_dynamic({}, 0)", v);
            if (needs_fmt_helper_fn(t)) {
                std::string fb = fresh_tmp("_ffb");
                out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", fb);
                out << std::format("        {}(&{}, {}, {});\n",
                    ensure_fmt_helper(t), fb, v, fmt_elem_top_in_range(t) ? "true" : "false");
                return std::format("cfire_c11_fmt_buf_finish(&{})", fb);
            }
            if (const auto* em = resolve_enum_meta(t)) {
                std::string eb = fresh_tmp("_efv");
                out << std::format("        cfire_owned_str {} = cfire_c11_str_lit(\"?\", 1u);\n", eb);
                out << std::format("        switch ((int32_t)({})) {{\n", v);
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& vn = em->variants[vi].name;
                    out << std::format("            case {}: {} = cfire_c11_str_lit({}, {}u); break;\n",
                        vi, eb, c_escape_string(vn), vn.size());
                }
                out << "            default: break;\n        }\n";
                return eb;
            }
            if (d.kind == frontend::TypeKind::Float32) return std::format("cfire_fmt_f32((float)({}), {})", v, def_spec);
            if (d.kind == frontend::TypeKind::Float64) return std::format("cfire_fmt_f64((double)({}), {})", v, def_spec);
            if (d.kind == frontend::TypeKind::Uint8 || d.kind == frontend::TypeKind::Uint16 ||
                d.kind == frontend::TypeKind::Uint32 || d.kind == frontend::TypeKind::Uint64 ||
                d.kind == frontend::TypeKind::Usize || d.kind == frontend::TypeKind::Byte) {
                return std::format("cfire_fmt_u64((uint64_t)({}), {})", v, def_spec);
            }
            return std::format("cfire_fmt_i64((int64_t)({}), {})", v, def_spec);
        };

        auto format_call_args_to_owned_str = [&](const std::string& out_var) {
            if (mc.args.empty()) {
                out << std::format("        cfire_owned_str {} = ((cfire_owned_str){{ (char*)\"\", 0u, 0u }});\n", out_var);
                return;
            }
            if (mc.args.size() == 1) {
                std::string s = format_arg_to_owned_str(mc.args[0]);
                out << std::format("        cfire_owned_str {} = {};\n", out_var, s);
                return;
            }
            std::string fb = fresh_tmp("_fpos");
            out << std::format("        cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", fb);
            if (const auto* fstr = std::get_if<ir::MirConstStr>(&mc.args[0])) {
                std::string dec_pat = decode_cfire_str(fstr->value, fstr->is_raw);
                std::string_view pat = dec_pat;
                std::size_t arg_idx = 1;
                std::string lit;
                auto flush_lit = [&]() {
                    if (!lit.empty()) {
                        out << std::format("        cfire_c11_fmt_buf_append_bytes(&{}, {}, {}u);\n",
                            fb, c_escape_string(lit), lit.size());
                        lit.clear();
                    }
                };
                for (std::size_t i = 0; i < pat.size(); ++i) {
                    if (pat[i] == '{') {
                        if (i + 1 < pat.size() && pat[i + 1] == '{') {
                            lit.push_back('{');
                            ++i;
                            continue;
                        }
                        auto close = pat.find('}', i + 1);
                        if (close != std::string_view::npos && arg_idx < mc.args.size()) {
                            flush_lit();
                            std::string_view inside = pat.substr(i + 1, close - (i + 1));
                            std::string_view spec_sv;
                            if (auto colon = inside.find(':'); colon != std::string_view::npos) {
                                spec_sv = inside.substr(colon + 1);
                            }
                            emit_fmt_append_val_buf_name(fi, fn, out, fb, mc.args[arg_idx++], parse_spec_str(spec_sv), mc.span);
                            i = close;
                            continue;
                        }
                    } else if (pat[i] == '}' && i + 1 < pat.size() && pat[i + 1] == '}') {
                        lit.push_back('}');
                        ++i;
                        continue;
                    }
                    lit.push_back(pat[i]);
                }
                flush_lit();
            } else {
                std::string pat = format_arg_to_owned_str(mc.args[0]);
                std::string pvar = fresh_tmp("_rpat");
                out << std::format("        cfire_owned_str {} = {};\n", pvar, pat);
                std::vector<std::string> rvals;
                rvals.reserve(mc.args.size() - 1);
                for (std::size_t ai = 1; ai < mc.args.size(); ++ai) {
                    rvals.push_back(format_arg_to_owned_str(mc.args[ai]));
                }
                std::string arrv = fresh_tmp("_rfa");
                out << std::format("        cfire_owned_str {}[{}] = {{ ", arrv, rvals.size());
                for (std::size_t i = 0; i < rvals.size(); ++i) {
                    if (i > 0) out << ", ";
                    out << rvals[i];
                }
                out << " };\n";
                std::string resv = fresh_tmp("_rfr");
                out << std::format("        cfire_owned_str {} = cfire_c11_fmt_rt({}, {}, {}u);\n", resv, pvar, arrv, rvals.size());
                out << std::format("        cfire_owned_str_free(&{});\n", pvar);
                out << std::format("        for (size_t _ri = 0; _ri < {}u; ++_ri) cfire_owned_str_free(&{}[_ri]);\n", rvals.size(), arrv);
                out << std::format("        cfire_c11_fmt_buf_append_owned(&{}, {});\n", fb, resv);
            }
            out << std::format("        cfire_owned_str {} = cfire_c11_fmt_buf_finish(&{});\n", out_var, fb);
        };

        switch (cb.op) {
            case Op::Println:
            case Op::Print:
            case Op::Eprintln:
            case Op::Eprint: {
                const bool ln = (cb.op == Op::Println || cb.op == Op::Eprintln);
                const bool err = (cb.op == Op::Eprintln || cb.op == Op::Eprint);
                std::string pfn = err ? (ln ? "cfire_c11_eprintln_str" : "cfire_c11_eprint_str")
                                      : (ln ? "cfire_c11_println_str" : "cfire_c11_print_str");
                std::string ps = fresh_tmp("_ps");
                format_call_args_to_owned_str(ps);
                out << std::format("        {}({});\n", pfn, ps);
                out << std::format("        cfire_owned_str_free(&{});\n", ps);
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            case Op::Format: {
                std::string fres = fresh_tmp("_fres");
                format_call_args_to_owned_str(fres);
                store_res(fres);
                return;
            }
            case Op::Panic: {
                std::string pm = fresh_tmp("_pm");
                if (mc.args.empty()) {
                    out << std::format("        cfire_owned_str {} = ((cfire_owned_str){{ (char*)\"panic\", 5u, 0u }});\n", pm);
                } else {
                    format_call_args_to_owned_str(pm);
                }
                out << std::format("        cfire_c11_panic_str({}, {}, {});\n", pm, fesc, mc.span.line);
                return;
            }
            case Op::Assert: {
                std::string c = mc.args.empty() ? "false" : emit_operand(fi, fn, mc.args[0], out, mc.span);
                const ir::MirRvBinary* assert_bin = nullptr;
                if (!mc.args.empty()) {
                    ir::LocalId cond_l = ir::kInvalidId;
                    if (const auto* cp = std::get_if<ir::MirOpCopy>(&mc.args[0])) cond_l = cp->local;
                    else if (const auto* mv = std::get_if<ir::MirOpMove>(&mc.args[0])) cond_l = mv->local;
                    if (cond_l != ir::kInvalidId) {
                        auto is_cmp_op = [](std::string_view op) {
                            return op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=";
                        };
                        auto op_writes_local = [](const ir::MirStmt& st, ir::LocalId l) {
                            if (const auto* as = std::get_if<ir::MirStmtAssign>(&st)) {
                                return as->place.projections.empty() && as->place.base == l;
                            }
                            return false;
                        };
                        auto extract_local = [](const ir::MirOperand& op) -> ir::LocalId {
                            if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) return cp->local;
                            if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) return mv->local;
                            if (const auto* br = std::get_if<ir::MirOpBorrow>(&op)) return br->local;
                            if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&op)) return mb->local;
                            if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) return pr->place.base;
                            return ir::kInvalidId;
                        };
                        for (const auto& b : fn.blocks) {
                            if (std::get_if<ir::MirTermCall>(&b.terminator) != &mc) continue;
                            for (std::size_t si = b.stmts.size(); si > 0; --si) {
                                const auto& st = b.stmts[si - 1];
                                if (const auto* as = std::get_if<ir::MirStmtAssign>(&st)) {
                                    if (as->place.projections.empty() && as->place.base == cond_l) {
                                        if (const auto* bin = std::get_if<ir::MirRvBinary>(&as->rvalue); bin && is_cmp_op(bin->op)) {
                                            ir::LocalId ll = extract_local(bin->left);
                                            ir::LocalId rl = extract_local(bin->right);
                                            bool clobbered = false;
                                            for (std::size_t sj = si; sj < b.stmts.size(); ++sj) {
                                                if ((ll != ir::kInvalidId && op_writes_local(b.stmts[sj], ll)) ||
                                                    (rl != ir::kInvalidId && op_writes_local(b.stmts[sj], rl))) {
                                                    clobbered = true;
                                                    break;
                                                }
                                            }
                                            if (!clobbered) assert_bin = bin;
                                        }
                                        break;
                                    }
                                }
                            }
                            break;
                        }
                    }
                }
                if (assert_bin != nullptr) {
                    out << std::format("        if (!(bool)({})) {{\n", c);
                    std::string ab = fresh_tmp("_asb");
                    out << std::format("            cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init();\n", ab);
                    if (mc.args.size() >= 2) {
                        std::string m = format_arg_to_owned_str(mc.args[1]);
                        if (!cb.assert_expr.empty()) {
                            std::string pfx = cb.assert_expr + ": ";
                            out << std::format("            cfire_c11_fmt_buf_append_bytes(&{}, {}, {}u);\n", ab, c_escape_string(pfx), pfx.size());
                        }
                        out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, {});\n", ab, m);
                    } else {
                        std::string amsg = cb.assert_expr.empty() ? "assertion failed" : (cb.assert_expr + ": assertion failed");
                        out << std::format("            cfire_c11_fmt_buf_append_bytes(&{}, {}, {}u);\n", ab, c_escape_string(amsg), amsg.size());
                    }
                    std::string lv = format_arg_to_owned_str(assert_bin->left);
                    std::string rv = format_arg_to_owned_str(assert_bin->right);
                    out << std::format("            cfire_c11_fmt_buf_append_bytes(&{}, \" [left: \", 8u);\n", ab);
                    out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, {});\n", ab, lv);
                    out << std::format("            cfire_c11_fmt_buf_append_bytes(&{}, \", right: \", 9u);\n", ab);
                    out << std::format("            cfire_c11_fmt_buf_append_owned(&{}, {});\n", ab, rv);
                    out << std::format("            cfire_c11_fmt_buf_append_bytes(&{}, \"]\", 1u);\n", ab);
                    out << std::format("            cfire_c11_assert_str_at(false, cfire_c11_fmt_buf_finish(&{}), {}, {});\n", ab, fesc, mc.span.line);
                    out << "        }\n";
                } else if (mc.args.size() >= 2) {
                    std::string m = format_arg_to_owned_str(mc.args[1]);
                    if (!cb.assert_expr.empty()) {
                        std::string ab = fresh_tmp("_asb");
                        std::string pfx = cb.assert_expr + ": ";
                        out << std::format("        {{ cfire_c11_fmt_buf {} = cfire_c11_fmt_buf_init(); "
                                           "cfire_c11_fmt_buf_append_bytes(&{}, {}, {}u); "
                                           "cfire_c11_fmt_buf_append_owned(&{}, {}); "
                                           "cfire_c11_assert_str_at((bool)({}), cfire_c11_fmt_buf_finish(&{}), {}, {}); }}\n",
                            ab, ab, c_escape_string(pfx), pfx.size(), ab, m, c, ab, fesc, mc.span.line);
                    } else {
                        out << std::format("        cfire_c11_assert_str_at((bool)({}), {}, {}, {});\n", c, m, fesc, mc.span.line);
                    }
                } else {
                    std::string amsg = cb.assert_expr.empty() ? "assertion failed" : (cb.assert_expr + ": assertion failed");
                    out << std::format("        cfire_c11_assert_at((bool)({}), {}, {}, {});\n", c, c_escape_string(amsg), fesc, mc.span.line);
                }
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            case Op::AssertEq:
            case Op::AssertNe: {
                if (mc.args.size() >= 2) {
                    frontend::TypeId lt = operand_mir_type(fn, lmap, mc.args[0]);
                    frontend::TypeId rt = operand_mir_type(fn, lmap, mc.args[1]);
                    std::string ls = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                    std::string rs = emit_operand(fi, fn, mc.args[1], out, mc.span, false);
                    std::string cond = emit_eq_ne_expr(cb.op == Op::AssertNe, lt, rt, mc.args[0], mc.args[1], ls, rs);
                    if (mc.args.size() >= 3) {
                        std::string m = format_arg_to_owned_str(mc.args[2]);
                        out << std::format("        cfire_c11_assert_str_at({}, {}, {}, {});\n", cond, m, fesc, mc.span.line);
                    } else {
                        out << std::format("        cfire_c11_assert_at({}, \"assertion failed\", {}, {});\n", cond, fesc, mc.span.line);
                    }
                }
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            case Op::MakeError: {
                std::string em = fresh_tmp("_em");
                std::string ev = fresh_tmp("_e");
                std::string code_expr = "1";
                if (!mc.args.empty()) {
                    std::string m0 = format_arg_to_owned_str(mc.args[0]);
                    out << std::format("        cfire_owned_str {} = {};\n", em, m0);
                    if (mc.args.size() >= 2) {
                        code_expr = std::format("(int32_t)({})", emit_operand(fi, fn, mc.args[1], out, mc.span));
                    }
                } else {
                    out << std::format("        cfire_owned_str {} = ((cfire_owned_str){{ (char*)\"error\", 5u, 0u }});\n", em);
                }
                out << std::format("        cfire_error {} = cfire_error_make({}, cfire_c11_str_view_of({}));\n", ev, code_expr, em);
                out << std::format("        cfire_owned_str_free(&{});\n", em);
                if (!mc.span.source_path.empty() && mc.span.line > 0) {
                    out << std::format("        cfire_error_push_frame(&{}, (cfire_str_view){{ {}, {}u }}, (cfire_str_view){{ {}, {}u }}, {}u);\n",
                        ev, c_escape_string(fn.debug_name), fn.debug_name.size(),
                        fesc, mc.span.source_path.size(), mc.span.line);
                }
                if (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) {
                    store_res(std::format("(({}){{ .is_ok = 0, .data = {{ .err = {} }} }})", c_type_name(dst_t), ev));
                } else {
                    store_res(ev);
                }
                return;
            }
            case Op::OrError: {
                std::string rs = cb.receiver ? emit_operand(fi, fn, *cb.receiver, out, mc.span, false) : "0";
                std::string ms = mc.args.empty() ? "((cfire_owned_str){ (char*)\"missing value\", 13u, 0u })" : format_arg_to_owned_str(mc.args[0]);
                std::string code_expr = (mc.args.size() >= 2) ? std::format("(int32_t)({})", emit_operand(fi, fn, mc.args[1], out, mc.span)) : std::string("1");
                std::string fc = c_type_name(dst_t);
                std::string orv = fresh_tmp("_or");
                std::string omv = fresh_tmp("_om");
                out << std::format("        {} {} = {{0}};\n", fc, orv);
                out << std::format("        if (({}).has_val) {{ {}.is_ok = 1; {}.data.ok = ({}).value; }} else {{ cfire_owned_str {} = {}; {}.is_ok = 0; {}.data.err = cfire_error_make({}, cfire_c11_str_view_of({})); cfire_owned_str_free(&{}); }}\n",
                    rs, orv, orv, rs, omv, ms, orv, orv, code_expr, omv, omv);
                store_res(orv);
                return;
            }
            case Op::IgnoreError: {
                if (cb.receiver && mc.dest && !dst_t.is_void() && tt_.get(dst_t).kind == frontend::TypeKind::Optional) {
                    frontend::TypeId rt = operand_mir_type(fn, lmap, *cb.receiver);
                    std::string rs = emit_operand(fi, fn, *cb.receiver, out, mc.span, true);
                    std::string ig = fresh_tmp("_ig");
                    std::string optv = fresh_tmp("_igopt");
                    out << std::format("        {} {} = {};\n", c_type_name(rt), ig, rs);
                    out << std::format("        {} {} = {{0}};\n", c_type_name(dst_t), optv);
                    out << std::format("        if ({}.is_ok) {{ {}.has_val = 1; {}.value = {}.data.ok; }} else {{ cfire_error_free(&{}.data.err); }}\n",
                        ig, optv, optv, ig, ig);
                    store_res(optv);
                } else if (cb.receiver) {
                    std::string rs = emit_operand(fi, fn, *cb.receiver, out, mc.span, true);
                    std::string ig = fresh_tmp("_ig");
                    out << std::format("        {{ {} {} = {}; if (!{}.is_ok) {{ cfire_error_free(&{}.data.err); }} }}\n",
                        c_type_name(operand_mir_type(fn, lmap, *cb.receiver)), ig, rs, ig, ig);
                    out << "        goto bb" << mc.next_bb << ";\n";
                } else {
                    out << "        goto bb" << mc.next_bb << ";\n";
                }
                return;
            }
            case Op::PrimitiveParse: {
                std::string raw_s = mc.args.empty() ? "((cfire_owned_str){ (char*)\"\", 0u, 0u })" : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                frontend::TypeId st_t = mc.args.empty() ? frontend::TypeId::Str() : operand_mir_type(fn, lmap, mc.args[0]);
                std::string s = (!mc.args.empty() && tt_.get(st_t).kind == frontend::TypeKind::Borrow)
                    ? std::format("cfire_c11_str_borrow_view({})", raw_s)
                    : raw_s;
                frontend::TypeId it = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) ? tt_.unwrap_fallible(dst_t) : dst_t;
                const auto& itd = tt_.get(it);
                std::string rc = c_type_name(dst_t);
                std::string pr = fresh_tmp("_pr");
                std::string pv = fresh_tmp("_pv");
                std::string tname = (!cb.name.empty()) ? cb.name : std::string("i64");
                std::string tesc = c_escape_string(tname);
                out << std::format("        {} {} = {{0}};\n", rc, pr);
                if (it == frontend::TypeId::Bool()) {
                    out << std::format("        bool {} = false;\n        if (cfire_c11_str_parse_bool({}, &{}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = {}; }}\n",
                        pv, s, pv, pr, pr, pr, pv);
                } else if (it == frontend::TypeId::Float32() || it == frontend::TypeId::Float64()) {
                    bool is_f32 = (it == frontend::TypeId::Float32());
                    out << std::format("        double {} = 0.0;\n        if (cfire_c11_str_parse_f64({}, &{}, {}, {}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = ({}){}; }}\n",
                        pv, s, pv, is_f32 ? "true" : "false", tesc, pr, pr, pr, c_type_name(it), pv);
                } else if (itd.kind == frontend::TypeKind::Uint8 || itd.kind == frontend::TypeKind::Uint16 ||
                           itd.kind == frontend::TypeKind::Uint32 || itd.kind == frontend::TypeKind::Uint64 ||
                           itd.kind == frontend::TypeKind::Usize || itd.kind == frontend::TypeKind::Byte) {
                    uint64_t hi = (it == frontend::TypeId::Uint8() || it == frontend::TypeId::Byte()) ? 255ULL
                        : (it == frontend::TypeId::Uint16() ? 65535ULL : (it == frontend::TypeId::Uint32() ? 4294967295ULL : UINT64_MAX));
                    out << std::format("        uint64_t {} = 0;\n        if (cfire_c11_str_parse_u64({}, &{}, {}ULL, {}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = ({}){}; }}\n",
                        pv, s, pv, hi, tesc, pr, pr, pr, c_type_name(it), pv);
                } else if (it == frontend::TypeId::Int8() || it == frontend::TypeId::Int16() || it == frontend::TypeId::Int32()) {
                    std::string lo_s = (it == frontend::TypeId::Int8()) ? "-128LL" : (it == frontend::TypeId::Int16() ? "-32768LL" : "INT32_MIN");
                    std::string hi_s = (it == frontend::TypeId::Int8()) ? "127LL" : (it == frontend::TypeId::Int16() ? "32767LL" : "INT32_MAX");
                    out << std::format("        int64_t {} = 0;\n        if (cfire_c11_str_parse_signed_range({}, &{}, {}, {}, {}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = ({}){}; }}\n",
                        pv, s, pv, lo_s, hi_s, tesc, pr, pr, pr, c_type_name(it), pv);
                } else {
                    out << std::format("        int64_t {} = 0;\n        if (cfire_c11_str_parse_i64({}, &{}, {}, &{}.data.err)) {{ {}.is_ok = 1; {}.data.ok = ({}){}; }}\n",
                        pv, s, pv, tesc, pr, pr, pr, c_type_name(it), pv);
                }
                store_res(pr);
                return;
            }
            case Op::WrappingShl:
            case Op::WrappingShr:
            case Op::CheckedShl:
            case Op::CheckedShr: {
                frontend::TypeId rt = cb.receiver ? operand_mir_type(fn, lmap, *cb.receiver) : frontend::TypeId::Int64();
                std::string a = cb.receiver ? emit_operand(fi, fn, *cb.receiver, out, mc.span) : "0";
                std::string b = mc.args.empty() ? "0" : emit_operand(fi, fn, mc.args[0], out, mc.span);
                const auto& rtd = tt_.get(rt);
                unsigned width = (rt == frontend::TypeId::Int8() || rt == frontend::TypeId::Uint8() || rt == frontend::TypeId::Byte()) ? 8u
                    : ((rt == frontend::TypeId::Int16() || rt == frontend::TypeId::Uint16()) ? 16u
                    : ((rt == frontend::TypeId::Int32() || rt == frontend::TypeId::Uint32()) ? 32u : 64u));
                bool is_u = (rtd.kind == frontend::TypeKind::Uint8 || rtd.kind == frontend::TypeKind::Uint16 ||
                             rtd.kind == frontend::TypeKind::Uint32 || rtd.kind == frontend::TypeKind::Uint64 ||
                             rtd.kind == frontend::TypeKind::Usize || rtd.kind == frontend::TypeKind::Byte);
                if (cb.op == Op::WrappingShl || cb.op == Op::WrappingShr) {
                    const char* fname = (cb.op == Op::WrappingShl)
                        ? (is_u ? "cfire_c11_wrapping_shl_u64" : "cfire_c11_wrapping_shl_i64")
                        : (is_u ? "cfire_c11_wrapping_shr_u64" : "cfire_c11_wrapping_shr_i64");
                    std::string expr = is_u
                        ? std::format("(({}){}((uint64_t)({}), (int64_t)({}), {}u))", c_type_name(dst_t), fname, a, b, width)
                        : std::format("(({}){}((int64_t)({}), (int64_t)({}), {}u))", c_type_name(dst_t), fname, a, b, width);
                    store_res(expr);
                } else {
                    frontend::TypeId it = (dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Optional) ? tt_.unwrap_optional(dst_t) : rt;
                    std::string oc = c_type_name(dst_t);
                    std::string sv = fresh_tmp("_sh");
                    std::string tv = fresh_tmp("_shv");
                    out << std::format("        {} {} = {{0}};\n", oc, sv);
                    const char* fname = (cb.op == Op::CheckedShl)
                        ? (is_u ? "cfire_c11_checked_shl_u64" : "cfire_c11_checked_shl_i64")
                        : (is_u ? "cfire_c11_checked_shr_u64" : "cfire_c11_checked_shr_i64");
                    if (is_u) {
                        out << std::format("        uint64_t {} = 0;\n        if ({}((uint64_t)({}), (int64_t)({}), {}u, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                            tv, fname, a, b, width, tv, sv, sv, c_type_name(it), tv);
                    } else {
                        out << std::format("        int64_t {} = 0;\n        if ({}((int64_t)({}), (int64_t)({}), {}u, &{})) {{ {}.has_val = 1; {}.value = ({}){}; }}\n",
                            tv, fname, a, b, width, tv, sv, sv, c_type_name(it), tv);
                    }
                    store_res(sv);
                }
                return;
            }
            case Op::ByteSliceCast:
            case Op::U8SliceCast: {
                if (mc.args.empty()) {
                    store_res("((cfire_owned_vec){ NULL, 0u, 0u })");
                    return;
                }
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                std::string av = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                const auto& atd = tt_.get(at);
                if (at == frontend::TypeId::Str()) {
                    store_res(std::format("cfire_c11_str_bytes({})", av));
                } else if (atd.kind == frontend::TypeKind::Borrow && atd.elem_type == frontend::TypeId::Str()) {
                    store_res(std::format("cfire_c11_str_bytes(cfire_c11_str_borrow_view({}))", av));
                } else if (atd.kind == frontend::TypeKind::Slice ||
                           (atd.kind == frontend::TypeKind::Borrow && atd.elem_type.is_valid() &&
                            tt_.get(atd.elem_type).kind == frontend::TypeKind::Slice)) {
                    std::string sv = fresh_tmp("_bs");
                    std::string ov = fresh_tmp("_bo");
                    out << std::format("        cfire_owned_vec {} = {};\n", sv, av);
                    out << std::format("        cfire_owned_vec {} = {{ NULL, 0u, 0u }};\n", ov);
                    out << std::format("        if ({}.len > 0u && {}.ptr) {{\n", sv, sv);
                    out << std::format("            {} = cfire_c11_vec_alloc_exact(1u, 1u, {}.len, {}.len);\n", ov, sv, sv);
                    out << std::format("            memcpy({}.ptr, {}.ptr, {}.len);\n", ov, sv, sv);
                    out << "        }\n";
                    store_res(ov);
                } else if (atd.kind == frontend::TypeKind::Array) {
                    std::string arr_c = c_type_name(at);
                    std::string arv = fresh_tmp("_ba");
                    std::string ov = fresh_tmp("_bo");
                    out << std::format("        {} {} = {};\n", arr_c, arv, av);
                    out << std::format("        cfire_owned_vec {} = {{ NULL, 0u, 0u }};\n", ov);
                    if (atd.array_len > 0) {
                        out << std::format("        {} = cfire_c11_vec_alloc_exact(1u, 1u, {}u, {}u);\n", ov, atd.array_len, atd.array_len);
                        out << std::format("        memcpy({}.ptr, {}.data, {}u);\n", ov, arv, atd.array_len);
                    }
                    store_res(ov);
                } else {
                    store_res(coerce_value_to_type(av, at, dst_t));
                }
                return;
            }
            case Op::StrBytePtr: {
                std::string s = cb.receiver ? emit_operand(fi, fn, *cb.receiver, out, mc.span, false) : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                store_res(std::format("((const uint8_t*)(({}).ptr))", s));
                return;
            }
            case Op::DataPtr: {
                std::string s = cb.receiver ? emit_operand(fi, fn, *cb.receiver, out, mc.span, false) : emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                store_res(std::format("((const void*)(({}).ptr))", s));
                return;
            }
            case Op::BlackBox: {
                if (mc.args.empty()) {
                    store_res("0");
                    return;
                }
                frontend::TypeId at = operand_mir_type(fn, lmap, mc.args[0]);
                std::string v = emit_operand(fi, fn, mc.args[0], out, mc.span);
                std::string tc = c_type_name(at);
                if (tc != "void") {
                    std::string bv = fresh_tmp("_bb");
                    out << std::format("        {} {} = {};\n        {{ const volatile unsigned char* _bbp = (const volatile unsigned char*)&{}; (void)*_bbp; }}\n",
                        tc, bv, v, bv);
                    store_res(bv);
                } else {
                    store_res("0");
                }
                return;
            }
            case Op::SqliteTx: {
                std::string rc = c_type_name(dst_t);
                std::string rv = fresh_tmp("_txr");
                out << std::format("        {} {} = {{0}};\n", rc, rv);
                std::string conn_addr = "NULL";
                std::string dbp = "NULL";
                if (cb.receiver) {
                    if (const auto* cp = std::get_if<ir::MirOpCopy>(&*cb.receiver)) conn_addr = local_addr_expr(fi, cp->local);
                    else if (const auto* mv = std::get_if<ir::MirOpMove>(&*cb.receiver)) conn_addr = local_addr_expr(fi, mv->local);
                    else if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&*cb.receiver)) conn_addr = local_addr_expr(fi, mb->local);
                    else if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&*cb.receiver)) conn_addr = "&" + global_c_name(gs->sym);
                    else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&*cb.receiver)) {
                        conn_addr = "&(" + emit_place_expr(fi, fn, pr->place, true, out, mc.span) + ")";
                    } else {
                        std::string tv = fresh_tmp("_txdb");
                        out << std::format("        cfire_sqlite_conn {} = {};\n", tv, emit_operand(fi, fn, *cb.receiver, out, mc.span, false));
                        conn_addr = "&" + tv;
                    }
                    dbp = std::format("(({})->db)", conn_addr);
                }
                std::string cl_expr = cb.closure_arg ? local_expr(fi, *cb.closure_arg) : "((cfire_closure_void){0})";
                std::string in_r = fresh_tmp("_txin");
                std::string rb_e = fresh_tmp("_txrb");
                out << std::format("        if (cfire_sqlite_exec_raw({}, (cfire_str_view){{ \"BEGIN IMMEDIATE\", 15u }}, &{}.data.err) == CFIRE_OK) {{\n",
                    dbp, rv);
                out << std::format("            {} {} = (({} (*)(void*, cfire_sqlite_conn*))(({}).fn))(({}).ctx, {});\n",
                    rc, in_r, rc, cl_expr, cl_expr, conn_addr);
                out << std::format("            if (!{}.is_ok) {{\n", in_r);
                out << std::format("                cfire_error {} = {{0}};\n", rb_e);
                out << std::format("                (void)cfire_sqlite_exec_raw({}, (cfire_str_view){{ \"ROLLBACK\", 8u }}, &{});\n", dbp, rb_e);
                out << std::format("                cfire_error_free(&{});\n", rb_e);
                out << std::format("                {}.data.err = {}.data.err;\n", rv, in_r);
                out << "            } else {\n";
                out << std::format("                {}.is_ok = (cfire_sqlite_exec_raw({}, (cfire_str_view){{ \"COMMIT\", 6u }}, &{}.data.err) == CFIRE_OK) ? 1 : 0;\n",
                    rv, dbp, rv);
                out << "            }\n        }\n";
                store_res(rv);
                return;
            }
            case Op::BuiltinMethod: {
                emit_builtin_method_call(fi, fn, mc, cb.name, cb.receiver, mc.args, dst_t, out);
                return;
            }
            case Op::OwnFromRaw: {
                if (!mc.args.empty()) {
                    std::string a0 = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                    store_res(std::format("(({})({}))", c_type_name(dst_t), a0));
                } else {
                    store_res("NULL");
                }
                return;
            }
            case Op::CliParse:
            case Op::CliTryParse: {
                frontend::TypeId tgt_t = (!cb.type_args.empty() && cb.type_args[0].is_valid())
                    ? cb.type_args[0]
                    : ((dst_t.is_valid() && tt_.get(dst_t).kind == frontend::TypeKind::Fallible) ? tt_.unwrap_fallible(dst_t) : dst_t);
                std::string tc = c_type_name(tgt_t);
                std::string rc = c_type_name(dst_t);
                std::string rv = fresh_tmp("_clip");
                out << std::format("        {} {} = {{0}};\n", rc, rv);
                std::string argv_var = fresh_tmp("_cargv");
                std::string argc_var = fresh_tmp("_cargc");
                std::string raws_var = fresh_tmp("_craws");
                std::string free_argv = fresh_tmp("_cfreea");
                out << std::format("        cfire_owned_str* {} = NULL;\n", raws_var);
                if (!mc.args.empty()) {
                    std::string a0 = emit_operand(fi, fn, mc.args[0], out, mc.span, false);
                    std::string sv = fresh_tmp("_clisv");
                    out << std::format("        cfire_owned_vec {} = {};\n", sv, a0);
                    out << std::format("        size_t {} = {}.len;\n", argc_var, sv);
                    out << std::format("        cfire_str_view* {} = {} > 0u ? (cfire_str_view*)cfire_alloc({} * sizeof(cfire_str_view), _Alignof(cfire_str_view)) : NULL;\n", argv_var, argc_var, argc_var);
                    out << std::format("        for (size_t _ci = 0u; _ci < {}; ++_ci) {{ {}[_ci] = cfire_c11_str_view_of(((const cfire_owned_str*){}.ptr)[_ci]); }}\n", argc_var, argv_var, sv);
                    out << std::format("        bool {} = false;\n", free_argv);
                } else {
                    out << std::format("        size_t _rawc = cfire_cli_argc();\n        size_t {} = (_rawc > 1u) ? (_rawc - 1u) : 0u;\n", argc_var);
                    out << std::format("        {} = {} > 0u ? (cfire_owned_str*)cfire_alloc({} * sizeof(cfire_owned_str), _Alignof(cfire_owned_str)) : NULL;\n", raws_var, argc_var, argc_var);
                    out << std::format("        cfire_str_view* {} = {} > 0u ? (cfire_str_view*)cfire_alloc({} * sizeof(cfire_str_view), _Alignof(cfire_str_view)) : NULL;\n", argv_var, argc_var, argc_var);
                    out << std::format("        for (size_t _ci = 0u; _ci < {}; ++_ci) {{ {}[_ci] = cfire_cli_arg(_ci + 1u); {}[_ci] = cfire_c11_str_view_of({}[_ci]); }}\n", argc_var, raws_var, argv_var, raws_var);
                    out << std::format("        bool {} = true;\n", free_argv);
                }
                const auto& ttd = tt_.get(tgt_t);
                std::string_view qn = ttd.base_name.empty() ? std::string_view(ttd.name) : std::string_view(ttd.base_name);
                const auto* sm = find_concrete_struct(mir_, qn, ttd.type_args);
                std::string out_v = fresh_tmp("_clio");
                std::string err_v = fresh_tmp("_clie");
                std::string ok_v = fresh_tmp("_cliok");
                out << std::format("        {} {} = {{0}}; cfire_error {} = {{0}}; bool {} = true;\n", tc, out_v, err_v, ok_v);
                if (sm) {
                    for (const auto& ir_st : hir_.structs) {
                        if (ir_st.ast.name != sm->name) continue;
                        for (std::size_t fii = 0; fii < ir_st.ast.fields.size(); ++fii) {
                            const auto& ast_fld = ir_st.ast.fields[fii];
                            std::string fname = c_ident(ast_fld.name);
                            if (fii < ir_st.field_defaults.size() && ir_st.field_defaults[fii]) {
                                const auto& dn = ir_st.field_defaults[fii]->node;
                                if (const auto* lit = std::get_if<ir::IrLiteral>(&dn)) {
                                    if (lit->kind == frontend::TokenKind::Int || lit->kind == frontend::TokenKind::Float) {
                                        out << std::format("        {}.{} = {};\n", out_v, fname, lit->value);
                                    } else if (lit->kind == frontend::TokenKind::KwTrue) {
                                        out << std::format("        {}.{} = true;\n", out_v, fname);
                                    } else if (lit->kind == frontend::TokenKind::KwFalse) {
                                        out << std::format("        {}.{} = false;\n", out_v, fname);
                                    } else if (lit->kind == frontend::TokenKind::String || lit->kind == frontend::TokenKind::RawString) {
                                        std::string dec = decode_cfire_str(lit->value, lit->kind == frontend::TokenKind::RawString);
                                        out << std::format("        {}.{} = cfire_c11_str_lit({}, {}u);\n", out_v, fname, c_escape_string(dec), dec.size());
                                    }
                                }
                            } else if (auto dit = ast_fld.tags.find("default"); dit != ast_fld.tags.end()) {
                                std::string_view dv = dit->second;
                                while (!dv.empty() && (dv.front() == ' ' || dv.front() == '\t')) dv.remove_prefix(1);
                                while (!dv.empty() && (dv.back() == ' ' || dv.back() == '\t')) dv.remove_suffix(1);
                                std::string dval(dv);
                                frontend::TypeId ft = frontend::TypeId::Str();
                                for (const auto& sf : sm->fields) {
                                    if (sf.name == ast_fld.name) { ft = sf.type; break; }
                                }
                                const auto& ftd = tt_.get(ft);
                                if (ft == frontend::TypeId::Str() || ftd.name == "path" || ftd.name == "fs.Path" || ftd.name == "fs::Path") {
                                    out << std::format("        {}.{} = cfire_c11_str_lit({}, {}u);\n", out_v, fname, c_escape_string(dval), dval.size());
                                } else if (ftd.kind == frontend::TypeKind::Bool) {
                                    out << std::format("        {}.{} = {};\n", out_v, fname, (dval == "true" || dval == "1") ? "true" : "false");
                                } else if (!dval.empty()) {
                                    out << std::format("        {}.{} = ({})({});\n", out_v, fname, c_type_name(ft), dval);
                                }
                            }
                        }
                        break;
                    }
                    if (hir_.cf) {
                        auto tit = hir_.cf->struct_tags.find(sm->name);
                        if (tit != hir_.cf->struct_tags.end()) {
                            for (const auto& tg : tit->second) {
                                if (tg.cli_long.empty()) continue;
                                frontend::TypeId ft = frontend::TypeId::Str();
                                for (const auto& sf : sm->fields) {
                                    if (sf.name == tg.field_name) { ft = sf.type; break; }
                                }
                                const auto& ftd = tt_.get(ft);
                                std::string fname = c_ident(tg.field_name);
                                std::string lmatch = std::format("({}[_i].len == {}u && memcmp({}[_i].ptr, {}, {}u) == 0)",
                                    argv_var, tg.cli_long.size(), argv_var, c_escape_string(tg.cli_long), tg.cli_long.size());
                                std::string match_expr = tg.cli_short.empty()
                                    ? lmatch
                                    : std::format("({} || ({}[_i].len == {}u && memcmp({}[_i].ptr, {}, {}u) == 0))",
                                        lmatch, argv_var, tg.cli_short.size(), argv_var, c_escape_string(tg.cli_short), tg.cli_short.size());
                                if (ftd.kind == frontend::TypeKind::Bool) {
                                    out << std::format("        for (size_t _i = 0u; _i < {}; ++_i) {{ if ({}) {{ if (_i + 1u < {} && (({}[_i+1u].len == 4u && memcmp({}[_i+1u].ptr, \"true\", 4u) == 0) || ({}[_i+1u].len == 5u && memcmp({}[_i+1u].ptr, \"false\", 5u) == 0))) {{ {}.{} = ({}[_i+1u].len == 4u); }} else {{ {}.{} = true; }} break; }} }}\n",
                                        argc_var, match_expr, argc_var, argv_var, argv_var, argv_var, argv_var, out_v, fname, argv_var, out_v, fname);
                                } else {
                                    out << std::format("        for (size_t _i = 0u; _i + 1u < {}; ++_i) {{ if ({}) {{\n", argc_var, match_expr);
                                    out << std::format("            cfire_owned_str _fval = cfire_owned_str_copy({}[_i + 1u].ptr ? {}[_i + 1u].ptr : \"\", {}[_i + 1u].len);\n", argv_var, argv_var, argv_var);
                                    if (ft == frontend::TypeId::Str() || ftd.name == "path" || ftd.name == "fs.Path" || ftd.name == "fs::Path") {
                                        out << std::format("            cfire_owned_str_free(&{}.{}); {}.{} = _fval;\n", out_v, fname, out_v, fname);
                                    } else if (ftd.kind == frontend::TypeKind::Float32 || ftd.kind == frontend::TypeKind::Float64) {
                                        std::string tn = (ftd.kind == frontend::TypeKind::Float32) ? "f32" : "f64";
                                        out << std::format("            double _dv = 0.0; cfire_error _pe = {{0}}; if (cfire_c11_str_parse_f64(_fval, &_dv, {}, \"{}\", &_pe)) {{ {}.{} = ({})_dv; }} else {{ cfire_error_free(&_pe); if ({}) {{ char _em[256]; int _en = snprintf(_em, sizeof(_em), \"invalid %s value for flag '%s'\", \"{}\", {}); if (_en > 0) {{ {} = cfire_error_make(1, (cfire_str_view){{ _em, (size_t)_en }}); }} {} = false; }} }} cfire_owned_str_free(&_fval);\n",
                                            (ftd.kind == frontend::TypeKind::Float32) ? "true" : "false", tn, out_v, fname, c_type_name(ft), ok_v, tn, c_escape_string(tg.cli_long), err_v, ok_v);
                                    } else {
                                        IntTypeInfo fii = get_int_type_info(ft);
                                        if (fii.is_unsigned) {
                                            out << std::format("            uint64_t _uv = 0u; cfire_error _pe = {{0}}; if (cfire_c11_str_parse_u64(_fval, &_uv, {}, \"{}\", &_pe)) {{ {}.{} = ({})_uv; }} else {{ cfire_error_free(&_pe); if ({}) {{ char _em[256]; int _en = snprintf(_em, sizeof(_em), \"invalid integer value for flag '%s'\", {}); if (_en > 0) {{ {} = cfire_error_make(1, (cfire_str_view){{ _em, (size_t)_en }}); }} {} = false; }} }} cfire_owned_str_free(&_fval);\n",
                                                fii.hi_lit, ftd.name, out_v, fname, c_type_name(ft), ok_v, c_escape_string(tg.cli_long), err_v, ok_v);
                                        } else {
                                            out << std::format("            int64_t _sv = 0; cfire_error _pe = {{0}}; if (cfire_c11_str_parse_signed_range(_fval, &_sv, {}, {}, \"{}\", &_pe)) {{ {}.{} = ({})_sv; }} else {{ cfire_error_free(&_pe); if ({}) {{ char _em[256]; int _en = snprintf(_em, sizeof(_em), \"invalid integer value for flag '%s'\", {}); if (_en > 0) {{ {} = cfire_error_make(1, (cfire_str_view){{ _em, (size_t)_en }}); }} {} = false; }} }} cfire_owned_str_free(&_fval);\n",
                                                fii.lo_lit, fii.hi_lit, ftd.name, out_v, fname, c_type_name(ft), ok_v, c_escape_string(tg.cli_long), err_v, ok_v);
                                        }
                                    }
                                    out << "            break;\n        } }\n";
                                }
                            }
                        }
                    }
                }
                out << std::format("        if ({} && {}) {{ for (size_t _ci = 0u; _ci < {}; ++_ci) cfire_owned_str_free(&{}[_ci]); cfire_free({}, {} * sizeof(cfire_owned_str), _Alignof(cfire_owned_str)); }}\n", free_argv, raws_var, argc_var, raws_var, raws_var, argc_var);
                out << std::format("        if ({}) cfire_free({}, {} * sizeof(cfire_str_view), _Alignof(cfire_str_view));\n", argv_var, argv_var, argc_var);
                out << std::format("        if ({}) {{ {}.is_ok = 1; {}.data.ok = {}; }} else {{ {}.is_ok = 0; {}.data.err = {}; }}\n",
                    ok_v, rv, rv, out_v, rv, rv, err_v);
                store_res(rv);
                return;
            }
            case Op::ScopeSpawn: {
                std::optional<ir::MirOperand> cl_op;
                if (cb.closure_arg) cl_op = ir::MirOpMove{*cb.closure_arg};
                else if (!mc.args.empty()) cl_op = mc.args[0];
                if (cl_op) {
                    std::string scv = fresh_tmp("_cursc");
                    out << std::format("        cfire_async_scope_t {} = cfire_async_scope_current();\n", scv);
                    std::optional<ir::MirPlace> dest_p;
                    if (mc.dest && !dst_t.is_void() && !dst_t.is_never()) dest_p = *mc.dest;
                    emit_async_scope_spawn_post(fi, fn, scv, *cl_op, dest_p, {}, out, mc.span);
                }
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
            }
            default:
                out << "        goto bb" << mc.next_bb << ";\n";
                return;
        }
    }

    void emit_fn_body(std::ostringstream& out, std::size_t fi) {
        const auto& fn = mir_.functions[fi];
        const auto& lmap = fn_locals_[fi];
        out << fn_signature_decl(fn, true) << " {\n";

        // Unpack lifted closure captures if any
        if (fn.is_lifted_closure) {
            for (const auto& ce : mir_.closure_envs) {
                if (ce.fn_sym == fn.sym) {
                    for (ir::LocalId pl : fn.param_locals) {
                        if (fn.locals[pl].debug_name == "_env") {
                            std::string ctag = cenv_tag(ce);
                            out << std::format("    cfire_cenv_{}* _l{} = (cfire_cenv_{}*)_ctx;\n", ctag, pl, ctag);
                        }
                    }
                    break;
                }
            }
        }

        // Collect all non-param locals & declare zero-initialized at top of C11 function
        std::unordered_set<ir::LocalId> param_set;
        if (fn.receiver_local) param_set.insert(*fn.receiver_local);
        for (ir::LocalId pl : fn.param_locals) param_set.insert(pl);

        for (const auto& l : fn.locals) {
            if (param_set.contains(l.id)) continue;
            const auto& li = lmap.at(l.id);
            if (li.c_type == "void") continue;
            out << std::format("    {} _l{} = {{0}};\n", li.c_type, l.id);
        }

        // Also ensure format buffers referenced in FmtBufInit are zero-init at top for jump safety
        std::unordered_set<ir::LocalId> fmt_bufs;
        for (const auto& bb : fn.blocks) {
            for (const auto& st : bb.stmts) {
                if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                    if (std::holds_alternative<ir::MirRvFmtBufInit>(asg->rvalue) && fmt_bufs.insert(asg->place.base).second) {
                        out << std::format("    cfire_c11_fmt_buf _fmt_{} = {{ NULL, 0u, 0u }};\n", asg->place.base);
                    }
                }
            }
        }

        // Identify types with custom user `fn drop()` — those stay inline at their exact exit blocks
        // so custom destructors never run on uninitialized locals. All runtime handles are zero-safe no-ops.
        std::unordered_map<std::uint32_t, bool> custom_drop_cache;
        auto type_has_custom_user_drop = [&](auto& self, frontend::TypeId tid, std::unordered_set<std::uint32_t>& vis) -> bool {
            if (!tid.is_valid() || tid.is_unknown() || !vis.insert(tid.index).second) return false;
            if (auto it = custom_drop_cache.find(tid.index); it != custom_drop_cache.end()) return it->second;
            bool res = false;
            const auto& td = tt_.get(tid);
            if (td.elem_type.is_valid() && self(self, td.elem_type, vis)) res = true;
            if (!res && td.key_type.is_valid() && self(self, td.key_type, vis)) res = true;
            if (!res) {
                for (frontend::TypeId p : td.param_types) {
                    if (self(self, p, vis)) { res = true; break; }
                }
            }
            if (!res) {
                for (frontend::TypeId a : td.type_args) {
                    if (self(self, a, vis)) { res = true; break; }
                }
            }
            if (!res && (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst)) {
                std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                    if (sm->has_drop) {
                        res = true;
                    } else {
                        for (const auto& f : sm->fields) {
                            if (self(self, f.type, vis)) { res = true; break; }
                        }
                    }
                }
            } else if (!res && td.kind == frontend::TypeKind::NominalEnum) {
                std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (const auto* em = find_concrete_enum(mir_, qname, td.type_args)) {
                    for (const auto& v : em->variants) {
                        for (frontend::TypeId pt : v.payload_types) {
                            if (self(self, pt, vis)) { res = true; break; }
                        }
                        if (res) break;
                    }
                }
            }
            custom_drop_cache[tid.index] = res;
            return res;
        };
        auto is_zero_safe_local_drop = [&](const ir::MirStmtDrop& dr) -> bool {
            if (dr.place.global_sym != ir::kInvalidId || !dr.place.projections.empty() || dr.place.base >= fn.locals.size()) {
                return false;
            }
            const auto& li = lmap.at(dr.place.base);
            if (!li.mir_type.is_valid() || !type_needs_drop(li.mir_type)) return false;
            std::unordered_set<std::uint32_t> vis;
            return !type_has_custom_user_drop(type_has_custom_user_drop, li.mir_type, vis);
        };

        std::size_t ret_block_count = 0;
        std::size_t ret_zero_safe_total = 0;
        std::map<ir::LocalId, ir::MirStmtDrop, std::greater<ir::LocalId>> shared_ret_drops;
        std::size_t pan_block_count = 0;
        std::size_t pan_zero_safe_total = 0;
        std::map<ir::LocalId, ir::MirStmtDrop, std::greater<ir::LocalId>> shared_panic_drops;
        for (const auto& bb : fn.blocks) {
            std::size_t ts = bb.stmts.size();
            while (ts > 0 && std::holds_alternative<ir::MirStmtDrop>(bb.stmts[ts - 1])) --ts;
            if (std::holds_alternative<ir::MirTermReturn>(bb.terminator)) {
                ++ret_block_count;
                for (std::size_t si = ts; si < bb.stmts.size(); ++si) {
                    const auto& dr = std::get<ir::MirStmtDrop>(bb.stmts[si]);
                    if (is_zero_safe_local_drop(dr)) {
                        ++ret_zero_safe_total;
                        shared_ret_drops.try_emplace(dr.place.base, dr);
                    }
                }
            } else if (const auto* pt = std::get_if<ir::MirTermPanic>(&bb.terminator)) {
                if (is_error_type(operand_mir_type(fn, lmap, pt->msg))) {
                    ++pan_block_count;
                    for (std::size_t si = ts; si < bb.stmts.size(); ++si) {
                        const auto& dr = std::get<ir::MirStmtDrop>(bb.stmts[si]);
                        if (is_zero_safe_local_drop(dr)) {
                            ++pan_zero_safe_total;
                            shared_panic_drops.try_emplace(dr.place.base, dr);
                        }
                    }
                }
            }
        }
        const bool use_shared_ret = (ret_block_count >= 2 && ret_zero_safe_total >= 16);
        const bool use_shared_panic = (pan_block_count >= 2 && pan_zero_safe_total >= 16);
        const bool ret_is_nonvoid = (!fn.return_type.is_void() && c_type_name(fn.return_type) != "void");
        if (use_shared_ret && ret_is_nonvoid) {
            out << std::format("    {} _cf_ret_val = {{0}};\n", c_type_name(fn.return_type));
        }
        if (use_shared_panic) {
            out << "    cfire_error _cf_pan_err = {0};\n";
        }
        auto emit_free_col_iters = [&]() {
            for (const auto& [clid, clinfo] : lmap) {
                if (clinfo.cursor_info.kind == CursorLocalInfo::Kind::Cursor &&
                    (clinfo.cursor_info.for_kind == ir::IrForKind::MapKV ||
                     clinfo.cursor_info.for_kind == ir::IrForKind::Set)) {
                    out << std::format("    if (_l{}) {{ cfire_col_iter_free(_l{}); _l{} = NULL; }}\n",
                        clid, clid, clid);
                }
            }
        };

        for (const auto& bb : fn.blocks) {
            out << std::format("bb{}:;\n", bb.id);
            const auto* ret_tm = std::get_if<ir::MirTermReturn>(&bb.terminator);
            const auto* pan_tm = std::get_if<ir::MirTermPanic>(&bb.terminator);
            const bool is_exit_block = (ret_tm != nullptr) || (pan_tm != nullptr);
            const bool pan_uses_shared = (pan_tm && use_shared_panic && is_error_type(operand_mir_type(fn, lmap, pan_tm->msg)));
            const bool ret_uses_shared = (ret_tm && use_shared_ret);
            const bool defer_trailing_drops =
                (ret_tm && (ret_uses_shared || (ret_tm->value && ret_is_nonvoid))) || pan_uses_shared;
            std::size_t trail_drop_start = bb.stmts.size();
            if (defer_trailing_drops) {
                while (trail_drop_start > 0 &&
                       std::holds_alternative<ir::MirStmtDrop>(bb.stmts[trail_drop_start - 1])) {
                    --trail_drop_start;
                }
            }
            std::vector<ir::LocalId> extra_drops;
            if (is_exit_block) {
                std::unordered_set<ir::LocalId> dropped_in_bb;
                for (const auto& st : bb.stmts) {
                    if (const auto* dr = std::get_if<ir::MirStmtDrop>(&st)) {
                        if (dr->place.global_sym == ir::kInvalidId && dr->place.projections.empty()) {
                            dropped_in_bb.insert(dr->place.base);
                        }
                    }
                }
                auto moved_op_local = [](const ir::MirOperand& op) -> ir::LocalId {
                    if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) return mv->local;
                    if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) {
                        if (pr->is_move && pr->place.global_sym == ir::kInvalidId && pr->place.projections.empty()) {
                            return pr->place.base;
                        }
                    }
                    return ir::kInvalidId;
                };
                ir::LocalId moved_ret_local = ir::kInvalidId;
                if (ret_tm && ret_tm->value) {
                    moved_ret_local = moved_op_local(*ret_tm->value);
                } else if (pan_tm) {
                    moved_ret_local = moved_op_local(pan_tm->msg);
                }
                for (std::size_t li = fn.locals.size(); li > 0; --li) {
                    ir::LocalId lid = static_cast<ir::LocalId>(li - 1);
                    if (lid == moved_ret_local || dropped_in_bb.contains(lid)) continue;
                    const auto& l = fn.locals[lid];
                    if (l.is_param || l.ownership == ir::MirOwnershipKind::Borrow ||
                        l.ownership == ir::MirOwnershipKind::MutBorrow) {
                        continue;
                    }
                    frontend::TypeId decl_t = l.type;
                    const bool is_unelaborated_type =
                        !decl_t.is_valid() || decl_t.is_unknown() ||
                        (tt_.get(decl_t).kind == frontend::TypeKind::Slice && tt_.get(decl_t).elem_type.is_unknown());
                    if (!is_unelaborated_type) continue;
                    const auto& info = lmap.at(lid);
                    if (info.cursor_info.kind == CursorLocalInfo::Kind::Cursor) continue;
                    if (info.c_type == "void" || info.c_type == "cfire_async_scope_t") continue;
                    if (info.mir_type.is_valid() && !info.mir_type.is_unknown() && type_needs_drop(info.mir_type)) {
                        extra_drops.push_back(lid);
                    }
                }
            }
            auto emit_extra_drops = [&]() {
                for (ir::LocalId lid : extra_drops) {
                    const auto& li = lmap.at(lid);
                    std::string dfn = ensure_type_helpers(li.mir_type);
                    out << std::format("        {}(&(_l{}));\n", dfn, lid);
                }
            };
            auto free_col_iters = [&]() {
                for (const auto& [clid, clinfo] : lmap) {
                    if (clinfo.cursor_info.kind == CursorLocalInfo::Kind::Cursor &&
                        (clinfo.cursor_info.for_kind == ir::IrForKind::MapKV ||
                         clinfo.cursor_info.for_kind == ir::IrForKind::Set)) {
                        out << std::format("        if (_l{}) {{ cfire_col_iter_free(_l{}); _l{} = NULL; }}\n",
                            clid, clid, clid);
                    }
                }
            };
            auto emit_drop = [&](const ir::MirStmtDrop& dr) {
                if (dr.place.base < fn.locals.size()) {
                    const auto& li = lmap.at(dr.place.base);
                    if (li.mir_type.is_valid() && type_needs_drop(li.mir_type)) {
                        std::string pe = emit_place_expr(fi, fn, dr.place, true, out, dr.span);
                        std::string dfn = ensure_type_helpers(li.mir_type);
                        out << std::format("        {}(&({}));\n", dfn, pe);
                    }
                }
            };
            int last_line = 0;
            for (std::size_t si = 0; si < trail_drop_start; ++si) {
                const auto& st = bb.stmts[si];
                if (const auto* asg = std::get_if<ir::MirStmtAssign>(&st)) {
                    if (asg->span.line > 0 && !asg->span.source_path.empty() && asg->span.line != last_line) {
                        out << std::format("#line {} {}\n", asg->span.line, c_escape_string(asg->span.source_path));
                        last_line = asg->span.line;
                    }
                    emit_assign_stmt(fi, fn, *asg, out);
                } else if (const auto* fl = std::get_if<ir::MirStmtFmtAppendLit>(&st)) {
                    if (!fl->text.empty()) {
                        std::string dec_fl = decode_cfire_str(fl->text, false);
                        if (!dec_fl.empty()) {
                            out << std::format("        cfire_c11_fmt_buf_append_bytes(&_fmt_{}, {}, {}u);\n",
                                fl->buf, c_escape_string(dec_fl), dec_fl.size());
                        }
                    }
                } else if (const auto* fv = std::get_if<ir::MirStmtFmtAppendVal>(&st)) {
                    emit_fmt_append_val(fi, fn, out, *fv);
                } else if (const auto* dr = std::get_if<ir::MirStmtDrop>(&st)) {
                    emit_drop(*dr);
                } else if (const auto* ao = std::get_if<ir::MirStmtAsyncScopeOp>(&st)) {
                    emit_async_scope_stmt(fi, fn, *ao, out);
                }
            }

            std::visit([&](const auto& tm) {
                using T = std::decay_t<decltype(tm)>;
                if constexpr (std::is_same_v<T, ir::MirTermGoto>) {
                    out << std::format("        goto bb{};\n", tm.target);
                } else if constexpr (std::is_same_v<T, ir::MirTermBranch>) {
                    std::string cs = emit_operand(fi, fn, tm.cond, out, fn.span);
                    out << std::format("        if ({}) goto bb{}; else goto bb{};\n", cs, tm.then_bb, tm.else_bb);
                } else if constexpr (std::is_same_v<T, ir::MirTermSwitchInt>) {
                    std::string ds = emit_operand(fi, fn, tm.discr, out, fn.span);
                    out << std::format("        switch ((int64_t)({})) {{\n", ds);
                    for (const auto& [v, bb_id] : tm.targets) {
                        out << std::format("            case {}LL: goto bb{};\n", v, bb_id);
                    }
                    out << std::format("            default: goto bb{};\n        }}\n", tm.otherwise);
                } else if constexpr (std::is_same_v<T, ir::MirTermCall>) {
                    emit_call_term(fi, fn, tm, out);
                } else if constexpr (std::is_same_v<T, ir::MirTermReturn>) {
                    auto emit_non_shared_ret_drops = [&]() {
                        for (std::size_t si = trail_drop_start; si < bb.stmts.size(); ++si) {
                            if (const auto* dr = std::get_if<ir::MirStmtDrop>(&bb.stmts[si])) {
                                if (ret_uses_shared && is_zero_safe_local_drop(*dr) && shared_ret_drops.contains(dr->place.base)) {
                                    continue;
                                }
                                emit_drop(*dr);
                            }
                        }
                    };
                    if (tm.value && !fn.return_type.is_void()) {
                        frontend::TypeId vt = operand_mir_type(fn, lmap, *tm.value);
                        std::string vs = emit_operand(fi, fn, *tm.value, out, tm.span);
                        std::string coerced = coerce_value_to_type(vs, vt, fn.return_type);
                        if (ret_uses_shared) {
                            if (ret_is_nonvoid) {
                                out << std::format("        _cf_ret_val = {};\n", coerced);
                            }
                            emit_non_shared_ret_drops();
                            emit_extra_drops();
                            out << "        goto _cf_ret_cleanup;\n";
                        } else if ((trail_drop_start < bb.stmts.size() || !extra_drops.empty()) && ret_is_nonvoid) {
                            std::string rv = fresh_tmp("_rv");
                            out << std::format("        {} {} = {};\n", c_type_name(fn.return_type), rv, coerced);
                            emit_non_shared_ret_drops();
                            emit_extra_drops();
                            free_col_iters();
                            out << std::format("        return {};\n", rv);
                        } else {
                            emit_non_shared_ret_drops();
                            emit_extra_drops();
                            free_col_iters();
                            out << std::format("        return {};\n", coerced);
                        }
                    } else if (!fn.return_type.is_void()) {
                        if (ret_uses_shared) {
                            if (tt_.get(fn.return_type).kind == frontend::TypeKind::Fallible) {
                                out << std::format("        _cf_ret_val = (({}){{ .is_ok = 1 }});\n", c_type_name(fn.return_type));
                            } else {
                                out << std::format("        _cf_ret_val = (({}){{0}});\n", c_type_name(fn.return_type));
                            }
                            emit_non_shared_ret_drops();
                            emit_extra_drops();
                            out << "        goto _cf_ret_cleanup;\n";
                        } else {
                            emit_non_shared_ret_drops();
                            emit_extra_drops();
                            free_col_iters();
                            if (tt_.get(fn.return_type).kind == frontend::TypeKind::Fallible) {
                                out << std::format("        {{ {} _zr = {{0}}; _zr.is_ok = 1; return _zr; }}\n", c_type_name(fn.return_type));
                            } else {
                                out << std::format("        {{ {} _zr = {{0}}; return _zr; }}\n", c_type_name(fn.return_type));
                            }
                        }
                    } else {
                        if (ret_uses_shared) {
                            emit_non_shared_ret_drops();
                            emit_extra_drops();
                            out << "        goto _cf_ret_cleanup;\n";
                        } else {
                            emit_non_shared_ret_drops();
                            emit_extra_drops();
                            free_col_iters();
                            out << "        return;\n";
                        }
                    }
                } else if constexpr (std::is_same_v<T, ir::MirTermPanic>) {
                    frontend::TypeId mt = operand_mir_type(fn, lmap, tm.msg);
                    std::string ms = emit_operand(fi, fn, tm.msg, out, tm.span);
                    if (is_error_type(mt)) {
                        if (pan_uses_shared) {
                            out << std::format("        _cf_pan_err = {};\n", ms);
                            for (std::size_t si = trail_drop_start; si < bb.stmts.size(); ++si) {
                                if (const auto* dr = std::get_if<ir::MirStmtDrop>(&bb.stmts[si])) {
                                    if (is_zero_safe_local_drop(*dr) && shared_panic_drops.contains(dr->place.base)) {
                                        continue;
                                    }
                                    emit_drop(*dr);
                                }
                            }
                            emit_extra_drops();
                            out << "        goto _cf_panic_cleanup;\n";
                        } else if (fn.is_main && fn.is_fallible) {
                            out << std::format("        {{ cfire_error _me = {}; cfire_c11_report_error(&_me);\n", ms);
                            emit_extra_drops();
                            free_col_iters();
                            out << std::format("          return (({}){{ .is_ok = 0, .data = {{ .err = {{0}} }} }}); }}\n",
                                c_type_name(fn.return_type));
                        } else {
                            out << std::format("        {{ cfire_error _me = {}; cfire_c11_report_error(&_me); abort(); }}\n", ms);
                        }
                    } else {
                        out << std::format("        cfire_c11_panic_str({}, {}, {});\n",
                            ms, c_escape_string(tm.span.source_path), tm.span.line);
                    }
                } else if constexpr (std::is_same_v<T, ir::MirTermUnreachable>) {
                    out << "        cfire_c11_panic_at(\"unreachable control flow reached\", \"\", 0);\n";
                }
            }, bb.terminator);
        }

        if (use_shared_ret) {
            out << "_cf_ret_cleanup:;\n";
            for (const auto& [lid, dr] : shared_ret_drops) {
                (void)lid;
                const auto& li = lmap.at(dr.place.base);
                if (li.mir_type.is_valid() && type_needs_drop(li.mir_type)) {
                    std::string pe = emit_place_expr(fi, fn, dr.place, true, out, dr.span);
                    std::string dfn = ensure_type_helpers(li.mir_type);
                    out << std::format("        {}(&({}));\n", dfn, pe);
                }
            }
            emit_free_col_iters();
            if (ret_is_nonvoid) out << "        return _cf_ret_val;\n";
            else out << "        return;\n";
        }
        if (use_shared_panic) {
            out << "_cf_panic_cleanup:;\n";
            for (const auto& [lid, dr] : shared_panic_drops) {
                (void)lid;
                const auto& li = lmap.at(dr.place.base);
                if (li.mir_type.is_valid() && type_needs_drop(li.mir_type)) {
                    std::string pe = emit_place_expr(fi, fn, dr.place, true, out, dr.span);
                    std::string dfn = ensure_type_helpers(li.mir_type);
                    out << std::format("        {}(&({}));\n", dfn, pe);
                }
            }
            emit_free_col_iters();
            if (fn.is_main && fn.is_fallible) {
                out << std::format("        cfire_c11_report_error(&_cf_pan_err);\n"
                                   "        return (({}){{ .is_ok = 0, .data = {{ .err = {{0}} }} }});\n",
                    c_type_name(fn.return_type));
            } else {
                out << "        cfire_c11_report_error(&_cf_pan_err);\n"
                       "        abort();\n";
            }
        }

        out << "}\n\n";
    }

    void emit_c_entry_point(std::ostringstream& out) {
        out << "int main(int argc, char** argv) {\n";
        out << "    cfire_rt_init();\n";
        out << "    cfire_rt_install_crash_guards();\n";
        out << "    { const char* _sup = getenv(\"CFIRE_SUPERVISED\"); if (_sup && _sup[0] == '1') setvbuf(stdout, NULL, _IONBF, 0); }\n";
        {
            std::vector<std::string> extras;
            if (hir_.cf) {
                for (const auto& f : hir_.cf->ast.functions) if (!f.source_path.empty()) extras.push_back(f.source_path);
                for (const auto& s : hir_.cf->ast.structs) if (!s.source_path.empty()) extras.push_back(s.source_path);
                for (const auto& e : hir_.cf->ast.enums) if (!e.source_path.empty()) extras.push_back(e.source_path);
                auto anchors = frontend::build_display_path_anchors(hir_.cf->ast.path, extras);
                if (anchors.emit_runtime_prefixes) {
                    auto to_emit = anchors.prefixes;
                    if (!hir_.cf->ast.path.empty()) {
                        std::filesystem::path ep(hir_.cf->ast.path);
                        if (auto pd = ep.parent_path(); !pd.empty()) {
                            std::string raw_dir = frontend::display_path_detail::ensure_trailing_slash(pd.lexically_normal().generic_string());
                            frontend::display_path_detail::add_unique_prefix(to_emit, raw_dir, "");
                        }
                    }
                    // Also register lexical (pre-symlink) prefixes for external sibling dirs (e.g. /tmp vs /private/tmp on macOS).
                    for (const auto& raw_sp : extras) {
                        if (raw_sp.empty() || raw_sp == "<cfire-synthetic>") continue;
                        std::filesystem::path sp(raw_sp);
                        std::error_code ec;
                        auto sp_lex = sp.lexically_normal().parent_path();
                        auto sp_can = std::filesystem::weakly_canonical(sp_lex, ec);
                        if (ec || sp_can.empty() || sp_lex.empty()) continue;
                        std::string lex_dir = frontend::display_path_detail::ensure_trailing_slash(sp_lex.generic_string());
                        std::string can_dir = frontend::display_path_detail::ensure_trailing_slash(sp_can.generic_string());
                        if (lex_dir == can_dir) continue;
                        for (const auto& existing : anchors.prefixes) {
                            if (can_dir.size() >= existing.normalized_prefix.size() &&
                                can_dir.starts_with(existing.normalized_prefix)) {
                                std::string rel_tail = can_dir.substr(existing.normalized_prefix.size());
                                std::string lex_prefix = lex_dir;
                                if (!rel_tail.empty() && lex_prefix.ends_with(rel_tail)) {
                                    lex_prefix.resize(lex_prefix.size() - rel_tail.size());
                                }
                                if (!lex_prefix.empty()) {
                                    frontend::display_path_detail::add_unique_prefix(to_emit, lex_prefix, existing.replacement);
                                }
                                break;
                            }
                        }
                    }
                    std::sort(to_emit.begin(), to_emit.end(),
                        [](const frontend::DisplayPathPrefix& a, const frontend::DisplayPathPrefix& b) {
                            return a.normalized_prefix.size() > b.normalized_prefix.size();
                        });
                    const std::size_t np = std::min<std::size_t>(to_emit.size(), 24);
                    for (std::size_t pi = 0; pi < np; ++pi) {
                        const auto& pfx = to_emit[pi];
                        out << std::format(
                            "    cfire_rt_register_display_prefix((cfire_str_view){{ {}, {}u }}, (cfire_str_view){{ {}, {}u }});\n",
                            c_escape_string(pfx.normalized_prefix), pfx.normalized_prefix.size(),
                            c_escape_string(pfx.replacement), pfx.replacement.size());
                    }
                }
            }
        }
        out << std::format("    cfire_rt_set_test_mode({});\n", mir_.test_mode ? 1 : 0);
        out << std::format("    cfire_rt_set_release_build({});\n", build::is_dev_debug_profile() ? 0 : 1);
        out << "    if (argc > 0 && argv != NULL) {\n";
        out << "        cfire_str_view* _args = (cfire_str_view*)cfire_alloc((size_t)argc * sizeof(cfire_str_view), _Alignof(cfire_str_view));\n";
        out << "        for (int _i = 0; _i < argc; ++_i) {\n";
        out << "            _args[_i].ptr = argv[_i] ? argv[_i] : \"\";\n";
        out << "            _args[_i].len = argv[_i] ? strlen(argv[_i]) : 0u;\n";
        out << "        }\n";
        out << "        cfire_rt_set_process_args((int32_t)argc, _args);\n";
        out << "        cfire_free(_args, (size_t)argc * sizeof(cfire_str_view), _Alignof(cfire_str_view));\n";
        out << "    }\n";

        for (const auto& fn : mir_.functions) {
            if (fn.is_global_init && !fn.is_generic_template) {
                if (auto it = fn_c_name_.find(fn.sym); it != fn_c_name_.end()) {
                    out << std::format("    {}();\n", it->second);
                }
                break;
            }
        }

        auto emit_global_drops = [&](std::string_view indent) {
            for (std::size_t gi = mir_.globals.size(); gi > 0; --gi) {
                const auto& gv = mir_.globals[gi - 1];
                if (gv.type.is_valid() && type_needs_drop(gv.type)) {
                    out << std::format("{}cfire_drop_{}(&{});\n", indent, type_helper_tag(gv.type), global_c_name(gv.sym));
                }
            }
        };

        if (mir_.test_mode) {
            out << "    const char* _tfilter = NULL;\n";
            out << "    int _tjson = 0;\n";
            out << "    for (int _ai = 1; _ai < argc; ++_ai) {\n";
            out << "        if (strcmp(argv[_ai], \"--filter\") == 0 && _ai + 1 < argc) { _tfilter = argv[++_ai]; }\n";
            out << "        else if (strncmp(argv[_ai], \"--filter=\", 9) == 0) { _tfilter = argv[_ai] + 9; }\n";
            out << "        else if (strncmp(argv[_ai], \"--cfire-test-filter=\", 20) == 0) { _tfilter = argv[_ai] + 20; }\n";
            out << "        else if (strcmp(argv[_ai], \"--cfire-test-json\") == 0 || strcmp(argv[_ai], \"--json\") == 0) { _tjson = 1; }\n";
            out << "    }\n";
            out << "    cfire_rt_test_install_crash_handlers();\n";
            out << "    int _passed = 0, _failed = 0, _trec_n = 0;\n";
            out << std::format("    struct {{ const char* name; int passed; const char* file; int line; char error[512]; }} _trecs[{}];\n",
                mir_.tests.size() + 1u);
            bool global_check_fd_leak = true;
            if (hir_.cf) {
                for (const auto& imp : hir_.cf->ast.imports) {
                    if (imp.is_foreign() || imp.path == "ext:gfx/surface") { global_check_fd_leak = false; break; }
                }
                if (global_check_fd_leak) {
                    for (const auto& imp : hir_.cf->ast.file_imports) {
                        if (imp.is_foreign() || imp.path == "ext:gfx/surface") { global_check_fd_leak = false; break; }
                    }
                }
            }
            for (const auto& td : mir_.tests) {
                auto it = fn_c_name_.find(td.fn_sym);
                if (it == fn_c_name_.end()) continue;
                const ir::MirFn* tfn = find_fn_by_sym(mir_, td.fn_sym);
                bool is_fallible = (tfn && tfn->is_fallible);
                bool check_fd = global_check_fd_leak && td.check_fd_leak;
                std::string tname = td.test_name;
                std::string tfile = tfn ? tfn->span.source_path : std::string{};
                std::int32_t tline = tfn ? tfn->span.line : 0;
                std::string tn_esc = c_escape_string(tname);
                std::string tf_esc = c_escape_string(tfile);
                out << std::format("    if (!_tfilter || strstr({}, _tfilter) != NULL) {{\n", tn_esc);
                out << std::format("        cfire_rt_test_begin((cfire_str_view){{ {}, {}u }}, (cfire_str_view){{ {}, {}u }}, {});\n",
                    tn_esc, tname.size(), tf_esc, tfile.size(), tline);
                if (check_fd) {
                    out << "        size_t _fds_before = cfire_rt_count_open_fds();\n";
                }
                out << "        jmp_buf _tjb; g_cfire_c11_test_fail_msg[0] = '\\0'; g_cfire_c11_test_jmp = &_tjb;\n";
                out << "        if (setjmp(_tjb) != 0) {\n";
                out << "            g_cfire_c11_test_jmp = NULL; cfire_rt_test_end();\n";
                out << std::format("            if (!_tjson) printf(\"--- FAIL: %s (%s)\\n\", {}, g_cfire_c11_test_fail_msg);\n", tn_esc);
                out << std::format("            _trecs[_trec_n].name = {}; _trecs[_trec_n].passed = 0; _trecs[_trec_n].file = {}; _trecs[_trec_n].line = {}; snprintf(_trecs[_trec_n].error, sizeof(_trecs[_trec_n].error), \"%s\", g_cfire_c11_test_fail_msg); ++_trec_n;\n",
                    tn_esc, tf_esc, tline);
                out << "            ++_failed;\n";
                out << "        } else {\n";
                auto emit_fd_post_check = [&]() {
                    if (!check_fd) {
                        out << std::format("                if (!_tjson) printf(\"--- PASS: %s\\n\", {});\n", tn_esc);
                        out << std::format("                _trecs[_trec_n].name = {}; _trecs[_trec_n].passed = 1; _trecs[_trec_n].file = \"\"; _trecs[_trec_n].line = 0; _trecs[_trec_n].error[0] = '\\0'; ++_trec_n;\n", tn_esc);
                        out << "                ++_passed;\n";
                        return;
                    }
                    out << "                size_t _fds_after = cfire_rt_count_open_fds();\n";
                    out << "                if (_fds_before > 0 && _fds_after > _fds_before) {\n";
                    out << "                    char _fdmsg[256]; snprintf(_fdmsg, sizeof(_fdmsg), \"resource leak canary (test leaked %zu open file descriptor(s) (missing 'defer file.close()' or 'defer db.close'?))\", _fds_after - _fds_before);\n";
                    out << std::format("                    if (!_tjson) printf(\"--- FAIL: %s (%s)\\n\", {}, _fdmsg);\n", tn_esc);
                    out << std::format("                    _trecs[_trec_n].name = {}; _trecs[_trec_n].passed = 0; _trecs[_trec_n].file = {}; _trecs[_trec_n].line = {}; snprintf(_trecs[_trec_n].error, sizeof(_trecs[_trec_n].error), \"%s\", _fdmsg); ++_trec_n;\n",
                        tn_esc, tf_esc, tline);
                    out << "                    ++_failed;\n";
                    out << "                } else {\n";
                    out << std::format("                    if (!_tjson) printf(\"--- PASS: %s\\n\", {});\n", tn_esc);
                    out << std::format("                    _trecs[_trec_n].name = {}; _trecs[_trec_n].passed = 1; _trecs[_trec_n].file = \"\"; _trecs[_trec_n].line = 0; _trecs[_trec_n].error[0] = '\\0'; ++_trec_n;\n", tn_esc);
                    out << "                    ++_passed;\n";
                    out << "                }\n";
                };
                if (is_fallible) {
                    std::string rc = c_type_name(tfn->return_type);
                    out << std::format("            {} _tr = {}();\n", rc, it->second);
                    out << "            g_cfire_c11_test_jmp = NULL; cfire_rt_test_end();\n";
                    out << "            if (!_tr.is_ok) {\n";
                    out << "                cfire_owned_str _trm = cfire_error_format_trace(&_tr.data.err);\n";
                    out << std::format("                if (!_tjson) printf(\"--- FAIL: %s (%.*s)\\n\", {}, (int)_trm.len, _trm.ptr ? _trm.ptr : \"\");\n", tn_esc);
                    out << std::format("                _trecs[_trec_n].name = {}; _trecs[_trec_n].passed = 0; _trecs[_trec_n].file = {}; _trecs[_trec_n].line = {}; snprintf(_trecs[_trec_n].error, sizeof(_trecs[_trec_n].error), \"%.*s\", (int)_trm.len, _trm.ptr ? _trm.ptr : \"\"); ++_trec_n;\n",
                        tn_esc, tf_esc, tline);
                    out << "                cfire_owned_str_free(&_trm); cfire_error_free(&_tr.data.err); ++_failed;\n";
                    out << "            } else {\n";
                    emit_fd_post_check();
                    out << "            }\n";
                } else {
                    out << std::format("            {}();\n", it->second);
                    out << "            g_cfire_c11_test_jmp = NULL; cfire_rt_test_end();\n";
                    emit_fd_post_check();
                }
                out << "        }\n    }\n";
            }
            out << "    if (_tjson) {\n";
            out << "        printf(\"{\\\"success\\\": %s, \\\"passed\\\": %d, \\\"failed\\\": %d, \\\"tests\\\": [\", _failed == 0 ? \"true\" : \"false\", _passed, _failed);\n";
            out << "        for (int _ri = 0; _ri < _trec_n; ++_ri) {\n";
            out << "            if (_ri > 0) fputs(\", \", stdout);\n";
            out << "            fputs(\"{\\\"name\\\": \\\"\", stdout); cfire_c11_print_json_escaped(_trecs[_ri].name);\n";
            out << "            printf(\"\\\", \\\"status\\\": \\\"%s\\\", \\\"duration_ms\\\": 0.00, \\\"file\\\": \\\"\", _trecs[_ri].passed ? \"pass\" : \"fail\");\n";
            out << "            cfire_c11_print_json_escaped(_trecs[_ri].file);\n";
            out << "            printf(\"\\\", \\\"line\\\": %d, \\\"error\\\": \\\"\", _trecs[_ri].line);\n";
            out << "            cfire_c11_print_json_escaped(_trecs[_ri].error);\n";
            out << "            fputs(\"\\\"}\", stdout);\n";
            out << "        }\n";
            out << "        puts(\"], \\\"benchmarks\\\": []}\");\n";
            out << "    } else if (_failed == 0) { printf(\"PASS (%d cfire tests succeeded)\\n\", _passed); }\n";
            out << "    else { printf(\"FAIL (%d of %d cfire tests failed)\\n\", _failed, _passed + _failed); }\n";
            emit_global_drops("    ");
            out << "    return _failed != 0 ? 1 : 0;\n";
        } else {
            const ir::MirFn* main_fn = nullptr;
            for (const auto& fn : mir_.functions) {
                if (fn.is_main && !fn.is_generic_template) { main_fn = &fn; break; }
            }
            if (main_fn) {
                if (main_fn->is_fallible) {
                    std::string rc = c_type_name(main_fn->return_type);
                    out << std::format("    {} _mres = cfire_user_main();\n", rc);
                    out << "    if (!_mres.is_ok) {\n";
                    out << "        cfire_c11_report_error(&_mres.data.err);\n";
                    emit_global_drops("        ");
                    out << "        return 1;\n";
                    out << "    }\n";
                } else {
                    out << "    cfire_user_main();\n";
                }
            }
            emit_global_drops("    ");
            out << "    return 0;\n";
        }
        out << "}\n";
    }
