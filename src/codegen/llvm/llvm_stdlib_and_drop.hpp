    // -----------------------------------------------------------------------
    // Formatting Helpers
    // -----------------------------------------------------------------------

    auto format_args_to_str_ptr(const std::vector<ir::MirOperand>& args, const ir::IrSpan& span) -> std::string {
        std::string buf = fresh_reg("pfb");
        fn_body_ << std::format("  {} = alloca %cfire.fmt_buf\n  call void @cfire_ll_fmt_buf_init(ptr {})\n", buf, buf);
        if (args.size() == 1) {
            emit_fmt_append_val_to_ptr(buf, args[0], {}, span);
        } else if (args.size() >= 2) {
            // If first arg is a literal format pattern containing `{...}`, substitute in order
            if (const auto* pat = std::get_if<ir::MirConstStr>(&args[0]); pat && pat->value.contains('{')) {
                auto parse_spec = [](std::string_view sp) -> ir::MirFmtSpec {
                    ir::MirFmtSpec s{};
                    std::size_t i = 0;
                    if (i + 1 < sp.size() && (sp[i + 1] == '<' || sp[i + 1] == '>' || sp[i + 1] == '^')) {
                        s.fill = sp[i];
                        s.align = sp[i + 1];
                        i += 2;
                    } else if (i < sp.size() && (sp[i] == '<' || sp[i] == '>' || sp[i] == '^')) {
                        s.align = sp[i++];
                    }
                    if (i < sp.size() && (sp[i] == '+' || sp[i] == '-' || sp[i] == ' ')) s.sign = sp[i++];
                    if (i < sp.size() && sp[i] == '#') { s.alt = true; ++i; }
                    if (i < sp.size() && sp[i] == '0') { s.zero = true; ++i; }
                    if (i < sp.size() && std::isdigit(static_cast<unsigned char>(sp[i]))) {
                        int w = 0;
                        while (i < sp.size() && std::isdigit(static_cast<unsigned char>(sp[i]))) w = w * 10 + (sp[i++] - '0');
                        s.width = w;
                    }
                    if (i < sp.size() && sp[i] == '.') {
                        ++i;
                        int p = 0;
                        while (i < sp.size() && std::isdigit(static_cast<unsigned char>(sp[i]))) p = p * 10 + (sp[i++] - '0');
                        s.prec = p;
                    }
                    if (i < sp.size()) s.type = sp[i];
                    return s;
                };
                std::string_view pv = pat->value;
                std::size_t pos = 0;
                std::size_t ai = 1;
                while (pos < pv.size()) {
                    auto lb = pv.find('{', pos);
                    if (lb == std::string_view::npos) {
                        std::string_view lit = pv.substr(pos);
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n",
                                                buf, intern_str(lit), size_ty_, lit.size());
                        break;
                    }
                    if (lb + 1 < pv.size() && pv[lb + 1] == '{') {
                        std::string_view lit = pv.substr(pos, lb - pos + 1);
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n",
                                                buf, intern_str(lit), size_ty_, lit.size());
                        pos = lb + 2;
                        continue;
                    }
                    auto rb = pv.find('}', lb + 1);
                    if (rb == std::string_view::npos) {
                        std::string_view lit = pv.substr(pos);
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n",
                                                buf, intern_str(lit), size_ty_, lit.size());
                        break;
                    }
                    if (lb > pos) {
                        std::string_view lit = pv.substr(pos, lb - pos);
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} {})\n",
                                                buf, intern_str(lit), size_ty_, lit.size());
                    }
                    ir::MirFmtSpec spec{};
                    std::string_view inner = pv.substr(lb + 1, rb - lb - 1);
                    if (auto colon = inner.find(':'); colon != std::string_view::npos) {
                        spec = parse_spec(inner.substr(colon + 1));
                    }
                    if (ai < args.size()) {
                        emit_fmt_append_val_to_ptr(buf, args[ai++], spec, span);
                    }
                    pos = rb + 1;
                }
            } else {
                for (std::size_t i = 0; i < args.size(); ++i) {
                    if (i > 0) {
                        fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr {}, ptr {}, {} 1)\n",
                                                buf, intern_str(" "), size_ty_);
                    }
                    emit_fmt_append_val_to_ptr(buf, args[i], {}, span);
                }
            }
        }
        std::string out = fresh_reg("pfs");
        fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_fmt_buf_finish(ptr {}, ptr {})\n", out, buf, out);
        return out;
    }

    void emit_fmt_append_val(ir::LocalId buf, const ir::MirOperand& op, const ir::MirFmtSpec& spec, const ir::IrSpan& span) {
        emit_fmt_append_val_to_ptr(cur_locals_.at(buf).alloca_name, op, spec, span);
    }

    void emit_fmt_append_val_to_ptr(const std::string& buf_ptr, const ir::MirOperand& op, const ir::MirFmtSpec& spec, const ir::IrSpan& span) {
        frontend::TypeId t = resolve_type(operand_type(op));
        std::string v = emit_operand(op, t, span);
        std::string ll = llvm_type(t);
        emit_fmt_append_typed_val(buf_ptr, v, ll, t, spec, span);
    }

    void emit_fmt_append_typed_val(
        const std::string& buf_ptr,
        const std::string& val,
        const std::string& ll,
        frontend::TypeId t,
        const ir::MirFmtSpec& spec,
        const ir::IrSpan& span
    ) {
        t = resolve_type(t);
        std::string dbg = dbg_suffix(span);
        std::string spec_args = std::format("i8 {}, i8 {}, i8 {}, i8 {}, i8 {}, i8 {}, i32 {}, i32 {}",
            static_cast<unsigned>(static_cast<unsigned char>(spec.fill)),
            static_cast<unsigned>(static_cast<unsigned char>(spec.align)),
            static_cast<unsigned>(static_cast<unsigned char>(spec.sign)),
            static_cast<unsigned>(static_cast<unsigned char>(spec.type)),
            spec.alt ? 1u : 0u,
            spec.zero ? 1u : 0u,
            spec.width,
            spec.prec);
        const auto k = tt_.get(t).kind;
        if (is_str_owned_type(t)) {
            std::string p = fresh_reg("fsp");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str {}, ptr {}\n", p, val, p);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_str(ptr {}, ptr {}, {}){}\n", buf_ptr, p, spec_args, dbg);
            return;
        }
        if (is_str_view_type(t)) {
            std::string p = fresh_reg("fvp");
            fn_body_ << std::format("  {} = alloca %cfire.str_view\n  store %cfire.str_view {}, ptr {}\n", p, val, p);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_view(ptr {}, ptr {}, {}){}\n", buf_ptr, p, spec_args, dbg);
            return;
        }
        if (k == frontend::TypeKind::Bool) {
            std::string b8 = fresh_reg("fb8");
            fn_body_ << std::format("  {} = zext i1 {} to i8\n", b8, val);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bool(ptr {}, i8 {}, {}){}\n", buf_ptr, b8, spec_args, dbg);
            return;
        }
        if (k == frontend::TypeKind::Char) {
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_char(ptr {}, i32 {}, {}){}\n", buf_ptr, val, spec_args, dbg);
            return;
        }
        if (is_signed_int_kind(k)) {
            std::string v64 = coerce_to_i64(val, t);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_i64(ptr {}, i64 {}, {}){}\n", buf_ptr, v64, spec_args, dbg);
            return;
        }
        if (is_unsigned_int_kind(k)) {
            std::string v64 = coerce_to_i64(val, t);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_u64(ptr {}, i64 {}, {}){}\n", buf_ptr, v64, spec_args, dbg);
            return;
        }
        if (is_float_kind(k)) {
            if (k == frontend::TypeKind::Float32) {
                fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_f32(ptr {}, float {}, {}){}\n", buf_ptr, val, spec_args, dbg);
            } else {
                fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_f64(ptr {}, double {}, {}){}\n", buf_ptr, val, spec_args, dbg);
            }
            return;
        }
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_stringify_dynamic", "declare void @cfire_ll_json_stringify_dynamic(ptr, i32, ptr)");
            std::string js = fresh_reg("fjso");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n", js, js);
            fn_body_ << std::format("  call void @cfire_ll_json_stringify_dynamic(ptr {}, i32 0, ptr {}){}\n", val, js, dbg);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_str(ptr {}, ptr {}, {}){}\n", buf_ptr, js, spec_args, dbg);
            fn_body_ << std::format("  call void @cfire_ll_str_free(ptr {})\n", js);
            return;
        }
        if (is_error_type(t)) {
            std::string ep = fresh_reg("fep");
            std::string mp = fresh_reg("fmp");
            fn_body_ << std::format("  {} = alloca %cfire.error\n  store %cfire.error {}, ptr {}\n  {} = alloca %cfire.str\n", ep, val, ep, mp);
            fn_body_ << std::format("  call void @cfire_ll_error_message(ptr {}, ptr {})\n", ep, mp);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_str(ptr {}, ptr {}, {}){}\n", buf_ptr, mp, spec_args, dbg);
            return;
        }
        // Composite helper (structs, enums, tuples, slices, optionals, fallibles)
        std::string hname = ensure_fmt_helper(t);
        std::string tmp = fresh_reg("fcp");
        fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", tmp, ll, ll, val, tmp);
        fn_body_ << std::format("  call void {}(ptr {}, ptr {}){}\n", hname, buf_ptr, tmp, dbg);
    }

    [[nodiscard]] auto find_to_string_fn(frontend::TypeId tid) const -> const ir::MirFn* {
        if (!tid.is_valid() || tid.is_unknown()) return nullptr;
        auto unwrap = [&](frontend::TypeId x) -> frontend::TypeId {
            while (x.is_valid() && !x.is_unknown()) {
                const auto k = tt_.get(x).kind;
                if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                    k == frontend::TypeKind::Borrow || k == frontend::TypeKind::MutBorrow) {
                    x = tt_.get(x).elem_type;
                    continue;
                }
                break;
            }
            return x;
        };
        frontend::TypeId ut = unwrap(tid);
        const ir::MirStructMeta* target_sm = find_struct_meta(ut);
        const ir::MirEnumMeta* target_em = find_enum_meta(ut);
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.debug_name != "to_string" || !fn.receiver_local || !fn.param_locals.empty()) continue;
            if (*fn.receiver_local >= fn.locals.size()) continue;
            frontend::TypeId rt = unwrap(fn.locals[*fn.receiver_local].type);
            if (rt == ut) return &fn;
            if (target_sm && find_struct_meta(rt) == target_sm) return &fn;
            if (target_em && find_enum_meta(rt) == target_em) return &fn;
        }
        return nullptr;
    }

    auto ensure_fmt_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (auto it = fmt_helper_cache_.find(t.index); it != fmt_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_fmt_t{}", type_stable_tag(t));
        fmt_helper_cache_[t.index] = h;
        pending_fmt_types_.emplace_back(t, h);
        return h;
    }

    void emit_composite_fmt_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_fn = cur_fn_;
        auto saved_body = fn_body_.str();
        auto saved_allocas = fn_allocas_.str();
        auto saved_reg = next_reg_;
        auto saved_lbl = next_lbl_;
        auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        fn_allocas_.str(""); fn_allocas_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        auto append_lit = [&](std::string_view lit) {
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr %buf, ptr {}, {} {})\n",
                                    intern_str(lit), size_ty_, lit.size());
        };
        const auto& td = tt_.get(t);
        if (is_col_deque_type(t)) {
            frontend::TypeId el_t = col_arg0(t);
            std::string el_ll = llvm_type(el_t);
            extern_c_decls_.try_emplace("cfire_col_deque_length", "declare i64 @cfire_col_deque_length(ptr)");
            extern_c_decls_.try_emplace("cfire_col_deque_at_ptr", std::format("declare ptr @cfire_col_deque_at_ptr(ptr, {})", size_ty_));
            append_lit("[");
            std::string dq = fresh_reg("fdq"), l64 = fresh_reg("fdql"), ia = fresh_reg("fdqi");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  {} = call i64 @cfire_col_deque_length(ptr {})\n  {} = alloca i64\n  store i64 0, ptr {}\n  br label %dq.h\ndq.h:\n",
                                    dq, l64, dq, ia, ia);
            std::string ci = fresh_reg("di"), cond = fresh_reg("dc"), gt0 = fresh_reg("dg");
            fn_body_ << std::format("  {} = load i64, ptr {}\n  {} = icmp slt i64 {}, {}\n  br i1 {}, label %dq.b, label %dq.d\ndq.b:\n  {} = icmp sgt i64 {}, 0\n  br i1 {}, label %dq.sep, label %dq.el\ndq.sep:\n",
                                    ci, ia, cond, ci, l64, cond, gt0, ci, gt0);
            append_lit(", ");
            fn_body_ << "  br label %dq.el\ndq.el:\n";
            std::string cis = (ptr_bits_ == 32) ? fresh_reg("di32") : ci;
            if (ptr_bits_ == 32) fn_body_ << std::format("  {} = trunc i64 {} to i32\n", cis, ci);
            std::string ep = fresh_reg("dep"), ev = fresh_reg("dev"), nx = fresh_reg("dnx");
            fn_body_ << std::format("  {} = call ptr @cfire_col_deque_at_ptr(ptr {}, {} {})\n  {} = load {}, ptr {}\n", ep, dq, size_ty_, cis, ev, el_ll, ep);
            emit_fmt_append_typed_val("%buf", ev, el_ll, el_t, {}, {});
            fn_body_ << std::format("  {} = add i64 {}, 1\n  store i64 {}, ptr {}\n  br label %dq.h\ndq.d:\n", nx, ci, nx, ia);
            append_lit("]");
        } else if (is_col_set_type(t) || is_col_sorted_set_type(t)) {
            const bool is_s = is_col_sorted_set_type(t);
            frontend::TypeId el_t = col_arg0(t);
            std::string el_ll = llvm_type(el_t);
            std::string it_fn = is_s ? "cfire_col_sorted_set_iter_new" : "cfire_col_set_iter_new";
            extern_c_decls_.try_emplace(it_fn, std::format("declare ptr @{}(ptr)", it_fn));
            extern_c_decls_.try_emplace("cfire_col_iter_next_elem", "declare zeroext i1 @cfire_col_iter_next_elem(ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_col_iter_free", "declare void @cfire_col_iter_free(ptr)");
            append_lit("{");
            std::string sv = fresh_reg("fsv"), it = fresh_reg("fit"), epa = fresh_reg("fep"), fa = fresh_reg("ffst");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  {} = call ptr @{}(ptr {})\n  {} = alloca ptr\n  {} = alloca i1\n  store i1 true, ptr {}\n  br label %st.h\nst.h:\n",
                                    sv, it, it_fn, sv, epa, fa, fa);
            std::string ok = fresh_reg("sok"), fst = fresh_reg("fst");
            fn_body_ << std::format("  {} = call zeroext i1 @cfire_col_iter_next_elem(ptr {}, ptr {})\n  br i1 {}, label %st.b, label %st.d\nst.b:\n  {} = load i1, ptr {}\n  br i1 {}, label %st.el, label %st.sep\nst.sep:\n",
                                    ok, it, epa, ok, fst, fa, fst);
            append_lit(", ");
            fn_body_ << "  br label %st.el\nst.el:\n  store i1 false, ptr " << fa << "\n";
            std::string ep = fresh_reg("ep"), ev = fresh_reg("ev");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n", ep, epa, ev, el_ll, ep);
            emit_fmt_append_typed_val("%buf", ev, el_ll, el_t, {}, {});
            fn_body_ << std::format("  br label %st.h\nst.d:\n  call void @cfire_col_iter_free(ptr {})\n", it);
            append_lit("}");
        } else if (is_col_map_type(t) || is_col_sorted_map_type(t)) {
            const bool is_s = is_col_sorted_map_type(t);
            frontend::TypeId kt = col_arg0(t), vt = col_arg1(t);
            std::string k_ll = llvm_type(kt), v_ll = llvm_type(vt);
            std::string it_fn = is_s ? "cfire_col_sorted_map_iter_new" : "cfire_col_map_iter_new";
            extern_c_decls_.try_emplace(it_fn, std::format("declare ptr @{}(ptr)", it_fn));
            extern_c_decls_.try_emplace("cfire_col_iter_next_kv", "declare zeroext i1 @cfire_col_iter_next_kv(ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_col_iter_free", "declare void @cfire_col_iter_free(ptr)");
            append_lit("{");
            std::string mv = fresh_reg("fmv"), it = fresh_reg("fit"), kpa = fresh_reg("fkp"), vpa = fresh_reg("fvp"), fa = fresh_reg("ffst");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  {} = call ptr @{}(ptr {})\n  {} = alloca ptr\n  {} = alloca ptr\n  {} = alloca i1\n  store i1 true, ptr {}\n  br label %mp.h\nmp.h:\n",
                                    mv, it, it_fn, mv, kpa, vpa, fa, fa);
            std::string ok = fresh_reg("mok"), fst = fresh_reg("fst");
            fn_body_ << std::format("  {} = call zeroext i1 @cfire_col_iter_next_kv(ptr {}, ptr {}, ptr {})\n  br i1 {}, label %mp.b, label %mp.d\nmp.b:\n  {} = load i1, ptr {}\n  br i1 {}, label %mp.el, label %mp.sep\nmp.sep:\n",
                                    ok, it, kpa, vpa, ok, fst, fa, fst);
            append_lit(", ");
            fn_body_ << "  br label %mp.el\nmp.el:\n  store i1 false, ptr " << fa << "\n";
            std::string kp = fresh_reg("kp"), vp = fresh_reg("vp"), kv = fresh_reg("kv"), vv = fresh_reg("vv");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n",
                                    kp, kpa, vp, vpa, kv, k_ll, kp, vv, v_ll, vp);
            emit_fmt_append_typed_val("%buf", kv, k_ll, kt, {}, {});
            append_lit(": ");
            emit_fmt_append_typed_val("%buf", vv, v_ll, vt, {}, {});
            fn_body_ << std::format("  br label %mp.h\nmp.d:\n  call void @cfire_col_iter_free(ptr {})\n", it);
            append_lit("}");
        } else if (is_json_value_type(t)) {
            std::string jv = fresh_reg("fjv");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n", jv);
            emit_fmt_append_typed_val("%buf", jv, "ptr", t, {}, {});
        } else if (const auto* em = find_enum_meta(t)) {
            if (!em->is_tagged_union) {
                std::string dv = fresh_reg("ed");
                fn_body_ << std::format("  {} = load i32, ptr %val\n  switch i32 {}, label %e.def [\n", dv, dv);
                for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                    fn_body_ << std::format("    i32 {}, label %e.v{}\n", em->variants[i].discriminant, i);
                }
                fn_body_ << "  ]\n";
                for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                    fn_body_ << std::format("e.v{}:\n", i);
                    append_lit(em->variants[i].name);
                    fn_body_ << "  br label %e.end\n";
                }
                fn_body_ << "e.def:\n";
                append_lit("?");
                fn_body_ << "  br label %e.end\ne.end:\n";
            } else {
                std::string tp = fresh_reg("etp");
                std::string dv = fresh_reg("ed");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i32, ptr {}\n", tp, ll, dv, tp);
                fn_body_ << std::format("  switch i32 {}, label %e.def [\n", dv);
                for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                    fn_body_ << std::format("    i32 {}, label %e.v{}\n", em->variants[i].discriminant, i);
                }
                fn_body_ << "  ]\n";
                for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                    fn_body_ << std::format("e.v{}:\n", i);
                    append_lit(em->variants[i].name);
                    auto pts = concrete_variant_payloads(*em, t, i);
                    if (!pts.empty()) {
                        append_lit("(");
                        std::string pay_ptr = fresh_reg("epay");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n", pay_ptr, ll);
                        std::string pay_ll = variant_payload_ll_type(*em, t, i);
                        for (std::size_t pi = 0; pi < pts.size(); ++pi) {
                            if (pi > 0) append_lit(", ");
                            std::string fll = llvm_type(pts[pi]);
                            std::string fp = fresh_reg("epf");
                            std::string fv = fresh_reg("efv");
                            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = load {}, ptr {}\n",
                                                    fp, pay_ll, pay_ptr, pi, fv, fll, fp);
                            emit_fmt_append_typed_val("%buf", fv, fll, pts[pi], {}, {});
                        }
                        append_lit(")");
                    }
                    fn_body_ << "  br label %e.end\n";
                }
                fn_body_ << "e.def:\n";
                append_lit("?");
                fn_body_ << "  br label %e.end\ne.end:\n";
            }
        } else if (td.kind == frontend::TypeKind::Tuple) {
            append_lit("(");
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (i > 0) append_lit(", ");
                frontend::TypeId pt = resolve_type(td.param_types[i]);
                std::string pll = llvm_type(pt);
                std::string fp = fresh_reg("tp");
                std::string fv = fresh_reg("tv");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n  {} = load {}, ptr {}\n",
                                        fp, ll, i, fv, pll, fp);
                emit_fmt_append_typed_val("%buf", fv, pll, pt, {}, {});
            }
            append_lit(")");
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = elem_type_of_seq(t);
            std::string el_ll = llvm_type(el_t);
            append_lit("[");
            std::string p0 = fresh_reg("vp");
            std::string p1 = fresh_reg("vl");
            std::string base = fresh_reg("vb");
            std::string len = fresh_reg("vln");
            std::string idx_a = fresh_reg("vi");
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 0\n  {} = load ptr, ptr {}\n", p0, base, p0);
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 1\n  {} = load {}, ptr {}\n", p1, len, size_ty_, p1);
            fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  br label %sl.hdr\n", idx_a, size_ty_, size_ty_, idx_a);
            fn_body_ << "sl.hdr:\n";
            std::string ci = fresh_reg("ci");
            std::string cond = fresh_reg("cc");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %sl.body, label %sl.end\n",
                                    ci, size_ty_, idx_a, cond, size_ty_, ci, len, cond);
            fn_body_ << "sl.body:\n";
            std::string gt0 = fresh_reg("gt0");
            fn_body_ << std::format("  {} = icmp ugt {} {}, 0\n  br i1 {}, label %sl.sep, label %sl.el\nsl.sep:\n", gt0, size_ty_, ci, gt0);
            append_lit(", ");
            fn_body_ << "  br label %sl.el\nsl.el:\n";
            std::string ep = fresh_reg("ep");
            std::string ev = fresh_reg("ev");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = load {}, ptr {}\n",
                                    ep, el_ll, base, size_ty_, ci, ev, el_ll, ep);
            if (is_any_str_type(el_t)) {
                std::string sp = fresh_reg("qsp"), sl = fresh_reg("qsl");
                fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n",
                                        sp, el_ll, ev, sl, el_ll, ev);
                fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_quoted_str(ptr %buf, ptr {}, {} {})\n",
                                        sp, size_ty_, sl);
            } else if (el_t == frontend::TypeId::Char()) {
                append_lit("\"");
                emit_fmt_append_typed_val("%buf", ev, el_ll, el_t, {}, {});
                append_lit("\"");
            } else {
                emit_fmt_append_typed_val("%buf", ev, el_ll, el_t, {}, {});
            }
            std::string nx = fresh_reg("nx");
            fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %sl.hdr\nsl.end:\n",
                                    nx, size_ty_, ci, size_ty_, nx, idx_a);
            append_lit("]");
        } else if (td.kind == frontend::TypeKind::Optional) {
            std::string p0 = fresh_reg("o0");
            std::string has = fresh_reg("oh");
            std::string c = fresh_reg("oc");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %o.some, label %o.none\no.some:\n",
                                    p0, ll, has, p0, c, has, c);
            std::string p1 = fresh_reg("o1");
            std::string iv = fresh_reg("ov");
            frontend::TypeId et = resolve_type(td.elem_type);
            std::string ell = llvm_type(et);
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n  {} = load {}, ptr {}\n", p1, ll, iv, ell, p1);
            emit_fmt_append_typed_val("%buf", iv, ell, et, {}, {});
            fn_body_ << "  br label %o.end\no.none:\n";
            append_lit("none");
            fn_body_ << "  br label %o.end\no.end:\n";
        } else if (const auto* tfn = find_to_string_fn(t)) {
            const auto& rloc = tfn->locals[*tfn->receiver_local];
            std::string rarg = rloc.is_mut ? "%val" : [&]() {
                std::string rv = fresh_reg("tsr");
                fn_body_ << std::format("  {} = load {}, ptr %val\n", rv, ll);
                return rv;
            }();
            std::string rty_str = rloc.is_mut ? "ptr" : ll;
            std::string ts = fresh_reg("ts");
            std::string tsp = fresh_reg("tsp");
            const std::string def_spec = "i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1";
            fn_body_ << std::format("  {} = call %cfire.str {}({} {})\n", ts, fn_ir_name(tfn->sym), rty_str, rarg);
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str {}, ptr {}\n", tsp, ts, tsp);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_str(ptr %buf, ptr {}, {})\n", tsp, def_spec);
            fn_body_ << std::format("  call void @cfire_ll_str_free(ptr {})\n", tsp);
        } else if (const auto* sm = find_struct_meta(t)) {
            append_lit(frontend::CheckedFile::strip_pkg_mangle(sm->name));
            append_lit("{");
            const auto& fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                if (i > 0) append_lit(", ");
                append_lit(fs[i].first);
                append_lit(": ");
                std::string fll = llvm_type(fs[i].second);
                std::string fp = fresh_reg("sfp");
                std::string fv = fresh_reg("sfv");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n  {} = load {}, ptr {}\n",
                                        fp, ll, i, fv, fll, fp);
                emit_fmt_append_typed_val("%buf", fv, fll, fs[i].second, {}, {});
            }
            append_lit("}");
        } else {
            append_lit("<value>");
        }

        body_ss_ << std::format("define internal void {}(ptr %buf, ptr %val) {{\nentry:\n", hname);
        body_ss_ << fn_body_.str();
        body_ss_ << "  ret void\n}\n\n";

        cur_fn_ = saved_fn;
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        fn_allocas_.str(saved_allocas); fn_allocas_.clear(); fn_allocas_.seekp(0, std::ios::end);
        next_reg_ = saved_reg;
        next_lbl_ = saved_lbl;
        current_sp_id_ = saved_sp;
    }

    // -----------------------------------------------------------------------
    // Wave 8B-2d: `core:collections` & `core:json` Lowering Helpers
    // -----------------------------------------------------------------------

    void emit_hash_val_into(const std::string& hp, const std::string& ptr, frontend::TypeId t) {
        t = resolve_type(t);
        if (!t.is_valid()) return;
        const auto& td = tt_.get(t);
        auto combine_h = [&](const std::string& k) {
            extern_c_decls_.try_emplace("cfire_ll_hash_combine", "declare i64 @cfire_ll_hash_combine(i64, i64)");
            std::string old_h = fresh_reg("ho"), nh = fresh_reg("hn");
            fn_body_ << std::format("  {} = load i64, ptr {}\n  {} = call i64 @cfire_ll_hash_combine(i64 {}, i64 {})\n  store i64 {}, ptr {}\n",
                                    old_h, hp, nh, old_h, k, nh, hp);
        };
        if (is_any_str_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_hash_bytes", std::format("declare i64 @cfire_ll_hash_bytes(ptr, {})", size_ty_));
            std::string ll = llvm_type(t);
            std::string sv = fresh_reg("hsv"), sp = fresh_reg("hsp"), sl = fresh_reg("hsl"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n  {} = call i64 @cfire_ll_hash_bytes(ptr {}, {} {})\n",
                                    sv, ll, ptr, sp, ll, sv, sl, ll, sv, k, sp, size_ty_, sl);
            combine_h(k);
            return;
        }
        if (td.kind == frontend::TypeKind::Float64) {
            extern_c_decls_.try_emplace("cfire_ll_hash_f64", "declare i64 @cfire_ll_hash_f64(double)");
            std::string v = fresh_reg("hf"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load double, ptr {}\n  {} = call i64 @cfire_ll_hash_f64(double {})\n", v, ptr, k, v);
            combine_h(k);
            return;
        }
        if (td.kind == frontend::TypeKind::Float32) {
            extern_c_decls_.try_emplace("cfire_ll_hash_f32", "declare i64 @cfire_ll_hash_f32(float)");
            std::string v = fresh_reg("hf"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load float, ptr {}\n  {} = call i64 @cfire_ll_hash_f32(float {})\n", v, ptr, k, v);
            combine_h(k);
            return;
        }
        if (td.kind == frontend::TypeKind::Bool) {
            extern_c_decls_.try_emplace("cfire_ll_hash_u64", "declare i64 @cfire_ll_hash_u64(i64)");
            std::string v = fresh_reg("hb"), u = fresh_reg("hbu"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load i1, ptr {}\n  {} = zext i1 {} to i64\n  {} = call i64 @cfire_ll_hash_u64(i64 {})\n", v, ptr, u, v, k, u);
            combine_h(k);
            return;
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            std::string ll = llvm_type(t);
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string fp = fresh_reg("hfp");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, ll, ptr, i);
                emit_hash_val_into(hp, fp, td.param_types[i]);
            }
            return;
        }
        if (find_struct_meta(t)) {
            std::string ll = llvm_type(t);
            auto fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                std::string fp = fresh_reg("hfp");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, ll, ptr, i);
                emit_hash_val_into(hp, fp, fs[i].second);
            }
            return;
        }
        if (const auto* em = find_enum_meta(t); em && !em->is_tagged_union) {
            extern_c_decls_.try_emplace("cfire_ll_hash_u64", "declare i64 @cfire_ll_hash_u64(i64)");
            std::string dv = fresh_reg("hdv"), u = fresh_reg("hdu"), k = fresh_reg("hk");
            fn_body_ << std::format("  {} = load i32, ptr {}\n  {} = sext i32 {} to i64\n  {} = call i64 @cfire_ll_hash_u64(i64 {})\n", dv, ptr, u, dv, k, u);
            combine_h(k);
            return;
        }
        extern_c_decls_.try_emplace("cfire_ll_hash_u64", "declare i64 @cfire_ll_hash_u64(i64)");
        std::string ll = llvm_type(t);
        std::string v = fresh_reg("hi"), u = v;
        if (ll == "ptr") {
            u = fresh_reg("hpu");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = ptrtoint ptr {} to i64\n", v, ptr, u, v);
        } else {
            fn_body_ << std::format("  {} = load {}, ptr {}\n", v, ll, ptr);
            u = coerce_to_i64(v, t);
        }
        std::string k = fresh_reg("hk");
        fn_body_ << std::format("  {} = call i64 @cfire_ll_hash_u64(i64 {})\n", k, u);
        combine_h(k);
    }

    auto emit_eq_val_expr(const std::string& ap, const std::string& bp, frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        const auto& td = tt_.get(t);
        if (is_any_str_type(t)) {
            std::string ll = llvm_type(t);
            std::string av = fresh_reg("ea"), bv = fresh_reg("eb");
            std::string ap0 = fresh_reg("eap"), al0 = fresh_reg("eal"), bp0 = fresh_reg("ebp"), bl0 = fresh_reg("ebl");
            std::string e8 = fresh_reg("ee8"), eq = fresh_reg("eeq");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n", av, ll, ap, bv, ll, bp);
            fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n",
                                    ap0, ll, av, al0, ll, av, bp0, ll, bv, bl0, ll, bv);
            fn_body_ << std::format("  {} = call i8 @cfire_ll_str_eq(ptr {}, {} {}, ptr {}, {} {})\n  {} = icmp ne i8 {}, 0\n",
                                    e8, ap0, size_ty_, al0, bp0, size_ty_, bl0, eq, e8);
            return eq;
        }
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_eq", "declare i8 @cfire_ll_json_eq(ptr, ptr)");
            std::string av = fresh_reg("ea"), bv = fresh_reg("eb"), e8 = fresh_reg("ee8"), eq = fresh_reg("eeq");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = load ptr, ptr {}\n  {} = call i8 @cfire_ll_json_eq(ptr {}, ptr {})\n  {} = icmp ne i8 {}, 0\n",
                                    av, ap, bv, bp, e8, av, bv, eq, e8);
            return eq;
        }
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = resolve_type(elem_type_of_seq(t));
            std::string el_ll = llvm_type(el_t);
            std::string av = fresh_reg("ea"), bv = fresh_reg("eb");
            std::string ap0 = fresh_reg("eap"), al0 = fresh_reg("eal"), bp0 = fresh_reg("ebp"), bl0 = fresh_reg("ebl");
            std::string res_a = fresh_reg("sres"), ia = fresh_reg("sidx"), leq = fresh_reg("sleq");
            std::string l_hdr = fresh_lbl("seq.h"), l_bdy = fresh_lbl("seq.b"), l_nx = fresh_lbl("seq.n"), l_ok = fresh_lbl("seq.ok"), l_dn = fresh_lbl("seq.d");
            fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  {} = load %cfire.vec, ptr {}\n", av, ap, bv, bp);
            fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n", ap0, av, al0, av);
            fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n", bp0, bv, bl0, bv);
            fn_body_ << std::format("  {} = alloca i1\n  store i1 false, ptr {}\n  {} = alloca {}\n  store {} 0, ptr {}\n",
                                    res_a, res_a, ia, size_ty_, size_ty_, ia);
            fn_body_ << std::format("  {} = icmp eq {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                    leq, size_ty_, al0, bl0, leq, l_hdr, l_dn, l_hdr);
            std::string ci = fresh_reg("sci"), lt = fresh_reg("slt");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                    ci, size_ty_, ia, lt, size_ty_, ci, al0, lt, l_bdy, l_ok, l_bdy);
            std::string epa = fresh_reg("sepa"), epb = fresh_reg("sepb");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = getelementptr inbounds {}, ptr {}, {} {}\n",
                                    epa, el_ll, ap0, size_ty_, ci, epb, el_ll, bp0, size_ty_, ci);
            std::string eeq = emit_eq_val_expr(epa, epb, el_t);
            fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", eeq, l_nx, l_dn, l_nx);
            std::string ni = fresh_reg("sni");
            fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %{}\n{}:\n  store i1 true, ptr {}\n  br label %{}\n{}:\n",
                                    ni, size_ty_, ci, size_ty_, ni, ia, l_hdr, l_ok, res_a, l_dn, l_dn);
            std::string rv = fresh_reg("seqv");
            fn_body_ << std::format("  {} = load i1, ptr {}\n", rv, res_a);
            return rv;
        }
        if (td.kind == frontend::TypeKind::Array) {
            std::string ll = llvm_type(t);
            frontend::TypeId el_t = resolve_type(td.elem_type);
            std::string acc = "true";
            for (std::size_t i = 0; i < td.array_len; ++i) {
                std::string af = fresh_reg("eaf"), bf = fresh_reg("ebf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
                                        af, ll, ap, i, bf, ll, bp, i);
                std::string fe = emit_eq_val_expr(af, bf, el_t);
                std::string nx = fresh_reg("eand");
                fn_body_ << std::format("  {} = and i1 {}, {}\n", nx, acc, fe);
                acc = nx;
            }
            return acc;
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            std::string ll = llvm_type(t);
            std::string acc = "true";
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string af = fresh_reg("eaf"), bf = fresh_reg("ebf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
                                        af, ll, ap, i, bf, ll, bp, i);
                std::string fe = emit_eq_val_expr(af, bf, td.param_types[i]);
                std::string nx = fresh_reg("eand");
                fn_body_ << std::format("  {} = and i1 {}, {}\n", nx, acc, fe);
                acc = nx;
            }
            return acc;
        }
        if (find_struct_meta(t)) {
            std::string ll = llvm_type(t);
            auto fs = concrete_struct_fields(t);
            std::string acc = "true";
            for (std::size_t i = 0; i < fs.size(); ++i) {
                std::string af = fresh_reg("eaf"), bf = fresh_reg("ebf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
                                        af, ll, ap, i, bf, ll, bp, i);
                std::string fe = emit_eq_val_expr(af, bf, fs[i].second);
                std::string nx = fresh_reg("eand");
                fn_body_ << std::format("  {} = and i1 {}, {}\n", nx, acc, fe);
                acc = nx;
            }
            return acc;
        }
        std::string ll = llvm_type(t);
        std::string av = fresh_reg("ea"), bv = fresh_reg("eb"), eq = fresh_reg("eeq");
        fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n", av, ll, ap, bv, ll, bp);
        if (is_float_kind(td.kind)) {
            fn_body_ << std::format("  {} = fcmp oeq {} {}, {}\n", eq, ll, av, bv);
        } else {
            fn_body_ << std::format("  {} = icmp eq {} {}, {}\n", eq, ll, av, bv);
        }
        return eq;
    }

    auto emit_less_val_expr(const std::string& ap, const std::string& bp, frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        const auto& td = tt_.get(t);
        if (is_any_str_type(t)) {
            std::string ll = llvm_type(t);
            std::string av = fresh_reg("la"), bv = fresh_reg("lb");
            std::string ap0 = fresh_reg("lap"), al0 = fresh_reg("lal"), bp0 = fresh_reg("lbp"), bl0 = fresh_reg("lbl");
            std::string c = fresh_reg("lc"), lt = fresh_reg("llt");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n", av, ll, ap, bv, ll, bp);
            fn_body_ << std::format("  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n  {} = extractvalue {} {}, 0\n  {} = extractvalue {} {}, 1\n",
                                    ap0, ll, av, al0, ll, av, bp0, ll, bv, bl0, ll, bv);
            fn_body_ << std::format("  {} = call i32 @cfire_ll_str_cmp(ptr {}, {} {}, ptr {}, {} {})\n  {} = icmp slt i32 {}, 0\n",
                                    c, ap0, size_ty_, al0, bp0, size_ty_, bl0, lt, c);
            return lt;
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            std::string ll = llvm_type(t);
            std::string ra = fresh_reg("lra"), l_d = fresh_lbl("ltup.d");
            fn_body_ << std::format("  {} = alloca i1\n  store i1 false, ptr {}\n", ra, ra);
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string af = fresh_reg("laf"), bf = fresh_reg("lbf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
                                        af, ll, ap, i, bf, ll, bp, i);
                std::string lt1 = emit_less_val_expr(af, bf, td.param_types[i]);
                std::string l_yes = fresh_lbl("lt.y"), l_chk = fresh_lbl("lt.c"), l_no = fresh_lbl("lt.n");
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n  store i1 true, ptr {}\n  br label %{}\n{}:\n",
                                        lt1, l_yes, l_chk, l_yes, ra, l_d, l_chk);
                std::string lt2 = emit_less_val_expr(bf, af, td.param_types[i]);
                fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", lt2, l_d, l_no, l_no);
            }
            std::string rv = fresh_reg("lrv");
            fn_body_ << std::format("  br label %{}\n{}:\n  {} = load i1, ptr {}\n", l_d, l_d, rv, ra);
            return rv;
        }
        std::string ll = llvm_type(t);
        std::string av = fresh_reg("la"), bv = fresh_reg("lb"), lt = fresh_reg("llt");
        fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = load {}, ptr {}\n", av, ll, ap, bv, ll, bp);
        if (is_float_kind(td.kind)) {
            fn_body_ << std::format("  {} = fcmp olt {} {}, {}\n", lt, ll, av, bv);
        } else if (is_signed_int_kind(td.kind) || (find_enum_meta(t) && !find_enum_meta(t)->is_tagged_union)) {
            fn_body_ << std::format("  {} = icmp slt {} {}, {}\n", lt, ll, av, bv);
        } else {
            fn_body_ << std::format("  {} = icmp ult {} {}, {}\n", lt, ll, av, bv);
        }
        return lt;
    }

    auto ensure_col_clone_wrap(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!type_needs_drop(t)) return "null";
        std::string h = std::format("@__cf_col_clone_t{}", type_stable_tag(t));
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        // CRITICAL: cfire_col_clone_fn takes (ptr %dst, ptr %src) — reversed from @__cf_clone_tN!
        emit_clone_ptr("%src", "%dst", t);
        body_ss_ << std::format("define internal void {}(ptr %dst, ptr %src) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "  ret void\n}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_drop_wrap(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!type_needs_drop(t)) return "null";
        std::string h = std::format("@__cf_col_drop_t{}", type_stable_tag(t));
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        emit_drop_ptr("%elem", t, {});
        body_ss_ << std::format("define internal void {}(ptr %elem) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "  ret void\n}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_default_wrap(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!is_col_container_type(t)) return "null";
        std::string h = std::format("@__cf_col_def_t{}", type_stable_tag(t));
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        ir::MirRvMakeContainer synth{};
        if (is_col_set_type(t)) synth.kind = ir::IrMakeKind::Set;
        else if (is_col_map_type(t)) synth.kind = ir::IrMakeKind::Map;
        else if (is_col_sorted_set_type(t)) synth.kind = ir::IrMakeKind::SortedSet;
        else if (is_col_sorted_map_type(t)) synth.kind = ir::IrMakeKind::SortedMap;
        else if (is_col_pq_type(t)) synth.kind = ir::IrMakeKind::PriorityQueue;
        else if (is_col_minq_type(t)) synth.kind = ir::IrMakeKind::MinQueue;
        else synth.kind = ir::IrMakeKind::Deque;
        synth.target_type = t;
        std::string nv = emit_col_make(synth, t, {});
        fn_body_ << std::format("  store ptr {}, ptr %dst\n", nv);
        body_ss_ << std::format("define internal void {}(ptr %dst) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "  ret void\n}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto emit_col_ops_alloca(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        auto [sz, al] = type_size_align(t);
        std::string dfn = ensure_col_drop_wrap(t);
        std::string cfn = ensure_col_clone_wrap(t);
        std::string zfn = ensure_col_default_wrap(t);
        std::string op = fresh_reg("cops");
        std::string f0 = fresh_reg("co0"), f1 = fresh_reg("co1"), f2 = fresh_reg("co2"), f3 = fresh_reg("co3"), f4 = fresh_reg("co4");
        fn_body_ << std::format("  {} = alloca %cfire.col_ops\n", op);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 0\n  store {} {}, ptr {}\n", f0, op, size_ty_, sz, f0);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 1\n  store {} {}, ptr {}\n", f1, op, size_ty_, al, f1);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 2\n  store ptr {}, ptr {}\n", f2, op, dfn, f2);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 3\n  store ptr {}, ptr {}\n", f3, op, cfn, f3);
        fn_body_ << std::format("  {} = getelementptr inbounds %cfire.col_ops, ptr {}, i32 0, i32 4\n  store ptr {}, ptr {}\n", f4, op, zfn, f4);
        return op;
    }

    auto ensure_col_hash_tramp(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        std::string h = std::format("@__cf_col_hash_t{}", type_stable_tag(t));
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        fn_body_ << "  %hp = alloca i64\n  store i64 0, ptr %hp\n";
        emit_hash_val_into("%hp", "%elem", t);
        fn_body_ << "  %hr = load i64, ptr %hp\n  ret i64 %hr\n";
        body_ss_ << std::format("define internal i64 {}(ptr %elem, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_eq_tramp(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        std::string h = std::format("@__cf_col_eq_t{}", type_stable_tag(t));
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        std::string eq = emit_eq_val_expr("%a", "%b", t);
        fn_body_ << std::format("  ret i1 {}\n", eq);
        body_ss_ << std::format("define internal zeroext i1 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_less_tramp(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        std::string h = std::format("@__cf_col_less_t{}", type_stable_tag(t));
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        std::string lt = emit_less_val_expr("%a", "%b", t);
        fn_body_ << std::format("  ret i1 {}\n", lt);
        body_ss_ << std::format("define internal zeroext i1 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto ensure_col_closure_pred_tramp(std::string_view kind, frontend::TypeId el_t, frontend::TypeId key_t) -> std::string {
        el_t = resolve_type(el_t);
        key_t = resolve_type(key_t);
        std::string el_ll = llvm_type(el_t);
        std::string key_ll = key_t.is_valid() ? llvm_type(key_t) : el_ll;
        std::string h = std::format("@__cf_col_cp_{}_t{}_k{}", kind, type_stable_tag(el_t), key_t.is_valid() ? type_stable_tag(key_t) : std::string("000000000000"));
        if (!col_helper_emitted_.insert(h).second) return h;
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;
        if (kind == "less" || kind == "eq") {
            fn_body_ << std::format("  %av = load {}, ptr %a\n  %bv = load {}, ptr %b\n  %r = call i1 %fn_p(ptr %ctx, {} %av, {} %bv)\n  ret i1 %r\n",
                                    el_ll, el_ll, el_ll, el_ll);
            body_ss_ << std::format("define internal zeroext i1 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        } else if (kind == "hash") {
            fn_body_ << std::format("  %av = load {}, ptr %elem\n  %r = call i64 %fn_p(ptr %ctx, {} %av)\n  ret i64 %r\n", el_ll, el_ll);
            body_ss_ << std::format("define internal i64 {}(ptr %elem, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        } else if (kind == "by" || kind == "uniq_eq") {
            fn_body_ << std::format("  %av = load {}, ptr %a\n  %bv = load {}, ptr %b\n  %ka = call {} %fn_p(ptr %ctx, {} %av)\n  %kb = call {} %fn_p(ptr %ctx, {} %bv)\n",
                                    el_ll, el_ll, key_ll, el_ll, key_ll, el_ll);
            fn_body_ << std::format("  %kap = alloca {}\n  store {} %ka, ptr %kap\n  %kbp = alloca {}\n  store {} %kb, ptr %kbp\n",
                                    key_ll, key_ll, key_ll, key_ll);
            std::string cmp = (kind == "by") ? emit_less_val_expr("%kap", "%kbp", key_t) : emit_eq_val_expr("%kap", "%kbp", key_t);
            if (type_needs_drop(key_t)) { emit_drop_ptr("%kap", key_t, {}); emit_drop_ptr("%kbp", key_t, {}); }
            fn_body_ << std::format("  ret i1 {}\n", cmp);
            body_ss_ << std::format("define internal zeroext i1 {}(ptr %a, ptr %b, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        } else { // uniq_hash
            fn_body_ << std::format("  %av = load {}, ptr %elem\n  %ka = call {} %fn_p(ptr %ctx, {} %av)\n", el_ll, key_ll, el_ll);
            fn_body_ << std::format("  %kap = alloca {}\n  store {} %ka, ptr %kap\n  %hp = alloca i64\n  store i64 0, ptr %hp\n", key_ll, key_ll);
            emit_hash_val_into("%hp", "%kap", key_t);
            if (type_needs_drop(key_t)) emit_drop_ptr("%kap", key_t, {});
            fn_body_ << "  %hr = load i64, ptr %hp\n  ret i64 %hr\n";
            body_ss_ << std::format("define internal i64 {}(ptr %elem, ptr %fn_p, ptr %ctx) {{\nentry:\n", h);
        }
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
        return h;
    }

    auto emit_col_pred_alloca(const std::string& tramp, const std::string& cl_val) -> std::string {
        std::string pp = fresh_reg("cprd");
        std::string p0 = fresh_reg("cp0"), p1 = fresh_reg("cp1");
        fn_body_ << std::format("  {} = alloca %cfire.col_pred\n  {} = getelementptr inbounds %cfire.col_pred, ptr {}, i32 0, i32 0\n  store ptr {}, ptr {}\n  {} = getelementptr inbounds %cfire.col_pred, ptr {}, i32 0, i32 1\n  store %cfire.closure {}, ptr {}\n",
                                pp, p0, pp, tramp, p0, p1, pp, cl_val, p1);
        return pp;
    }

    auto inspect_closure_ret_type(const ir::MirOperand& op) -> frontend::TypeId {
        std::optional<ir::LocalId> lid = take_local_id_of(op);
        if (lid) {
            if (auto it = cur_closure_locals_.find(*lid); it != cur_closure_locals_.end()) {
                auto cid = it->second;
                if (cid < mir_.closure_envs.size()) {
                    if (auto fit = fns_by_sym_.find(mir_.closure_envs[cid].fn_sym); fit != fns_by_sym_.end()) {
                        return resolve_type(fit->second->return_type);
                    }
                }
            }
        }
        frontend::TypeId ft = resolve_type(operand_type(op));
        if (ft.is_valid() && tt_.get(ft).kind == frontend::TypeKind::Function && tt_.get(ft).ret_type.is_valid()) {
            return resolve_type(tt_.get(ft).ret_type);
        }
        return frontend::TypeId::Unknown();
    }

    auto emit_col_make(const ir::MirRvMakeContainer& r, frontend::TypeId dst_t, const ir::IrSpan& span) -> std::string {
        std::string dbg = dbg_suffix(span);
        const bool is_map = (r.kind == ir::IrMakeKind::Map || r.kind == ir::IrMakeKind::SortedMap);
        frontend::TypeId k_or_el = col_arg0(dst_t);
        frontend::TypeId v_t = is_map ? col_arg1(dst_t) : frontend::TypeId::Void();
        std::string ops0 = emit_col_ops_alloca(k_or_el);
        std::string ops1 = is_map ? emit_col_ops_alloca(v_t) : std::string{};
        const ir::MirOperand* op_less = nullptr;
        const ir::MirOperand* op_by = nullptr;
        const ir::MirOperand* op_uniq = nullptr;
        const ir::MirOperand* op_eq = nullptr;
        const ir::MirOperand* op_hash = nullptr;
        for (std::size_t ai = 0; ai < r.args.size(); ++ai) {
            std::string lbl = (ai < r.arg_labels.size()) ? r.arg_labels[ai] : std::string{};
            if (lbl == "less") op_less = &r.args[ai];
            else if (lbl == "by") op_by = &r.args[ai];
            else if (lbl == "unique_by") op_uniq = &r.args[ai];
            else if (lbl == "eq") op_eq = &r.args[ai];
            else if (lbl == "hash") op_hash = &r.args[ai];
        }
        auto emit_zero_pred = [&]() -> std::string {
            std::string zp = fresh_reg("zprd");
            fn_body_ << std::format("  {} = alloca %cfire.col_pred\n  store %cfire.col_pred zeroinitializer, ptr {}\n", zp, zp);
            return zp;
        };
        auto emit_custom_pred = [&](std::string_view kind, const ir::MirOperand* cop) -> std::string {
            frontend::TypeId kt = inspect_closure_ret_type(*cop);
            std::string tr = ensure_col_closure_pred_tramp(kind, k_or_el, kt);
            std::string clv = emit_operand(*cop, operand_type(*cop), span);
            if (const auto* mv = std::get_if<ir::MirOpMove>(cop)) {
                fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", cur_locals_.at(mv->local).alloca_name);
            }
            return emit_col_pred_alloca(tr, clv);
        };
        std::string less_p = "null";
        if (op_less) less_p = emit_custom_pred("less", op_less);
        else if (op_by) less_p = emit_custom_pred("by", op_by);
        else if (r.kind == ir::IrMakeKind::SortedSet || r.kind == ir::IrMakeKind::SortedMap ||
                 r.kind == ir::IrMakeKind::PriorityQueue || r.kind == ir::IrMakeKind::MinQueue) {
            less_p = emit_col_pred_alloca(ensure_col_less_tramp(k_or_el), "zeroinitializer");
        }
        bool has_uniq = (op_uniq != nullptr || op_eq != nullptr);
        std::string hash_p = "null", eq_p = "null";
        if (op_uniq) {
            frontend::TypeId kt = inspect_closure_ret_type(*op_uniq);
            std::string htr = ensure_col_closure_pred_tramp("uniq_hash", k_or_el, kt);
            std::string etr = ensure_col_closure_pred_tramp("uniq_eq", k_or_el, kt);
            std::string clv = emit_operand(*op_uniq, operand_type(*op_uniq), span);
            if (const auto* mv = std::get_if<ir::MirOpMove>(op_uniq)) {
                fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", cur_locals_.at(mv->local).alloca_name);
            }
            hash_p = emit_col_pred_alloca(htr, clv);
            std::string ctx = fresh_reg("uctx"), drp = fresh_reg("udrp"), hd = fresh_reg("uhd");
            std::string lr = fresh_lbl("ur.r"), ld = fresh_lbl("ur.d");
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n  {} = extractvalue %cfire.closure {}, 2\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_arc_retain(ptr {})\n  br label %{}\n{}:\n",
                                    ctx, clv, drp, clv, hd, drp, hd, lr, ld, lr, ctx, ld, ld);
            eq_p = emit_col_pred_alloca(etr, clv);
        } else if (op_eq || op_hash) {
            eq_p = op_eq ? emit_custom_pred("eq", op_eq) : emit_col_pred_alloca(ensure_col_eq_tramp(k_or_el), "zeroinitializer");
            hash_p = op_hash ? emit_custom_pred("hash", op_hash) : emit_zero_pred();
        } else if (r.kind == ir::IrMakeKind::Set || r.kind == ir::IrMakeKind::Map) {
            hash_p = emit_col_pred_alloca(ensure_col_hash_tramp(k_or_el), "zeroinitializer");
            eq_p = emit_col_pred_alloca(ensure_col_eq_tramp(k_or_el), "zeroinitializer");
        }
        std::string res = fresh_reg("col");
        if (r.kind == ir::IrMakeKind::Set) {
            extern_c_decls_.try_emplace("cfire_ll_col_set_new", "declare ptr @cfire_ll_col_set_new(ptr, ptr, ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_set_new(ptr {}, ptr {}, ptr {}){}\n", res, ops0, hash_p, eq_p, dbg);
        } else if (r.kind == ir::IrMakeKind::Map) {
            extern_c_decls_.try_emplace("cfire_ll_col_map_new", "declare ptr @cfire_ll_col_map_new(ptr, ptr, ptr, ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_map_new(ptr {}, ptr {}, ptr {}, ptr {}){}\n", res, ops0, ops1, hash_p, eq_p, dbg);
        } else if (r.kind == ir::IrMakeKind::SortedSet) {
            extern_c_decls_.try_emplace("cfire_ll_col_sorted_set_new", "declare ptr @cfire_ll_col_sorted_set_new(ptr, ptr, i8, ptr, ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_sorted_set_new(ptr {}, ptr {}, i8 {}, ptr {}, ptr {}){}\n",
                                    res, ops0, less_p, has_uniq ? 1 : 0, hash_p, eq_p, dbg);
        } else if (r.kind == ir::IrMakeKind::SortedMap) {
            extern_c_decls_.try_emplace("cfire_ll_col_sorted_map_new", "declare ptr @cfire_ll_col_sorted_map_new(ptr, ptr, ptr, i8, ptr, ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_sorted_map_new(ptr {}, ptr {}, ptr {}, i8 {}, ptr {}, ptr {}){}\n",
                                    res, ops0, ops1, less_p, has_uniq ? 1 : 0, hash_p, eq_p, dbg);
        } else if (r.kind == ir::IrMakeKind::PriorityQueue || r.kind == ir::IrMakeKind::MinQueue) {
            extern_c_decls_.try_emplace("cfire_ll_col_pq_new", "declare ptr @cfire_ll_col_pq_new(ptr, ptr, i8)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_pq_new(ptr {}, ptr {}, i8 {}){}\n",
                                    res, ops0, less_p, r.kind == ir::IrMakeKind::MinQueue ? 1 : 0, dbg);
        } else {
            extern_c_decls_.try_emplace("cfire_ll_col_deque_new", "declare ptr @cfire_ll_col_deque_new(ptr)");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_col_deque_new(ptr {}){}\n", res, ops0, dbg);
        }
        return res;
    }

    auto load_handle_no_clone(const ir::MirOperand& op, frontend::TypeId t, const ir::IrSpan& span) -> std::string {
        std::string p;
        if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) p = cur_locals_.at(cp->local).alloca_name;
        else if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) p = cur_locals_.at(mv->local).alloca_name;
        else if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&op)) p = cur_locals_.at(mb->local).alloca_name;
        else if (const auto* br = std::get_if<ir::MirOpBorrow>(&op)) p = cur_locals_.at(br->local).alloca_name;
        else if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) p = emit_place_ptr(pr->place, span);
        if (!p.empty()) {
            std::string r = fresh_reg("hdl");
            fn_body_ << std::format("  {} = load ptr, ptr {}{}\n", r, p, dbg_suffix(span));
            return r;
        }
        return emit_operand(op, t, span);
    }

    void emit_col_method_call(
        frontend::TypeId rt,
        const std::string& m,
        const ir::MirOperand& recv,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::string hv = load_handle_no_clone(recv, rt, span);
        auto spill_val = [&](const ir::MirOperand& op, frontend::TypeId t, bool consume_move) -> std::string {
            std::string ll = llvm_type(t);
            std::string v = emit_operand(op, t, span);
            std::string p = fresh_reg("csp");
            fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n", p, ll, ll, v, p);
            if (consume_move) {
                if (const auto* mv = std::get_if<ir::MirOpMove>(&op); mv && type_needs_drop(t)) {
                    fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", ll, cur_locals_.at(mv->local).alloca_name);
                }
            }
            return p;
        };
        auto emit_opt_from_bool_out = [&](const std::string& fn_nm, const std::string& arg_list, const std::string& decl) {
            extern_c_decls_.try_emplace(fn_nm, decl);
            if (!dest) return;
            std::string dp = emit_place_ptr(*dest, span, true);
            std::string oll = llvm_type(place_type(*dest));
            std::string vp = fresh_reg("covp"), ok = fresh_reg("cook"), o8 = fresh_reg("coo8"), tp = fresh_reg("cotp");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", oll, dp, vp, oll, dp);
            fn_body_ << std::format("  {} = call zeroext i1 @{}({}ptr {})\n", ok, fn_nm, arg_list, vp);
            fn_body_ << std::format("  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n", o8, ok, tp, oll, dp, o8, tp);
        };
        auto emit_vec_out = [&](const std::string& fn_nm, const std::string& arg_list, const std::string& decl) {
            extern_c_decls_.try_emplace(fn_nm, decl);
            if (!dest) return;
            std::string vp = fresh_reg("cvp");
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr {}\n  call void @{}({}ptr {})\n", vp, vp, fn_nm, arg_list, vp);
            std::string v = fresh_reg("cvv");
            fn_body_ << std::format("  {} = load %cfire.vec, ptr {}\n  store %cfire.vec {}, ptr {}\n", v, vp, v, emit_place_ptr(*dest, span, true));
        };
        auto emit_len_empty = [&](const std::string& pfx) {
            if (m == "length" || m == "len" || m == "size") {
                std::string fn_nm = pfx + "_length";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare i64 @{}(ptr)", fn_nm));
                std::string lv = fresh_reg("clen");
                fn_body_ << std::format("  {} = call i64 @{}(ptr {}){}\n", lv, fn_nm, hv, dbg);
                if (dest) {
                    frontend::TypeId dt = place_type(*dest);
                    fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), coerce_val(lv, frontend::TypeId::Int64(), dt, span), emit_place_ptr(*dest, span, true));
                }
                return true;
            }
            if (m == "is_empty") {
                std::string fn_nm = pfx + "_is_empty";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr)", fn_nm));
                std::string ev = fresh_reg("cemp");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}){}\n", ev, fn_nm, hv, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ev, emit_place_ptr(*dest, span, true));
                return true;
            }
            if (m == "clear") {
                std::string fn_nm = pfx + "_clear";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr)", fn_nm));
                fn_body_ << std::format("  call void @{}(ptr {}){}\n", fn_nm, hv, dbg);
                return true;
            }
            return false;
        };

        if (is_col_set_type(rt) || is_col_sorted_set_type(rt)) {
            const bool is_s = is_col_sorted_set_type(rt);
            const std::string pfx = is_s ? "cfire_col_sorted_set" : "cfire_col_set";
            frontend::TypeId el_t = col_arg0(rt);
            if (emit_len_empty(pfx)) return;
            if ((m == "insert" || m == "upsert") && !args.empty()) {
                std::string fn_nm = pfx + "_" + m + "_take";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                std::string ep = spill_val(args[0], el_t, true);
                std::string ok = fresh_reg("csok");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}){}\n", ok, fn_nm, hv, ep, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span, true));
                return;
            }
            if ((m == "contains" || m == "remove") && !args.empty()) {
                std::string fn_nm = pfx + "_" + m;
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                std::string ep = spill_val(args[0], el_t, false);
                std::string ok = fresh_reg("csok");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}){}\n", ok, fn_nm, hv, ep, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span, true));
                return;
            }
            if (m == "extend" && !args.empty()) {
                std::string fn_nm = pfx + "_extend";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr, ptr)", fn_nm));
                std::string ov = load_handle_no_clone(args[0], rt, span);
                fn_body_ << std::format("  call void @{}(ptr {}, ptr {}){}\n", fn_nm, hv, ov, dbg);
                return;
            }
            if ((m == "union" || m == "intersection" || m == "difference" || m == "symmetric_difference") && !args.empty()) {
                std::string fn_nm = pfx + "_" + m;
                extern_c_decls_.try_emplace(fn_nm, std::format("declare ptr @{}(ptr, ptr)", fn_nm));
                std::string ov = load_handle_no_clone(args[0], rt, span);
                std::string res = fresh_reg("csalg");
                fn_body_ << std::format("  {} = call ptr @{}(ptr {}, ptr {}){}\n", res, fn_nm, hv, ov, dbg);
                if (dest) fn_body_ << std::format("  store ptr {}, ptr {}\n", res, emit_place_ptr(*dest, span, true));
                return;
            }
            if ((m == "is_subset" || m == "is_superset" || m == "is_disjoint") && !args.empty()) {
                std::string fn_nm = pfx + "_" + m;
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                std::string ov = load_handle_no_clone(args[0], rt, span);
                std::string ok = fresh_reg("cspred");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}){}\n", ok, fn_nm, hv, ov, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span, true));
                return;
            }
            if (m == "to_slice") {
                std::string fn_nm = is_s ? "cfire_ll_col_sorted_set_to_vec" : "cfire_ll_col_set_to_vec";
                emit_vec_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare void @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (is_s && (m == "first" || m == "last")) {
                std::string fn_nm = pfx + "_" + m + "_clone";
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                return;
            }
        } else if (is_col_map_type(rt) || is_col_sorted_map_type(rt)) {
            const bool is_s = is_col_sorted_map_type(rt);
            const std::string pfx = is_s ? "cfire_col_sorted_map" : "cfire_col_map";
            frontend::TypeId kt = col_arg0(rt), vt = col_arg1(rt);
            if (emit_len_empty(pfx)) return;
            if (m == "contains" && !args.empty()) {
                std::string fn_nm = pfx + "_contains";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                std::string kp = spill_val(args[0], kt, false);
                std::string ok = fresh_reg("cmok");
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}){}\n", ok, fn_nm, hv, kp, dbg);
                if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", ok, emit_place_ptr(*dest, span, true));
                return;
            }
            if (m == "get" && !args.empty()) {
                std::string fn_nm = pfx + "_get_clone";
                std::string kp = spill_val(args[0], kt, false);
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ptr {}, ", hv, kp), std::format("declare zeroext i1 @{}(ptr, ptr, ptr)", fn_nm));
                return;
            }
            if ((m == "insert" || m == "upsert") && args.size() >= 2) {
                std::string fn_nm = pfx + "_insert_take";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr, ptr, ptr)", fn_nm));
                std::string kp = spill_val(args[0], kt, true);
                std::string vp = spill_val(args[1], vt, true);
                std::string vll = llvm_type(vt);
                std::string prev = fresh_reg("cmprv"), had = fresh_reg("cmhd");
                fn_body_ << std::format("  {} = alloca {}\n  store {} zeroinitializer, ptr {}\n", prev, vll, vll, prev);
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}, ptr {}, ptr {}){}\n", had, fn_nm, hv, kp, vp, prev, dbg);
                if (type_needs_drop(vt)) {
                    std::string ld = fresh_lbl("cmi.d"), lc = fresh_lbl("cmi.c");
                    fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", had, ld, lc, ld);
                    emit_drop_ptr(prev, vt, span);
                    fn_body_ << std::format("  br label %{}\n{}:\n", lc, lc);
                }
                if (dest) {
                    frontend::TypeId dt = place_type(*dest);
                    if (tt_.get(dt).kind == frontend::TypeKind::Bool) {
                        std::string ins = fresh_reg("cmins");
                        fn_body_ << std::format("  {} = xor i1 {}, true\n  store i1 {}, ptr {}\n", ins, had, ins, emit_place_ptr(*dest, span, true));
                    } else if (tt_.get(dt).kind == frontend::TypeKind::Optional) {
                        std::string dp = emit_place_ptr(*dest, span, true), oll = llvm_type(dt);
                        std::string l_s = fresh_lbl("cmo.s"), l_n = fresh_lbl("cmo.n"), l_d = fresh_lbl("cmo.d");
                        std::string tp = fresh_reg("cmt"), opv = fresh_reg("cmov"), pv = fresh_reg("cmpv");
                        fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n  store {} {}, ptr {}\n  br label %{}\n{}:\n  store {} zeroinitializer, ptr {}\n  br label %{}\n{}:\n",
                                                had, l_s, l_n, l_s, tp, oll, dp, tp, opv, oll, dp, pv, vll, prev, vll, pv, opv, l_d, l_n, oll, dp, l_d, l_d);
                    }
                }
                return;
            }
            if (m == "remove" && !args.empty()) {
                std::string fn_nm = pfx + "_remove_take";
                std::string kp = spill_val(args[0], kt, false);
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ptr {}, ", hv, kp), std::format("declare zeroext i1 @{}(ptr, ptr, ptr)", fn_nm));
                return;
            }
            if (m == "keys") {
                std::string fn_nm = is_s ? "cfire_ll_col_sorted_map_keys_vec" : "cfire_ll_col_map_keys_vec";
                emit_vec_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare void @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (m == "values") {
                std::string fn_nm = is_s ? "cfire_ll_col_sorted_map_values_vec" : "cfire_ll_col_map_values_vec";
                emit_vec_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare void @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (m == "entries") {
                auto [ks, ka] = type_size_align(kt);
                auto [vs, va] = type_size_align(vt);
                std::size_t ma = std::max(ka, va);
                std::size_t voff = align_up(ks, va);
                std::size_t esz = align_up(voff + vs, ma);
                std::string fn_nm = is_s ? "cfire_ll_col_sorted_map_entries_vec" : "cfire_ll_col_map_entries_vec";
                emit_vec_out(fn_nm,
                    std::format("ptr {}, {} {}, {} {}, {} 0, {} {}, ", hv, size_ty_, esz, size_ty_, ma, size_ty_, size_ty_, voff),
                    std::format("declare void @{}(ptr, {}, {}, {}, {}, ptr)", fn_nm, size_ty_, size_ty_, size_ty_, size_ty_));
                return;
            }
            if (is_s && (m == "first" || m == "last")) {
                auto [ks, ka] = type_size_align(kt);
                auto [vs, va] = type_size_align(vt);
                std::size_t ma = std::max(ka, va);
                std::size_t voff = align_up(ks, va);
                std::size_t esz = align_up(voff + vs, ma);
                std::string fn_nm = std::format("cfire_col_sorted_map_{}_entry_clone", m);
                extern_c_decls_.try_emplace(fn_nm, std::format("declare zeroext i1 @{}(ptr, ptr, {}, {}, {})", fn_nm, size_ty_, size_ty_, size_ty_));
                if (!dest) return;
                std::string dp = emit_place_ptr(*dest, span, true), oll = llvm_type(place_type(*dest));
                std::string vp = fresh_reg("smvp"), ok = fresh_reg("smok"), o8 = fresh_reg("smo8"), tp = fresh_reg("smtp");
                fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", oll, dp, vp, oll, dp);
                fn_body_ << std::format("  {} = call zeroext i1 @{}(ptr {}, ptr {}, {} {}, {} 0, {} {})\n", ok, fn_nm, hv, vp, size_ty_, esz, size_ty_, size_ty_, voff);
                fn_body_ << std::format("  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n", o8, ok, tp, oll, dp, o8, tp);
                return;
            }
        } else if (is_col_pq_type(rt) || is_col_minq_type(rt)) {
            frontend::TypeId el_t = col_arg0(rt);
            if (emit_len_empty("cfire_col_pq")) return;
            if (m == "push" && !args.empty()) {
                extern_c_decls_.try_emplace("cfire_col_pq_push_take", "declare void @cfire_col_pq_push_take(ptr, ptr)");
                std::string ep = spill_val(args[0], el_t, true);
                fn_body_ << std::format("  call void @cfire_col_pq_push_take(ptr {}, ptr {}){}\n", hv, ep, dbg);
                return;
            }
            if (m == "peek" || m == "top") {
                emit_opt_from_bool_out("cfire_col_pq_peek_clone", std::format("ptr {}, ", hv), "declare zeroext i1 @cfire_col_pq_peek_clone(ptr, ptr)");
                return;
            }
            if (m == "pop") {
                emit_opt_from_bool_out("cfire_col_pq_pop_take", std::format("ptr {}, ", hv), "declare zeroext i1 @cfire_col_pq_pop_take(ptr, ptr)");
                return;
            }
            if (m == "to_sorted_slice") {
                emit_vec_out("cfire_ll_col_pq_to_sorted_vec", std::format("ptr {}, ", hv), "declare void @cfire_ll_col_pq_to_sorted_vec(ptr, ptr)");
                return;
            }
        } else if (is_col_deque_type(rt)) {
            frontend::TypeId el_t = col_arg0(rt);
            if (emit_len_empty("cfire_col_deque")) return;
            if ((m == "push_back" || m == "push_front") && !args.empty()) {
                std::string fn_nm = "cfire_col_deque_" + m + "_take";
                extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr, ptr)", fn_nm));
                std::string ep = spill_val(args[0], el_t, true);
                fn_body_ << std::format("  call void @{}(ptr {}, ptr {}){}\n", fn_nm, hv, ep, dbg);
                return;
            }
            if (m == "pop_back" || m == "pop_front") {
                std::string fn_nm = "cfire_col_deque_" + m + "_take";
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (m == "front" || m == "back") {
                std::string fn_nm = "cfire_col_deque_" + m + "_clone";
                emit_opt_from_bool_out(fn_nm, std::format("ptr {}, ", hv), std::format("declare zeroext i1 @{}(ptr, ptr)", fn_nm));
                return;
            }
            if (m == "get" && !args.empty()) {
                std::string idx = coerce_to_i64(emit_operand(args[0], frontend::TypeId::Int64(), span), operand_type(args[0]));
                emit_opt_from_bool_out("cfire_col_deque_get_clone", std::format("ptr {}, i64 {}, ", hv, idx), "declare zeroext i1 @cfire_col_deque_get_clone(ptr, i64, ptr)");
                return;
            }
        }
        record_error(std::format("unsupported collection method '{}' on type '{}' in --backend=llvm", m, tt_.to_string(rt)));
    }

    void emit_json_value_method_call(
        frontend::TypeId rt,
        const std::string& m,
        const ir::MirOperand& recv,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::string jv = load_handle_no_clone(recv, rt, span);
        if (m == "is_null" || m == "is_bool" || m == "is_int" || m == "is_float" ||
            m == "is_number" || m == "is_string" || m == "is_array" || m == "is_object" || m == "as_bool") {
            std::string fn_nm = "cfire_ll_json_" + m;
            extern_c_decls_.try_emplace(fn_nm, std::format("declare i8 @{}(ptr)", fn_nm));
            std::string r8 = fresh_reg("jb8"), r1 = fresh_reg("jb1");
            fn_body_ << std::format("  {} = call i8 @{}(ptr {}){}\n  {} = icmp ne i8 {}, 0\n", r8, fn_nm, jv, dbg, r1, r8);
            if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", r1, emit_place_ptr(*dest, span, true));
            return;
        }
        if (m == "as_int") {
            extern_c_decls_.try_emplace("cfire_ll_json_as_int", "declare i64 @cfire_ll_json_as_int(ptr)");
            std::string r = fresh_reg("ji");
            fn_body_ << std::format("  {} = call i64 @cfire_ll_json_as_int(ptr {}){}\n", r, jv, dbg);
            if (dest) fn_body_ << std::format("  store i64 {}, ptr {}\n", r, emit_place_ptr(*dest, span, true));
            return;
        }
        if (m == "as_float") {
            extern_c_decls_.try_emplace("cfire_ll_json_as_float", "declare double @cfire_ll_json_as_float(ptr)");
            std::string r = fresh_reg("jf");
            fn_body_ << std::format("  {} = call double @cfire_ll_json_as_float(ptr {}){}\n", r, jv, dbg);
            if (dest) fn_body_ << std::format("  store double {}, ptr {}\n", r, emit_place_ptr(*dest, span, true));
            return;
        }
        if (m == "size" || m == "length") {
            extern_c_decls_.try_emplace("cfire_ll_json_size", std::format("declare {} @cfire_ll_json_size(ptr)", size_ty_));
            std::string r = fresh_reg("jsz");
            fn_body_ << std::format("  {} = call {} @cfire_ll_json_size(ptr {}){}\n", r, size_ty_, jv, dbg);
            if (dest) {
                frontend::TypeId dt = place_type(*dest);
                fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(dt), coerce_val(r, frontend::TypeId::Usize(), dt, span), emit_place_ptr(*dest, span, true));
            }
            return;
        }
        if (m == "as_str") {
            if (!dest) return;
            frontend::TypeId dt = place_type(*dest);
            if (is_str_view_type(dt)) {
                extern_c_decls_.try_emplace("cfire_ll_json_as_str_view", "declare void @cfire_ll_json_as_str_view(ptr, ptr, ptr)");
                std::string pp = fresh_reg("jsp"), np = fresh_reg("jsn"), pv = fresh_reg("pv"), nv = fresh_reg("nv"), s0 = fresh_reg("s0"), s1 = fresh_reg("s1");
                fn_body_ << std::format("  {} = alloca ptr\n  {} = alloca {}\n  call void @cfire_ll_json_as_str_view(ptr {}, ptr {}, ptr {})\n  {} = load ptr, ptr {}\n  {} = load {}, ptr {}\n",
                                        pp, np, size_ty_, jv, pp, np, pv, pp, nv, size_ty_, np);
                fn_body_ << std::format("  {} = insertvalue %cfire.str_view zeroinitializer, ptr {}, 0\n  {} = insertvalue %cfire.str_view {}, {} {}, 1\n  store %cfire.str_view {}, ptr {}\n",
                                        s0, pv, s1, s0, size_ty_, nv, s1, emit_place_ptr(*dest, span, true));
            } else {
                extern_c_decls_.try_emplace("cfire_ll_json_as_str_owned", "declare void @cfire_ll_json_as_str_owned(ptr, ptr)");
                std::string sp = fresh_reg("jso"), sv = fresh_reg("jsv");
                fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n  call void @cfire_ll_json_as_str_owned(ptr {}, ptr {})\n  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n",
                                        sp, sp, jv, sp, sv, sp, sv, emit_place_ptr(*dest, span, true));
            }
            return;
        }
        if (m == "keys" || m == "as_array") {
            std::string fn_nm = "cfire_ll_json_" + m;
            extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr, ptr)", fn_nm));
            if (!dest) return;
            std::string vp = fresh_reg("jvp"), vv = fresh_reg("jvv");
            fn_body_ << std::format("  {} = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr {}\n  call void @{}(ptr {}, ptr {})\n  {} = load %cfire.vec, ptr {}\n  store %cfire.vec {}, ptr {}\n",
                                    vp, vp, fn_nm, jv, vp, vv, vp, vv, emit_place_ptr(*dest, span, true));
            return;
        }
        if (m == "get" && !args.empty() && dest) {
            extern_c_decls_.try_emplace("cfire_ll_json_get_opt", std::format("declare i8 @cfire_ll_json_get_opt(ptr, ptr, {}, ptr)", size_ty_));
            auto [kp, kl] = str_data_and_len(args[0], span);
            std::string dp = emit_place_ptr(*dest, span, true), oll = llvm_type(place_type(*dest));
            std::string vp = fresh_reg("jgvp"), ok = fresh_reg("jgok"), tp = fresh_reg("jgtp");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = call i8 @cfire_ll_json_get_opt(ptr {}, ptr {}, {} {}, ptr {}){}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                    oll, dp, vp, oll, dp, ok, jv, kp, size_ty_, kl, vp, dbg, tp, oll, dp, ok, tp);
            return;
        }
        if (m == "at" && !args.empty() && dest) {
            extern_c_decls_.try_emplace("cfire_ll_json_at_opt", std::format("declare i8 @cfire_ll_json_at_opt(ptr, {}, ptr)", size_ty_));
            std::string i64v = coerce_to_i64(emit_operand(args[0], frontend::TypeId::Int64(), span), operand_type(args[0]));
            std::string isz = i64v;
            if (ptr_bits_ == 32) { isz = fresh_reg("ja32"); fn_body_ << std::format("  {} = trunc i64 {} to i32\n", isz, i64v); }
            std::string dp = emit_place_ptr(*dest, span, true), oll = llvm_type(place_type(*dest));
            std::string vp = fresh_reg("javp"), ok = fresh_reg("jaok"), tp = fresh_reg("jatp");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = call i8 @cfire_ll_json_at_opt(ptr {}, {} {}, ptr {}){}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                    oll, dp, vp, oll, dp, ok, jv, size_ty_, isz, vp, dbg, tp, oll, dp, ok, tp);
            return;
        }
        record_error(std::format("unsupported json.Value method '{}' in --backend=llvm", m));
    }

    auto ensure_json_parse_helper(frontend::TypeId t, bool strict = false) -> std::string {
        t = resolve_type(t);
        if (!t.is_valid() || t.is_unknown()) t = frontend::TypeId::Int64();
        const std::uint64_t key = (static_cast<std::uint64_t>(t.index) << 1) | (strict ? 1u : 0u);
        if (auto it = json_parse_helper_cache_.find(key); it != json_parse_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_json_parse{}_t{}", strict ? "_strict" : "", type_stable_tag(t));
        json_parse_helper_cache_[key] = h;
        pending_json_parse_types_.emplace_back(t, h, strict);
        return h;
    }

    auto ensure_json_stringify_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (!t.is_valid() || t.is_unknown()) t = frontend::TypeId::Int64();
        if (auto it = json_str_helper_cache_.find(t.index); it != json_str_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_json_str_t{}", type_stable_tag(t));
        json_str_helper_cache_[t.index] = h;
        pending_json_str_types_.emplace_back(t, h);
        return h;
    }

    void emit_json_parse_helper(frontend::TypeId t, const std::string& hname, bool strict = false) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        auto set_err_lit = [&](std::string_view msg) {
            extern_c_decls_.try_emplace("cfire_ll_json_set_err", std::format("declare void @cfire_ll_json_set_err(ptr, ptr, {})", size_ty_));
            fn_body_ << std::format("  call void @cfire_ll_json_set_err(ptr %err, ptr {}, {} {})\n", intern_str(msg), size_ty_, msg.size());
        };
        const auto& td = tt_.get(t);
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_release", "declare void @cfire_ll_json_release(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_json_retain", "declare ptr @cfire_ll_json_retain(ptr)");
            fn_body_ << "  call void @cfire_ll_json_release(ptr %out)\n  %r = call ptr @cfire_ll_json_retain(ptr %jv)\n  store ptr %r, ptr %out\n  ret i32 0\n";
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId et = resolve_type(td.elem_type);
            extern_c_decls_.try_emplace("cfire_ll_json_is_null", "declare i8 @cfire_ll_json_is_null(ptr)");
            fn_body_ << "  %isn = call i8 @cfire_ll_json_is_null(ptr %jv)\n  %nc = icmp ne i8 %isn, 0\n  br i1 %nc, label %j.null, label %j.some\nj.null:\n";
            if (type_needs_drop(t)) emit_drop_ptr("%out", t, {});
            fn_body_ << std::format("  store {} zeroinitializer, ptr %out\n  ret i32 0\nj.some:\n", ll);
            std::string fh = ensure_json_parse_helper(et, strict);
            fn_body_ << std::format("  %vp = getelementptr inbounds {}, ptr %out, i32 0, i32 1\n  %st = call i32 {}(ptr %jv, ptr %kp, {} %kn, ptr %vp, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %tp = getelementptr inbounds {}, ptr %out, i32 0, i32 0\n  store i8 1, ptr %tp\n  ret i32 0\nj.err:\n  ret i32 1\n",
                                    ll, fh, size_ty_, ll);
        } else if (is_str_owned_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_decode_str", std::format("declare i32 @cfire_ll_json_decode_str(ptr, ptr, {}, ptr, ptr)", size_ty_));
            fn_body_ << std::format("  %st = call i32 @cfire_ll_json_decode_str(ptr %jv, ptr %kp, {} %kn, ptr %out, ptr %err)\n  ret i32 %st\n", size_ty_);
        } else if (td.kind == frontend::TypeKind::Bool) {
            extern_c_decls_.try_emplace("cfire_ll_json_decode_bool", std::format("declare i32 @cfire_ll_json_decode_bool(ptr, ptr, {}, ptr, ptr)", size_ty_));
            fn_body_ << std::format("  %ba = alloca i8\n  %st = call i32 @cfire_ll_json_decode_bool(ptr %jv, ptr %kp, {} %kn, ptr %ba, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %b8 = load i8, ptr %ba\n  %b1 = icmp ne i8 %b8, 0\n  store i1 %b1, ptr %out\n  ret i32 0\nj.err:\n  ret i32 1\n", size_ty_);
        } else if (is_float_kind(td.kind)) {
            extern_c_decls_.try_emplace("cfire_ll_json_decode_f64", std::format("declare i32 @cfire_ll_json_decode_f64(ptr, ptr, {}, ptr, ptr)", size_ty_));
            fn_body_ << std::format("  %da = alloca double\n  %st = call i32 @cfire_ll_json_decode_f64(ptr %jv, ptr %kp, {} %kn, ptr %da, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %dv = load double, ptr %da\n", size_ty_);
            if (td.kind == frontend::TypeKind::Float32) fn_body_ << "  %fv = fptrunc double %dv to float\n  store float %fv, ptr %out\n";
            else fn_body_ << "  store double %dv, ptr %out\n";
            fn_body_ << "  ret i32 0\nj.err:\n  ret i32 1\n";
        } else if (is_int_kind(td.kind)) {
            unsigned bits = int_bits(td.kind, ptr_bits_);
            if (is_unsigned_int_kind(td.kind)) {
                extern_c_decls_.try_emplace("cfire_ll_json_decode_u64_range", std::format("declare i32 @cfire_ll_json_decode_u64_range(ptr, ptr, {}, i64, ptr, {}, ptr, ptr)", size_ty_, size_ty_));
                std::uint64_t mx = (bits >= 64) ? UINT64_MAX : ((std::uint64_t{1} << bits) - 1u);
                std::string lbl = tt_.to_string(t);
                fn_body_ << std::format("  %ua = alloca i64\n  %st = call i32 @cfire_ll_json_decode_u64_range(ptr %jv, ptr %kp, {} %kn, i64 {}, ptr {}, {} {}, ptr %ua, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %uv = load i64, ptr %ua\n",
                                        size_ty_, static_cast<std::int64_t>(mx), intern_str(lbl), size_ty_, lbl.size());
                if (bits < 64) fn_body_ << std::format("  %tr = trunc i64 %uv to {}\n  store {} %tr, ptr %out\n", ll, ll);
                else fn_body_ << "  store i64 %uv, ptr %out\n";
                fn_body_ << "  ret i32 0\nj.err:\n  ret i32 1\n";
            } else {
                extern_c_decls_.try_emplace("cfire_ll_json_decode_i64_range", std::format("declare i32 @cfire_ll_json_decode_i64_range(ptr, ptr, {}, i64, i64, ptr, {}, ptr, ptr)", size_ty_, size_ty_));
                std::int64_t mn = (bits >= 64) ? INT64_MIN : -(std::int64_t{1} << (bits - 1));
                std::int64_t mx = (bits >= 64) ? INT64_MAX : ((std::int64_t{1} << (bits - 1)) - 1);
                std::string lbl = tt_.to_string(t);
                fn_body_ << std::format("  %ia = alloca i64\n  %st = call i32 @cfire_ll_json_decode_i64_range(ptr %jv, ptr %kp, {} %kn, i64 {}, i64 {}, ptr {}, {} {}, ptr %ia, ptr %err)\n  %ok = icmp eq i32 %st, 0\n  br i1 %ok, label %j.ok, label %j.err\nj.ok:\n  %iv = load i64, ptr %ia\n",
                                        size_ty_, mn, mx, intern_str(lbl), size_ty_, lbl.size());
                if (bits < 64) fn_body_ << std::format("  %tr = trunc i64 %iv to {}\n  store {} %tr, ptr %out\n", ll, ll);
                else fn_body_ << "  store i64 %iv, ptr %out\n";
                fn_body_ << "  ret i32 0\nj.err:\n  ret i32 1\n";
            }
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = resolve_type(td.elem_type);
            std::string el_ll = llvm_type(el_t);
            auto [esz, ea] = type_size_align(el_t);
            std::string fh = ensure_json_parse_helper(el_t, strict);
            extern_c_decls_.try_emplace("cfire_ll_json_is_array", "declare i8 @cfire_ll_json_is_array(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_json_size", std::format("declare {} @cfire_ll_json_size(ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_ll_json_index_at_borrowed", std::format("declare ptr @cfire_ll_json_index_at_borrowed(ptr, {})", size_ty_));
            fn_body_ << "  %isa = call i8 @cfire_ll_json_is_array(ptr %jv)\n  %ac = icmp ne i8 %isa, 0\n  br i1 %ac, label %j.arr, label %j.bad\nj.bad:\n";
            set_err_lit("expected json array");
            fn_body_ << std::format("  ret i32 1\nj.arr:\n  %n = call {} @cfire_ll_json_size(ptr %jv)\n  %vp = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr %vp\n  call void @cfire_ll_vec_init_cap(ptr %vp, {} {}, {} {}, {} %n, {} %n)\n",
                                    size_ty_, size_ty_, esz, size_ty_, ea, size_ty_, size_ty_);
            fn_body_ << std::format("  %bp = getelementptr inbounds %cfire.vec, ptr %vp, i32 0, i32 0\n  %base = load ptr, ptr %bp\n  %ia = alloca {}\n  store {} 0, ptr %ia\n  br label %j.lh\nj.lh:\n",
                                    size_ty_, size_ty_);
            fn_body_ << std::format("  %ci = load {}, ptr %ia\n  %lt = icmp ult {} %ci, %n\n  br i1 %lt, label %j.lb, label %j.done\nj.lb:\n  %ev = call ptr @cfire_ll_json_index_at_borrowed(ptr %jv, {} %ci)\n  %ep = getelementptr inbounds {}, ptr %base, {} %ci\n  %est = call i32 {}(ptr %ev, ptr null, {} 0, ptr %ep, ptr %err)\n  %eok = icmp eq i32 %est, 0\n  br i1 %eok, label %j.nx, label %j.fail\nj.nx:\n  %ni = add {} %ci, 1\n  store {} %ni, ptr %ia\n  br label %j.lh\nj.fail:\n",
                                    size_ty_, size_ty_, size_ty_, el_ll, size_ty_, fh, size_ty_, size_ty_, size_ty_);
            if (type_needs_drop(t)) emit_drop_ptr("%vp", t, {});
            fn_body_ << "  ret i32 1\nj.done:\n";
            if (type_needs_drop(t)) emit_drop_ptr("%out", t, {});
            fn_body_ << "  %fv = load %cfire.vec, ptr %vp\n  store %cfire.vec %fv, ptr %out\n  ret i32 0\n";
        } else if (const auto* sm = find_struct_meta(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_is_object", "declare i8 @cfire_ll_json_is_object(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_json_obj_lookup_borrowed", std::format("declare i8 @cfire_ll_json_obj_lookup_borrowed(ptr, ptr, {}, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_ll_json_is_null", "declare i8 @cfire_ll_json_is_null(ptr)");
            fn_body_ << "  %iso = call i8 @cfire_ll_json_is_object(ptr %jv)\n  %oc = icmp ne i8 %iso, 0\n  br i1 %oc, label %j.obj, label %j.bad\nj.bad:\n";
            set_err_lit("expected json object");
            fn_body_ << std::format("  ret i32 1\nj.obj:\n  %st_buf = alloca {}\n  store {} zeroinitializer, ptr %st_buf\n", ll, ll);
            auto fs = concrete_struct_fields(t);
            if (strict) {
                extern_c_decls_.try_emplace(
                    "cfire_ll_json_check_known_keys",
                    std::format("declare i32 @cfire_ll_json_check_known_keys(ptr, ptr, ptr, {}, ptr, {}, ptr)", size_ty_, size_ty_));
                std::vector<std::string> jkeys;
                for (std::size_t i = 0; i < sm->fields.size() && i < fs.size(); ++i) {
                    const auto& f = sm->fields[i];
                    std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                    if (!jkey.empty()) jkeys.push_back(std::move(jkey));
                }
                std::string kpa = fresh_reg("jkpa"), kla = fresh_reg("jkla"), kst = fresh_reg("jkst"), kok = fresh_reg("jkok");
                std::string l_kbad = fresh_lbl("jk.bad"), l_kok = fresh_lbl("jk.ok");
                if (jkeys.empty()) {
                    fn_body_ << std::format("  {} = call i32 @cfire_ll_json_check_known_keys(ptr %jv, ptr null, ptr null, {} 0, ptr {}, {} {}, ptr %err)\n",
                        kst, size_ty_, intern_str(sm->name), size_ty_, sm->name.size());
                } else {
                    fn_body_ << std::format("  {} = alloca [{} x ptr]\n  {} = alloca [{} x {}]\n", kpa, jkeys.size(), kla, jkeys.size(), size_ty_);
                    for (std::size_t ki = 0; ki < jkeys.size(); ++ki) {
                        std::string ep_ = fresh_reg("jkpe"), el_ = fresh_reg("jkle");
                        fn_body_ << std::format("  {} = getelementptr inbounds [{} x ptr], ptr {}, i32 0, i32 {}\n  store ptr {}, ptr {}\n",
                            ep_, jkeys.size(), kpa, ki, intern_str(jkeys[ki]), ep_);
                        fn_body_ << std::format("  {} = getelementptr inbounds [{} x {}], ptr {}, i32 0, i32 {}\n  store {} {}, ptr {}\n",
                            el_, jkeys.size(), size_ty_, kla, ki, size_ty_, jkeys[ki].size(), el_);
                    }
                    fn_body_ << std::format("  {} = call i32 @cfire_ll_json_check_known_keys(ptr %jv, ptr {}, ptr {}, {} {}, ptr {}, {} {}, ptr %err)\n",
                        kst, kpa, kla, size_ty_, jkeys.size(), intern_str(sm->name), size_ty_, sm->name.size());
                }
                fn_body_ << std::format("  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n  ret i32 1\n{}:\n",
                    kok, kst, kok, l_kok, l_kbad, l_kbad, l_kok);
            }
            for (std::size_t i = 0; i < sm->fields.size() && i < fs.size(); ++i) {
                const auto& f = sm->fields[i];
                std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                if (jkey.empty()) continue;
                frontend::TypeId ft = resolve_type(fs[i].second);
                const bool is_opt = (tt_.get(ft).kind == frontend::TypeKind::Optional);
                frontend::TypeId base_t = is_opt ? resolve_type(tt_.get(ft).elem_type) : ft;
                std::string fh = ensure_json_parse_helper(ft, strict);
                std::string fp = fresh_reg("jfp"), fv_a = fresh_reg("jfva"), fnd8 = fresh_reg("jfnd"), fnd = fresh_reg("jfc");
                std::string fv = fresh_reg("jfv"), isn8 = fresh_reg("jisn"), go = fresh_reg("jgo");
                std::string l_parse = fresh_lbl("jf.p"), l_after = fresh_lbl("jf.a"), l_fail = fresh_lbl("jf.e");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %st_buf, i32 0, i32 {}\n", fp, ll, i);
                fn_body_ << std::format("  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = call i8 @cfire_ll_json_obj_lookup_borrowed(ptr %jv, ptr {}, {} {}, ptr {})\n",
                                        fv_a, fv_a, fnd8, intern_str(jkey), size_ty_, jkey.size(), fv_a);
                fn_body_ << std::format("  {} = icmp ne i8 {}, 0\n  {} = load ptr, ptr {}\n  {} = call i8 @cfire_ll_json_is_null(ptr {})\n  {} = select i1 {}, i8 {}, i8 1\n  %nn{} = icmp eq i8 {}, 0\n  br i1 %nn{}, label %{}, label %{}\n",
                                        fnd, fnd8, fv, fv_a, isn8, fv, go, fnd, isn8, i, go, i, l_parse, l_after);
                fn_body_ << std::format("{}:\n  %pst{} = call i32 {}(ptr {}, ptr {}, {} {}, ptr {}, ptr %err)\n  %pok{} = icmp eq i32 %pst{}, 0\n  br i1 %pok{}, label %{}, label %{}\n{}:\n",
                                        l_parse, i, fh, fv, intern_str(jkey), size_ty_, jkey.size(), fp, i, i, i, l_after, l_fail, l_fail);
                if (type_needs_drop(t)) emit_drop_ptr("%st_buf", t, {});
                fn_body_ << std::format("  ret i32 1\n{}:\n", l_after);
                if (f.validation.has_rules) {
                    const auto& vr = f.validation;
                    std::string l_vok = fresh_lbl("jv.ok"), l_vbad = fresh_lbl("jv.bad"), l_vdone = fresh_lbl("jv.done");
                    std::string vptr = fp;
                    if (is_opt) {
                        std::string tp = fresh_reg("jvtp"), tv = fresh_reg("jvtv"), hc = fresh_reg("jvhc");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                                tp, llvm_type(ft), fp, tv, tp, hc, tv, hc, l_vok, l_vdone, l_vok);
                        vptr = fresh_reg("jvvp");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", vptr, llvm_type(ft), fp);
                    }
                    auto fail_if = [&](const std::string& cond_reg, const std::string& msg) {
                        std::string l_nxt = fresh_lbl("jvn");
                        fn_body_ << std::format("  br i1 {}, label %{}, label %{}\n{}:\n", cond_reg, l_vbad, l_nxt, l_vbad);
                        set_err_lit(msg);
                        if (type_needs_drop(t)) emit_drop_ptr("%st_buf", t, {});
                        fn_body_ << std::format("  ret i32 1\n{}:\n", l_nxt);
                        l_vbad = fresh_lbl("jv.bad");
                    };
                    std::string bll = llvm_type(base_t);
                    if (vr.has_min && (is_int_kind(tt_.get(base_t).kind) || is_float_kind(tt_.get(base_t).kind))) {
                        std::string vv = fresh_reg("jvv"), cmp = fresh_reg("jvc");
                        fn_body_ << std::format("  {} = load {}, ptr {}\n", vv, bll, vptr);
                        if (is_float_kind(tt_.get(base_t).kind)) fn_body_ << std::format("  {} = fcmp olt {} {}, {}\n", cmp, bll, vv, std::stod(vr.min_raw));
                        else fn_body_ << std::format("  {} = icmp {} {} {}, {}\n", cmp, is_signed_int_kind(tt_.get(base_t).kind) ? "slt" : "ult", bll, vv, vr.min_raw);
                        fail_if(cmp, std::format("validation failed for field '{}': value below min {}", jkey, vr.min_raw));
                    }
                    if (vr.has_max && (is_int_kind(tt_.get(base_t).kind) || is_float_kind(tt_.get(base_t).kind))) {
                        std::string vv = fresh_reg("jvv"), cmp = fresh_reg("jvc");
                        fn_body_ << std::format("  {} = load {}, ptr {}\n", vv, bll, vptr);
                        if (is_float_kind(tt_.get(base_t).kind)) fn_body_ << std::format("  {} = fcmp ogt {} {}, {}\n", cmp, bll, vv, std::stod(vr.max_raw));
                        else fn_body_ << std::format("  {} = icmp {} {} {}, {}\n", cmp, is_signed_int_kind(tt_.get(base_t).kind) ? "sgt" : "ugt", bll, vv, vr.max_raw);
                        fail_if(cmp, std::format("validation failed for field '{}': value exceeds max {}", jkey, vr.max_raw));
                    }
                    if ((vr.non_empty || vr.has_min_len || vr.has_max_len) && (is_str_owned_type(base_t) || is_slice_like_type(base_t))) {
                        std::string lp = fresh_reg("jvlp"), ln = fresh_reg("jvl");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = load {}, ptr {}\n", lp, bll, vptr, ln, size_ty_, lp);
                        if (vr.non_empty) {
                            std::string cmp = fresh_reg("jvc");
                            fn_body_ << std::format("  {} = icmp eq {} {}, 0\n", cmp, size_ty_, ln);
                            fail_if(cmp, std::format("validation failed for field '{}': must not be empty", jkey));
                        }
                        if (vr.has_min_len) {
                            std::string cmp = fresh_reg("jvc");
                            fn_body_ << std::format("  {} = icmp ult {} {}, {}\n", cmp, size_ty_, ln, vr.min_len);
                            fail_if(cmp, std::format("validation failed for field '{}': length below min_len {}", jkey, vr.min_len));
                        }
                        if (vr.has_max_len) {
                            std::string cmp = fresh_reg("jvc");
                            fn_body_ << std::format("  {} = icmp ugt {} {}, {}\n", cmp, size_ty_, ln, vr.max_len);
                            fail_if(cmp, std::format("validation failed for field '{}': length exceeds max_len {}", jkey, vr.max_len));
                        }
                    }
                    if (is_opt) fn_body_ << std::format("  br label %{}\n{}:\n", l_vdone, l_vdone);
                }
            }
            if (type_needs_drop(t)) emit_drop_ptr("%out", t, {});
            fn_body_ << std::format("  %sres = load {}, ptr %st_buf\n  store {} %sres, ptr %out\n  ret i32 0\n", ll, ll);
        } else if (const auto* em = find_enum_meta(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_is_string", "declare i8 @cfire_ll_json_is_string(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_json_as_str_view", "declare void @cfire_ll_json_as_str_view(ptr, ptr, ptr)");
            fn_body_ << "  %iss = call i8 @cfire_ll_json_is_string(ptr %jv)\n  %sc = icmp ne i8 %iss, 0\n  br i1 %sc, label %j.es, label %j.ebad\nj.ebad:\n";
            set_err_lit("expected json string for enum");
            fn_body_ << std::format("  ret i32 1\nj.es:\n  %pa = alloca ptr\n  %na = alloca {}\n  call void @cfire_ll_json_as_str_view(ptr %jv, ptr %pa, ptr %na)\n  %sp = load ptr, ptr %pa\n  %sn = load {}, ptr %na\n", size_ty_, size_ty_);
            for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                const auto& v = em->variants[vi];
                fn_body_ << std::format("  %e{} = call i8 @cfire_ll_str_eq(ptr %sp, {} %sn, ptr {}, {} {})\n  %m{} = icmp ne i8 %e{}, 0\n  br i1 %m{}, label %j.ev{}, label %j.en{}\nj.ev{}:\n  store i32 {}, ptr %out\n  ret i32 0\nj.en{}:\n",
                                        vi, size_ty_, intern_str(v.name), size_ty_, v.name.size(), vi, vi, vi, vi, vi, vi, v.discriminant, vi);
            }
            set_err_lit("unknown enum variant");
            fn_body_ << "  ret i32 1\n";
        } else {
            set_err_lit("unsupported type in json.parse");
            fn_body_ << "  ret i32 1\n";
        }

        body_ss_ << std::format("define internal i32 {}(ptr %jv, ptr %kp, {} %kn, ptr %out, ptr %err) {{\nentry:\n", hname, size_ty_);
        body_ss_ << fn_body_.str() << "}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
    }

    void emit_json_stringify_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_; auto saved_lbl = next_lbl_; auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        auto append_lit = [&](std::string_view lit) {
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_bytes(ptr %buf, ptr {}, {} {})\n",
                                    intern_str(lit), size_ty_, lit.size());
        };
        const auto& td = tt_.get(t);
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_stringify_dynamic", "declare void @cfire_ll_json_stringify_dynamic(ptr, i32, ptr)");
            fn_body_ << "  %jv = load ptr, ptr %val\n  %js = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr %js\n  call void @cfire_ll_json_stringify_dynamic(ptr %jv, i32 0, ptr %js)\n  call void @cfire_ll_fmt_buf_append_str(ptr %buf, ptr %js, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n  call void @cfire_ll_str_free(ptr %js)\n";
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId et = resolve_type(td.elem_type);
            std::string sh = ensure_json_stringify_helper(et);
            fn_body_ << std::format("  %tp = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  %h = load i8, ptr %tp\n  %c = icmp ne i8 %h, 0\n  br i1 %c, label %js.s, label %js.n\njs.n:\n", ll);
            append_lit("null");
            fn_body_ << std::format("  br label %js.d\njs.s:\n  %vp = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n  call void {}(ptr %buf, ptr %vp)\n  br label %js.d\njs.d:\n", ll, sh);
        } else if (is_any_str_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_escape_string", std::format("declare void @cfire_ll_json_escape_string(ptr, {}, ptr)", size_ty_));
            append_lit("\"");
            fn_body_ << std::format("  %sv = load {}, ptr %val\n  %sp = extractvalue {} %sv, 0\n  %sn = extractvalue {} %sv, 1\n  %es = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr %es\n  call void @cfire_ll_json_escape_string(ptr %sp, {} %sn, ptr %es)\n  call void @cfire_ll_fmt_buf_append_str(ptr %buf, ptr %es, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n  call void @cfire_ll_str_free(ptr %es)\n",
                                    ll, ll, ll, size_ty_);
            append_lit("\"");
        } else if (td.kind == frontend::TypeKind::Bool) {
            fn_body_ << "  %b = load i1, ptr %val\n  br i1 %b, label %jt, label %jf\njt:\n";
            append_lit("true");
            fn_body_ << "  br label %jd\njf:\n";
            append_lit("false");
            fn_body_ << "  br label %jd\njd:\n";
        } else if (is_float_kind(td.kind)) {
            fn_body_ << std::format("  %fv = load {}, ptr %val\n", ll);
            if (td.kind == frontend::TypeKind::Float32) {
                fn_body_ << "  call void @cfire_ll_fmt_buf_append_f32(ptr %buf, float %fv, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n";
            } else {
                fn_body_ << "  call void @cfire_ll_fmt_buf_append_f64(ptr %buf, double %fv, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n";
            }
        } else if (is_signed_int_kind(td.kind)) {
            std::string iv = fresh_reg("iv");
            fn_body_ << std::format("  {} = load {}, ptr %val\n", iv, ll);
            std::string v64 = coerce_to_i64(iv, t);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_i64(ptr %buf, i64 {}, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n", v64);
        } else if (is_unsigned_int_kind(td.kind)) {
            std::string uv = fresh_reg("uv");
            fn_body_ << std::format("  {} = load {}, ptr %val\n", uv, ll);
            std::string v64 = coerce_to_i64(uv, t);
            fn_body_ << std::format("  call void @cfire_ll_fmt_buf_append_u64(ptr %buf, i64 {}, i8 32, i8 0, i8 0, i8 0, i8 0, i8 0, i32 -1, i32 -1)\n", v64);
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = resolve_type(td.elem_type);
            std::string el_ll = llvm_type(el_t);
            std::string sh = ensure_json_stringify_helper(el_t);
            append_lit("[");
            fn_body_ << std::format("  %bp = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 0\n  %base = load ptr, ptr %bp\n  %lp = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 1\n  %len = load {}, ptr %lp\n  %ia = alloca {}\n  store {} 0, ptr %ia\n  br label %js.h\njs.h:\n",
                                    size_ty_, size_ty_, size_ty_);
            fn_body_ << std::format("  %ci = load {}, ptr %ia\n  %lt = icmp ult {} %ci, %len\n  br i1 %lt, label %js.b, label %js.d\njs.b:\n  %g0 = icmp ugt {} %ci, 0\n  br i1 %g0, label %js.sep, label %js.el\njs.sep:\n",
                                    size_ty_, size_ty_, size_ty_);
            append_lit(",");
            fn_body_ << std::format("  br label %js.el\njs.el:\n  %ep = getelementptr inbounds {}, ptr %base, {} %ci\n  call void {}(ptr %buf, ptr %ep)\n  %ni = add {} %ci, 1\n  store {} %ni, ptr %ia\n  br label %js.h\njs.d:\n",
                                    el_ll, size_ty_, sh, size_ty_, size_ty_);
            append_lit("]");
        } else if (const auto* sm = find_struct_meta(t)) {
            append_lit("{");
            auto fs = concrete_struct_fields(t);
            bool first = true;
            for (std::size_t i = 0; i < sm->fields.size() && i < fs.size(); ++i) {
                const auto& f = sm->fields[i];
                std::string jkey = (f.json_key == "-") ? std::string{} : (!f.json_key.empty() ? f.json_key : f.name);
                if (jkey.empty()) continue;
                std::string sh = ensure_json_stringify_helper(fs[i].second);
                std::string fp = fresh_reg("jsfp");
                append_lit((first ? "\"" : ",\"") + llvm_json_escape_str(jkey) + "\":");
                first = false;
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n  call void {}(ptr %buf, ptr {})\n", fp, ll, i, sh, fp);
            }
            append_lit("}");
        } else if (const auto* em = find_enum_meta(t)) {
            fn_body_ << "  %dv = load i32, ptr %val\n  switch i32 %dv, label %je.d [\n";
            for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                fn_body_ << std::format("    i32 {}, label %je.v{}\n", em->variants[vi].discriminant, vi);
            }
            fn_body_ << "  ]\n";
            for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                fn_body_ << std::format("je.v{}:\n", vi);
                append_lit("\"" + llvm_json_escape_str(em->variants[vi].name) + "\"");
                fn_body_ << "  br label %je.end\n";
            }
            fn_body_ << "je.d:\n";
            append_lit("\"\"");
            fn_body_ << "  br label %je.end\nje.end:\n";
        } else {
            append_lit("null");
        }

        body_ss_ << std::format("define internal void {}(ptr %buf, ptr %val) {{\nentry:\n", hname);
        body_ss_ << fn_body_.str() << "  ret void\n}\n\n";
        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg; next_lbl_ = saved_lbl; current_sp_id_ = saved_sp;
    }

    auto build_json_schema_string(frontend::TypeId t, std::unordered_set<std::uint32_t>& visiting) const -> std::string {
        return mir_queries::build_json_schema_string(
            tt_,
            t,
            visiting,
            [this](frontend::TypeId tid) { return resolve_type(tid); },
            [this](frontend::TypeId tid) { return is_json_value_type(tid); },
            [this](frontend::TypeId tid) { return find_enum_meta(tid); },
            [this](frontend::TypeId tid) { return find_struct_meta(tid); },
            true);
    }

    void emit_json_direct_call(
        std::string_view sn,
        const std::vector<frontend::TypeId>& type_args,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        if (sn == "cfire::json::escape_string" && !args.empty()) {
            extern_c_decls_.try_emplace("cfire_ll_json_escape_string", std::format("declare void @cfire_ll_json_escape_string(ptr, {}, ptr)", size_ty_));
            auto [sp, sl] = str_data_and_len(args[0], span);
            std::string op = fresh_reg("jeo"), ov = fresh_reg("jev");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n  call void @cfire_ll_json_escape_string(ptr {}, {} {}, ptr {}){}\n",
                                    op, op, sp, size_ty_, sl, op, dbg);
            if (dest) fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", ov, op, ov, emit_place_ptr(*dest, span, true));
            return;
        }
        if (sn == "cfire::json::parse_dynamic" && !args.empty() && dest) {
            extern_c_decls_.try_emplace("cfire_ll_json_parse_dynamic", std::format("declare i32 @cfire_ll_json_parse_dynamic(ptr, {}, ptr, ptr)", size_ty_));
            auto [sp, sl] = str_data_and_len(args[0], span);
            std::string dp = emit_place_ptr(*dest, span, true), rll = llvm_type(place_type(*dest));
            std::string okp = fresh_reg("jpdok"), ep = fresh_reg("jpde"), st = fresh_reg("jpds"), isok = fresh_reg("jpdi"), ok8 = fresh_reg("jpd8"), tp = fresh_reg("jpdt");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 2\n", rll, dp, okp, rll, dp, ep, rll, dp);
            fn_body_ << std::format("  {} = call i32 @cfire_ll_json_parse_dynamic(ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                    st, sp, size_ty_, sl, okp, ep, dbg, isok, st, ok8, isok, tp, rll, dp, ok8, tp);
            return;
        }
        if (sn == "cfire::json::stringify_dynamic" && !args.empty()) {
            extern_c_decls_.try_emplace("cfire_ll_json_stringify_dynamic", "declare void @cfire_ll_json_stringify_dynamic(ptr, i32, ptr)");
            std::string jv = emit_operand(args[0], operand_type(args[0]), span);
            std::string ind = (args.size() >= 2) ? coerce_val(emit_operand(args[1], frontend::TypeId::Int32(), span), operand_type(args[1]), frontend::TypeId::Int32(), span) : "0";
            std::string op = fresh_reg("jsdo"), ov = fresh_reg("jsdv");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  store %cfire.str zeroinitializer, ptr {}\n  call void @cfire_ll_json_stringify_dynamic(ptr {}, i32 {}, ptr {}){}\n", op, op, jv, ind, op, dbg);
            if (dest) fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", ov, op, ov, emit_place_ptr(*dest, span, true));
            return;
        }
        if (sn == "cfire::json::schema" && dest) {
            frontend::TypeId tt = (!type_args.empty() && type_args[0].is_valid()) ? type_args[0] : frontend::TypeId::Unknown();
            std::unordered_set<std::uint32_t> vis;
            std::string sch = build_json_schema_string(tt, vis);
            std::string sp = fresh_reg("jscp"), sv = fresh_reg("jscv");
            fn_body_ << std::format("  {} = alloca %cfire.str\n  call void @cfire_ll_str_from_lit(ptr {}, {} {}, ptr {})\n  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n",
                                    sp, intern_str(sch), size_ty_, sch.size(), sp, sv, sp, sv, emit_place_ptr(*dest, span, true));
            return;
        }
        if (sn == "cfire::json::stringify" && !args.empty()) {
            frontend::TypeId tt = (!type_args.empty() && type_args[0].is_valid()) ? resolve_type(type_args[0]) : resolve_type(operand_type(args[0]));
            std::string ll = llvm_type(tt);
            std::string sh = ensure_json_stringify_helper(tt);
            std::string av = emit_operand(args[0], tt, span);
            std::string vp = fresh_reg("jsv"), bp = fresh_reg("jsb"), op = fresh_reg("jso"), ov = fresh_reg("jsr");
            fn_body_ << std::format("  {} = alloca {}\n  store {} {}, ptr {}\n  {} = alloca %cfire.fmt_buf\n  call void @cfire_ll_fmt_buf_init(ptr {})\n  call void {}(ptr {}, ptr {}){}\n  {} = alloca %cfire.str\n  call void @cfire_ll_fmt_buf_finish(ptr {}, ptr {})\n",
                                    vp, ll, ll, av, vp, bp, bp, sh, bp, vp, dbg, op, bp, op);
            if (dest) fn_body_ << std::format("  {} = load %cfire.str, ptr {}\n  store %cfire.str {}, ptr {}\n", ov, op, ov, emit_place_ptr(*dest, span, true));
            return;
        }
        if ((sn == "cfire::json::parse" || sn == "cfire::json::parse_strict") && !args.empty() && dest) {
            const bool is_strict_json = (sn == "cfire::json::parse_strict");
            extern_c_decls_.try_emplace("cfire_ll_json_parse_dynamic", std::format("declare i32 @cfire_ll_json_parse_dynamic(ptr, {}, ptr, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_ll_json_release", "declare void @cfire_ll_json_release(ptr)");
            frontend::TypeId dst_t = place_type(*dest);
            frontend::TypeId tt = (!type_args.empty() && type_args[0].is_valid()) ? resolve_type(type_args[0])
                : ((tt_.get(dst_t).kind == frontend::TypeKind::Fallible) ? resolve_type(tt_.unwrap_fallible(dst_t)) : frontend::TypeId::Unknown());
            if (tt_.get(dst_t).kind == frontend::TypeKind::Fallible) {
                frontend::TypeId unwrap_t = resolve_type(tt_.unwrap_fallible(dst_t));
                if (unwrap_t.is_valid() && !unwrap_t.is_unknown() &&
                    !is_json_value_type(tt) && !find_struct_meta(tt) && !find_enum_meta(tt) &&
                    (is_json_value_type(unwrap_t) || find_struct_meta(unwrap_t) || find_enum_meta(unwrap_t))) {
                    tt = unwrap_t;
                }
            }
            auto [sp, sl] = is_slice_like_type(operand_type(args[0]))
                ? [&]() {
                      std::string vv = emit_operand(args[0], operand_type(args[0]), span);
                      std::string p = fresh_reg("jpbp"), n = fresh_reg("jpbl");
                      fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n", p, vv, n, vv);
                      return std::pair<std::string, std::string>{p, n};
                  }()
                : str_data_and_len(args[0], span);
            std::string dp = emit_place_ptr(*dest, span, true), rll = llvm_type(dst_t);
            std::string okp = fresh_reg("jpok"), ep = fresh_reg("jpe");
            fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 2\n", rll, dp, okp, rll, dp, ep, rll, dp);
            if (is_json_value_type(tt)) {
                std::string st = fresh_reg("jpst"), isok = fresh_reg("jpi"), ok8 = fresh_reg("jp8"), tp = fresh_reg("jpt");
                fn_body_ << std::format("  {} = call i32 @cfire_ll_json_parse_dynamic(ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
                                        st, sp, size_ty_, sl, okp, ep, dbg, isok, st, ok8, isok, tp, rll, dp, ok8, tp);
            } else {
                std::string fh = ensure_json_parse_helper(tt, is_strict_json);
                std::string root_a = fresh_reg("jrta"), st1 = fresh_reg("jps1"), ok1 = fresh_reg("jpo1");
                std::string l_dec = fresh_lbl("jp.dec"), l_d = fresh_lbl("jp.d"), l_ok = fresh_lbl("jp.ok");
                fn_body_ << std::format("  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = call i32 @cfire_ll_json_parse_dynamic(ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                        root_a, root_a, st1, sp, size_ty_, sl, root_a, ep, dbg, ok1, st1, ok1, l_dec, l_d, l_dec);
                std::string rv = fresh_reg("jrtv"), st2 = fresh_reg("jps2"), ok2 = fresh_reg("jpo2"), tp = fresh_reg("jpt");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  {} = call i32 {}(ptr {}, ptr null, {} 0, ptr {}, ptr {})\n  call void @cfire_ll_json_release(ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  br label %{}\n{}:\n",
                                        rv, root_a, st2, fh, rv, size_ty_, okp, ep, root_a, ok2, st2, ok2, l_ok, l_d, l_ok, tp, rll, dp, tp, l_d, l_d);
            }
            return;
        }
        record_error(std::format("unsupported json function '{}' in --backend=llvm", sn));
    }

    // -----------------------------------------------------------------------
    // ext:db/sqlite lowering (Wave 8B-2e)
    // -----------------------------------------------------------------------

    auto fallible_err_idx(frontend::TypeId ft) const -> int {
        frontend::TypeId ok_t = tt_.unwrap_fallible(ft);
        return (!ok_t.is_valid() || tt_.get(ok_t).kind == frontend::TypeKind::Void) ? 1 : 2;
    }

    auto sqlite_conn_addr(const ir::MirOperand& op, const ir::IrSpan& span) -> std::string {
        if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) return cur_locals_.at(cp->local).alloca_name;
        if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) return cur_locals_.at(mv->local).alloca_name;
        if (const auto* mb = std::get_if<ir::MirOpMutBorrow>(&op)) return cur_locals_.at(mb->local).alloca_name;
        if (const auto* br = std::get_if<ir::MirOpBorrow>(&op)) return cur_locals_.at(br->local).alloca_name;
        if (const auto* pr = std::get_if<ir::MirOpPlaceRead>(&op)) return emit_place_ptr(pr->place, span);
        if (const auto* gs = std::get_if<ir::MirOpGlobalSym>(&op)) return global_ir_name(gs->sym);
        std::string tmp = fresh_reg("sqtmp");
        std::string val = emit_operand(op, operand_type(op), span);
        fn_body_ << std::format("  {} = alloca ptr\n  store ptr {}, ptr {}\n", tmp, val, tmp);
        return tmp;
    }

    auto sqlite_key_bytes(const ir::MirOperand& op, const ir::IrSpan& span) -> std::tuple<std::string, std::string, int> {
        frontend::TypeId kt = resolve_type(operand_type(op));
        if (is_any_str_type(kt)) {
            auto [kp, kl] = str_data_and_len(op, span);
            return {kp, kl, 0};
        }
        std::string kv = emit_operand(op, kt, span);
        std::string kp = fresh_reg("sqkp"), kl = fresh_reg("sqkl");
        fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n", kp, kv, kl, kv);
        return {kp, kl, 1};
    }

    void emit_sqlite_direct_call(
        std::string_view sn,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        if (!dest || args.empty()) {
            record_error(std::format("unsupported sqlite function '{}' in --backend=llvm", sn));
            return;
        }
        frontend::TypeId dst_t = place_type(*dest);
        std::string dp = emit_place_ptr(*dest, span, true);
        std::string rll = llvm_type(dst_t);
        int eidx = fallible_err_idx(dst_t);
        std::string okp = fresh_reg("sqook"), ep = fresh_reg("sqoe");
        fn_body_ << std::format(
            "  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
            rll, dp, okp, rll, dp, ep, rll, dp, eidx);
        auto [pp, pl] = str_data_and_len(args[0], span);
        std::string st = fresh_reg("sqost");
        if (sn == "cfire::sqlite::open") {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_open",
                std::format("declare i32 @cfire_ll_sqlite_open(ptr, {}, ptr, ptr)", size_ty_));
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_open(ptr {}, {} {}, ptr {}, ptr {}){}\n",
                st, pp, size_ty_, pl, okp, ep, dbg);
        } else if (sn == "cfire::sqlite::open_encrypted") {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_open_encrypted",
                std::format("declare i32 @cfire_ll_sqlite_open_encrypted(ptr, {}, ptr, {}, i8, ptr, ptr)", size_ty_, size_ty_));
            std::string kp, kl;
            int is_hex = 0;
            if (args.size() > 1) {
                std::tie(kp, kl, is_hex) = sqlite_key_bytes(args[1], span);
            } else {
                kp = intern_str("");
                kl = "0";
                is_hex = 0;
            }
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_open_encrypted(ptr {}, {} {}, ptr {}, {} {}, i8 {}, ptr {}, ptr {}){}\n",
                st, pp, size_ty_, pl, kp, size_ty_, kl, is_hex, okp, ep, dbg);
        } else {
            record_error(std::format("unsupported sqlite function '{}' in --backend=llvm", sn));
            return;
        }
        std::string isok = fresh_reg("sqoi"), ok8 = fresh_reg("sqo8"), tp = fresh_reg("sqot");
        fn_body_ << std::format(
            "  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 {}, ptr {}\n",
            isok, st, ok8, isok, tp, rll, dp, ok8, tp);
    }

    void emit_sqlite_bind_args(
        const std::string& stmt_v,
        const std::vector<ir::MirOperand>& args,
        std::size_t start_idx,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        int bind_idx = 1;
        for (std::size_t ai = start_idx; ai < args.size(); ++ai, ++bind_idx) {
            frontend::TypeId at = resolve_type(operand_type(args[ai]));
            const auto& atd = tt_.get(at);
            frontend::TypeId uat = unwrap_borrows(at);
            const auto& uatd = tt_.get(uat);
            if (is_any_str_type(at)) {
                extern_c_decls_.try_emplace(
                    "cfire_ll_sqlite_bind_text",
                    std::format("declare void @cfire_ll_sqlite_bind_text(ptr, i32, ptr, {})", size_ty_));
                auto [sp, sl] = str_data_and_len(args[ai], span);
                fn_body_ << std::format(
                    "  call void @cfire_ll_sqlite_bind_text(ptr {}, i32 {}, ptr {}, {} {}){}\n",
                    stmt_v, bind_idx, sp, size_ty_, sl, dbg);
            } else if (uat == frontend::TypeId::Bool()) {
                extern_c_decls_.try_emplace("cfire_sqlite_bind_i32", "declare void @cfire_sqlite_bind_i32(ptr, i32, i32)");
                std::string av = emit_operand(args[ai], frontend::TypeId::Bool(), span);
                std::string v32 = fresh_reg("sqb");
                fn_body_ << std::format(
                    "  {} = zext i1 {} to i32\n  call void @cfire_sqlite_bind_i32(ptr {}, i32 {}, i32 {}){}\n",
                    v32, av, stmt_v, bind_idx, v32, dbg);
            } else if (uatd.kind == frontend::TypeKind::Float32 || uatd.kind == frontend::TypeKind::Float64) {
                extern_c_decls_.try_emplace("cfire_sqlite_bind_f64", "declare void @cfire_sqlite_bind_f64(ptr, i32, double)");
                std::string av = coerce_val(emit_operand(args[ai], uat, span), uat, frontend::TypeId::Float64(), span);
                fn_body_ << std::format(
                    "  call void @cfire_sqlite_bind_f64(ptr {}, i32 {}, double {}){}\n",
                    stmt_v, bind_idx, av, dbg);
            } else if (uatd.kind == frontend::TypeKind::Slice) {
                extern_c_decls_.try_emplace(
                    "cfire_ll_sqlite_bind_blob",
                    std::format("declare void @cfire_ll_sqlite_bind_blob(ptr, i32, ptr, {})", size_ty_));
                frontend::TypeId el = resolve_type(elem_type_of_seq(uat));
                std::string av = emit_operand(args[ai], uat, span);
                std::string bp = fresh_reg("sqbp"), bl = fresh_reg("sqbl");
                fn_body_ << std::format("  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n", bp, av, bl, av);
                std::string nbytes = bl;
                if (el == frontend::TypeId::Float32()) {
                    nbytes = fresh_reg("sqbn");
                    fn_body_ << std::format("  {} = shl {} {}, 2\n", nbytes, size_ty_, bl);
                }
                fn_body_ << std::format(
                    "  call void @cfire_ll_sqlite_bind_blob(ptr {}, i32 {}, ptr {}, {} {}){}\n",
                    stmt_v, bind_idx, bp, size_ty_, nbytes, dbg);
            } else if (atd.kind == frontend::TypeKind::Int8 || atd.kind == frontend::TypeKind::Int16 ||
                       atd.kind == frontend::TypeKind::Int32 || atd.kind == frontend::TypeKind::Uint8 ||
                       atd.kind == frontend::TypeKind::Uint16 || atd.kind == frontend::TypeKind::Byte ||
                       uatd.kind == frontend::TypeKind::Int8 || uatd.kind == frontend::TypeKind::Int16 ||
                       uatd.kind == frontend::TypeKind::Int32 || uatd.kind == frontend::TypeKind::Uint8 ||
                       uatd.kind == frontend::TypeKind::Uint16 || uatd.kind == frontend::TypeKind::Byte) {
                extern_c_decls_.try_emplace("cfire_sqlite_bind_i32", "declare void @cfire_sqlite_bind_i32(ptr, i32, i32)");
                std::string av = coerce_val(emit_operand(args[ai], uat, span), uat, frontend::TypeId::Int32(), span);
                fn_body_ << std::format(
                    "  call void @cfire_sqlite_bind_i32(ptr {}, i32 {}, i32 {}){}\n",
                    stmt_v, bind_idx, av, dbg);
            } else {
                extern_c_decls_.try_emplace("cfire_sqlite_bind_i64", "declare void @cfire_sqlite_bind_i64(ptr, i32, i64)");
                std::string av = coerce_val(emit_operand(args[ai], uat, span), uat, frontend::TypeId::Int64(), span);
                fn_body_ << std::format(
                    "  call void @cfire_sqlite_bind_i64(ptr {}, i32 {}, i64 {}){}\n",
                    stmt_v, bind_idx, av, dbg);
            }
        }
    }

    void emit_sqlite_map_row(
        frontend::TypeId row_t,
        const ir::MirStructMeta* sm,
        const std::string& stmt_v,
        const std::string& row_slot_ptr,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::string row_ll = llvm_type(row_t);
        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n", row_ll, row_slot_ptr);
        if (!sm) return;
        std::string memcpy_nm = std::format("llvm.memcpy.p0.p0.{}", size_ty_);
        int col = 0;
        for (std::size_t fidx = 0; fidx < sm->fields.size(); ++fidx) {
            const auto& f = sm->fields[fidx];
            if (f.db_column.empty()) continue;
            frontend::TypeId ft = resolve_type(f.type);
            const auto& ftd = tt_.get(ft);
            std::string fp = fresh_reg("sqrf");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, row_ll, row_slot_ptr, fidx);
            if (ftd.kind == frontend::TypeKind::Slice) {
                extern_c_decls_.try_emplace("cfire_ll_sqlite_column_bytes", "declare void @cfire_ll_sqlite_column_bytes(ptr, i32, ptr)");
                extern_c_decls_.try_emplace("cfire_owned_bytes_free", "declare void @cfire_owned_bytes_free(ptr)");
                extern_c_decls_.try_emplace(
                    memcpy_nm,
                    std::format("declare void @{}(ptr noalias writeonly, ptr noalias readonly, {}, i1 immarg)", memcpy_nm, size_ty_));
                frontend::TypeId el = resolve_type(elem_type_of_seq(ft));
                std::string ba = fresh_reg("sqba"), bv = fresh_reg("sqbv"), bp = fresh_reg("sqbbp"), bl = fresh_reg("sqbbl");
                fn_body_ << std::format(
                    "  {} = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr {}\n  call void @cfire_ll_sqlite_column_bytes(ptr {}, i32 {}, ptr {}){}\n",
                    ba, ba, stmt_v, col, ba, dbg);
                fn_body_ << std::format(
                    "  {} = load %cfire.vec, ptr {}\n  {} = extractvalue %cfire.vec {}, 0\n  {} = extractvalue %cfire.vec {}, 1\n",
                    bv, ba, bp, bv, bl, bv);
                std::string cnt = bl, nbytes = bl;
                std::size_t esz = 1, eal = 1;
                if (el == frontend::TypeId::Float32()) {
                    esz = 4; eal = 4;
                    cnt = fresh_reg("sqfc");
                    nbytes = fresh_reg("sqfn");
                    fn_body_ << std::format("  {} = udiv {} {}, 4\n  {} = mul {} {}, 4\n", cnt, size_ty_, bl, nbytes, size_ty_, cnt);
                }
                fn_body_ << std::format(
                    "  call void @cfire_ll_vec_init_cap(ptr {}, {} {}, {} {}, {} {}, {} {})\n",
                    fp, size_ty_, esz, size_ty_, eal, size_ty_, cnt, size_ty_, cnt);
                std::string has_n = fresh_reg("sqhn"), has_p = fresh_reg("sqhp"), docp = fresh_reg("sqdc");
                std::string l_cp = fresh_lbl("sqmc.c"), l_d = fresh_lbl("sqmc.d");
                fn_body_ << std::format(
                    "  {} = icmp ugt {} {}, 0\n  {} = icmp ne ptr {}, null\n  {} = and i1 {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                    has_n, size_ty_, nbytes, has_p, bp, docp, has_n, has_p, docp, l_cp, l_d, l_cp);
                std::string dstp = fresh_reg("sqdp");
                fn_body_ << std::format(
                    "  {} = load ptr, ptr {}\n  call void @{}(ptr {}, ptr {}, {} {}, i1 false)\n  br label %{}\n{}:\n  call void @cfire_owned_bytes_free(ptr {})\n",
                    dstp, fp, memcpy_nm, dstp, bp, size_ty_, nbytes, l_d, l_d, ba);
            } else if (ft == frontend::TypeId::Uint64() || ft == frontend::TypeId::Usize() ||
                       ft == frontend::TypeId::Int64() || ft == frontend::TypeId::Isize()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_i64", "declare i64 @cfire_sqlite_column_i64(ptr, i32)");
                std::string v = fresh_reg("sqi64");
                fn_body_ << std::format("  {} = call i64 @cfire_sqlite_column_i64(ptr {}, i32 {}){}\n", v, stmt_v, col, dbg);
                std::string cv = coerce_val(v, frontend::TypeId::Int64(), ft, span);
                fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(ft), cv, fp);
            } else if (ft == frontend::TypeId::Int32() || ft == frontend::TypeId::Int16() ||
                       ft == frontend::TypeId::Int8() || ft == frontend::TypeId::Uint32() ||
                       ft == frontend::TypeId::Uint16() || ft == frontend::TypeId::Uint8() ||
                       ft == frontend::TypeId::Byte()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_i32", "declare i32 @cfire_sqlite_column_i32(ptr, i32)");
                std::string v = fresh_reg("sqi32");
                fn_body_ << std::format("  {} = call i32 @cfire_sqlite_column_i32(ptr {}, i32 {}){}\n", v, stmt_v, col, dbg);
                std::string cv = coerce_val(v, frontend::TypeId::Int32(), ft, span);
                fn_body_ << std::format("  store {} {}, ptr {}\n", llvm_type(ft), cv, fp);
            } else if (ft == frontend::TypeId::Float64()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_f64", "declare double @cfire_sqlite_column_f64(ptr, i32)");
                std::string v = fresh_reg("sqf64");
                fn_body_ << std::format("  {} = call double @cfire_sqlite_column_f64(ptr {}, i32 {}){}\n  store double {}, ptr {}\n", v, stmt_v, col, dbg, v, fp);
            } else if (ft == frontend::TypeId::Float32()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_f64", "declare double @cfire_sqlite_column_f64(ptr, i32)");
                std::string v = fresh_reg("sqf64d"), vf = fresh_reg("sqf32");
                fn_body_ << std::format("  {} = call double @cfire_sqlite_column_f64(ptr {}, i32 {}){}\n  {} = fptrunc double {} to float\n  store float {}, ptr {}\n", v, stmt_v, col, dbg, vf, v, vf, fp);
            } else if (ft == frontend::TypeId::Bool()) {
                extern_c_decls_.try_emplace("cfire_sqlite_column_i32", "declare i32 @cfire_sqlite_column_i32(ptr, i32)");
                std::string v = fresh_reg("sqbi"), vb = fresh_reg("sqbb");
                fn_body_ << std::format("  {} = call i32 @cfire_sqlite_column_i32(ptr {}, i32 {}){}\n  {} = icmp ne i32 {}, 0\n  store i1 {}, ptr {}\n", v, stmt_v, col, dbg, vb, v, vb, fp);
            } else {
                extern_c_decls_.try_emplace("cfire_ll_sqlite_column_str", "declare void @cfire_ll_sqlite_column_str(ptr, i32, ptr)");
                fn_body_ << std::format("  call void @cfire_ll_sqlite_column_str(ptr {}, i32 {}, ptr {}){}\n", stmt_v, col, fp, dbg);
            }
            ++col;
        }
    }

    void emit_sqlite_method_call(
        frontend::TypeId /*rt*/,
        const std::string& m,
        const std::vector<frontend::TypeId>& type_args,
        const ir::MirOperand& recv,
        const std::vector<ir::MirOperand>& args,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        std::string conn_a = sqlite_conn_addr(recv, span);
        if (m == "close") {
            extern_c_decls_.try_emplace("cfire_sqlite_close", "declare void @cfire_sqlite_close(ptr)");
            std::string p = fresh_reg("sqcp"), nn = fresh_reg("sqcn");
            std::string l_c = fresh_lbl("sqc.c"), l_d = fresh_lbl("sqc.d");
            fn_body_ << std::format(
                "  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_sqlite_close(ptr {}){}\n  br label %{}\n{}:\n",
                p, conn_a, conn_a, nn, p, nn, l_c, l_d, l_c, p, dbg, l_d, l_d);
            return;
        }
        std::string dbp = fresh_reg("sqdb");
        fn_body_ << std::format("  {} = load ptr, ptr {}\n", dbp, conn_a);
        if (m == "has_cipher_support") {
            extern_c_decls_.try_emplace("cfire_ll_sqlite_has_cipher_support", "declare i8 @cfire_ll_sqlite_has_cipher_support(ptr)");
            std::string v = fresh_reg("sqhc"), b = fresh_reg("sqhcb");
            fn_body_ << std::format("  {} = call i8 @cfire_ll_sqlite_has_cipher_support(ptr {}){}\n  {} = icmp ne i8 {}, 0\n", v, dbp, dbg, b, v);
            if (dest) fn_body_ << std::format("  store i1 {}, ptr {}\n", b, emit_place_ptr(*dest, span, true));
            return;
        }

        frontend::TypeId dst_t = dest ? place_type(*dest) : frontend::TypeId::Unknown();
        if (!dest || !dst_t.is_valid() || tt_.get(dst_t).kind != frontend::TypeKind::Fallible) {
            record_error(std::format("unsupported sqlite method '{}' in --backend=llvm", m));
            return;
        }
        std::string dp = emit_place_ptr(*dest, span, true);
        std::string rll = llvm_type(dst_t);
        int eidx = fallible_err_idx(dst_t);
        std::string tp = fresh_reg("sqmt"), ep = fresh_reg("sqme");
        fn_body_ << std::format(
            "  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n",
            rll, dp, tp, rll, dp, ep, rll, dp, eidx);

        if (m == "exec_script" && !args.empty()) {
            auto [sp, sl] = str_data_and_len(args[0], span);
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_exec_script",
                std::format("declare i32 @cfire_ll_sqlite_exec_script(ptr, ptr, {}, ptr)", size_ty_));
            std::string st = fresh_reg("sqex"), isok = fresh_reg("sqeo"), ok8 = fresh_reg("sqe8");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_exec_script(ptr {}, ptr {}, {} {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                st, dbp, sp, size_ty_, sl, ep, dbg, isok, st, ok8, isok, ok8, tp);
            return;
        }
        if (m == "exec" && !args.empty()) {
            auto [sp, sl] = str_data_and_len(args[0], span);
            if (args.size() == 1) {
                extern_c_decls_.try_emplace(
                    "cfire_ll_sqlite_exec_raw",
                    std::format("declare i32 @cfire_ll_sqlite_exec_raw(ptr, ptr, {}, ptr)", size_ty_));
                std::string st = fresh_reg("sqex"), isok = fresh_reg("sqeo"), ok8 = fresh_reg("sqe8");
                fn_body_ << std::format(
                    "  {} = call i32 @cfire_ll_sqlite_exec_raw(ptr {}, ptr {}, {} {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                    st, dbp, sp, size_ty_, sl, ep, dbg, isok, st, ok8, isok, ok8, tp);
            } else {
                extern_c_decls_.try_emplace(
                    "cfire_ll_sqlite_prepare",
                    std::format("declare i32 @cfire_ll_sqlite_prepare(ptr, ptr, {}, ptr, ptr)", size_ty_));
                extern_c_decls_.try_emplace("cfire_sqlite_step", "declare i32 @cfire_sqlite_step(ptr, ptr, ptr, ptr)");
                extern_c_decls_.try_emplace("cfire_sqlite_finalize", "declare void @cfire_sqlite_finalize(ptr)");
                std::string sa = fresh_reg("sqsa"), ca = fresh_reg("sqca"), pst = fresh_reg("sqps"), pok = fresh_reg("sqpo");
                std::string l_b = fresh_lbl("sqex.b"), l_d = fresh_lbl("sqex.d");
                fn_body_ << std::format(
                    "  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = alloca i32\n  store i32 -1, ptr {}\n  {} = call i32 @cfire_ll_sqlite_prepare(ptr {}, ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                    sa, sa, ca, ca, pst, dbp, sp, size_ty_, sl, sa, ep, dbg, pok, pst, pok, l_b, l_d, l_b);
                std::string sv = fresh_reg("sqsv");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sa);
                emit_sqlite_bind_args(sv, args, 1, span);
                std::string sst = fresh_reg("sqss"), sok = fresh_reg("sqso"), s8 = fresh_reg("sqs8");
                fn_body_ << std::format(
                    "  {} = call i32 @cfire_sqlite_step(ptr {}, ptr {}, ptr {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n  call void @cfire_sqlite_finalize(ptr {})\n  br label %{}\n{}:\n",
                    sst, dbp, sv, ca, ep, sok, sst, s8, sok, s8, tp, sv, l_d, l_d);
            }
            return;
        }
        if (m == "query" && !args.empty()) {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_prepare",
                std::format("declare i32 @cfire_ll_sqlite_prepare(ptr, ptr, {}, ptr, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_sqlite_step", "declare i32 @cfire_sqlite_step(ptr, ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_sqlite_finalize", "declare void @cfire_sqlite_finalize(ptr)");
            frontend::TypeId ok_slice = tt_.unwrap_fallible(dst_t);
            frontend::TypeId row_t = !type_args.empty() ? resolve_type(type_args[0]) : resolve_type(elem_type_of_seq(ok_slice));
            const ir::MirStructMeta* sm = find_struct_meta(row_t);
            auto [rsz, ral] = type_size_align(row_t);
            auto [sp, sl] = str_data_and_len(args[0], span);
            std::string sa = fresh_reg("sqsa"), ra = fresh_reg("sqra"), ca = fresh_reg("sqca"), oka = fresh_reg("sqoka");
            std::string pst = fresh_reg("sqqp"), pok = fresh_reg("sqqo");
            std::string l_b = fresh_lbl("sqq.b"), l_lp = fresh_lbl("sqq.lp"), l_row = fresh_lbl("sqq.row");
            std::string l_err = fresh_lbl("sqq.err"), l_fin = fresh_lbl("sqq.fin"), l_ok = fresh_lbl("sqq.ok");
            std::string l_drop = fresh_lbl("sqq.drp"), l_d = fresh_lbl("sqq.d");
            fn_body_ << std::format(
                "  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = alloca %cfire.vec\n  store %cfire.vec zeroinitializer, ptr {}\n  {} = alloca i32\n  {} = alloca i1\n  store i1 true, ptr {}\n",
                sa, sa, ra, ra, ca, oka, oka);
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_prepare(ptr {}, ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                pst, dbp, sp, size_ty_, sl, sa, ep, dbg, pok, pst, pok, l_b, l_d, l_b);
            std::string sv = fresh_reg("sqsv");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sa);
            emit_sqlite_bind_args(sv, args, 1, span);
            fn_body_ << std::format("  br label %{}\n{}:\n", l_lp, l_lp);
            std::string sst = fresh_reg("sqqs"), sok = fresh_reg("sqqso");
            fn_body_ << std::format(
                "  store i32 -1, ptr {}\n  {} = call i32 @cfire_sqlite_step(ptr {}, ptr {}, ptr {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n",
                ca, sst, dbp, sv, ca, ep, sok, sst, sok, l_lp + "_ck", l_err);
            std::string cdv = fresh_reg("sqqc"), isrow = fresh_reg("sqqr");
            fn_body_ << std::format(
                "{}:\n  {} = load i32, ptr {}\n  {} = icmp eq i32 {}, 1\n  br i1 {}, label %{}, label %{}\n",
                l_lp + "_ck", cdv, ca, isrow, cdv, isrow, l_row, l_fin);
            fn_body_ << std::format("{}:\n  store i1 false, ptr {}\n  br label %{}\n{}:\n", l_err, oka, l_fin, l_row);
            std::string slot = fresh_reg("sqsl");
            fn_body_ << std::format("  {} = call ptr @cfire_ll_vec_push_slot(ptr {}, {} {}, {} {})\n", slot, ra, size_ty_, rsz, size_ty_, ral);
            emit_sqlite_map_row(row_t, sm, sv, slot, span);
            fn_body_ << std::format("  br label %{}\n{}:\n  call void @cfire_sqlite_finalize(ptr {})\n", l_lp, l_fin, sv);
            std::string okv = fresh_reg("sqqov");
            fn_body_ << std::format("  {} = load i1, ptr {}\n  br i1 {}, label %{}, label %{}\n{}:\n", okv, oka, okv, l_ok, l_drop, l_ok);
            std::string vecv = fresh_reg("sqqv"), okp = fresh_reg("sqqokp");
            fn_body_ << std::format(
                "  {} = load %cfire.vec, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store %cfire.vec {}, ptr {}\n  store i8 1, ptr {}\n  br label %{}\n{}:\n",
                vecv, ra, okp, rll, dp, vecv, okp, tp, l_d, l_drop);
            if (ok_slice.is_valid() && type_needs_drop(ok_slice)) {
                emit_drop_ptr(ra, ok_slice, span);
            }
            fn_body_ << std::format("  br label %{}\n{}:\n", l_d, l_d);
            return;
        }
        if ((m == "query_scalar_i64" || m == "query_scalar_f64" || m == "query_scalar_str") && !args.empty()) {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_prepare",
                std::format("declare i32 @cfire_ll_sqlite_prepare(ptr, ptr, {}, ptr, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_sqlite_step", "declare i32 @cfire_sqlite_step(ptr, ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_sqlite_finalize", "declare void @cfire_sqlite_finalize(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_sqlite_column_is_null", "declare i8 @cfire_ll_sqlite_column_is_null(ptr, i32)");
            auto [sp, sl] = str_data_and_len(args[0], span);
            std::string isnull_db = fresh_reg("sqnd");
            std::string l_cl = fresh_lbl("sqs.cl"), l_go = fresh_lbl("sqs.go"), l_b = fresh_lbl("sqs.b");
            std::string l_st = fresh_lbl("sqs.st"), l_val = fresh_lbl("sqs.v"), l_fin = fresh_lbl("sqs.fin"), l_d = fresh_lbl("sqs.d");
            fn_body_ << std::format("  {} = icmp eq ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n", isnull_db, dbp, isnull_db, l_cl, l_go, l_cl);
            constexpr std::string_view kClosed = "sqlite connection is closed";
            fn_body_ << std::format("  call void @cfire_ll_error_make_code(i32 1, ptr {}, {} {}, ptr {})\n  br label %{}\n{}:\n",
                                    intern_str(kClosed), size_ty_, kClosed.size(), ep, l_d, l_go);
            std::string sa = fresh_reg("sqsa"), ca = fresh_reg("sqca"), pst = fresh_reg("sqsp"), pok = fresh_reg("sqspo");
            fn_body_ << std::format(
                "  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = alloca i32\n  store i32 -1, ptr {}\n  {} = call i32 @cfire_ll_sqlite_prepare(ptr {}, ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                sa, sa, ca, ca, pst, dbp, sp, size_ty_, sl, sa, ep, dbg, pok, pst, pok, l_b, l_d, l_b);
            std::string sv = fresh_reg("sqsv");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n", sv, sa);
            emit_sqlite_bind_args(sv, args, 1, span);
            std::string sst = fresh_reg("sqss"), sok = fresh_reg("sqso");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_sqlite_step(ptr {}, ptr {}, ptr {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n  store i8 1, ptr {}\n",
                sst, dbp, sv, ca, ep, sok, sst, sok, l_st, l_fin, l_st, tp);
            std::string cdv = fresh_reg("sqsc"), isrow = fresh_reg("sqsr"), cnl = fresh_reg("sqsn"), notnl = fresh_reg("sqsnn"), hasv = fresh_reg("sqsh");
            fn_body_ << std::format(
                "  {} = load i32, ptr {}\n  {} = icmp eq i32 {}, 1\n  {} = call i8 @cfire_ll_sqlite_column_is_null(ptr {}, i32 0)\n  {} = icmp eq i8 {}, 0\n  {} = and i1 {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                cdv, ca, isrow, cdv, cnl, sv, notnl, cnl, hasv, isrow, notnl, hasv, l_val, l_fin, l_val);
            frontend::TypeId opt_t = tt_.unwrap_fallible(dst_t);
            std::string opt_ll = llvm_type(opt_t);
            std::string optp = fresh_reg("sqop"), hvp = fresh_reg("sqhv"), valp = fresh_reg("sqvp");
            fn_body_ << std::format(
                "  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 0\n  store i8 1, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n",
                optp, rll, dp, hvp, opt_ll, optp, hvp, valp, opt_ll, optp);
            if (m == "query_scalar_i64") {
                extern_c_decls_.try_emplace("cfire_sqlite_column_i64", "declare i64 @cfire_sqlite_column_i64(ptr, i32)");
                std::string v = fresh_reg("sqvi");
                fn_body_ << std::format("  {} = call i64 @cfire_sqlite_column_i64(ptr {}, i32 0)\n  store i64 {}, ptr {}\n", v, sv, v, valp);
            } else if (m == "query_scalar_f64") {
                extern_c_decls_.try_emplace("cfire_sqlite_column_f64", "declare double @cfire_sqlite_column_f64(ptr, i32)");
                std::string v = fresh_reg("sqvf");
                fn_body_ << std::format("  {} = call double @cfire_sqlite_column_f64(ptr {}, i32 0)\n  store double {}, ptr {}\n", v, sv, v, valp);
            } else {
                extern_c_decls_.try_emplace("cfire_ll_sqlite_column_text_len", "declare void @cfire_ll_sqlite_column_text_len(ptr, i32, ptr)");
                fn_body_ << std::format("  call void @cfire_ll_sqlite_column_text_len(ptr {}, i32 0, ptr {})\n", sv, valp);
            }
            fn_body_ << std::format("  br label %{}\n{}:\n  call void @cfire_sqlite_finalize(ptr {})\n  br label %{}\n{}:\n", l_fin, l_fin, sv, l_d, l_d);
            return;
        }
        if (m == "user_version") {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_prepare",
                std::format("declare i32 @cfire_ll_sqlite_prepare(ptr, ptr, {}, ptr, ptr)", size_ty_));
            extern_c_decls_.try_emplace("cfire_sqlite_step", "declare i32 @cfire_sqlite_step(ptr, ptr, ptr, ptr)");
            extern_c_decls_.try_emplace("cfire_sqlite_finalize", "declare void @cfire_sqlite_finalize(ptr)");
            extern_c_decls_.try_emplace("cfire_ll_sqlite_column_is_null", "declare i8 @cfire_ll_sqlite_column_is_null(ptr, i32)");
            extern_c_decls_.try_emplace("cfire_sqlite_column_i64", "declare i64 @cfire_sqlite_column_i64(ptr, i32)");
            constexpr std::string_view kClosed = "sqlite connection is closed";
            constexpr std::string_view kPragma = "PRAGMA user_version;";
            std::string isnull_db = fresh_reg("sqund");
            std::string l_cl = fresh_lbl("squ.cl"), l_go = fresh_lbl("squ.go"), l_b = fresh_lbl("squ.b");
            std::string l_st = fresh_lbl("squ.st"), l_val = fresh_lbl("squ.v"), l_fin = fresh_lbl("squ.fin"), l_d = fresh_lbl("squ.d");
            fn_body_ << std::format("  {} = icmp eq ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_error_make_code(i32 1, ptr {}, {} {}, ptr {})\n  br label %{}\n{}:\n",
                                    isnull_db, dbp, isnull_db, l_cl, l_go, l_cl, intern_str(kClosed), size_ty_, kClosed.size(), ep, l_d, l_go);
            std::string sa = fresh_reg("sqsa"), ca = fresh_reg("sqca"), pst = fresh_reg("sqsp"), pok = fresh_reg("sqspo");
            fn_body_ << std::format(
                "  {} = alloca ptr\n  store ptr null, ptr {}\n  {} = alloca i32\n  store i32 -1, ptr {}\n  {} = call i32 @cfire_ll_sqlite_prepare(ptr {}, ptr {}, {} {}, ptr {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
                sa, sa, ca, ca, pst, dbp, intern_str(kPragma), size_ty_, kPragma.size(), sa, ep, dbg, pok, pst, pok, l_b, l_d, l_b);
            std::string sv = fresh_reg("sqsv"), sst = fresh_reg("sqss"), sok = fresh_reg("sqso");
            fn_body_ << std::format(
                "  {} = load ptr, ptr {}\n  {} = call i32 @cfire_sqlite_step(ptr {}, ptr {}, ptr {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n  store i8 1, ptr {}\n",
                sv, sa, sst, dbp, sv, ca, ep, sok, sst, sok, l_st, l_fin, l_st, tp);
            std::string cdv = fresh_reg("sqsc"), isrow = fresh_reg("sqsr"), cnl = fresh_reg("sqsn"), notnl = fresh_reg("sqsnn"), hasv = fresh_reg("sqsh");
            fn_body_ << std::format(
                "  {} = load i32, ptr {}\n  {} = icmp eq i32 {}, 1\n  {} = call i8 @cfire_ll_sqlite_column_is_null(ptr {}, i32 0)\n  {} = icmp eq i8 {}, 0\n  {} = and i1 {}, {}\n  br i1 {}, label %{}, label %{}\n{}:\n",
                cdv, ca, isrow, cdv, cnl, sv, notnl, cnl, hasv, isrow, notnl, hasv, l_val, l_fin, l_val);
            std::string v = fresh_reg("squv"), okp = fresh_reg("squokp");
            fn_body_ << std::format(
                "  {} = call i64 @cfire_sqlite_column_i64(ptr {}, i32 0)\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n  store i64 {}, ptr {}\n  br label %{}\n{}:\n  call void @cfire_sqlite_finalize(ptr {})\n  br label %{}\n{}:\n",
                v, sv, okp, rll, dp, v, okp, l_fin, l_fin, sv, l_d, l_d);
            return;
        }
        if (m == "set_user_version" && !args.empty()) {
            extern_c_decls_.try_emplace("cfire_ll_sqlite_set_user_version", "declare i32 @cfire_ll_sqlite_set_user_version(ptr, i64, ptr)");
            std::string vv = coerce_val(emit_operand(args[0], operand_type(args[0]), span), operand_type(args[0]), frontend::TypeId::Int64(), span);
            std::string st = fresh_reg("sqsu"), isok = fresh_reg("sqsuo"), ok8 = fresh_reg("sqsu8");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_set_user_version(ptr {}, i64 {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                st, dbp, vv, ep, dbg, isok, st, ok8, isok, ok8, tp);
            return;
        }
        if (m == "load_extension" && !args.empty()) {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_load_extension",
                std::format("declare i32 @cfire_ll_sqlite_load_extension(ptr, ptr, {}, ptr, {}, ptr)", size_ty_, size_ty_));
            auto [pp, pl] = str_data_and_len(args[0], span);
            auto [epp, epl] = (args.size() > 1) ? str_data_and_len(args[1], span) : std::pair<std::string, std::string>{intern_str(""), "0"};
            std::string st = fresh_reg("sqle"), isok = fresh_reg("sqleo"), ok8 = fresh_reg("sqle8");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_load_extension(ptr {}, ptr {}, {} {}, ptr {}, {} {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                st, dbp, pp, size_ty_, pl, epp, size_ty_, epl, ep, dbg, isok, st, ok8, isok, ok8, tp);
            return;
        }
        if ((m == "apply_key" || m == "rekey") && !args.empty()) {
            extern_c_decls_.try_emplace(
                "cfire_ll_sqlite_apply_key",
                std::format("declare i32 @cfire_ll_sqlite_apply_key(ptr, ptr, {}, i8, i8, ptr)", size_ty_));
            auto [kp, kl, is_hex] = sqlite_key_bytes(args[0], span);
            int is_rekey = (m == "rekey") ? 1 : 0;
            std::string st = fresh_reg("sqak"), isok = fresh_reg("sqako"), ok8 = fresh_reg("sqak8");
            fn_body_ << std::format(
                "  {} = call i32 @cfire_ll_sqlite_apply_key(ptr {}, ptr {}, {} {}, i8 {}, i8 {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  {} = zext i1 {} to i8\n  store i8 {}, ptr {}\n",
                st, dbp, kp, size_ty_, kl, is_hex, is_rekey, ep, dbg, isok, st, ok8, isok, ok8, tp);
            return;
        }
        record_error(std::format("unsupported sqlite method '{}' in --backend=llvm", m));
    }

    void emit_sqlite_tx(
        const ir::MirCallBuiltin& cb,
        const std::optional<ir::MirPlace>& dest,
        const ir::IrSpan& span
    ) {
        std::string dbg = dbg_suffix(span);
        if (!dest || !cb.receiver) {
            record_error("sqlite transaction missing destination or receiver in --backend=llvm");
            return;
        }
        extern_c_decls_.try_emplace(
            "cfire_ll_sqlite_exec_raw",
            std::format("declare i32 @cfire_ll_sqlite_exec_raw(ptr, ptr, {}, ptr)", size_ty_));
        frontend::TypeId dst_t = place_type(*dest);
        frontend::TypeId ok_t = tt_.unwrap_fallible(dst_t);
        const bool is_void_ok = !ok_t.is_valid() || tt_.get(ok_t).kind == frontend::TypeKind::Void;
        int eidx = is_void_ok ? 1 : 2;
        std::string dp = emit_place_ptr(*dest, span, true);
        std::string rll = llvm_type(dst_t);
        std::string ep = fresh_reg("txe");
        fn_body_ << std::format("  store {} zeroinitializer, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", rll, dp, ep, rll, dp, eidx);
        std::string conn_a = sqlite_conn_addr(*cb.receiver, span);
        std::string dbp = fresh_reg("txdb");
        fn_body_ << std::format("  {} = load ptr, ptr {}\n", dbp, conn_a);
        constexpr std::string_view kBegin = "BEGIN IMMEDIATE";
        constexpr std::string_view kRollback = "ROLLBACK";
        constexpr std::string_view kCommit = "COMMIT";
        std::string bst = fresh_reg("txbs"), bok = fresh_reg("txbo");
        std::string l_in = fresh_lbl("tx.in"), l_rb = fresh_lbl("tx.rb"), l_cm = fresh_lbl("tx.cm");
        std::string l_cok = fresh_lbl("tx.cok"), l_cerr = fresh_lbl("tx.cerr"), l_d = fresh_lbl("tx.d");
        fn_body_ << std::format(
            "  {} = call i32 @cfire_ll_sqlite_exec_raw(ptr {}, ptr {}, {} {}, ptr {}){}\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n{}:\n",
            bst, dbp, intern_str(kBegin), size_ty_, kBegin.size(), ep, dbg, bok, bst, bok, l_in, l_d, l_in);
        std::string cl_val = fresh_reg("txcl"), fn_p = fresh_reg("txfn"), ctx_p = fresh_reg("txctx");
        if (cb.closure_arg) {
            fn_body_ << std::format("  {} = load %cfire.closure, ptr {}\n", cl_val, cur_locals_.at(*cb.closure_arg).alloca_name);
        } else {
            fn_body_ << std::format("  {} = insertvalue %cfire.closure zeroinitializer, ptr null, 0\n", cl_val);
        }
        fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 0\n  {} = extractvalue %cfire.closure {}, 1\n", fn_p, cl_val, ctx_p, cl_val);
        std::string in_r = fresh_reg("txir"), in_ok = fresh_reg("txio"), in_fail = fresh_reg("txif");
        fn_body_ << std::format(
            "  {} = call {} {}(ptr {}, ptr {}){}\n  {} = extractvalue {} {}, 0\n  {} = icmp eq i8 {}, 0\n  br i1 {}, label %{}, label %{}\n",
            in_r, rll, fn_p, ctx_p, conn_a, dbg, in_ok, rll, in_r, in_fail, in_ok, in_fail, l_rb, l_cm);
        std::string rbe = fresh_reg("txrbe"), in_err = fresh_reg("txie");
        fn_body_ << std::format(
            "{}:\n  {} = alloca %cfire.error\n  store %cfire.error zeroinitializer, ptr {}\n  call i32 @cfire_ll_sqlite_exec_raw(ptr {}, ptr {}, {} {}, ptr {})\n  call void @cfire_ll_error_free(ptr {})\n  {} = extractvalue {} {}, {}\n  store %cfire.error {}, ptr {}\n  br label %{}\n",
            l_rb, rbe, rbe, dbp, intern_str(kRollback), size_ty_, kRollback.size(), rbe, rbe, in_err, rll, in_r, eidx, in_err, ep, l_d);
        std::string cst = fresh_reg("txcs"), cok = fresh_reg("txco");
        fn_body_ << std::format(
            "{}:\n  {} = call i32 @cfire_ll_sqlite_exec_raw(ptr {}, ptr {}, {} {}, ptr {})\n  {} = icmp eq i32 {}, 0\n  br i1 {}, label %{}, label %{}\n",
            l_cm, cst, dbp, intern_str(kCommit), size_ty_, kCommit.size(), ep, cok, cst, cok, l_cok, l_cerr);
        fn_body_ << std::format("{}:\n  store {} {}, ptr {}\n  br label %{}\n{}:\n", l_cok, rll, in_r, dp, l_d, l_cerr);
        if (!is_void_ok && type_needs_drop(ok_t)) {
            std::string tmp_a = fresh_reg("txdrop"), ok_p = fresh_reg("txokp");
            fn_body_ << std::format(
                "  {} = alloca {}\n  store {} {}, ptr {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n",
                tmp_a, rll, rll, in_r, tmp_a, ok_p, rll, tmp_a);
            emit_drop_ptr(ok_p, ok_t, span);
        }
        fn_body_ << std::format("  br label %{}\n{}:\n", l_d, l_d);
    }

    // -----------------------------------------------------------------------
    // Drop Glue
    // -----------------------------------------------------------------------

    void emit_drop_ptr(const std::string& ptr, frontend::TypeId t, const ir::IrSpan& span) {
        t = resolve_type(t);
        if (!type_needs_drop(t)) return;
        std::string dbg = dbg_suffix(span);
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Str) {
            fn_body_ << std::format("  call void @cfire_ll_str_free(ptr {}){}\n", ptr, dbg);
            return;
        }
        if (td.kind == frontend::TypeKind::Error) {
            fn_body_ << std::format("  call void @cfire_ll_error_free(ptr {}){}\n", ptr, dbg);
            return;
        }
        if (is_async_task_type(t)) {
            std::string tp = fresh_reg("tkdp");
            std::string nn = fresh_reg("tkdn");
            std::string l_r = fresh_lbl("tkd.r");
            std::string l_d = fresh_lbl("tkd.d");
            extern_c_decls_.try_emplace("cfire_async_task_release", "declare void @cfire_async_task_release(ptr)");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_async_task_release(ptr {}){}\n  br label %{}\n{}:\n",
                                    tp, ptr, ptr, nn, tp, nn, l_r, l_d, l_r, tp, dbg, l_d, l_d);
            return;
        }
        if (is_sync_handle_type(t)) {
            std::string p = fresh_reg("sydp"), nn = fresh_reg("sydn");
            std::string l_r = fresh_lbl("syd.r"), l_d = fresh_lbl("syd.d");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n",
                                    p, ptr, ptr, nn, p, nn, l_r, l_d, l_r);
            if (is_sync_channel_type(t)) {
                extern_c_decls_.try_emplace("cfire_chan_release", "declare void @cfire_chan_release(ptr)");
                fn_body_ << std::format("  call void @cfire_chan_release(ptr {}){}\n", p, dbg);
            } else if (is_sync_mutex_type(t)) {
                if (sync_generic_arg(t).is_void()) {
                    extern_c_decls_.try_emplace("cfire_mutex_release", "declare void @cfire_mutex_release(ptr)");
                    fn_body_ << std::format("  call void @cfire_mutex_release(ptr {}){}\n", p, dbg);
                } else {
                    extern_c_decls_.try_emplace("cfire_mutex_box_release", "declare void @cfire_mutex_box_release(ptr)");
                    fn_body_ << std::format("  call void @cfire_mutex_box_release(ptr {}){}\n", p, dbg);
                }
            } else if (is_sync_mutex_guard_type(t)) {
                extern_c_decls_.try_emplace("cfire_mutex_box_unlock", "declare void @cfire_mutex_box_unlock(ptr)");
                extern_c_decls_.try_emplace("cfire_mutex_box_release", "declare void @cfire_mutex_box_release(ptr)");
                fn_body_ << std::format("  call void @cfire_mutex_box_unlock(ptr {})\n  call void @cfire_mutex_box_release(ptr {}){}\n", p, p, dbg);
            } else if (is_sync_atomic_type(t)) {
                extern_c_decls_.try_emplace("cfire_atomic_release", "declare void @cfire_atomic_release(ptr)");
                fn_body_ << std::format("  call void @cfire_atomic_release(ptr {}){}\n", p, dbg);
            } else if (is_opaque_sync_context_type(t)) {
                extern_c_decls_.try_emplace("cfire_ctx_release", "declare void @cfire_ctx_release(ptr)");
                fn_body_ << std::format("  call void @cfire_ctx_release(ptr {}){}\n", p, dbg);
            }
            fn_body_ << std::format("  br label %{}\n{}:\n", l_d, l_d);
            return;
        }
        if (is_json_value_type(t)) {
            extern_c_decls_.try_emplace("cfire_ll_json_release", "declare void @cfire_ll_json_release(ptr)");
            fn_body_ << std::format("  call void @cfire_ll_json_release(ptr {}){}\n", ptr, dbg);
            return;
        }
        if (is_sqlite_conn_type(t)) {
            extern_c_decls_.try_emplace("cfire_sqlite_close", "declare void @cfire_sqlite_close(ptr)");
            std::string p = fresh_reg("sqdp"), nn = fresh_reg("sqdn");
            std::string l_c = fresh_lbl("sqd.c"), l_d = fresh_lbl("sqd.d");
            fn_body_ << std::format(
                "  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_sqlite_close(ptr {}){}\n  br label %{}\n{}:\n",
                p, ptr, ptr, nn, p, nn, l_c, l_d, l_c, p, dbg, l_d, l_d);
            return;
        }
        if (is_col_container_type(t)) {
            std::string p = fresh_reg("cldp"), nn = fresh_reg("cldn");
            std::string l_r = fresh_lbl("cld2.r"), l_d = fresh_lbl("cld2.d");
            std::string fn_nm = is_col_set_type(t) ? "cfire_col_set_free"
                : is_col_map_type(t) ? "cfire_col_map_free"
                : is_col_sorted_set_type(t) ? "cfire_col_sorted_set_free"
                : is_col_sorted_map_type(t) ? "cfire_col_sorted_map_free"
                : (is_col_pq_type(t) || is_col_minq_type(t)) ? "cfire_col_pq_free"
                : "cfire_col_deque_free";
            extern_c_decls_.try_emplace(fn_nm, std::format("declare void @{}(ptr)", fn_nm));
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr null, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @{}(ptr {}){}\n  br label %{}\n{}:\n",
                                    p, ptr, ptr, nn, p, nn, l_r, l_d, l_r, fn_nm, p, dbg, l_d, l_d);
            return;
        }
        if (td.kind == frontend::TypeKind::Function) {
            std::string cv = fresh_reg("cldv");
            std::string ctx = fresh_reg("cldctx");
            std::string drp = fresh_reg("clddrp");
            std::string hd = fresh_reg("cldhd");
            std::string l_c = fresh_lbl("cld.c");
            std::string l_d = fresh_lbl("cld.d");
            fn_body_ << std::format("  {} = load %cfire.closure, ptr {}{}\n", cv, ptr, dbg);
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n", ctx, cv);
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 2\n", drp, cv);
            fn_body_ << std::format("  store %cfire.closure zeroinitializer, ptr {}\n", ptr);
            fn_body_ << std::format("  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void {}(ptr {})\n  br label %{}\n{}:\n",
                                    hd, drp, hd, l_c, l_d, l_c, drp, ctx, l_d, l_d);
            return;
        }
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = elem_type_of_seq(t);
            auto [esz, ea] = type_size_align(el_t);
            if (!type_needs_drop(el_t)) {
                fn_body_ << std::format("  call void @cfire_ll_vec_free(ptr {}, {} {}, {} {}){}\n",
                                        ptr, size_ty_, esz, size_ty_, ea, dbg);
                return;
            }
        }
        std::string hname = ensure_drop_helper(t);
        fn_body_ << std::format("  call void {}(ptr {}){}\n", hname, ptr, dbg);
    }

    auto ensure_drop_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (auto it = drop_helper_cache_.find(t.index); it != drop_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_drop_t{}", type_stable_tag(t));
        drop_helper_cache_[t.index] = h;
        pending_drop_types_.emplace_back(t, h);
        return h;
    }

    void emit_composite_drop_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_;
        auto saved_lbl = next_lbl_;
        auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = elem_type_of_seq(t);
            auto [esz, ea] = type_size_align(el_t);
            std::string el_ll = llvm_type(el_t);
            std::string p0 = fresh_reg("dp0");
            std::string p1 = fresh_reg("dp1");
            std::string p2 = fresh_reg("dp2");
            std::string cap = fresh_reg("dcap");
            std::string is_own = fresh_reg("down");
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 2\n  {} = load {}, ptr {}\n  {} = icmp ugt {} {}, 0\n  br i1 {}, label %d.own, label %d.done\nd.own:\n",
                                    p2, cap, size_ty_, p2, is_own, size_ty_, cap, is_own);
            std::string base = fresh_reg("db");
            std::string len = fresh_reg("dl");
            std::string idx_a = fresh_reg("di");
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 0\n  {} = load ptr, ptr {}\n", p0, base, p0);
            fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %val, i32 0, i32 1\n  {} = load {}, ptr {}\n", p1, len, size_ty_, p1);
            fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  br label %d.hdr\nd.hdr:\n", idx_a, size_ty_, size_ty_, idx_a);
            std::string ci = fresh_reg("ci");
            std::string cond = fresh_reg("cc");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %d.body, label %d.free\nd.body:\n",
                                    ci, size_ty_, idx_a, cond, size_ty_, ci, len, cond);
            std::string ep = fresh_reg("ep");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n", ep, el_ll, base, size_ty_, ci);
            emit_drop_ptr(ep, el_t, {});
            std::string nx = fresh_reg("nx");
            fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %d.hdr\nd.free:\n",
                                    nx, size_ty_, ci, size_ty_, nx, idx_a);
            fn_body_ << std::format("  call void @cfire_ll_vec_free(ptr %val, {} {}, {} {})\n  br label %d.done\nd.done:\n",
                                    size_ty_, esz, size_ty_, ea);
        } else if (td.kind == frontend::TypeKind::Own) {
            frontend::TypeId inner = resolve_type(td.elem_type);
            auto [isz, ia] = type_size_align(inner);
            std::string p = fresh_reg("op");
            std::string nn = fresh_reg("nn");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %d.nn, label %d.done\nd.nn:\n", p, nn, p, nn);
            emit_drop_ptr(p, inner, {});
            fn_body_ << std::format("  call void @cfire_ll_free(ptr {}, {} {}, {} {})\n  store ptr null, ptr %val\n  br label %d.done\nd.done:\n", p, size_ty_, isz, size_ty_, ia);
        } else if (td.kind == frontend::TypeKind::Shared) {
            frontend::TypeId inner = resolve_type(td.elem_type);
            std::string box_ll = shared_box_ll_type(inner);
            auto [bsz, ba] = shared_box_size_align(inner);
            std::string p = fresh_reg("sp");
            std::string nn = fresh_reg("snn");
            std::string rel = fresh_reg("srel");
            std::string dead = fresh_reg("sdead");
            std::string vp = fresh_reg("svp");
            fn_body_ << std::format("  {} = load ptr, ptr %val\n  store ptr null, ptr %val\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %d.chk, label %d.done\nd.chk:\n", p, nn, p, nn);
            fn_body_ << std::format("  {} = call i8 @cfire_ll_arc_release(ptr {})\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %d.free, label %d.done\nd.free:\n", rel, p, dead, rel, dead);
            if (type_needs_drop(inner)) {
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 1\n", vp, box_ll, p);
                emit_drop_ptr(vp, inner, {});
            }
            fn_body_ << std::format("  call void @cfire_ll_free(ptr {}, {} {}, {} {})\n  br label %d.done\nd.done:\n", p, size_ty_, bsz, size_ty_, ba);
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId et = resolve_type(td.elem_type);
            if (type_needs_drop(et)) {
                std::string p0 = fresh_reg("p0");
                std::string h = fresh_reg("oh");
                std::string c = fresh_reg("oc");
                std::string p1 = fresh_reg("p1");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %d.s, label %d.done\nd.s:\n",
                                        p0, ll, h, p0, c, h, c);
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n", p1, ll);
                emit_drop_ptr(p1, et, {});
                fn_body_ << "  br label %d.done\nd.done:\n";
            }
        } else if (td.kind == frontend::TypeKind::Fallible) {
            std::string p0 = fresh_reg("p0");
            std::string h = fresh_reg("fh");
            std::string c = fresh_reg("fc");
            bool has_val = td.elem_type.is_valid() && tt_.get(td.elem_type).kind != frontend::TypeKind::Void;
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %d.ok, label %d.err\nd.ok:\n",
                                    p0, ll, h, p0, c, h, c);
            if (has_val && type_needs_drop(td.elem_type)) {
                std::string p1 = fresh_reg("p1");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n", p1, ll);
                emit_drop_ptr(p1, td.elem_type, {});
            }
            std::string pe = fresh_reg("pe");
            fn_body_ << std::format("  br label %d.done\nd.err:\n  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n  call void @cfire_ll_error_free(ptr {})\n  br label %d.done\nd.done:\n",
                                    pe, ll, has_val ? 2 : 1, pe);
        } else if (const auto* em = find_enum_meta(t); em && em->is_tagged_union) {
            std::string tp = fresh_reg("tp");
            std::string dv = fresh_reg("dv");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 0\n  {} = load i32, ptr {}\n  switch i32 {}, label %d.done [\n", tp, ll, dv, tp, dv);
            for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                fn_body_ << std::format("    i32 {}, label %d.v{}\n", em->variants[i].discriminant, i);
            }
            fn_body_ << "  ]\n";
            for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                fn_body_ << std::format("d.v{}:\n", i);
                auto pts = concrete_variant_payloads(*em, t, i);
                std::string pay_ptr = fresh_reg("ep");
                bool any_d = false;
                for (auto pt : pts) if (type_needs_drop(pt)) any_d = true;
                if (any_d) {
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 1\n", pay_ptr, ll);
                    std::string pay_ll = variant_payload_ll_type(*em, t, i);
                    for (std::size_t pi = 0; pi < pts.size(); ++pi) {
                        if (!type_needs_drop(pts[pi])) continue;
                        std::string fp = fresh_reg("epf");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", fp, pay_ll, pay_ptr, pi);
                        emit_drop_ptr(fp, pts[pi], {});
                    }
                }
                fn_body_ << "  br label %d.done\n";
            }
            fn_body_ << "d.done:\n";
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (!type_needs_drop(td.param_types[i])) continue;
                std::string fp = fresh_reg("tf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n", fp, ll, i);
                emit_drop_ptr(fp, td.param_types[i], {});
            }
        } else if (const auto* sm = find_struct_meta(t); sm != nullptr) {
            if (sm->has_drop) {
                std::string stripped = frontend::CheckedFile::strip_pkg_mangle(sm->name);
                for (const auto& fn : mir_.functions) {
                    if (fn.debug_name != "drop" || !fn.receiver_local) continue;
                    if (*fn.receiver_local >= fn.locals.size()) continue;
                    const auto& rd = tt_.get(fn.locals[*fn.receiver_local].type);
                    std::string rname = (rd.kind == frontend::TypeKind::GenericInst) ? rd.base_name : rd.name;
                    if (rname == sm->name || frontend::CheckedFile::strip_pkg_mangle(rname) == stripped) {
                        fn_body_ << std::format("  call void {}(ptr %val)\n", fn_ir_name(fn.sym));
                        break;
                    }
                }
            }
            const auto& fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                if (!type_needs_drop(fs[i].second)) continue;
                std::string fp = fresh_reg("sf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %val, i32 0, i32 {}\n", fp, ll, i);
                emit_drop_ptr(fp, fs[i].second, {});
            }
        }

        body_ss_ << std::format("define internal void {}(ptr %val) {{\nentry:\n", hname);
        body_ss_ << fn_body_.str();
        body_ss_ << "  ret void\n}\n\n";

        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg;
        next_lbl_ = saved_lbl;
        current_sp_id_ = saved_sp;
    }

    auto ensure_clone_helper(frontend::TypeId t) -> std::string {
        t = resolve_type(t);
        if (auto it = clone_helper_cache_.find(t.index); it != clone_helper_cache_.end()) return it->second;
        std::string h = std::format("@__cf_clone_t{}", type_stable_tag(t));
        clone_helper_cache_[t.index] = h;
        pending_clone_types_.emplace_back(t, h);
        return h;
    }

    void emit_clone_ptr(const std::string& src, const std::string& dst, frontend::TypeId t) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        if (!type_needs_drop(t)) {
            std::string v = fresh_reg("cpv");
            fn_body_ << std::format("  {} = load {}, ptr {}\n  store {} {}, ptr {}\n", v, ll, src, ll, v, dst);
            return;
        }
        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Str) {
            fn_body_ << std::format("  call void @cfire_ll_str_clone(ptr {}, ptr {})\n", src, dst);
            return;
        }
        if (td.kind == frontend::TypeKind::Error) {
            fn_body_ << std::format("  call void @cfire_ll_error_clone(ptr {}, ptr {})\n", src, dst);
            return;
        }
        if (td.kind == frontend::TypeKind::Function) {
            std::string cv = fresh_reg("ccv"), ctx = fresh_reg("cctx"), drp = fresh_reg("cdrp"), hd = fresh_reg("chd");
            std::string l_r = fresh_lbl("ccl.r"), l_d = fresh_lbl("ccl.d");
            fn_body_ << std::format("  {} = load %cfire.closure, ptr {}\n  store %cfire.closure {}, ptr {}\n", cv, src, cv, dst);
            fn_body_ << std::format("  {} = extractvalue %cfire.closure {}, 1\n  {} = extractvalue %cfire.closure {}, 2\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_ll_arc_retain(ptr {})\n  br label %{}\n{}:\n",
                                    ctx, cv, drp, cv, hd, drp, hd, l_r, l_d, l_r, ctx, l_d, l_d);
            return;
        }
        if (is_async_task_type(t)) {
            std::string p = fresh_reg("ctp"), nn = fresh_reg("ctn"), l_r = fresh_lbl("ctk.r"), l_d = fresh_lbl("ctk.d");
            extern_c_decls_.try_emplace("cfire_async_task_retain", "declare void @cfire_async_task_retain(ptr)");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr {}, ptr {}\n  {} = icmp ne ptr {}, null\n  br i1 {}, label %{}, label %{}\n{}:\n  call void @cfire_async_task_retain(ptr {})\n  br label %{}\n{}:\n",
                                    p, src, p, dst, nn, p, nn, l_r, l_d, l_r, p, l_d, l_d);
            return;
        }
        if (td.kind == frontend::TypeKind::Own || is_move_only_or_own_type(t)) {
            if (is_sync_mutex_guard_type(t)) {
                fn_body_ << std::format("  store ptr null, ptr {}\n", dst);
            } else {
                std::string v = fresh_reg("opv");
                fn_body_ << std::format("  {} = load {}, ptr {}\n  store {} {}, ptr {}\n", v, ll, src, ll, v, dst);
            }
            return;
        }
        if (is_handle_with_clone_ret(t)) {
            std::string v = fresh_reg("cjv");
            fn_body_ << std::format("  {} = load ptr, ptr {}\n", v, src);
            std::string cl = emit_col_or_json_clone_val(v, t);
            fn_body_ << std::format("  store ptr {}, ptr {}\n", cl, dst);
            return;
        }
        if (td.kind == frontend::TypeKind::Shared || is_sync_handle_type(t)) {
            if (is_sync_mutex_guard_type(t)) {
                fn_body_ << std::format("  store ptr null, ptr {}\n", dst);
            } else {
                std::string v = fresh_reg("hcv");
                fn_body_ << std::format("  {} = load ptr, ptr {}\n  store ptr {}, ptr {}\n", v, src, v, dst);
                emit_retain_handle_val(v, t);
            }
            return;
        }
        std::string h = ensure_clone_helper(t);
        fn_body_ << std::format("  call void {}(ptr {}, ptr {})\n", h, src, dst);
    }

    void emit_composite_clone_helper(frontend::TypeId t, const std::string& hname) {
        t = resolve_type(t);
        std::string ll = llvm_type(t);
        if (ll == "void") ll = "i8";
        auto saved_body = fn_body_.str();
        auto saved_reg = next_reg_;
        auto saved_lbl = next_lbl_;
        auto saved_sp = current_sp_id_;
        fn_body_.str(""); fn_body_.clear();
        next_reg_ = 0; next_lbl_ = 0; current_sp_id_ = 0;

        const auto& td = tt_.get(t);
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el_t = elem_type_of_seq(t);
            auto [esz, ea] = type_size_align(el_t);
            std::string el_ll = llvm_type(el_t);
            if (!type_needs_drop(el_t)) {
                fn_body_ << std::format("  call void @cfire_ll_vec_clone_raw(ptr %src, {} {}, {} {}, ptr %dst)\n", size_ty_, esz, size_ty_, ea);
            } else {
                std::string p0 = fresh_reg("sp0"), p1 = fresh_reg("sp1"), db = fresh_reg("sb"), len = fresh_reg("sl");
                std::string d0 = fresh_reg("dp0"), dbase = fresh_reg("db"), ia = fresh_reg("ci");
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %src, i32 0, i32 0\n  {} = load ptr, ptr {}\n", p0, db, p0);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %src, i32 0, i32 1\n  {} = load {}, ptr {}\n", p1, len, size_ty_, p1);
                fn_body_ << std::format("  call void @cfire_ll_vec_init_cap(ptr %dst, {} {}, {} {}, {} {}, {} {})\n", size_ty_, esz, size_ty_, ea, size_ty_, len, size_ty_, len);
                fn_body_ << std::format("  {} = getelementptr inbounds %cfire.vec, ptr %dst, i32 0, i32 0\n  {} = load ptr, ptr {}\n", d0, dbase, d0);
                fn_body_ << std::format("  {} = alloca {}\n  store {} 0, ptr {}\n  br label %c.hdr\nc.hdr:\n", ia, size_ty_, size_ty_, ia);
                std::string ci = fresh_reg("i"), cond = fresh_reg("cc");
                fn_body_ << std::format("  {} = load {}, ptr {}\n  {} = icmp ult {} {}, {}\n  br i1 {}, label %c.body, label %c.done\nc.body:\n", ci, size_ty_, ia, cond, size_ty_, ci, len, cond);
                std::string sep = fresh_reg("se"), dep = fresh_reg("de");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, {} {}\n  {} = getelementptr inbounds {}, ptr {}, {} {}\n", sep, el_ll, db, size_ty_, ci, dep, el_ll, dbase, size_ty_, ci);
                emit_clone_ptr(sep, dep, el_t);
                std::string nx = fresh_reg("nx");
                fn_body_ << std::format("  {} = add {} {}, 1\n  store {} {}, ptr {}\n  br label %c.hdr\nc.done:\n", nx, size_ty_, ci, size_ty_, nx, ia);
            }
        } else if (td.kind == frontend::TypeKind::Optional) {
            frontend::TypeId et = resolve_type(td.elem_type);
            std::string p0 = fresh_reg("p0"), h = fresh_reg("oh"), c = fresh_reg("oc"), sp1 = fresh_reg("sp1"), dp1 = fresh_reg("dp1"), d0 = fresh_reg("d0");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %c.s, label %c.n\nc.s:\n",
                                    p0, ll, h, p0, c, h, c);
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 0\n  store i8 1, ptr {}\n", d0, ll, d0);
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 1\n", sp1, ll, dp1, ll);
            emit_clone_ptr(sp1, dp1, et);
            fn_body_ << std::format("  br label %c.done\nc.n:\n  store {} zeroinitializer, ptr %dst\n  br label %c.done\nc.done:\n", ll);
        } else if (td.kind == frontend::TypeKind::Fallible) {
            bool has_val = td.elem_type.is_valid() && tt_.get(td.elem_type).kind != frontend::TypeKind::Void;
            std::string p0 = fresh_reg("p0"), h = fresh_reg("fh"), c = fresh_reg("fc"), d0 = fresh_reg("d0");
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 0\n  {} = load i8, ptr {}\n  {} = icmp ne i8 {}, 0\n  br i1 {}, label %c.ok, label %c.err\nc.ok:\n",
                                    p0, ll, h, p0, c, h, c);
            fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 0\n  store i8 1, ptr {}\n", d0, ll, d0);
            if (has_val) {
                std::string sp1 = fresh_reg("sp1"), dp1 = fresh_reg("dp1");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 1\n", sp1, ll, dp1, ll);
                emit_clone_ptr(sp1, dp1, td.elem_type);
            }
            std::string spe = fresh_reg("spe"), dpe = fresh_reg("dpe");
            fn_body_ << std::format("  br label %c.done\nc.err:\n  store {} zeroinitializer, ptr %dst\n  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 {}\n  call void @cfire_ll_error_clone(ptr {}, ptr {})\n  br label %c.done\nc.done:\n",
                                    ll, spe, ll, has_val ? 2 : 1, dpe, ll, has_val ? 2 : 1, spe, dpe);
        } else if (const auto* em = find_enum_meta(t); em && em->is_tagged_union) {
            std::string tp = fresh_reg("tp"), dv = fresh_reg("dv"), dtp = fresh_reg("dtp");
            fn_body_ << std::format("  store {} zeroinitializer, ptr %dst\n  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 0\n  {} = load i32, ptr {}\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 0\n  store i32 {}, ptr {}\n  switch i32 {}, label %c.done [\n",
                                    ll, tp, ll, dv, tp, dtp, ll, dv, dtp, dv);
            for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                fn_body_ << std::format("    i32 {}, label %c.v{}\n", em->variants[i].discriminant, i);
            }
            fn_body_ << "  ]\n";
            for (std::uint32_t i = 0; i < em->variants.size(); ++i) {
                fn_body_ << std::format("c.v{}:\n", i);
                auto pts = concrete_variant_payloads(*em, t, i);
                if (!pts.empty()) {
                    std::string sp = fresh_reg("esp"), dp = fresh_reg("edp");
                    fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 1\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 1\n", sp, ll, dp, ll);
                    std::string pay_ll = variant_payload_ll_type(*em, t, i);
                    for (std::size_t pi = 0; pi < pts.size(); ++pi) {
                        std::string sf = fresh_reg("esf"), df = fresh_reg("edf");
                        fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr {}, i32 0, i32 {}\n", sf, pay_ll, sp, pi, df, pay_ll, dp, pi);
                        emit_clone_ptr(sf, df, pts[pi]);
                    }
                }
                fn_body_ << "  br label %c.done\n";
            }
            fn_body_ << "c.done:\n";
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string sf = fresh_reg("tsf"), df = fresh_reg("tdf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 {}\n", sf, ll, i, df, ll, i);
                emit_clone_ptr(sf, df, td.param_types[i]);
            }
        } else if (find_struct_meta(t) != nullptr) {
            const auto& fs = concrete_struct_fields(t);
            for (std::size_t i = 0; i < fs.size(); ++i) {
                std::string sf = fresh_reg("ssf"), df = fresh_reg("sdf");
                fn_body_ << std::format("  {} = getelementptr inbounds {}, ptr %src, i32 0, i32 {}\n  {} = getelementptr inbounds {}, ptr %dst, i32 0, i32 {}\n", sf, ll, i, df, ll, i);
                emit_clone_ptr(sf, df, fs[i].second);
            }
        } else {
            std::string v = fresh_reg("fbv");
            fn_body_ << std::format("  {} = load {}, ptr %src\n  store {} {}, ptr %dst\n", v, ll, ll, v);
        }

        body_ss_ << std::format("define internal void {}(ptr %src, ptr %dst) {{\nentry:\n", hname);
        body_ss_ << fn_body_.str();
        body_ss_ << "  ret void\n}\n\n";

        fn_body_.str(saved_body); fn_body_.clear(); fn_body_.seekp(0, std::ios::end);
        next_reg_ = saved_reg;
        next_lbl_ = saved_lbl;
        current_sp_id_ = saved_sp;
    }
