// Generated shard for SemaFnChecker (expr)



    CFIRE_SEMA_INLINE auto SemaFnChecker::classify_builtin_receiver(std::string_view t) -> BuiltinReceiver {
        while (t.starts_with("&mut ") || t.starts_with("*mut ")) t.remove_prefix(5);
        while (t.starts_with("&") || t.starts_with("*")) t.remove_prefix(1);
        if (t == "str") return BuiltinReceiver::Str;
        if (t.starts_with("[]")) return BuiltinReceiver::Slice;
        if (t.starts_with("[") && t.size() > 1 && std::isdigit(static_cast<unsigned char>(t[1]))) return BuiltinReceiver::Array;
        if (t.starts_with("map[")) return BuiltinReceiver::Map;
        return BuiltinReceiver::None;
    }


    // the receiver kind of a builtin method call, from the receiver's TypeId (borrows and pointers
    // auto-deref). Falls back to the receiver's spelled type when inference has no TypeId.
    CFIRE_SEMA_INLINE auto SemaFnChecker::builtin_recv_bits(const ExprPtr& obj) const -> std::uint16_t {
        if (!obj) return 0;
        TypeId t = infer_expr_type_id_sema(obj);
        for (int guard = 0; guard < 4 && t.is_valid(); ++guard) {
            const auto& d = cf_.type_table.get(t);
            if (d.kind == TypeKind::Borrow || d.kind == TypeKind::MutBorrow || d.kind == TypeKind::RawPtr || d.kind == TypeKind::MutPtr ||
                d.kind == TypeKind::Own || d.kind == TypeKind::Shared) {
                t = d.elem_type;
                continue;
            }
            break;
        }
        if (t.is_valid()) {
            switch (cf_.type_table.get(t).kind) {
                case TypeKind::Int8: case TypeKind::Int16: case TypeKind::Int32: case TypeKind::Int64:
                case TypeKind::Uint8: case TypeKind::Uint16: case TypeKind::Uint32: case TypeKind::Uint64:
                case TypeKind::Isize: case TypeKind::Usize:
                    return BmInt;
                case TypeKind::Float32: case TypeKind::Float64: return BmFloat;
                case TypeKind::Bool: return BmBool;
                case TypeKind::Char: return BmChar;
                case TypeKind::Str: return BmStr;
                case TypeKind::Slice: return BmSlice;
                case TypeKind::SeqView: return BmSeqView;
                case TypeKind::Array: return BmArray;
                case TypeKind::Map: return BmMap;
                case TypeKind::GenericInst:
                    if (is_map_like_tid(t)) return BmMap;
                    break;
                case TypeKind::Optional: return BmOptional;
                case TypeKind::Fallible: return BmFallible;
                default: break;
            }
        }
        if (std::string tn = type_name_of(obj); !tn.empty()) {
            if (std::uint16_t b = builtin_recv_bits_for_type_name(tn); b != 0) return b;
        }
        return bm_bits_of(classify_builtin_receiver(type_name_of(obj)));
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::builtin_self_type(const ExprPtr& obj) const -> TypeId {
        TypeId t = infer_expr_type_id_sema(obj);
        for (int guard = 0; guard < 4 && t.is_valid(); ++guard) {
            const auto& d = cf_.type_table.get(t);
            if (d.kind != TypeKind::Borrow && d.kind != TypeKind::MutBorrow && d.kind != TypeKind::RawPtr && d.kind != TypeKind::MutPtr) break;
            t = d.elem_type;
        }
        return t;
    }


    // Resolves a builtin-method type spelling (`Self`, `T?`, `[]K`, `&str?`, `usize`) against the receiver.
    CFIRE_SEMA_INLINE auto SemaFnChecker::resolve_builtin_type(std::string_view spec, TypeId self) const -> TypeId {
        while (!spec.empty() && spec.front() == ' ') spec.remove_prefix(1);
        while (!spec.empty() && (spec.back() == ' ' || spec.back() == '=')) spec.remove_suffix(1);
        if (spec.empty()) return TypeId::Unknown();
        if (spec == "fn") {
            TypeId elem = resolve_builtin_type("T", self);
            if (elem.is_valid() && !elem.is_unknown()) {
                return cf_.type_table.make_function({elem, elem}, TypeId::Bool());
            }
            return TypeId::Unknown();
        }
        if (spec == "fn_pred") {
            TypeId elem = resolve_builtin_type("T", self);
            if (elem.is_valid() && !elem.is_unknown()) {
                return cf_.type_table.make_function({elem}, TypeId::Bool());
            }
            return TypeId::Unknown();
        }
        if (spec == "fn_key" || spec == "fn_map") {
            TypeId elem = resolve_builtin_type("T", self);
            if (elem.is_valid() && !elem.is_unknown()) {
                return cf_.type_table.make_function({elem}, TypeId::Unknown());
            }
            return TypeId::Unknown();
        }
        if (spec == "SeqView[T]") {
            TypeId elem = resolve_builtin_type("T", self);
            return (elem.is_valid() && !elem.is_unknown()) ? cf_.type_table.make_seq_view(elem) : TypeId::Unknown();
        }
        if (spec == "MapEntry[K, V]") {
            TypeId mk, mv;
            return is_map_like_tid(self, &mk, &mv)
                ? cf_.type_table.make_generic_inst("MapEntry", {mk, mv})
                : TypeId::Unknown();
        }
        if (spec.ends_with('?')) {
            TypeId inner = resolve_builtin_type(spec.substr(0, spec.size() - 1), self);
            return inner.is_valid() ? cf_.type_table.make_optional(inner) : inner;
        }
        if (spec.ends_with('!')) {
            TypeId inner = resolve_builtin_type(spec.substr(0, spec.size() - 1), self);
            return inner.is_valid() ? cf_.type_table.make_fallible(inner) : inner;
        }
        if (spec.starts_with("[]")) {
            TypeId inner = resolve_builtin_type(spec.substr(2), self);
            return inner.is_valid() ? cf_.type_table.make_slice(inner) : inner;
        }
        if (spec == "&str") return TypeId::Str();
        if (spec == "void") return TypeId::Void();
        const auto& sd = cf_.type_table.get(self);
        if (spec == "Self") return self;
        if (spec == "T") {
            if (self == TypeId::Str()) return TypeId::Char();
            if (sd.kind == TypeKind::Slice || sd.kind == TypeKind::SeqView || sd.kind == TypeKind::Array ||
                sd.kind == TypeKind::Optional || sd.kind == TypeKind::Fallible) return sd.elem_type;
            return TypeId::Unknown();
        }
        if (spec == "K") {
            TypeId mk;
            return is_map_like_tid(self, &mk, nullptr) ? mk : TypeId::Unknown();
        }
        if (spec == "V") {
            TypeId mv;
            return is_map_like_tid(self, nullptr, &mv) ? mv : TypeId::Unknown();
        }
        if (spec == "*T") {
            if (self == TypeId::Str()) return type_id_of("*c_char");
            if ((sd.kind == TypeKind::Slice || sd.kind == TypeKind::Array) && sd.elem_type.is_valid()) return cf_.type_table.make_raw_ptr(sd.elem_type);
            return TypeId::Unknown();
        }
        return type_id_of(spec);
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::lookup_builtin_method(const MemberExpr& mem) const -> const BuiltinMethod* {
        if (!mem.object) return nullptr;
        if (const auto* oid = std::get_if<IdentExpr>(&mem.object->node);
            oid && !is_ident_in_scope_sema(oid->name) && (is_namespace_ident_sema(oid->name) || resolve_enum_by_prefix_sema(oid->name) != nullptr)) {
            return nullptr;
        }
        std::uint16_t bits = builtin_recv_bits(mem.object);
        if (bits == 0) return nullptr;
        return find_builtin_method(bits, mem.field);
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::builtin_method_allowed(BuiltinReceiver k, std::string_view m) -> bool {
        if (k == BuiltinReceiver::None) return true;
        return find_builtin_method(bm_bits_of(k), m) != nullptr;
    }


    // arity, argument types and `mut` receivers of builtin method calls, all read from the table.
    CFIRE_SEMA_INLINE auto SemaFnChecker::check_builtin_method_call(const CallExpr& call, const MemberExpr& mem, int line, int col) -> std::expected<void, std::string> {
        const BuiltinMethod* bm = lookup_builtin_method(mem);
        if (!bm) return {};
        if (!bm->lowered && (bm->recv & (BmOptional | BmFallible)) == 0) {
            if (bm->mutates) {
                if (auto r = check_mutable_place(mem.object, "cfire/MUT-RECEIVER", std::format("call mutating method '{}'", bm->name), line, col); !r) {
                    return r;
                }
            }
            return {};
        }
        TypeId self = builtin_self_type(mem.object);
        if (bm->name == "ignore_error" && (bm->recv & BmFallible) != 0 &&
            self.is_valid() && cf_.type_table.get(self).kind == TypeKind::Fallible &&
            cf_.type_table.get(self).elem_type == TypeId::Void()) {
            return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                "cannot call '.ignore_error()' on 'void!'; handle or discard explicitly with '_ = expr or { }' or 'expr or err { ... }'"));
        }
        const std::size_t want = builtin_param_count(*bm);
        const std::size_t got = call.args.size() + (call.block_arg ? 1 : 0);
        std::string self_name = self.is_valid() ? cf_.type_table.to_string(self) : std::string("value");
        const std::size_t required = builtin_required_param_count(*bm);
        if (got < required || got > want) {
            std::string expected = required == want ? std::to_string(want) : std::format("{} to {}", required, want);
            return emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", std::format("method '{}' on '{}' expects {} argument(s), got {}", bm->name, self_name, expected, got)));
        }
        std::vector<std::string_view> params;
        for (std::string_view rest = bm->params; !rest.empty();) {
            auto comma = rest.find(',');
            params.push_back(rest.substr(0, comma));
            if (comma == std::string_view::npos) break;
            rest.remove_prefix(comma + 1);
        }
        for (std::size_t i = 0; i < call.args.size() && i < params.size(); ++i) {
            std::string_view pspec = params[i];
            while (!pspec.empty() && pspec.front() == ' ') pspec.remove_prefix(1);
            if (pspec == "fn" || pspec == "fn_key" || pspec == "fn_pred" ||
                pspec == "fn_map" || pspec == "fn_fold" || pspec == "Acc") continue;
            const auto& arg = call.args[i];
            if (pspec.find('|') != std::string_view::npos) {
                TypeId got_t = infer_expr_type_id_sema(arg.value);
                if (!got_t.is_unknown() && !got_t.is_error() && !got_t.is_foreign() && !got_t.is_never()) {
                    if (cf_.type_table.is_optional(got_t)) {
                        return emit_error(diag_at(arg.line, arg.col, "cfire/UNWRAPPED-OPTIONAL",
                            std::format("argument {} of '{}.{}' expects unwrapped value, got optional '{}'", i + 1, self_name, bm->name, cf_.type_table.to_string(got_t))));
                    }
                    if (cf_.type_table.is_fallible(got_t)) {
                        return emit_error(diag_at(arg.line, arg.col, "cfire/UNHANDLED-RESULT",
                            std::format("argument {} of '{}.{}' expects unwrapped value, got fallible '{}'", i + 1, self_name, bm->name, cf_.type_table.to_string(got_t))));
                    }
                    bool matched = false;
                    std::string expected_names;
                    for (std::string_view rem = pspec; !rem.empty();) {
                        auto bar = rem.find('|');
                        std::string_view alt = rem.substr(0, bar);
                        TypeId alt_t = resolve_builtin_type(alt, self);
                        if (!expected_names.empty()) expected_names += "' or '";
                        expected_names += cf_.type_table.to_string(alt_t);
                        if (cf_.type_table.is_assignable(alt_t, got_t)) {
                            matched = true;
                            break;
                        }
                        if (bar == std::string_view::npos) break;
                        rem.remove_prefix(bar + 1);
                    }
                    if (!matched) {
                        return emit_error(diag_at(arg.line, arg.col, "cfire/TYPE-MISMATCH",
                            std::format("argument {} of '{}.{}' expects '{}', got '{}'",
                                i + 1, self_name, bm->name, expected_names, cf_.type_table.to_string(got_t))));
                    }
                }
                continue;
            }
            TypeId want_t = resolve_builtin_type(params[i], self);
            if (arg.value && std::holds_alternative<ArrayLitExpr>(arg.value->node) && !is_concrete_checkable_type(want_t)) continue;
            // Float literals adapt to the receiver's width too (`x.min(0.5)` on an `f32`).
            TypeId got_t = infer_expr_type_id_sema(arg.value);
            if (cf_.type_table.is_numeric(want_t) && cf_.type_table.is_numeric(got_t) && is_numeric_literal_expr(arg.value)) continue;
            if (auto r = check_type_compatible(want_t, got_t, arg.value,
                    std::format("argument {} of '{}.{}'", i + 1, self_name, bm->name), arg.line, arg.col); !r) {
                return r;
            }
        }
        if (bm->mutates) {
            if (auto r = check_mutable_place(mem.object, "cfire/MUT-RECEIVER", std::format("call mutating method '{}'", bm->name), line, col); !r) {
                return r;
            }
        }
        auto unwrap_borrow = [&](TypeId t) -> TypeId {
            while (t.is_valid()) {
                const auto& kd = cf_.type_table.get(t);
                if ((kd.kind == TypeKind::Borrow || kd.kind == TypeKind::MutBorrow) && kd.elem_type.is_valid()) {
                    t = kd.elem_type;
                } else {
                    break;
                }
            }
            return t;
        };
        TypeId base_self = self.is_valid() ? unwrap_borrow(self) : TypeId{};
        bool is_seq_recv = false;
        if (base_self.is_valid()) {
            const auto sk = cf_.type_table.get(base_self).kind;
            is_seq_recv = (sk == TypeKind::Slice || sk == TypeKind::Array || sk == TypeKind::SeqView);
        }
        if (is_seq_recv && bm->elem_req != ElemConstraint::None) {
            TypeId elem_t = resolve_builtin_type("T", self);
            if (is_concrete_checkable_type(elem_t) && !cf_.type_table.contains_type_param(elem_t) && !cf_.type_table.contains_foreign(elem_t)) {
                switch (bm->elem_req) {
                    case ElemConstraint::Numeric:
                        if (!cf_.type_table.is_numeric_or_constrained(elem_t)) {
                            return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY",
                                std::format("'.{}()' requires numeric elements, got '{}'", bm->name, cf_.type_table.to_string(elem_t))));
                        }
                        break;
                    case ElemConstraint::Ordered: {
                        TypeCapabilities oc = compute_type_capabilities(cf_, elem_t);
                        if (!oc.ordered || !is_type_ordered_sema(elem_t)) {
                            std::string reason = oc.non_ordered_reason.empty()
                                ? std::format("element type '{}' is not ordered", cf_.type_table.to_string(elem_t))
                                : oc.non_ordered_reason;
                            return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY",
                                std::format("'.{}()': {}", bm->name, reason)));
                        }
                        break;
                    }
                    case ElemConstraint::Equatable: {
                        TypeCapabilities eqc = compute_type_capabilities(cf_, elem_t);
                        if (!eqc.equatable) {
                            std::string reason = eqc.non_equatable_reason.empty()
                                ? std::format("element type '{}' is not equatable", cf_.type_table.to_string(elem_t))
                                : eqc.non_equatable_reason;
                            return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY",
                                std::format("'.{}()': {}", bm->name, reason)));
                        }
                        break;
                    }
                    case ElemConstraint::Formattable: {
                        TypeCapabilities fc = compute_type_capabilities(cf_, elem_t);
                        if (!fc.formattable) {
                            std::string reason = fc.non_formattable_reason.empty()
                                ? std::format("element type '{}' is not formattable", cf_.type_table.to_string(elem_t))
                                : fc.non_formattable_reason;
                            return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY",
                                std::format("'.{}()': {}", bm->name, reason)));
                        }
                        break;
                    }
                    case ElemConstraint::None:
                        break;
                }
            }
        }
        return {};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_mutable_place(
        const ExprPtr& obj, std::string_view diag_code, std::string_view action_desc, int line, int col
    ) -> std::expected<void, std::string> {
        if (!obj) return {};
        const Expr* cur = obj;
        while (cur) {
            if (const auto* id = std::get_if<IdentExpr>(&cur->node)) {
                if (imm_vars_.contains(id->name) && !smart_ptr_vars_.contains(id->name)) {
                    if (cur == obj) {
                        if (auto vit = var_type_ids_.find(id->name); vit != var_type_ids_.end()) {
                            const auto& vd = cf_.type_table.get(vit->second);
                            if (vd.kind == TypeKind::MutPtr || vd.kind == TypeKind::MutBorrow) return {};
                        }
                    }
                    if (diag_code == "cfire/MUT-RECEIVER") {
                        return emit_error(diag_at(line, col, diag_code,
                            std::format("cannot {} on immutable variable '{}'; declare it with 'mut'", action_desc, id->name),
                            {{"var", id->name}}));
                    }
                    return emit_error(diag_at(line, col, diag_code,
                        std::format("cannot {} immutable variable '{}'", action_desc, id->name),
                        {{"var", id->name}}));
                }
                if (!is_ident_in_scope_sema(id->name)) {
                    for (const auto& gv : cf_.ast.global_vars) {
                        if (gv.name == id->name && !gv.is_mut &&
                            (gv.package_name.empty() || gv.package_name == pkg_name_)) {
                            return emit_error(diag_at(line, col, diag_code,
                                std::format("cannot {} immutable global '{}'", action_desc, id->name)));
                        }
                    }
                }
                return {};
            }
            if (const auto* un = std::get_if<UnaryExpr>(&cur->node); un && un->op == "*" && un->operand) {
                TypeId ot = infer_expr_type_id_sema(un->operand);
                if (ot.is_valid() && !ot.is_unknown() && !ot.is_error() && !ot.is_foreign()) {
                    const auto& od = cf_.type_table.get(ot);
                    if (od.kind == TypeKind::RawPtr || od.kind == TypeKind::Borrow) {
                        return emit_error(diag_at(line, col, diag_code,
                            std::format("cannot {} through read-only pointer or borrow", action_desc)));
                    }
                }
                return {};
            }
            if (const auto* mem = std::get_if<MemberExpr>(&cur->node); mem && mem->object) {
                TypeId ot = infer_expr_type_id_sema(mem->object);
                if (ot.is_valid() && !ot.is_unknown() && !ot.is_error() && !ot.is_foreign()) {
                    const auto& od = cf_.type_table.get(ot);
                    if (od.kind == TypeKind::Own || od.kind == TypeKind::Shared ||
                        od.kind == TypeKind::MutPtr || od.kind == TypeKind::MutBorrow) {
                        return {};
                    }
                    if (od.kind == TypeKind::RawPtr || od.kind == TypeKind::Borrow) {
                        return emit_error(diag_at(line, col, diag_code,
                            std::format("cannot {} through read-only pointer or borrow", action_desc)));
                    }
                }
                if (const auto* oid = std::get_if<IdentExpr>(&mem->object->node);
                    oid && smart_ptr_vars_.contains(oid->name)) {
                    return {};
                }
                cur = mem->object;
                continue;
            }
            if (const auto* idx = std::get_if<IndexExpr>(&cur->node); idx && idx->object) {
                TypeId ot = infer_expr_type_id_sema(idx->object);
                if (ot.is_valid() && !ot.is_unknown() && !ot.is_error() && !ot.is_foreign()) {
                    const auto& od = cf_.type_table.get(ot);
                    if (od.kind == TypeKind::Own || od.kind == TypeKind::Shared ||
                        od.kind == TypeKind::MutPtr || od.kind == TypeKind::MutBorrow) {
                        return {};
                    }
                    if (od.kind == TypeKind::RawPtr || od.kind == TypeKind::Borrow) {
                        return emit_error(diag_at(line, col, diag_code,
                            std::format("cannot {} through read-only pointer or borrow", action_desc)));
                    }
                }
                cur = idx->object;
                continue;
            }
            return emit_error(diag_at(line, col, diag_code,
                std::format("cannot {} on a temporary or read-only expression; bind it to a 'mut' variable first", action_desc)));
        }
        return {};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::reject_void_value(
        const ExprPtr& e, std::string_view context, int line, int col
    ) -> std::expected<void, std::string> {
        if (!e) return {};
        TypeId t = infer_expr_type_id_sema(e);
        if (t.is_void()) {
            int dline = e->line > 0 ? e->line : line;
            int dcol = e->col > 0 ? e->col : col;
            return emit_error(diag_at(dline, dcol, "cfire/TYPE-MISMATCH",
                std::format("cannot use 'void' expression in {}", context)));
        }
        return {};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_fn_arg_compatible(
        TypeId want_fn,
        TypeId got_fn,
        const ExprPtr& arg_expr,
        const ClosureExpr* cl,
        std::string_view context,
        int line,
        int col
    ) -> std::expected<void, std::string> {
        if (!want_fn.is_valid() || want_fn.is_unknown() || want_fn.is_foreign() || want_fn.is_error()) return {};
        if (!got_fn.is_valid() || got_fn.is_unknown() || got_fn.is_foreign() || got_fn.is_error()) return {};
        const auto& wd = cf_.type_table.get(want_fn);
        if (wd.kind != TypeKind::Function) return {};
        const auto& gd = cf_.type_table.get(got_fn);
        if (gd.kind != TypeKind::Function) {
            return check_type_compatible(want_fn, got_fn, arg_expr, context, line, col);
        }
        if (wd.param_types.size() != gd.param_types.size()) {
            return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                std::format("type mismatch for {}: expected '{}', got '{}'",
                    context, cf_.type_table.to_string(want_fn), cf_.type_table.to_string(got_fn))));
        }
        const TypeId str_view = type_id_of("&str");
        auto is_str_like = [&](TypeId t) { return t == TypeId::Str() || (str_view.is_valid() && t == str_view); };
        auto normalize_std_type_alias = [](std::string s) -> std::string {
            auto rep = [&](std::string_view from, std::string_view to) {
                if (s == from) s = std::string(to);
                else if (s.starts_with("&mut ") && s.substr(5) == from) s = "&mut " + std::string(to);
                else if (s.starts_with("&") && !s.starts_with("&mut ") && s.substr(1) == from) s = "&" + std::string(to);
            };
            rep("websocket.WebSocket", "websocket.Conn");
            rep("WebSocket", "websocket.Conn");
            rep("http.HttpServer", "http.Server");
            rep("sqlite.Db", "sqlite.Conn");
            rep("sqlite.Database", "sqlite.Conn");
            return s;
        };
        for (std::size_t i = 0; i < wd.param_types.size(); ++i) {
            TypeId wp = wd.param_types[i];
            TypeId gp = gd.param_types[i];
            if (!wp.is_valid() || wp.is_unknown() || wp.is_foreign() || wp.is_error() || cf_.type_table.contains_type_param(wp)) continue;
            if (!gp.is_valid() || gp.is_unknown() || gp.is_foreign() || gp.is_error() || cf_.type_table.contains_type_param(gp)) continue;
            if (wp == gp || (is_str_like(wp) && is_str_like(gp))) continue;
            if (normalize_std_type_alias(cf_.type_table.to_string(wp)) ==
                normalize_std_type_alias(cf_.type_table.to_string(gp))) {
                continue;
            }
            return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                std::format("type mismatch for {}: parameter {} expects '{}', got '{}'",
                    context, i + 1, cf_.type_table.to_string(wp), cf_.type_table.to_string(gp))));
        }
        TypeId wr = wd.ret_type;
        TypeId gr = gd.ret_type;
        if (!wr.is_valid() || wr.is_unknown() || wr.is_foreign() || wr.is_error() || cf_.type_table.contains_type_param(wr)) return {};
        if (!gr.is_valid() || gr.is_unknown() || gr.is_foreign() || gr.is_error() || cf_.type_table.contains_type_param(gr)) return {};
        if (wr == gr) return {};
        const TypeId err_t = type_id_of("Error");
        if (cl) {
            if (gr.is_void()) {
                if (wr.is_void() || (cf_.type_table.is_fallible(wr) && cf_.type_table.unwrap_fallible(wr).is_void())) {
                    return {};
                }
                return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                    std::format("type mismatch for {}: expected '{}', got closure returning 'void'",
                        context, cf_.type_table.to_string(want_fn))));
            }
            const ExprPtr* first_ret_expr = nullptr;
            for (const auto& st : cl->body) {
                if (!st) continue;
                if (const auto* rs = std::get_if<ReturnStmt>(&st->node); rs && rs->value) {
                    if (type_name_of(rs->value) == "Error") continue;
                    first_ret_expr = &rs->value;
                    break;
                }
            }
            TypeId target_ret = cf_.type_table.is_fallible(wr) ? cf_.type_table.unwrap_fallible(wr) : wr;
            if (first_ret_expr) {
                if (err_t.is_valid() && gr == err_t && cf_.type_table.is_fallible(wr)) return {};
                return check_type_compatible(target_ret, gr, *first_ret_expr,
                    std::format("return value of {}", context), (*first_ret_expr)->line, (*first_ret_expr)->col);
            }
        }
        if (cf_.type_table.is_fallible(wr)) {
            TypeId uw = cf_.type_table.unwrap_fallible(wr);
            if (gr == uw || (err_t.is_valid() && gr == err_t)) return {};
            if (cf_.type_table.is_assignable(uw, gr)) return {};
        } else if (cf_.type_table.is_optional(wr)) {
            if (cf_.type_table.is_assignable(wr, gr)) return {};
        } else if (cf_.type_table.is_assignable(wr, gr)) {
            return {};
        }
        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
            std::format("type mismatch for {}: expected '{}', got '{}'",
                context, cf_.type_table.to_string(want_fn), cf_.type_table.to_string(got_fn))));
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_builtin_callback_arg(
        const CallExpr& call, const MemberExpr& mem, const BuiltinMethod& bm, int line, int col
    ) -> std::expected<void, std::string> {
        const bool is_fold = (bm.params == "Acc, fn_fold");
        const bool is_cb = is_fold || bm.params == "fn" || bm.params == "fn_key" || bm.params == "fn_pred" || bm.params == "fn_map";
        if (!is_cb) return {};
        TypeId self_tid = builtin_self_type(mem.object);
        TypeId elem_tid = resolve_builtin_type("T", self_tid);
        std::string self_name = self_tid.is_valid() ? cf_.type_table.to_string(self_tid) : std::string("value");
        if (is_fold) {
            if (call.args.empty() || !call.args[0].value) return {};
            TypeId acc_tid = infer_expr_type_id_sema(call.args[0].value);
            if (acc_tid.is_void()) {
                return emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-MISMATCH",
                    std::format("initial accumulator of '{}.fold' cannot be 'void'", self_name)));
            }
            if (!elem_tid.is_valid() || elem_tid.is_unknown() || !acc_tid.is_valid() || acc_tid.is_unknown()) return {};
            TypeId want_fn = cf_.type_table.make_function({acc_tid, elem_tid}, acc_tid);
            std::string ctx = std::format("argument 2 of '{}.fold'", self_name);
            if (call.args.size() >= 2 && call.args[1].value) {
                TypeId got_fn = infer_expr_type_id_sema(call.args[1].value);
                const auto* cl = std::get_if<ClosureExpr>(&call.args[1].value->node);
                return check_fn_arg_compatible(want_fn, got_fn, call.args[1].value, cl, ctx, call.args[1].line, call.args[1].col);
            }
            if (call.block_arg) {
                TypeId got_fn = infer_closure_type_id_sema(*call.block_arg);
                int cl_line = !call.block_arg->body.empty() && call.block_arg->body[0] ? call.block_arg->body[0]->line : line;
                return check_fn_arg_compatible(want_fn, got_fn, nullptr, &*call.block_arg, ctx, cl_line, col);
            }
            return {};
        }
        ExprPtr arg_expr = (!call.args.empty() && call.args[0].value) ? call.args[0].value : nullptr;
        const ClosureExpr* cl = arg_expr ? std::get_if<ClosureExpr>(&arg_expr->node) : (call.block_arg ? &*call.block_arg : nullptr);
        if (!arg_expr && !cl) return {};
        int arg_line = arg_expr ? call.args[0].line : (!cl->body.empty() && cl->body[0] ? cl->body[0]->line : line);
        int arg_col = arg_expr ? call.args[0].col : col;
        std::string ctx = std::format("argument 1 of '{}.{}'", self_name, bm.name);
        if (bm.params == "fn" || bm.params == "fn_pred") {
            TypeId want_fn = resolve_builtin_type(bm.params, self_tid);
            if (!want_fn.is_valid() || want_fn.is_unknown()) return {};
            TypeId got_fn = arg_expr ? infer_expr_type_id_sema(arg_expr) : infer_closure_type_id_sema(*cl);
            return check_fn_arg_compatible(want_fn, got_fn, arg_expr, cl, ctx, arg_line, arg_col);
        }
        if (!elem_tid.is_valid() || elem_tid.is_unknown()) return {};
        TypeId got_fn = arg_expr ? infer_expr_type_id_sema(arg_expr) : infer_closure_type_id_sema(*cl);
        if (!got_fn.is_valid() || got_fn.is_unknown() || got_fn.is_error() || got_fn.is_foreign()) return {};
        const auto& gd = cf_.type_table.get(got_fn);
        if (gd.kind != TypeKind::Function || gd.param_types.size() != 1) {
            return emit_error(diag_at(arg_line, arg_col, "cfire/TYPE-MISMATCH",
                std::format("type mismatch for {}: expected 'fn({}) -> R', got '{}'",
                    ctx, cf_.type_table.to_string(elem_tid), cf_.type_table.to_string(got_fn))));
        }
        const TypeId str_view = type_id_of("&str");
        auto is_str_like = [&](TypeId t) { return t == TypeId::Str() || (str_view.is_valid() && t == str_view); };
        TypeId gp = gd.param_types[0];
        if (gp.is_valid() && !gp.is_unknown() && !gp.is_error() && !gp.is_foreign() &&
            !cf_.type_table.contains_type_param(gp) && gp != elem_tid && !(is_str_like(elem_tid) && is_str_like(gp))) {
            return emit_error(diag_at(arg_line, arg_col, "cfire/TYPE-MISMATCH",
                std::format("type mismatch for {}: parameter 1 expects '{}', got '{}'",
                    ctx, cf_.type_table.to_string(elem_tid), cf_.type_table.to_string(gp))));
        }
        TypeId gr = gd.ret_type;
        if (gr.is_void()) {
            return emit_error(diag_at(arg_line, arg_col, "cfire/TYPE-MISMATCH",
                std::format("callback for '{}.{}' cannot return 'void'", self_name, bm.name)));
        }
        if (bm.params == "fn_key" && gr.is_valid() && !gr.is_unknown() && !gr.is_error() && !gr.is_foreign()) {
            if (cf_.type_table.is_optional(gr) || cf_.type_table.is_fallible(gr) || !is_type_ordered_sema(gr)) {
                return emit_error(diag_at(arg_line, arg_col, "cfire/TYPE-MISMATCH",
                    std::format("sort key type '{}' returned by '{}.{}' callback does not support ascending order ('<')",
                        cf_.type_table.to_string(gr), self_name, bm.name)));
            }
        }
        return {};
    }


    // Canonical cfire spelling for raw C++ members, used for the diagnostic hint and `cfire fix`.
    CFIRE_SEMA_INLINE auto SemaFnChecker::builtin_method_replacement(BuiltinReceiver k, std::string_view m) -> std::string_view {
        if (m == "size" || m == "len") return "length";
        if (k != BuiltinReceiver::Map && (m == "push_back" || m == "emplace_back")) return "push";
        if (k != BuiltinReceiver::Map && m == "pop_back") return "pop";
        if (k == BuiltinReceiver::Map && m == "erase") return "remove";
        if (k == BuiltinReceiver::Map && (m == "count" || m == "find")) return "contains";
        return "";
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_numeric_literal_expr(const ExprPtr& e) -> bool {
        if (!e) return false;
        if (const auto* un = std::get_if<UnaryExpr>(&e->node); un && un->op == "-") return is_numeric_literal_expr(un->operand);
        const auto* lit = std::get_if<LiteralExpr>(&e->node);
        return lit && (lit->kind == TokenKind::Int || lit->kind == TokenKind::Float);
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_builtin_method_surface(const MemberExpr& mem, int line, int col) -> std::expected<void, std::string> {
        if (mem.field == "find" || mem.field == "rfind") return {};  // has its own diagnostic
        if (mem.field == "release" && smart_wrap_of(mem.object) == "own") return {};
        if (const auto* oid = mem.object ? std::get_if<IdentExpr>(&mem.object->node) : nullptr;
            oid && !is_ident_in_scope_sema(oid->name) && (is_namespace_ident_sema(oid->name) || resolve_enum_by_prefix_sema(oid->name) != nullptr)) {
            return {};
        }
        const std::uint16_t bits = builtin_recv_bits(mem.object);
        if (bits == 0) {
            if (mem.field == "len") {
                TypeId recv_t = unwrap_receiver_type(infer_expr_type_id_sema(mem.object), /*unwrap_opt=*/true);
                const auto& rd = cf_.type_table.get(recv_t);
                if (rd.kind == TypeKind::GenericInst && classify_std_container(rd.base_name) != StdContainerKind::None) {
                    return emit_error(diag_at(line, col, "cfire/RETIRED-API", "'.len()' has been renamed; use '.length()' instead", {{"from", ".len("}, {"to", ".length("}}));
                }
            }
            return {};
        }
        if (find_builtin_method(bits, mem.field)) return {};
        if ((bits & BmMap) != 0) {
            TypeId recv_t = builtin_self_type(mem.object);
            bool is_sorted = false;
            if (is_map_like_tid(recv_t, nullptr, nullptr, &is_sorted)) {
                const auto& rd = cf_.type_table.get(recv_t);
                if (rd.kind == TypeKind::GenericInst) {
                    if (mem.field == "upsert") return {};
                    if (is_sorted && (mem.field == "first" || mem.field == "last")) return {};
                    if (mem.field == "size") {
                        return emit_error(diag_at(line, col, "cfire/RETIRED-API", "'.size()' has been retired; use '.length()' instead", {{"from", ".size("}, {"to", ".length("}}));
                    }
                }
            }
        }
        std::string_view type_name = bm_kind_name(bits);
        for (const auto& r : kRetiredBuiltinMethods) {
            if ((r.recv & bits) && r.name == mem.field) {
                return emit_error(diag_at(line, col, "cfire/RETIRED-API", std::format("'.{}()' has been renamed; use '.{}()' instead", mem.field, r.replacement), {{"from", "." + std::string(mem.field) + "("}, {"to", "." + std::string(r.replacement) + "("}}));
            }
        }
        for (const auto& r : kRetiredBuiltinToAssoc) {
            if ((r.recv & bits) && r.name == mem.field) {
                return emit_error(diag_at(line, col, "cfire/RETIRED-API",
                    std::format("'.{}()' has been removed; {}", r.name, r.hint),
                    {{"rewrite", "method_to_assoc"}, {"method", std::string(r.name)}, {"to", std::string(r.target)}}));
            }
        }
        // parsing is associated with the target type (`i32.parse(s)`), not a `str` method.
        if ((bits & BmStr) && mem.field.starts_with("parse_")) {
            std::string target = mem.field.substr(6);
            return emit_error(diag_at(line, col, "cfire/RETIRED-API", std::format("'.{}()' has been removed; use '{}.parse(s)' (returns '{}!')", mem.field, target, target), {{"rewrite", "method_to_assoc"}, {"method", std::string(mem.field)}, {"to", target + ".parse"}}));
        }
        if ((bits & (BmOptional | BmFallible)) != 0) {
            const bool is_opt = (bits & BmOptional) != 0;
            std::string hint;
            if (mem.field == "ignore_error" && is_opt) {
                hint = "; '.ignore_error()' converts 'T!' -> 'T?' and is only valid on fallible 'T!' values";
            } else if (mem.field == "or_error" && !is_opt) {
                hint = "; '.or_error(...)' promotes 'T?' -> 'T!' and is only valid on optional 'T?' values";
            } else if (mem.field == "has_value") {
                hint = is_opt
                    ? "; use 'x != none' or 'if v := x { ... }' in cfire (raw C++ wrapper members are not part of the cfire API)"
                    : "; use 'if v := x { ... }' or 'match x { Ok(v) => ..., Err(e) => ... }' in cfire (raw C++ wrapper members are not part of the cfire API)";
            } else if (mem.field == "value") {
                hint = is_opt
                    ? "; use 'x or default' or 'if v := x { ... }' in cfire (raw C++ wrapper members are not part of the cfire API)"
                    : "; use 'try x', 'x or ...', or 'if v := x { ... }' in cfire (raw C++ wrapper members are not part of the cfire API)";
            } else if (mem.field == "value_or") {
                hint = "; use 'x or fallback' in cfire (raw C++ wrapper members are not part of the cfire API)";
            } else if (mem.field == "error") {
                hint = is_opt
                    ? "; optional 'T?' has no error payload (only 'T!' does)"
                    : "; use 'x or err { ... }' or 'match x { Ok(v) => ..., Err(e) => ... }' in cfire (raw C++ wrapper members are not part of the cfire API)";
            } else {
                hint = "; only '.or_error()' on 'T?' and '.ignore_error()' on 'T!' are supported (unwrap with 'if v := x', 'or', or 'try' first)";
            }
            return emit_error(diag_at(line, col, "cfire/UNKNOWN-METHOD",
                std::format("unknown {} method '{}'{}", type_name, mem.field, hint),
                {{"method", std::string(mem.field)}, {"replacement", ""}}));
        }
        if ((bits & (BmInt | BmFloat | BmBool | BmChar)) && mem.field.size() > 0) {
            // Numbers, floats, bool and char have a closed method set too; anything else is a typo or a C++ member.
            return emit_error(diag_at(line, col, "cfire/UNKNOWN-METHOD", std::format("unknown {} method '{}'", type_name, mem.field), {{"method", std::string(mem.field)}, {"replacement", ""}}));
        }
        auto kind = classify_builtin_receiver(type_name_of(mem.object));
        if (mem.field == "clone") {
            return emit_error(diag_at(line, col, "cfire/UNKNOWN-METHOD",
                std::format("unknown {} method 'clone'; values copy on assignment in cfire — write 'mut copy := xs' for an owned mutable copy", type_name),
                {{"method", "clone"}, {"replacement", ""}}));
        }
        std::string_view repl = builtin_method_replacement(kind, mem.field);
        std::string hint = repl.empty()
            ? std::string("; raw C++ members are not part of the cfire API")
            : std::format("; use '.{}()' instead", repl);
        return emit_error(diag_at(line, col, "cfire/UNKNOWN-METHOD", std::format("unknown {} method '{}'{}", type_name, mem.field, hint), {{"method", std::string(mem.field)}, {"replacement", std::string(repl)}}));
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_stdlib_ns_imported(std::string_view ns, int line, int col) -> std::expected<void, std::string> {
        if (cf_.shadowed_default_qualifiers.contains(std::string(ns))) {
            std::string active_alias = lookup_or_empty(cf_.shadowed_default_qualifiers, std::string(ns));
            return emit_error(diag_at(line, col, "cfire/UNDECLARED-IDENT", std::format("module '{}' is imported as '{}'; use '{}.<member>'", ns, active_alias, active_alias)));
        }
        const auto& idx = StdlibCatalogIndex::instance();
        if (!idx.has_namespace(ns) || is_ident_in_scope_sema(std::string(ns))) return {};
        if (is_stdlib_ns_imported(ns)) return {};
        if (reported_missing_imports_.contains(std::string(ns))) return {};
        reported_missing_imports_.insert(std::string(ns));
        std::string mod_path = idx.import_path_for(ns);
        return emit_error(diag_at(line, col, "cfire/MISSING-IMPORT", std::format("module '{}' is not imported; add 'import \"{}\"'", ns, mod_path), {{"module", mod_path}}));
    }


    // `local_decl`: a local variable's type, which analyze.hpp's declaration pass does not see (stdlib type names).
    CFIRE_SEMA_INLINE auto SemaFnChecker::check_type_ref_separators(const TypeRef& tr, int line, int col, bool local_decl) -> std::expected<void, std::string> {
        if (local_decl && (tr.is_ptr || tr.is_mut_ptr)) {
            return emit_error(diag_at(line, col, "cfire/RAW-POINTER", "raw pointer types ('*T', '*mut T') exist only in C++ interop; hold the value itself, an index, or 'own[T]'/'shared[T]'"));
        }
        if (local_decl && (tr.is_borrow || tr.is_mut_borrow)) {
            return emit_error(diag_at(line, col, "cfire/REFERENCE-TYPE", "'&T' is not a cfire type: write 'T'; a binding of a view is already a view"));
        }
        if (tr.raw_name.starts_with("abi.") || tr.name.starts_with("abi.")) {
            if (local_decl && !CheckedFile::is_stdlib_source_path(path_)) {
                return emit_error(diag_at(line, col, "cfire/STDLIB-ABI-LEAK",
                    std::format("stdlib ABI type '{}' cannot be used outside 'runtime/std/'", tr.raw_name.empty() ? tr.name : tr.raw_name)));
            }
            return {};
        }
        if (!tr.raw_name.empty()) {
            auto dcol = tr.raw_name.find("::");
            auto dot = tr.raw_name.find('.');
            if (dcol != std::string::npos && (dot == std::string::npos || dcol < dot)) {
                std::string qual = tr.raw_name.substr(0, dcol);
                if (!cf_.enums.contains(qual) &&
                    (qual == "cpp" || is_cpp_qualifier_sema(qual) || is_vendor_alias_sema(qual) ||
                     !resolve_stdlib_ns_sema(qual).empty() || is_namespace_ident_sema(qual) ||
                     cf_.shadowed_default_qualifiers.contains(qual))) {
                    std::string rest = tr.raw_name.substr(dcol + 2);
                    return emit_error(diag_at(line, col, "cfire/DEPRECATED-SEPARATOR", std::format("use '{}.{}' instead of '{}::{}'", qual, rest, qual, rest), {{"kind", "qualifier"}}));
                }
            }
            if (dot != std::string::npos) {
                std::string qual = tr.raw_name.substr(0, dot);
                if (cf_.shadowed_default_qualifiers.contains(qual)) {
                    std::string active_alias = lookup_or_empty(cf_.shadowed_default_qualifiers, qual);
                    std::string rest = tr.raw_name.substr(dot + 1);
                    return emit_error(diag_at(line, col, "cfire/UNDECLARED-IDENT", std::format("module '{}' is imported as '{}'; use '{}.{}'", qual, active_alias, active_alias, rest)));
                }
                std::string ns = local_decl ? resolve_stdlib_ns_sema(qual) : std::string();
                if (local_decl && ns.empty() && !is_cpp_qualifier_sema(qual) && !is_vendor_alias_sema(qual)) {
                    if (const auto* se = cfire::StdlibRegistry::instance().find_by_pkg_tag(qual)) {
                        ns = se->ns_alias;
                    } else {
                        std::string resolved_pkg = resolve_pkg_for_qualifier_sema(qual);
                        if (!resolved_pkg.empty()) {
                            if (const auto* se2 = cfire::StdlibRegistry::instance().find_by_pkg_tag(resolved_pkg)) {
                                ns = se2->ns_alias;
                            } else if (resolved_pkg.starts_with("core:") || resolved_pkg.starts_with("ext:")) {
                                ns = cfire::modules::canonical_ns_for_import(resolved_pkg).first;
                            } else if (auto cit = cf_.core_aliases.find(qual); cit != cf_.core_aliases.end()) {
                                ns = cit->second;
                            } else if (resolved_pkg.starts_with("cfire_std_") && StdlibCatalogIndex::instance().has_namespace(qual)) {
                                ns = qual;
                            }
                        }
                    }
                }
                if (!ns.empty() && !is_cpp_qualifier_sema(qual) && !is_vendor_alias_sema(qual)) {
                    const bool manifest = std::filesystem::path(cf_.ast.path).filename() == "build.cf" || cf_.ast.package_name == "build";
                    if (std::string why = stdlib_type_name_problem(ns, tr.raw_name.substr(dot + 1), manifest); !why.empty()) {
                        return emit_error(diag_at(line, col, "cfire/UNKNOWN-STDLIB-TYPE", why));
                    }
                }
            }
            // a bare type name in a local declaration resolves, or it is a cfire error (not a clang one).
            if (local_decl && dot == std::string::npos && dcol == std::string::npos && !tr.is_fn && !tr.is_tuple) {
                if (std::string why = bare_type_name_problem(tr.raw_name, cf_.declared_type_names, fn_type_params_); !why.empty()) {
                    return emit_error(diag_at(line, col, "cfire/UNDECLARED-TYPE", why, {{"name", tr.raw_name}}));
                }
            }
        }
        if (tr.is_map) {
            return emit_error(diag_at(line, col, "cfire/DEPRECATED-MAP-TYPE",
                "raw 'map[K]V' type syntax is not valid in cfire; import \"core:collections\" and use 'collections.Map[K, V]' instead",
                {{"rewrite", "map_to_collections"}}));
        }
        if (tr.elem_type) {
            if (auto r = check_type_ref_separators(*tr.elem_type, line, col, local_decl); !r) return r;
        }
        if (tr.key_type) {
            if (auto r = check_type_ref_separators(*tr.key_type, line, col, local_decl); !r) return r;
        }
        for (const auto& arg : tr.type_args) {
            if (auto r = check_type_ref_separators(arg, line, col, local_decl); !r) return r;
        }
        for (const auto& tup : tr.tuple_types) {
            if (auto r = check_type_ref_separators(tup, line, col, local_decl); !r) return r;
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_ident_in_scope_sema(const std::string& ident) const -> bool {
        if (local_defined_vars_.contains(ident) || mut_vars_.contains(ident) ||
            imm_vars_.contains(ident) || move_params_.contains(ident)) {
            return true;
        }
        if (cf_.fn_sigs.contains(ident)) return true;
        if (!pkg_name_.empty() && cf_.fn_sigs.contains(pkg_name_ + "." + ident)) return true;
        return cf_.all_global_var_names.contains(ident);
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_builtin_ident_sema(std::string_view name) -> bool {
        return name == "_" || name == "break" || name == "continue" ||
               name == "println" || name == "print" || name == "eprintln" || name == "eprint" ||
               name == "format" || name == "embed_bytes" || name == "embed_str" || name == "readln" || name == "input" || name == "black_box" ||
               name == "panic" || name == "assert" ||
               name == "assert_eq" || name == "assert_ne" || name == "assert_true" || name == "assert_false" ||
               name == "assert_err" || name == "assert_ok" || name == "error" || name == "make" ||
               name == "len" || name == "cap" || name == "append" || name == "copy" || name == "delete" ||
               name == "close" || name == "exit" || name == "some" || name == "none" || name == "ok" ||
               name == "err" || name == "own" || name == "shared" || name == "async" ||
               name == "i8" || name == "i16" || name == "i32" || name == "i64" || name == "isize" ||
               name == "u8" || name == "u16" || name == "u32" || name == "u64" || name == "usize" ||
               name == "byte" || name == "f32" || name == "f64" || name == "bool" || name == "str" ||
               name == "char" || name == "void" || name == "any" ||
               name == "c_int" || name == "c_char" || name == "c_void" || name == "c_long" ||
               name == "c_ulong" || name == "c_float" || name == "c_double" ||
               name.starts_with("[]") || name.starts_with("[") || name.starts_with("map[") ||
               name.starts_with("*") || name.starts_with("&");
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_known_identifier_sema(const std::string& name) const -> bool {
        if (cf_.shadowed_default_qualifiers.contains(name)) return false;
        if (cf_.has_cpp_interop && (name == "nullptr" || name == "null")) return true;
        if (name.empty() || is_builtin_ident_sema(name)) return true;
        if (is_ident_in_scope_sema(name)) return true;
        if (is_namespace_ident_sema(name)) return true;
        if (cf_.struct_tags.contains(name) || cf_.struct_defs.contains(name) || cf_.enums.contains(name) || cf_.type_aliases.contains(name) || cf_.variant_to_enum.contains(name)) return true;
        // Check compound names like `Shape.Circle`, `audio.Waveform::Sine`, `Waveform::Sine`, `http.Response`
        auto dot = name.find('.');
        auto dcol = name.find("::");
        std::size_t sep = std::min(dot, dcol);
        if (sep != std::string::npos) {
            std::string prefix = name.substr(0, sep);
            if (is_known_identifier_sema(prefix)) return true;
            if (prefix == "Waveform" || prefix == "SfxPreset" || prefix == "SessionMode" ||
                prefix == "Align" || prefix == "Icon" || prefix == "FrameMode" || prefix == "TouchKind" ||
                prefix == "OpenMode" ||
                prefix == "SeekWhence" || prefix == "Level" || prefix == "Format" || prefix == "Provider") {
                return true;
            }
            if (dcol != std::string::npos) {
                std::string suffix = name.substr(dcol + 2);
                if (cf_.variant_to_enum.contains(suffix)) return true;
            }
        }
        return false;
    }


    // ---------------------------------------------------------------------------------
    // Canonical nominal type identity (canonical type identity)
    //
    // '.' qualifies a package (`webui.App`, `rl.Rectangle`); '::' walks type-level
    // paths (`pkg.Type::Variant`, `Enum::Variant`). The same source type reaches sema in
    // different spellings: the parser joins annotations with '::' (`rl::Rectangle`),
    // struct literals keep the source separator (`rl.Rectangle`), and stdlib catalog
    // signatures are written from inside their module (`App`). Every name -> TypeId
    // conversion goes through `type_id_of`, which restores the package boundary by
    // *resolution* (is the leading segment a package/alias in this file?), never by
    // blind separator rewriting. The canonical key uses the import alias as written.
    // ---------------------------------------------------------------------------------

    CFIRE_SEMA_INLINE auto SemaFnChecker::is_package_qualifier_sema(std::string_view head) const -> bool {
        if (head.empty()) return false;
        return is_cpp_qualifier_sema(head) || is_namespace_ident_sema(head) || is_vendor_alias_sema(head);
    }


    /// Canonicalizes a bare (unwrapped) nominal path: `rl::Rectangle` -> `rl.Rectangle`,
    /// `webui.App` -> `webui.App`, `Enum::Variant` / local `App` unchanged.
    CFIRE_SEMA_INLINE auto SemaFnChecker::canonical_nominal_path_in_pkg_sema(std::string_view name, std::string_view owner_pkg) const -> std::string {
        // Generic application `pkg.Box[T]`: canonicalize the head and each argument.
        if (auto br = name.find('['); br != std::string_view::npos && name.ends_with(']') && br > 0) {
            std::string out = canonical_nominal_path_in_pkg_sema(name.substr(0, br), owner_pkg) + "[";
            std::string_view args = name.substr(br + 1, name.size() - br - 2);
            int depth = 0;
            std::size_t start = 0;
            for (std::size_t i = 0; i <= args.size(); ++i) {
                if (i < args.size() && (args[i] == '[' || args[i] == '(')) ++depth;
                else if (i < args.size() && (args[i] == ']' || args[i] == ')')) --depth;
                else if (i == args.size() || (args[i] == ',' && depth == 0)) {
                    std::string_view a = args.substr(start, i - start);
                    while (!a.empty() && a.front() == ' ') a.remove_prefix(1);
                    if (start > 0) out += ", ";
                    out += canonical_type_name_in_pkg_sema(a, owner_pkg);
                    start = i + 1;
                }
            }
            return out + "]";
        }
        auto sep = name.find_first_of(".:");
        if (sep == std::string_view::npos) {
            // Bare name declared in the owning (non-main) package is that package's type.
            if (!owner_pkg.empty() && owner_pkg != "main" && !name.starts_with("cfire_pkg_") && !name.starts_with("cfire_std_")) {
                if (auto pit = cf_.pkg_nominal_types.find(std::string(owner_pkg)); pit != cf_.pkg_nominal_types.end()) {
                    if (pit->second.contains(std::string(name))) {
                        return std::format("{}.{}", owner_pkg, name);
                    }
                }
            }
            return std::string(name);
        }
        const bool is_dcolon = name[sep] == ':' && sep + 1 < name.size() && name[sep + 1] == ':';
        if (name[sep] == ':' && !is_dcolon) return std::string(name);
        std::string_view head = name.substr(0, sep);
        std::string_view rest = name.substr(sep + (is_dcolon ? 2 : 1));
        if (std::string resolved_pkg = resolve_pkg_for_qualifier_sema(head); !resolved_pkg.empty()) {
            return std::format("{}.{}", resolved_pkg, rest);
        }
        if (is_package_qualifier_sema(head)) return std::format("{}.{}", head, rest);
        return std::string(name);
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::canonical_nominal_path_sema(std::string_view name) const -> std::string {
        return canonical_nominal_path_in_pkg_sema(name, pkg_name_);
    }


    /// Canonicalizes a full type spelling, recursing through the same wrappers that
    /// `TypeTable::from_name` decomposes.
    CFIRE_SEMA_INLINE auto SemaFnChecker::canonical_type_name_in_pkg_sema(std::string_view name, std::string_view owner_pkg) const -> std::string {
        if (name.empty()) return {};
        if (name.ends_with('?')) return canonical_type_name_in_pkg_sema(name.substr(0, name.size() - 1), owner_pkg) + "?";
        if (name.ends_with('!')) return canonical_type_name_in_pkg_sema(name.substr(0, name.size() - 1), owner_pkg) + "!";
        if (name.starts_with("[]")) return "[]" + canonical_type_name_in_pkg_sema(name.substr(2), owner_pkg);
        if (name.starts_with("&mut ")) return "&mut " + canonical_type_name_in_pkg_sema(name.substr(5), owner_pkg);
        if (name.starts_with('&')) return "&" + canonical_type_name_in_pkg_sema(name.substr(1), owner_pkg);
        if (name.starts_with("*mut ")) return "*mut " + canonical_type_name_in_pkg_sema(name.substr(5), owner_pkg);
        if (name.starts_with('*')) return "*" + canonical_type_name_in_pkg_sema(name.substr(1), owner_pkg);
        if (name.starts_with("own[") && name.ends_with(']')) return "own[" + canonical_type_name_in_pkg_sema(name.substr(4, name.size() - 5), owner_pkg) + "]";
        if (name.starts_with("shared[") && name.ends_with(']')) return "shared[" + canonical_type_name_in_pkg_sema(name.substr(7, name.size() - 8), owner_pkg) + "]";
        if (name.starts_with('[')) {
            // Fixed array `[N]T`
            if (auto rb = name.find(']'); rb != std::string_view::npos) {
                return std::string(name.substr(0, rb + 1)) + canonical_type_name_in_pkg_sema(name.substr(rb + 1), owner_pkg);
            }
        }
        if (name.starts_with("map[")) {
            int depth = 0;
            for (std::size_t i = 3; i < name.size(); ++i) {
                if (name[i] == '[') ++depth;
                else if (name[i] == ']' && --depth == 0) {
                    return "map[" + canonical_type_name_in_pkg_sema(name.substr(4, i - 4), owner_pkg) + "]" + canonical_type_name_in_pkg_sema(name.substr(i + 1), owner_pkg);
                }
            }
        }
        if (name.starts_with('(') && name.ends_with(')')) {
            int p_depth = 0;
            int b_depth = 0;
            std::string out = "(";
            std::size_t start = 1;
            bool outer_encloses = true;
            for (std::size_t i = 0; i < name.size(); ++i) {
                if (name[i] == '(') ++p_depth;
                else if (name[i] == ')') {
                    --p_depth;
                    if (p_depth == 0 && i + 1 < name.size()) {
                        outer_encloses = false;
                        break;
                    }
                } else if (name[i] == '[') ++b_depth;
                else if (name[i] == ']') --b_depth;
                else if (name[i] == ',' && p_depth == 1 && b_depth == 0) {
                    std::string_view part = name.substr(start, i - start);
                    while (!part.empty() && std::isspace(static_cast<unsigned char>(part.front()))) part.remove_prefix(1);
                    while (!part.empty() && std::isspace(static_cast<unsigned char>(part.back()))) part.remove_suffix(1);
                    if (out.size() > 1) out += ", ";
                    out += canonical_type_name_in_pkg_sema(part, owner_pkg);
                    start = i + 1;
                }
            }
            if (outer_encloses && p_depth == 0) {
                std::string_view last_part = name.substr(start, (name.size() - 1) - start);
                while (!last_part.empty() && std::isspace(static_cast<unsigned char>(last_part.front()))) last_part.remove_prefix(1);
                while (!last_part.empty() && std::isspace(static_cast<unsigned char>(last_part.back()))) last_part.remove_suffix(1);
                if (out.size() > 1) out += ", ";
                out += canonical_type_name_in_pkg_sema(last_part, owner_pkg);
                out += ")";
                return out;
            }
        }
        if (name.starts_with('(') || name.starts_with("fn")) return std::string(name); // fn types
        return canonical_nominal_path_in_pkg_sema(name, owner_pkg);
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::canonical_type_name_sema(std::string_view name) const -> std::string {
        return canonical_type_name_in_pkg_sema(name, pkg_name_);
    }


    /// Canonicalizes every nominal leaf of a parsed TypeRef (annotations, fields, params).
    CFIRE_SEMA_INLINE auto SemaFnChecker::canonical_typeref_in_pkg_sema(TypeRef tr, std::string_view owner_pkg) const -> TypeRef {
        if (!tr.name.empty() && !tr.is_fn && !tr.is_tuple) tr.name = canonical_type_name_in_pkg_sema(tr.name, owner_pkg);
        if (tr.elem_type) tr.elem_type = std::make_shared<TypeRef>(canonical_typeref_in_pkg_sema(*tr.elem_type, owner_pkg));
        if (tr.key_type) tr.key_type = std::make_shared<TypeRef>(canonical_typeref_in_pkg_sema(*tr.key_type, owner_pkg));
        for (auto& a : tr.type_args) a = canonical_typeref_in_pkg_sema(a, owner_pkg);
        for (auto& t : tr.tuple_types) t = canonical_typeref_in_pkg_sema(t, owner_pkg);
        for (auto& p : tr.fn_params) p = canonical_typeref_in_pkg_sema(p, owner_pkg);
        if (tr.fn_ret) tr.fn_ret = std::make_shared<TypeRef>(canonical_typeref_in_pkg_sema(*tr.fn_ret, owner_pkg));
        return tr;
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::canonical_typeref_sema(TypeRef tr) const -> TypeRef {
        return canonical_typeref_in_pkg_sema(std::move(tr), pkg_name_);
    }


    /// Single entry point for converting a type spelling into an interned TypeId.
    /// Strict: used for explicit annotations, which must be spelled as canonical type identity requires.
    CFIRE_SEMA_INLINE auto SemaFnChecker::type_id_of(std::string_view name) const -> TypeId {
        return cf_.type_table.from_name(canonical_type_name_sema(name));
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::type_id_of(const TypeRef& tr) const -> TypeId {
        return cf_.type_table.from_typeref(canonical_typeref_sema(tr));
    }


    /// Hint: explain local-vs-package mismatches that share a leaf name.
    CFIRE_SEMA_INLINE auto SemaFnChecker::nominal_mismatch_hint_sema(TypeId a, TypeId b) const -> std::string {
        auto is_nominal = [this](TypeId t) {
            if (!t.is_valid() || t.is_unknown()) return false;
            const auto k = cf_.type_table.get(t).kind;
            return k == TypeKind::NominalStruct || k == TypeKind::NominalEnum;
        };
        if (!is_nominal(a) || !is_nominal(b)) return {};
        std::string sa = cf_.type_table.to_string(a);
        std::string sb = cf_.type_table.to_string(b);
        auto leaf_of = [](const std::string& s) -> std::string_view {
            auto p = s.rfind('.');
            return p == std::string::npos ? std::string_view(s) : std::string_view(s).substr(p + 1);
        };
        const bool qa = sa.find('.') != std::string::npos;
        const bool qb = sb.find('.') != std::string::npos;
        if (qa == qb || leaf_of(sa) != leaf_of(sb)) return {};
        const std::string& local = qa ? sb : sa;
        const std::string& pkg = qa ? sa : sb;
        return std::format("; '{}' is a local type, distinct from '{}' (did you mean '{}'?)", local, pkg, pkg);
    }


    /// The qualifier this file uses for a stdlib/vendor module: its import alias if one
    /// was given, otherwise the module's own namespace.
    CFIRE_SEMA_INLINE auto SemaFnChecker::local_qualifier_for_module_sema(std::string_view module_import, std::string_view default_ns) const -> std::string {
        for (const auto& imp : cf_.ast.imports) {
            if (imp.path == module_import && !imp.alias.empty()) return imp.alias;
        }
        return std::string(default_ns);
    }


    /// Stdlib catalog signatures name module-local types bare (`-> App`). Qualify such a
    /// return type with the module's qualifier in this file (`webui.App`), using the
    /// metadata table as the source of truth for which names a module declares.
    CFIRE_SEMA_INLINE auto SemaFnChecker::qualify_stdlib_type_sema(const StdFnSigInfo& sig, std::string_view qualifier) const -> std::string {
        const std::string& t = sig.unwrapped_return_type;
        const auto& idx = StdlibCatalogIndex::instance();
        auto declares = [&](std::string_view bare) {
            if (auto it = idx.ns_types_and_consts.find(sig.ns_alias); it != idx.ns_types_and_consts.end()) {
                return it->second.contains(std::string(bare));
            }
            return false;
        };
        auto is_ident_char = [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
        };
        std::string out;
        out.reserve(t.size() + 16);
        std::size_t pos = 0;
        bool in_q = false;
        while (pos < t.size()) {
            char c = t[pos];
            if (c == '"' && (pos == 0 || t[pos - 1] != '\\')) {
                in_q = !in_q;
                out.push_back(c);
                ++pos;
                continue;
            }
            if (!in_q && (std::isalpha(static_cast<unsigned char>(c)) || c == '_')) {
                bool preceded_by_dot_or_colon = (!out.empty() && (out.back() == '.' || out.back() == ':'));
                std::size_t end = pos + 1;
                while (end < t.size() && is_ident_char(t[end])) ++end;
                std::string_view ident = std::string_view(t).substr(pos, end - pos);
                std::size_t after = end;
                while (after < t.size() && std::isspace(static_cast<unsigned char>(t[after]))) ++after;
                bool followed_by_colon = (after < t.size() && t[after] == ':' && !(after + 1 < t.size() && t[after + 1] == ':'));
                bool followed_by_dot_or_colon = (end < t.size() && (t[end] == '.' || t[end] == ':'));
                bool qualified = false;
                if (!preceded_by_dot_or_colon && !followed_by_colon && !followed_by_dot_or_colon && declares(ident)) {
                    const auto& d = cf_.type_table.get(cf_.type_table.from_name(ident));
                    if (d.kind == TypeKind::NominalStruct || d.kind == TypeKind::NominalEnum) {
                        out += std::string(qualifier);
                        out.push_back('.');
                        out += ident;
                        qualified = true;
                    }
                }
                if (!qualified) out += ident;
                pos = end;
            } else {
                out.push_back(c);
                ++pos;
            }
        }
        return out;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::resolve_ident(const std::string& name) const -> std::optional<Resolution> {
        Resolution res;
        // 1. Function parameter
        if (param_names_.contains(name)) {
            res.kind = SymbolKind::Param;
            res.canonical_name = sanitize_cpp_ident(name);
            res.is_mut = mut_vars_.contains(name);
            res.is_optional = optional_vars_.contains(name);
            res.is_smart_ptr = smart_ptr_vars_.contains(name);
            res.is_raw_ptr = raw_or_smart_ptr_vars_.contains(name) && !smart_ptr_vars_.contains(name);
            if (auto it = var_types_.find(name); it != var_types_.end()) {
                res.type_name = it->second;
            }
            return res;
        }
        // 2. Local variable
        if (local_defined_vars_.contains(name) || mut_vars_.contains(name) || imm_vars_.contains(name)) {
            res.kind = SymbolKind::Local;
            res.canonical_name = sanitize_cpp_ident(name);
            res.is_mut = mut_vars_.contains(name);
            res.is_optional = optional_vars_.contains(name);
            res.is_smart_ptr = smart_ptr_vars_.contains(name);
            res.is_raw_ptr = raw_or_smart_ptr_vars_.contains(name) && !smart_ptr_vars_.contains(name);
            if (auto it = var_types_.find(name); it != var_types_.end()) {
                res.type_name = it->second;
            }
            return res;
        }
        // 3. Enum Variant
        if (auto vit = cf_.variant_to_enum.find(name); vit != cf_.variant_to_enum.end()) {
            res.kind = SymbolKind::EnumVariant;
            res.owner_type = vit->second;
            res.canonical_name = name;
            res.type_name = vit->second;
            return res;
        }
        // 4. Struct
        if (!pkg_name_.empty()) {
            for (const auto& st : cf_.ast.structs) {
                std::string st_pkg = st.package_name.empty() ? cf_.ast.package_name : st.package_name;
                if (st.name == name && st_pkg == pkg_name_) {
                    res.kind = SymbolKind::Struct;
                    res.canonical_name = st.name;
                    res.type_name = st.name;
                    res.package_name = st.package_name;
                    return res;
                }
            }
        }
        for (const auto& st : cf_.ast.structs) {
            if (st.name == name) {
                res.kind = SymbolKind::Struct;
                res.canonical_name = st.name;
                res.type_name = st.name;
                res.package_name = st.package_name;
                return res;
            }
        }
        // 5. Enum (or enum type alias)
        if (cf_.enums.contains(name)) {
            res.kind = SymbolKind::Struct;
            res.canonical_name = name;
            res.type_name = name;
            return res;
        }
        if (cf_.type_aliases.contains(name)) {
            res.kind = SymbolKind::Struct;
            res.canonical_name = name;
            res.type_name = name;
            return res;
        }
        // 6. Global variable
        {
            const std::string target_pkg = pkg_name_.empty() ? cf_.ast.package_name : pkg_name_;
            for (const auto& gv : cf_.ast.global_vars) {
                std::string gv_pkg = gv.package_name.empty() ? cf_.ast.package_name : gv.package_name;
                if (gv.name == name && gv_pkg == target_pkg) {
                    res.kind = SymbolKind::Global;
                    res.package_name = gv.package_name;
                    res.type_name = gv.type ? gv.type->name : "";
                    if (!gv.package_name.empty() && cf_.colliding_gv_names.contains(gv.name)) {
                        res.canonical_name = std::format("cfire_pkg_{}__{}", gv.package_name, sanitize_cpp_ident(gv.name));
                    } else {
                        res.canonical_name = sanitize_cpp_ident(gv.name);
                    }
                    return res;
                }
            }
        }
        for (const auto& gv : cf_.ast.global_vars) {
            if (gv.name == name && gv.package_name.empty()) {
                res.kind = SymbolKind::Global;
                res.package_name = gv.package_name;
                res.type_name = gv.type ? gv.type->name : "";
                res.canonical_name = sanitize_cpp_ident(gv.name);
                return res;
            }
        }
        for (const auto& gv : cf_.ast.global_vars) {
            if (gv.name == name) {
                res.kind = SymbolKind::Global;
                res.package_name = gv.package_name;
                res.type_name = gv.type ? gv.type->name : "";
                if (!gv.package_name.empty() && cf_.colliding_gv_names.contains(gv.name)) {
                    res.canonical_name = std::format("cfire_pkg_{}__{}", gv.package_name, sanitize_cpp_ident(gv.name));
                } else {
                    res.canonical_name = sanitize_cpp_ident(gv.name);
                }
                return res;
            }
        }
        // 7. Function
        if (!pkg_name_.empty()) {
            if (auto pit = cf_.fn_sigs.find(pkg_name_ + "." + name); pit != cf_.fn_sigs.end()) {
                res.kind = SymbolKind::Function;
                res.package_name = pit->second.package_name;
                if (!pit->second.package_name.empty() && cf_.colliding_fn_names.contains(pit->second.name)) {
                    res.canonical_name = std::format("cfire_pkg_{}__{}", pit->second.package_name, sanitize_cpp_ident(pit->second.name));
                } else {
                    res.canonical_name = sanitize_cpp_ident(pit->second.name);
                }
                return res;
            }
        }
        if (auto it = cf_.fn_sigs.find(name); it != cf_.fn_sigs.end()) {
            res.kind = SymbolKind::Function;
            res.package_name = it->second.package_name;
            if (!it->second.package_name.empty() && cf_.colliding_fn_names.contains(it->second.name)) {
                res.canonical_name = std::format("cfire_pkg_{}__{}", it->second.package_name, sanitize_cpp_ident(it->second.name));
            } else {
                res.canonical_name = sanitize_cpp_ident(it->second.name);
            }
            return res;
        }
        // 8. CoreNamespace or Vendor
        if (is_namespace_ident_sema(name) || is_vendor_alias_sema(name) || name == "cpp") {
            res.kind = SymbolKind::CoreNamespace;
            res.canonical_name = name;
            return res;
        }
        return std::nullopt;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::resolve_member(const MemberExpr& mem) const -> std::optional<Resolution> {
        Resolution res;
        if (!mem.object) return std::nullopt;

        // methods on builtin types lower to the `cfire::bm` overload set.
        if (const BuiltinMethod* bm = lookup_builtin_method(mem); bm && bm->lowered) {
            res.kind = SymbolKind::Method;
            res.owner_type = "builtin";
            res.canonical_name = std::format("cfire::bm::{}", bm->name);
            TypeId rt = resolve_builtin_type(bm->ret, builtin_self_type(mem.object));
            if (rt.is_valid()) res.type_name = cf_.type_table.to_string(rt);
            return res;
        }

        // 1. If object is an IdentExpr
        if (const auto* id = std::get_if<IdentExpr>(&mem.object->node)) {
            // Foreign FFI prefix "cpp" or alias
            if (id->name == "cpp" || is_cpp_qualifier_sema(id->name)) {
                res.kind = SymbolKind::CoreNamespace;
                res.canonical_name = mem.field;
                return res;
            }
            // Vendor alias
            if (is_vendor_alias_sema(id->name)) {
                res.kind = SymbolKind::Function;
                res.canonical_name = mem.field;
                return res;
            }
            // Enum variant: Shape::Circle or Shape.Circle (including through enum type aliases)
            if (!is_ident_in_scope_sema(id->name)) {
                if (const auto* en = resolve_enum_by_prefix_sema(id->name)) {
                    res.kind = SymbolKind::EnumVariant;
                    res.owner_type = en->name;
                    res.canonical_name = std::format("{}::{}", id->name, mem.field);
                    res.type_name = en->name;
                    return res;
                }
            }
            // If id is NOT a local/param variable, check core namespace and packages
            if (!param_names_.contains(id->name) && !local_defined_vars_.contains(id->name) &&
                !mut_vars_.contains(id->name) && !imm_vars_.contains(id->name)) {
                std::string resolved_pkg = resolve_pkg_for_qualifier_sema(id->name);
                if (resolved_pkg.empty()) resolved_pkg = id->name;
                std::string pkg_qualified = resolved_pkg + "." + mem.field;
                if (auto it = cf_.fn_sigs.find(pkg_qualified); it != cf_.fn_sigs.end()) {
                    res.kind = SymbolKind::Function;
                    res.package_name = resolved_pkg;
                    if (it->second.is_extern_c) {
                        res.canonical_name = it->second.extern_link_name.empty()
                            ? sanitize_cpp_ident(mem.field)
                            : it->second.extern_link_name;
                    } else if (it->second.is_stdlib && !resolved_pkg.empty()) {
                        res.canonical_name = std::format("cfire_std_{}__{}", resolved_pkg, sanitize_cpp_ident(mem.field));
                    } else if (cf_.colliding_fn_names.contains(mem.field)) {
                        res.canonical_name = std::format("cfire_pkg_{}__{}", resolved_pkg, sanitize_cpp_ident(mem.field));
                    } else {
                        res.canonical_name = sanitize_cpp_ident(mem.field);
                    }
                    return res;
                }
                for (const auto& gv : cf_.ast.global_vars) {
                    if (gv.name == mem.field && gv.package_name == resolved_pkg) {
                        res.kind = SymbolKind::Global;
                        res.package_name = resolved_pkg;
                        res.type_name = gv.type ? gv.type->name : "";
                        if (gv.is_stdlib && !resolved_pkg.empty()) {
                            res.canonical_name = std::format("cfire_std_{}__{}", resolved_pkg, sanitize_cpp_ident(mem.field));
                        } else if (cf_.colliding_gv_names.contains(mem.field)) {
                            res.canonical_name = std::format("cfire_pkg_{}__{}", resolved_pkg, sanitize_cpp_ident(mem.field));
                        } else {
                            res.canonical_name = sanitize_cpp_ident(mem.field);
                        }
                        return res;
                    }
                }
                if (is_namespace_ident_sema(id->name)) {
                    res.kind = SymbolKind::CoreNamespace;
                    std::string actual_ns = resolve_stdlib_ns_sema(id->name);
                    if (actual_ns.empty()) actual_ns = id->name;
                    for (const auto& imp : cf_.ast.imports) {
                        if (imp.alias == id->name) {
                            auto colon = imp.path.rfind(':');
                            auto slash = imp.path.rfind('/');
                            std::size_t sep = std::string::npos;
                            if (colon != std::string::npos && slash != std::string::npos) sep = std::max(colon, slash);
                            else if (colon != std::string::npos) sep = colon;
                            else sep = slash;
                            actual_ns = (sep == std::string::npos) ? imp.path : imp.path.substr(sep + 1);
                            break;
                        }
                    }
                    if (actual_ns == "os" && (mem.field == "stdin" || mem.field == "stdout" || mem.field == "stderr")) {
                        res.canonical_name = std::format("cfire::os::{}_file", mem.field);
                    } else {
                        res.canonical_name = std::format("cfire::{}::{}", actual_ns, mem.field);
                    }
                    return res;
                }
            }
        }

        // 2. Struct fields and methods
        std::string owner_type;
        TypeId raw_obj_t = TypeId::Unknown();
        bool is_type_param_recv = false;
        if (mem.object) {
            raw_obj_t = infer_expr_type_id_sema(mem.object);
            TypeId un_ot = unwrap_receiver_type(raw_obj_t, /*unwrap_opt=*/true);
            const auto& uod = cf_.type_table.get(un_ot);
            if (uod.kind == TypeKind::TypeParam) is_type_param_recv = true;
            owner_type = (uod.kind == TypeKind::GenericInst) ? uod.base_name : uod.name;
            if (auto lb = owner_type.find('['); lb != std::string::npos) owner_type = owner_type.substr(0, lb);
        }
        if (owner_type.empty()) owner_type = type_name_of(mem.object);
        if (fn_type_params_.contains(owner_type)) is_type_param_recv = true;
        if (!is_type_param_recv && !owner_type.empty()) {
            if (auto sit = cf_.struct_tags.find(owner_type); sit != cf_.struct_tags.end()) {
                for (const auto& f : sit->second) {
                    if (f.field_name == mem.field) {
                        res.kind = SymbolKind::Field;
                        res.owner_type = owner_type;
                        res.canonical_name = sanitize_cpp_ident(mem.field);
                        res.type_name = f.field_type.name;
                        res.is_optional = f.field_type.is_optional;
                        res.is_smart_ptr = !f.field_type.smart_wrap.empty();
                        res.is_raw_ptr = f.field_type.is_ptr || f.field_type.is_mut_ptr;
                        std::uint8_t deref_depth = 0;
                        if (raw_obj_t.is_valid() && !raw_obj_t.is_unknown() &&
                            !raw_obj_t.is_error() && !raw_obj_t.is_foreign()) {
                            TypeId cur = raw_obj_t;
                            for (int step = 0; step < 8 && cur.is_valid(); ++step) {
                                const auto& cd = cf_.type_table.get(cur);
                                if (cd.kind == TypeKind::Borrow || cd.kind == TypeKind::MutBorrow) {
                                    cur = cd.elem_type;
                                    continue;
                                }
                                if (cd.kind == TypeKind::Own || cd.kind == TypeKind::Shared ||
                                    cd.kind == TypeKind::RawPtr || cd.kind == TypeKind::MutPtr ||
                                    cd.kind == TypeKind::Optional) {
                                    ++deref_depth;
                                    cur = cd.elem_type;
                                    continue;
                                }
                                break;
                            }
                        }
                        if (deref_depth == 0) {
                            if (const auto* oid = std::get_if<IdentExpr>(&mem.object->node)) {
                                if (smart_ptr_vars_.contains(oid->name) || raw_or_smart_ptr_vars_.contains(oid->name) || optional_vars_.contains(oid->name)) {
                                    deref_depth = 1;
                                }
                            }
                        }
                        res.auto_deref_depth = deref_depth;
                        res.is_auto_deref = (deref_depth > 0);
                        return res;
                    }
                }
            }
            if (owner_type == "MapEntry" && (mem.field == "key" || mem.field == "value")) {
                res.kind = SymbolKind::Field;
                res.owner_type = owner_type;
                res.canonical_name = mem.field;
                std::uint8_t deref_depth = 0;
                if (raw_obj_t.is_valid() && !raw_obj_t.is_unknown() && !raw_obj_t.is_error() && !raw_obj_t.is_foreign()) {
                    TypeId cur = raw_obj_t;
                    for (int step = 0; step < 8 && cur.is_valid(); ++step) {
                        const auto& cd = cf_.type_table.get(cur);
                        if (cd.kind == TypeKind::Borrow || cd.kind == TypeKind::MutBorrow) { cur = cd.elem_type; continue; }
                        if (cd.kind == TypeKind::Own || cd.kind == TypeKind::Shared ||
                            cd.kind == TypeKind::RawPtr || cd.kind == TypeKind::MutPtr ||
                            cd.kind == TypeKind::Optional) {
                            ++deref_depth; cur = cd.elem_type; continue;
                        }
                        break;
                    }
                }
                res.auto_deref_depth = deref_depth;
                res.is_auto_deref = (deref_depth > 0);
                return res;
            }
            if (cf_.methods.contains(owner_type + "::" + mem.field) || cf_.methods.contains(owner_type + "." + mem.field)) {
                res.kind = SymbolKind::Method;
                res.owner_type = owner_type;
                res.canonical_name = std::format("cfire_method_{}", mem.field);
                return res;
            }
        }

        // 3. User method across types
        if (cf_.method_owners.contains(mem.field) || cf_.method_owner.contains(mem.field)) {
            res.kind = SymbolKind::Method;
            res.canonical_name = std::format("cfire_method_{}", mem.field);
            return res;
        }

        return std::nullopt;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::resolve_interface_method_sig_sema(const MemberExpr& mem) const -> const InterfaceMethodSig* {
        if (!mem.object) return nullptr;
        TypeId rt = unwrap_receiver_type(infer_expr_type_id_sema(mem.object), /*unwrap_opt=*/true);
        std::string recv_t = rt.is_valid() && !rt.is_unknown() ? cf_.type_table.to_string(rt) : type_name_of(mem.object);
        if (recv_t.empty()) return nullptr;
        auto it = fn_type_param_bounds_.find(recv_t);
        if (it == fn_type_param_bounds_.end()) return nullptr;
        for (const auto& bound : it->second) {
            auto iit = cf_.interface_defs.find(bound);
            if (iit == cf_.interface_defs.end()) continue;
            for (const auto& m : iit->second.methods) {
                if (m.name == mem.field) return &m;
            }
        }
        return nullptr;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::resolve_enum_by_prefix_sema(std::string_view prefix) const -> const EnumDecl* {
        auto resolve_impl = [&](auto& self, std::string_view pfx, int depth) -> const EnumDecl* {
            if (pfx.empty() || depth > 4) return nullptr;
            std::string p_str(pfx);
            if (auto it = cf_.enums.find(p_str); it != cf_.enums.end()) {
                return &it->second;
            }
            if (auto ait = cf_.type_aliases.find(p_str); ait != cf_.type_aliases.end() && ait->second.target.type_args.empty()) {
                std::string tgt = !ait->second.target.raw_name.empty() ? ait->second.target.raw_name : ait->second.target.name;
                for (std::size_t i = 0; i + 1 < tgt.size(); ++i) {
                    if (tgt[i] == ':' && tgt[i + 1] == ':') { tgt.replace(i, 2, "."); }
                }
                if (const auto* hit = self(self, tgt, depth + 1)) return hit;
            }
            if (auto dot = pfx.find('.'); dot != std::string_view::npos) {
                std::string_view pkg = pfx.substr(0, dot);
                std::string_view ename = pfx.substr(dot + 1);
                std::string rpkg = resolve_pkg_for_qualifier_sema(pkg);
                if (rpkg.empty()) rpkg = std::string(pkg);
                if (auto it = cf_.enums.find(std::format("cfire_std_{}__{}", rpkg, ename)); it != cf_.enums.end()) {
                    return &it->second;
                }
                std::string mangled = std::format("cfire_pkg_{}__{}", rpkg, ename);
                if (auto it = cf_.enums.find(mangled); it != cf_.enums.end()) {
                    return &it->second;
                }
                for (const std::string& ak : {
                         std::format("cfire_std_{}__{}", rpkg, ename),
                         std::format("cfire_pkg_{}__{}", rpkg, ename),
                         std::format("{}.{}", rpkg, ename),
                         std::format("{}.{}", pkg, ename)}) {
                    if (auto ait = cf_.type_aliases.find(ak); ait != cf_.type_aliases.end() && ait->second.target.type_args.empty()) {
                        std::string tgt = !ait->second.target.raw_name.empty() ? ait->second.target.raw_name : ait->second.target.name;
                        for (std::size_t i = 0; i + 1 < tgt.size(); ++i) {
                            if (tgt[i] == ':' && tgt[i + 1] == ':') { tgt.replace(i, 2, "."); }
                        }
                        if (!tgt.contains('.') && !ait->second.source_path.empty()) {
                            // Try resolving target relative to alias's package imports if unqualified
                        }
                        if (const auto* hit = self(self, tgt, depth + 1)) return hit;
                    }
                }
                for (const auto& [k, en] : cf_.enums) {
                    (void)k;
                    std::string orig = en.name;
                    if (orig.starts_with("cfire_pkg_") || orig.starts_with("cfire_std_")) {
                        if (auto sep = orig.find("__"); sep != std::string::npos) orig = orig.substr(sep + 2);
                    }
                    if ((en.package_name == rpkg || en.package_name == pkg) && orig == ename) {
                        return &en;
                    }
                }
            }
            return nullptr;
        };
        return resolve_impl(resolve_impl, prefix, 0);
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_expr_type_unresolved_for_redundancy_sema(const ExprPtr& inner) const -> bool {
        if (!inner) return true;
        auto is_resolution_code = [](std::string_view code) -> bool {
            return code == "cfire/UNRESOLVED-PACKAGE" || code == "cfire/UNKNOWN-MODULE" ||
                   code == "cfire/UNDECLARED-TYPE" || code == "cfire/UNDECLARED-IDENT" ||
                   code == "cfire/UNKNOWN-METHOD" || code == "cfire/UNKNOWN-FIELD" ||
                   code == "cfire/UNKNOWN-STDLIB-FN" || code == "cfire/UNKNOWN-STDLIB-TYPE" ||
                   code == "cfire/SYNTAX";
        };
        for (const auto& d : cf_.diagnostics) {
            if (d.severity == "error" && is_resolution_code(d.code)) return true;
        }
        for (const auto& d : diags_) {
            if (d.severity == "error" && is_resolution_code(d.code)) return true;
        }
        TypeId t = infer_expr_type_id_sema(inner);
        if (t.is_error() || cf_.type_table.contains_error(t)) return true;
        if (!t.is_unknown()) return false;
        if (std::holds_alternative<ArrayLitExpr>(inner->node) ||
            std::holds_alternative<TupleExpr>(inner->node) ||
            std::holds_alternative<ClosureExpr>(inner->node)) {
            return false;
        }
        if (const auto* call = std::get_if<CallExpr>(&inner->node)) {
            if (const auto* cid = call->callee ? std::get_if<IdentExpr>(&call->callee->node) : nullptr) {
                if (auto it = cf_.fn_sigs.find(cid->name); it != cf_.fn_sigs.end() && it->second.return_type.name == "void" && !it->second.return_type.is_fallible && !it->second.return_type.is_optional) {
                    return false;
                }
                if (!pkg_name_.empty()) {
                    if (auto pit = cf_.fn_sigs.find(pkg_name_ + "." + cid->name); pit != cf_.fn_sigs.end() && pit->second.return_type.name == "void" && !pit->second.return_type.is_fallible && !pit->second.return_type.is_optional) {
                        return false;
                    }
                }
            } else if (const auto* mem = call->callee ? std::get_if<MemberExpr>(&call->callee->node) : nullptr) {
                if (const auto* sig = resolve_member_call_sig(*mem); sig && sig->return_type.name == "void" && !sig->return_type.is_fallible && !sig->return_type.is_optional) {
                    return false;
                }
                if (const auto* im = resolve_interface_method_sig_sema(*mem); im && im->return_type.name == "void" && !im->return_type.is_fallible && !im->return_type.is_optional) {
                    return false;
                }
                const auto& idx = StdlibCatalogIndex::instance();
                const auto* obj_id = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                if (obj_id && !is_ident_in_scope_sema(obj_id->name)) {
                    if (std::string ns = resolve_stdlib_ns_sema(obj_id->name); !ns.empty() && idx.has_namespace(ns)) {
                        if (const auto* sfn = idx.find_ns_fn(ns, mem->field); sfn && sfn->unwrapped_return_type == "void" && !sfn->is_fallible && !sfn->is_optional) {
                            return false;
                        }
                    }
                }
            }
        }
        return true;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::expr_returns_fallible_sema(const ExprPtr& e, std::string* out_callee, std::string* out_ret) const -> bool {
        if (!e) return false;
        if (const auto* or_ex = std::get_if<OrExpr>(&e->node)) {
            if (or_ex->fallback_val) {
                return expr_returns_fallible_sema(or_ex->fallback_val, out_callee, out_ret);
            }
            return false;
        }
        if (const auto* call = std::get_if<CallExpr>(&e->node)) {
            if (const auto* cid = std::get_if<IdentExpr>(&call->callee->node);
                cid && cid->name == "make" && call->type_args.size() == 1 && !is_ident_in_scope_sema("make")) {
                // `make(T, ...)` is fallible exactly when the constructor it calls is.
                const TypeRef& t = call->type_args[0];
                const TypeRef& target = (!t.smart_wrap.empty() && t.elem_type) ? *t.elem_type : t;
                if (const FnDecl* ctor = find_user_ctor(target)) {
                    if (out_callee) *out_callee = "make";
                    if (out_ret) *out_ret = format_type_ref_sema(target);
                    return ctor->return_type.is_fallible;
                }
                if (const auto* sc = find_stdlib_ctor(target.name)) {
                    if (const auto* sig = StdlibCatalogIndex::instance().find_ns_fn(sc->ns, std::string(sc->type) + ".make")) {
                        if (out_callee) *out_callee = "make";
                        if (out_ret) *out_ret = std::format("{}.{}", sc->ns, sc->type);
                        return sig->is_fallible;
                    }
                }
                return false;
            }
            if (const auto* cid = std::get_if<IdentExpr>(&call->callee->node)) {
                const FnDecl* sig = nullptr;
                if (!pkg_name_.empty()) {
                    if (auto pit = cf_.fn_sigs.find(pkg_name_ + "." + cid->name); pit != cf_.fn_sigs.end()) {
                        sig = &pit->second;
                    }
                }
                if (!sig) {
                    if (auto it = cf_.fn_sigs.find(cid->name); it != cf_.fn_sigs.end()) {
                        sig = &it->second;
                    }
                }
                if (sig && sig->return_type.is_fallible) {
                    if (out_callee) *out_callee = cid->name;
                    if (out_ret) *out_ret = format_type_ref_sema(sig->return_type);
                    return true;
                }
                if (fn_ret_fallible_vars_.contains(cid->name)) {
                    if (out_callee) *out_callee = cid->name;
                    if (out_ret) *out_ret = "T!";
                    return true;
                }
            } else if (const auto* mem = std::get_if<MemberExpr>(&call->callee->node)) {
                if (TypeId prim = primitive_type_prefix(mem->object); prim.is_valid() && mem->field == "parse") {
                    std::string tname = cf_.type_table.to_string(prim);
                    if (out_callee) *out_callee = tname + ".parse";
                    if (out_ret) *out_ret = tname + "!";
                    return true;
                }
                if (mem->field == "or_error" && mem->object) {
                    TypeId recv_t = builtin_self_type(mem->object);
                    if (cf_.type_table.is_optional(recv_t)) {
                        TypeId elem = cf_.type_table.get(recv_t).elem_type;
                        if (out_callee) *out_callee = "or_error";
                        if (out_ret) *out_ret = elem.is_valid() ? cf_.type_table.to_string(elem) + "!" : std::string("T!");
                        return true;
                    }
                }
                const auto* obj_id = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                if (obj_id && !is_ident_in_scope_sema(obj_id->name)) {
                    if (obj_id->name == "str" && mem->field == "from_utf8") {
                        if (out_callee) *out_callee = "str.from_utf8";
                        if (out_ret) *out_ret = "str!";
                        return true;
                    }
                    if (obj_id->name == "str" && (mem->field == "from_utf8_lossy" || mem->field == "from_bytes_unchecked" || mem->field == "join")) return false;
                    if (obj_id->name == "char" && mem->field == "from_u32") return false;
                }
                const auto& idx = StdlibCatalogIndex::instance();
                if (obj_id && !is_ident_in_scope_sema(obj_id->name) &&
                    resolve_pkg_for_qualifier_sema(obj_id->name) == "core_cli" &&
                    (mem->field == "parse" || mem->field == "try_parse")) {
                    if (out_callee) *out_callee = "cli." + mem->field;
                    if (out_ret) *out_ret = "T!";
                    return true;
                }
                const std::string resolved_ns = obj_id ? resolve_stdlib_ns_sema(obj_id->name) : std::string{};
                if (obj_id && !resolved_ns.empty() && !is_ident_in_scope_sema(obj_id->name)) {
                    if (const auto* sfn = idx.find_ns_fn(resolved_ns, mem->field)) {
                        if (sfn->is_fallible) {
                            if (out_callee) *out_callee = resolved_ns + "." + mem->field;
                            if (out_ret) *out_ret = sfn->return_type;
                            return true;
                        }
                    }
                }
                if (const auto* sig = resolve_member_call_sig(*mem)) {
                    if (sig->return_type.is_fallible) {
                        if (out_callee) *out_callee = mem->field;
                        if (out_ret) *out_ret = format_type_ref_sema(sig->return_type);
                        return true;
                    }
                }
                if (const auto* im = resolve_interface_method_sig_sema(*mem)) {
                    if (im->return_type.is_fallible) {
                        if (out_callee) *out_callee = mem->field;
                        if (out_ret) *out_ret = format_type_ref_sema(im->return_type);
                        return true;
                    }
                }
                auto lookup_recv_fallible = [&](std::string_view raw_t) -> const StdFnSigInfo* {
                    if (raw_t.empty()) return nullptr;
                    if (auto mit = idx.receiver_methods.find(std::string(raw_t) + "." + mem->field);
                        mit != idx.receiver_methods.end()) {
                        return &mit->second;
                    }
                    std::string canon = canonical_nominal_path_sema(raw_t);
                    if (auto dot = canon.find('.'); dot != std::string::npos) {
                        if (std::string cns = resolve_stdlib_ns_sema(canon.substr(0, dot)); !cns.empty()) {
                            canon = cns + canon.substr(dot);
                        }
                    }
                    if (!canon.empty()) {
                        if (auto mit = idx.receiver_methods.find(canon + "." + mem->field);
                            mit != idx.receiver_methods.end()) {
                            return &mit->second;
                        }
                    }
                    return nullptr;
                };
                if (obj_id) {
                    if (const std::string* vt = lookup_var_type_str(obj_id->name)) {
                        if (const auto* m = lookup_recv_fallible(*vt); m && m->is_fallible) {
                            if (out_callee) *out_callee = obj_id->name + "." + mem->field;
                            if (out_ret) *out_ret = m->return_type;
                            return true;
                        }
                    }
                }
                if (mem->object) {
                    if (const auto* m = lookup_recv_fallible(type_name_of(mem->object)); m && m->is_fallible) {
                        if (out_callee) *out_callee = mem->field;
                        if (out_ret) *out_ret = m->return_type;
                        return true;
                    }
                }
            }
        }
        return false;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_expr_fallible_for_unwrap_sema(const ExprPtr& e) const -> bool {
        if (!e) return false;
        if (const auto* or_ex = std::get_if<OrExpr>(&e->node)) {
            if (or_ex->fallback_val) {
                return is_expr_fallible_for_unwrap_sema(or_ex->fallback_val);
            }
            return false;
        }
        if (std::holds_alternative<TryExpr>(e->node)) {
            return false;
        }
        if (expr_returns_fallible_sema(e)) return true;
        if (const auto* id = std::get_if<IdentExpr>(&e->node)) {
            return fallible_vars_.contains(id->name);
        }
        if (const auto* mem = std::get_if<MemberExpr>(&e->node)) {
            if (!mem->is_namespace && mem->object) {
                std::string owner_t = type_name_of(mem->object);
                if (!owner_t.empty()) {
                    for (const auto& st : cf_.ast.structs) {
                        if (st.name == owner_t) {
                            for (const auto& fld : st.fields) {
                                if (fld.name == mem->field) return fld.type.is_fallible;
                            }
                        }
                    }
                }
            }
            return false;
        }
        if (const auto* call = std::get_if<CallExpr>(&e->node)) {
            if (const auto* cid = std::get_if<IdentExpr>(&call->callee->node)) {
                if (cid->name == "ok" || cid->name == "err" || cid->name == "error" || cid->name == "Err") {
                    return true;
                }
                if (fn_ret_fallible_vars_.contains(cid->name)) {
                    return true;
                }
                const bool is_cfire_fn = cf_.fn_sigs.contains(cid->name) ||
                    (!pkg_name_.empty() && cf_.fn_sigs.contains(pkg_name_ + "." + cid->name));
                if (cid->name.starts_with("cpp::") || cid->name.starts_with("cpp.") ||
                    cid->name.starts_with("rl::") || cid->name.starts_with("rg::") ||
                    (!is_cfire_fn && cf_.cpp_fn_params.contains(cid->name))) {
                    return true;
                }
                return false;
            }
            if (const auto* mem = std::get_if<MemberExpr>(&call->callee->node)) {
                if (const BuiltinMethod* bm = lookup_builtin_method(*mem)) return !bm->ret.empty() && bm->ret.ends_with('!');
                const auto& idx = StdlibCatalogIndex::instance();
                const auto* obj_id = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                if (obj_id && !is_ident_in_scope_sema(obj_id->name)) {
                    if (obj_id->name == "cpp") {
                        return true;
                    }
                    std::string resolved_ns = resolve_stdlib_ns_sema(obj_id->name);
                    if ((resolved_ns == "fs" && (mem->field == "read_all" || mem->field == "write_all")) ||
                        (resolved_ns == "os" && mem->field == "socketpair")) {
                        return true;
                    }
                    if (!resolved_ns.empty() && idx.has_namespace(resolved_ns)) {
                        if (const auto* sfn = idx.find_ns_fn(resolved_ns, mem->field)) {
                            return sfn->is_fallible;
                        }
                        return false;
                    }
                }
                if (const auto* sig = resolve_member_call_sig(*mem)) {
                    return sig->return_type.is_fallible;
                }
                if (const auto* im = resolve_interface_method_sig_sema(*mem)) {
                    return im->return_type.is_fallible;
                }
                if (mem->field == "read_str" || mem->field == "write_str" ||
                    mem->field == "read_all" || mem->field == "read" || mem->field == "write" ||
                    mem->field == "call_rpc" || mem->field == "run_webview_test" ||
                    mem->field == "generate_struct" || mem->field == "generate_struct_once" || mem->field == "generate_struct_from_file" ||
                    mem->field == "run_struct" || mem->field == "run_struct_validated" ||
                    mem->field == "embed" || mem->field == "embed_image" ||
                    mem->field == "ocr" || mem->field == "detect_language" ||
                    mem->field == "stream" || mem->field == "ask" || mem->field == "tx") {
                    return true;
                }
                if (auto uit = idx.unambiguous_methods.find(mem->field); uit != idx.unambiguous_methods.end()) {
                    if (uit->second.is_fallible) return true;
                }
                std::string dot_suffix = "." + mem->field;
                for (const auto& [k, minfo] : idx.receiver_methods) {
                    if (k.ends_with(dot_suffix) && minfo.is_fallible) return true;
                }
                std::string col_suffix = "::" + mem->field;
                for (const auto& [k, mdecl] : cf_.methods) {
                    if (k.ends_with(col_suffix) && mdecl.return_type.is_fallible) return true;
                }
                const auto* oid = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                if (oid && (oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) || is_vendor_alias_sema(oid->name))) return true;
            }
        }
        return false;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_expr_optional_for_unwrap_sema(const ExprPtr& e) const -> bool {
        if (!e) return false;
        if (const auto* or_ex = std::get_if<OrExpr>(&e->node)) {
            if (or_ex->fallback_val) {
                return is_expr_optional_for_unwrap_sema(or_ex->fallback_val);
            }
            return false;
        }
        if (const auto* tr = std::get_if<TryExpr>(&e->node)) {
            // `try f` on a `T?!` function leaves a `T?` (`try regex.find(p, s) or { ... }`).
            TypeId unwrapped = infer_expr_type_id_sema(e);
            if (unwrapped.is_valid() && cf_.type_table.is_optional(unwrapped)) return true;
            if (const auto* call = tr->inner ? std::get_if<CallExpr>(&tr->inner->node) : nullptr) {
                if (const auto* mem = std::get_if<MemberExpr>(&call->callee->node)) {
                    if (const auto* sig = resolve_member_call_sig(*mem);
                        sig && sig->return_type.is_fallible && sig->return_type.is_optional) {
                        return true;
                    }
                    const auto* obj_id = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                    const auto& idx = StdlibCatalogIndex::instance();
                    if (obj_id && !is_ident_in_scope_sema(obj_id->name)) {
                        if (std::string ns = resolve_stdlib_ns_sema(obj_id->name); !ns.empty() && idx.has_namespace(ns)) {
                            if (const auto* sfn = idx.find_ns_fn(ns, mem->field)) return sfn->is_fallible && sfn->unwrapped_return_type.ends_with('?');
                        }
                    }
                }
            }
            return false;
        }
        if (expr_returns_optional_sema(e)) return true;
        if (const auto* call = std::get_if<CallExpr>(&e->node)) {
            if (const auto* cid = std::get_if<IdentExpr>(&call->callee->node)) {
                const bool is_cfire_fn = cf_.fn_sigs.contains(cid->name) ||
                    (!pkg_name_.empty() && cf_.fn_sigs.contains(pkg_name_ + "." + cid->name));
                if (cid->name.starts_with("cpp::") || cid->name.starts_with("cpp.") ||
                    cid->name.starts_with("rl::") || cid->name.starts_with("rg::") ||
                    (!is_cfire_fn && cf_.cpp_fn_params.contains(cid->name))) {
                    return true;
                }
                return false;
            }
            if (const auto* mem = std::get_if<MemberExpr>(&call->callee->node)) {
                const auto& idx = StdlibCatalogIndex::instance();
                if (type_name_of(e).ends_with("?")) return true;  // a typed receiver method (`pq.pop() -> T?`)
                if (const BuiltinMethod* bm = lookup_builtin_method(*mem)) return !bm->ret.empty() && bm->ret.ends_with('?');
                const auto* obj_id = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                if (obj_id && !is_ident_in_scope_sema(obj_id->name)) {
                    if (obj_id->name == "cpp") {
                        return true;
                    }
                    if (std::string ns = resolve_stdlib_ns_sema(obj_id->name); !ns.empty() && idx.has_namespace(ns)) {
                        if (const auto* sfn = idx.find_ns_fn(ns, mem->field)) {
                            return sfn->is_optional;
                        }
                        return false;
                    }
                }
                if (const auto* sig = resolve_member_call_sig(*mem)) {
                    return sig->return_type.is_optional && !sig->return_type.is_fallible;
                }
                if (const auto* im = resolve_interface_method_sig_sema(*mem)) {
                    return im->return_type.is_optional && !im->return_type.is_fallible;
                }
                if (auto uit = idx.unambiguous_methods.find(mem->field); uit != idx.unambiguous_methods.end()) {
                    if (uit->second.is_optional) return true;
                }
                std::string dot_suffix = "." + mem->field;
                for (const auto& [k, minfo] : idx.receiver_methods) {
                    if (k.ends_with(dot_suffix) && minfo.is_optional) return true;
                }
                std::string col_suffix = "::" + mem->field;
                for (const auto& [k, mdecl] : cf_.methods) {
                    if (k.ends_with(col_suffix) && mdecl.return_type.is_optional) return true;
                }
                const auto* oid = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                if (oid && (oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) || is_vendor_alias_sema(oid->name))) return true;
            }
        }
        return false;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::validate_move_operand(
        const ExprPtr& operand,
        bool required_by_sig,
        int line,
        int col
    ) -> std::expected<void, std::string> {
        if (!operand) return {};
        if (std::holds_alternative<UnaryExpr>(operand->node)) {
            return emit_error(diag_at(line, col, "cfire/INVALID-MOVE", std::format("cannot use 'move' on temporary or unary expression; 'move' only applies to owned variables")));
        }
        auto pi = extract_path_info(operand);
        if (!pi) {
            return emit_error(diag_at(line, col, "cfire/INVALID-MOVE", std::format("cannot use 'move' on temporary or literal expression; 'move' only applies to owned variables")));
        }
        if (pi->path == pi->root && scalar_primitive_vars_.contains(pi->root) && !required_by_sig) {
            std::string tname = lookup_or(var_types_, pi->root, "primitive");
            return emit_error(diag_at(line, col, "cfire/INVALID-MOVE", std::format("'move' has no effect on Copy primitive variable '{}' of type '{}'", pi->root, tname)));
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_effectful_stmt_expr(const ExprPtr& e) -> bool {
        if (!e) return true;
        if (std::holds_alternative<CallExpr>(e->node) ||
            std::holds_alternative<MatchExpr>(e->node)) {
            return true;
        }
        if (const auto* tr = std::get_if<TryExpr>(&e->node)) {
            return is_effectful_stmt_expr(tr->inner);
        }
        if (const auto* or_ex = std::get_if<OrExpr>(&e->node)) {
            return is_effectful_stmt_expr(or_ex->inner) || !or_ex->handler_body.empty();
        }
        if (const auto* id = std::get_if<IdentExpr>(&e->node)) {
            return id->name == "break" || id->name == "continue";
        }
        return false;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::extract_root_ident_sema(const ExprPtr& e) -> std::string {
        if (!e) return "";
        if (const auto* id = std::get_if<IdentExpr>(&e->node)) return id->name;
        if (const auto* mem = std::get_if<MemberExpr>(&e->node)) return extract_root_ident_sema(mem->object);
        if (const auto* idx = std::get_if<IndexExpr>(&e->node)) return extract_root_ident_sema(idx->object);
        if (const auto* sl = std::get_if<SliceExpr>(&e->node)) return extract_root_ident_sema(sl->object);
        if (const auto* call = std::get_if<CallExpr>(&e->node)) return extract_root_ident_sema(call->callee);
        if (const auto* un = std::get_if<UnaryExpr>(&e->node)) return extract_root_ident_sema(un->operand);
        if (const auto* tr = std::get_if<TryExpr>(&e->node)) return extract_root_ident_sema(tr->inner);
        if (const auto* or_ex = std::get_if<OrExpr>(&e->node)) return extract_root_ident_sema(or_ex->inner);
        if (const auto* bin = std::get_if<BinaryExpr>(&e->node)) {
            auto l = extract_root_ident_sema(bin->left);
            return !l.empty() ? l : extract_root_ident_sema(bin->right);
        }
        return "";
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_expr(const ExprPtr& e, TypeId expected) -> std::expected<void, std::string> {
        if (!e) return {};
        const std::size_t errors_before = errors_.size();
        auto finalize = [&](std::expected<void, std::string> res) -> std::expected<void, std::string> {
            if (!res || errors_.size() > errors_before) {
                e->resolved_type_id = TypeId::Error().index;
                return res;
            }
            if (e->resolved_type_id == 0) {
                TypeId t = infer_expr_type_id_sema(e);
                if (t.is_unknown() && expected.is_valid() && !expected.is_unknown()) {
                    if (const auto* lit = std::get_if<LiteralExpr>(&e->node); lit && lit->kind == TokenKind::KwNone &&
                        cf_.type_table.is_optional(expected)) {
                        t = expected;
                    } else if (auto* arr = std::get_if<ArrayLitExpr>(&e->node); arr && arr->elements.empty()) {
                        const auto& ed = cf_.type_table.get(expected);
                        if (ed.kind == TypeKind::Slice || ed.kind == TypeKind::Array) {
                            arr->resolved_elem_type_id = ed.elem_type.index;
                            t = cf_.type_table.make_slice(ed.elem_type);
                        }
                    }
                }
                if (t.is_valid()) e->resolved_type_id = t.index;
                if (t.is_unknown() && errors_.empty() && !cf_.has_cpp_interop && fn_type_params_.empty() &&
                    !non_value_ctx_exprs_.contains(e) &&
                    std::filesystem::path(cf_.ast.path).filename() != "build.cf" &&
                    cf_.ast.package_name != "build") {
                    const bool skip_node =
                        std::holds_alternative<LiteralExpr>(e->node) ||
                        std::holds_alternative<ArrayLitExpr>(e->node) ||
                        std::holds_alternative<ClosureExpr>(e->node) ||
                        std::holds_alternative<IdentExpr>(e->node);
                    bool skip_member_or_call = false;
                    if (const auto* mem = std::get_if<MemberExpr>(&e->node)) {
                        if (callee_members_.contains(mem)) {
                            skip_member_or_call = true;
                        } else if (mem->object) {
                            if (const auto* oid = std::get_if<IdentExpr>(&mem->object->node)) {
                                if (!is_ident_in_scope_sema(oid->name) &&
                                    (oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) ||
                                     is_vendor_alias_sema(oid->name) || is_namespace_ident_sema(oid->name) ||
                                     is_unresolved_local_pkg_alias_sema(oid->name) ||
                                     resolve_enum_by_prefix_sema(oid->name) != nullptr ||
                                     cf_.struct_defs.contains(oid->name) || cf_.enums.contains(oid->name))) {
                                    skip_member_or_call = true;
                                }
                            }
                        }
                    } else if (const auto* cl = std::get_if<CallExpr>(&e->node); cl && cl->callee) {
                        if (const auto* cm = std::get_if<MemberExpr>(&cl->callee->node); cm && cm->object) {
                            if (const auto* oid = std::get_if<IdentExpr>(&cm->object->node)) {
                                if (oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) ||
                                    is_vendor_alias_sema(oid->name) ||
                                    is_unresolved_local_pkg_alias_sema(oid->name)) {
                                    skip_member_or_call = true;
                                }
                            }
                        }
                    }
                    if (!skip_node && !skip_member_or_call) {
                        bool has_unresolved_local = false;
                        for (const auto& imp : cf_.ast.imports) {
                            if (!imp.path.starts_with("./") && !imp.path.starts_with("../")) continue;
                            auto slash = imp.path.rfind('/');
                            std::string_view tail = (slash == std::string_view::npos)
                                ? std::string_view(imp.path)
                                : std::string_view(imp.path).substr(slash + 1);
                            std::string_view eff_alias = imp.alias.empty() ? tail : std::string_view(imp.alias);
                            if (is_unresolved_local_pkg_alias_sema(eff_alias)) {
                                has_unresolved_local = true;
                                break;
                            }
                        }
                        if (!has_unresolved_local) {
                            e->resolved_type_id = TypeId::Error().index;
                            if (const auto* mem = std::get_if<MemberExpr>(&e->node)) {
                                return emit_error(diag_at(e->line, e->col, "cfire/UNKNOWN-FIELD",
                                    std::format("unknown field or member '{}'", mem->field)));
                            }
                            return emit_error(diag_at(e->line, e->col, "cfire/UNKNOWN-TYPE",
                                "cannot resolve type of expression"));
                        }
                    }
                }
            }
            return res;
        };
        if (auto* id = std::get_if<IdentExpr>(&e->node)) {
            id->resolution = resolve_ident(id->name);
            if (id->name == "_") return finalize({});
            if (id->name == "break" || id->name == "continue") {
                if (loop_depth_ == 0) {
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/BREAK-OUTSIDE-LOOP", std::format("'{}' cannot be used outside of a 'for' loop", id->name))));
                }
                return finalize({});
            }
            if (auto r = record_var_read(id->name, e->line, e->col, e->id); !r) return finalize(std::move(r));
            auto dot = id->name.find('.');
            auto dcol = id->name.find("::");
            std::size_t sep = std::min(dot, dcol);
            if (sep != std::string::npos) {
                std::string prefix = id->name.substr(0, sep);
                if (!is_ident_in_scope_sema(prefix)) {
                    cf_.mark_qualifier_used(path_, prefix);
                    std::string mp = CheckedFile::extract_mangled_pkg(prefix);
                    if (!mp.empty() && mp != cf_.normalize_pkg(pkg_name_)) {
                        cf_.mark_qualifier_used(path_, mp);
                    }
                    if (std::string leaf = CheckedFile::extract_mangled_stdlib_leaf(prefix); !leaf.empty()) {
                        cf_.mark_qualifier_used(path_, leaf);
                    }
                    if (const auto* en = resolve_enum_by_prefix_sema(prefix)) {
                        cf_.mark_type_used(en->package_name, en->name);
                        cf_.mark_package_import_used(path_, pkg_name_, en->package_name);
                        check_cross_package_decl(en->package_name, en->is_pub, "enum",
                            CheckedFile::strip_pkg_mangle(en->name), en->source_path, en->line, e->line, e->col);
                    } else if (dot != std::string::npos && dcol != std::string::npos && dot < dcol) {
                        std::string epfx = id->name.substr(0, dcol);
                        if (const auto* qen = resolve_enum_by_prefix_sema(epfx)) {
                            cf_.mark_type_used(qen->package_name, qen->name);
                            cf_.mark_package_import_used(path_, pkg_name_, qen->package_name);
                            check_cross_package_decl(qen->package_name, qen->is_pub, "enum",
                                CheckedFile::strip_pkg_mangle(qen->name), qen->source_path, qen->line, e->line, e->col);
                        }
                    }
                }
                if (auto r = check_stdlib_ns_imported(prefix, e->line, e->col); !r) return finalize(std::move(r));
            }
            if (id->resolution) {
                const auto& res = *id->resolution;
                if (res.kind == SymbolKind::CoreNamespace) {
                    cf_.mark_qualifier_used(path_, id->name);
                } else if (res.kind == SymbolKind::EnumVariant) {
                    if (const DeclVisInfo* dv = cf_.lookup_type_vis(res.owner_type, pkg_name_)) {
                        cf_.mark_type_used(dv->package_name, dv->name);
                        cf_.mark_package_import_used(path_, pkg_name_, dv->package_name);
                        check_cross_package_decl(dv->package_name, dv->is_pub, dv->kind, dv->name,
                            dv->source_path, dv->line, e->line, e->col);
                    }
                } else if (res.kind == SymbolKind::Struct) {
                    if (const DeclVisInfo* dv = cf_.lookup_type_vis(res.type_name, pkg_name_)) {
                        cf_.mark_type_used(dv->package_name, dv->name);
                        cf_.mark_package_import_used(path_, pkg_name_, dv->package_name);
                        check_cross_package_decl(dv->package_name, dv->is_pub, dv->kind, dv->name,
                            dv->source_path, dv->line, e->line, e->col);
                    }
                } else if (res.kind == SymbolKind::Global) {
                    for (const auto& gv : cf_.ast.global_vars) {
                        if (gv.name == id->name && cf_.normalize_pkg(gv.package_name) == cf_.normalize_pkg(res.package_name)) {
                            cf_.mark_global_used(gv.package_name, gv.name);
                            cf_.mark_package_import_used(path_, pkg_name_, gv.package_name);
                            check_cross_package_decl(gv.package_name, gv.is_pub, "global", gv.name,
                                gv.source_path, gv.line, e->line, e->col);
                            break;
                        }
                    }
                } else if (res.kind == SymbolKind::Function) {
                    const FnDecl* sig = nullptr;
                    if (!res.package_name.empty()) {
                        if (auto pit = cf_.fn_sigs.find(res.package_name + "." + id->name); pit != cf_.fn_sigs.end()) sig = &pit->second;
                    }
                    if (!sig) {
                        if (auto it = cf_.fn_sigs.find(id->name); it != cf_.fn_sigs.end()) sig = &it->second;
                    }
                    if (sig && !sig->receiver) {
                        cf_.mark_package_import_used(path_, pkg_name_, sig->package_name);
                        check_cross_package_decl(sig->package_name, sig->is_pub, "fn", sig->name,
                            sig->source_path, sig->line, e->line, e->col);
                        if (sig->name != fn_name_ || cf_.normalize_pkg(sig->package_name) != cf_.normalize_pkg(pkg_name_)) {
                            cf_.mark_fn_used(sig->package_name, sig->name);
                        }
                    }
                }
            }
            if (!is_known_identifier_sema(id->name)) {
                if (cf_.shadowed_default_qualifiers.contains(id->name)) {
                    std::string active_alias = lookup_or_empty(cf_.shadowed_default_qualifiers, id->name);
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNDECLARED-IDENT", std::format("module '{}' is imported as '{}'; use '{}.<member>'", id->name, active_alias, active_alias))));
                }
                if (cf_.cpp_fn_params.contains(id->name)) {
                    std::string cpp_q = cf_.cpp_qualifiers.empty() ? "cpp" : *cf_.cpp_qualifiers.begin();
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNDECLARED-IDENT", std::format("undeclared identifier '{}'; did you mean '{}.{}'?", id->name, cpp_q, id->name))));
                }
                if (id->name == "null" || id->name == "nullptr") {
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNDECLARED-IDENT",
                        std::format("'{}' is not a cfire keyword; use 'none' for empty optionals or pointers", id->name))));
                }
                return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNDECLARED-IDENT", std::format("undeclared identifier '{}'", id->name))));
            }
            if (!non_value_ctx_exprs_.contains(e) && !is_ident_in_scope_sema(id->name)) {
                auto is_builtin_callable = [](std::string_view n) -> bool {
                    return n == "println" || n == "print" || n == "eprintln" || n == "eprint" ||
                           n == "format" || n == "embed_bytes" || n == "embed_str" || n == "readln" || n == "input" || n == "black_box" ||
                           n == "panic" || n == "assert" || n == "assert_eq" || n == "assert_ne" ||
                           n == "assert_true" || n == "assert_false" || n == "assert_err" || n == "assert_ok" ||
                           n == "error" || n == "make" || n == "len" || n == "cap" || n == "append" ||
                           n == "copy" || n == "delete" || n == "close" || n == "exit" || n == "some" ||
                           n == "ok" || n == "err" || n == "own" || n == "shared" || n == "async";
                };
                auto is_primitive_type_kw = [](std::string_view n) -> bool {
                    return n == "i8" || n == "i16" || n == "i32" || n == "i64" || n == "isize" ||
                           n == "u8" || n == "u16" || n == "u32" || n == "u64" || n == "usize" ||
                           n == "byte" || n == "f32" || n == "f64" || n == "bool" || n == "str" ||
                           n == "char" || n == "void" || n == "any" || n == "c_int" || n == "c_char" ||
                           n == "c_void" || n == "c_long" || n == "c_ulong" || n == "c_float" ||
                           n == "c_double";
                };
                if (is_builtin_callable(id->name)) {
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/INVALID-EXPR",
                        std::format("builtin '{}' must be called with '(...)', not used as a bare value", id->name))));
                }
                if (is_primitive_type_kw(id->name)) {
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/INVALID-EXPR",
                        std::format("type '{}' cannot be used as a value", id->name))));
                }
                if (is_namespace_ident_sema(id->name) && !is_cpp_qualifier_sema(id->name)) {
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/INVALID-EXPR",
                        std::format("module namespace '{}' cannot be used as a value; access a member with '{}.<name>'", id->name, id->name))));
                }
                if ((cf_.struct_tags.contains(id->name) || cf_.enums.contains(id->name) || cf_.type_aliases.contains(id->name)) &&
                    !cf_.variant_to_enum.contains(id->name)) {
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/INVALID-EXPR",
                        std::format("type '{}' cannot be used as a value", id->name))));
                }
            }
            if (in_old_ && !ensures_ret_binder_.empty() && id->name == ensures_ret_binder_) {
                return finalize(emit_error(diag_at(e->line, e->col, "cfire/CONTRACT-ERROR",
                    std::format("cannot reference 'ensures' return binding '{}' inside 'old(...)'", id->name))));
            }
            return finalize({});
        }
        if (const auto* lit = std::get_if<LiteralExpr>(&e->node)) {
            auto r = check_literal_expr(*lit, e->line, e->col);
            if (r && lit->kind == TokenKind::KwNone && expected.is_valid() && !expected.is_unknown() &&
                cf_.type_table.is_optional(expected)) {
                e->resolved_type_id = expected.index;
            }
            return finalize(std::move(r));
        }
        if (const auto* un = std::get_if<UnaryExpr>(&e->node)) {
            if ((un->op == "&" || un->op == "&mut") && !CheckedFile::is_stdlib_source_path(path_)) {
                return finalize(emit_error(diag_at(e->line, e->col, "cfire/RAW-POINTER", std::format(
                    "'{}x' takes a raw pointer, which cfire keeps to C++ interop: pass the value itself (parameters are views by default, "
                    "'mut' when the callee changes it), give each task its slot with 'scope.spawn |mut xs[i]|', hold heap data in "
                    "'own[T]'/'shared[T]', or move raw pointer code into a '.c'/'.cpp' helper via 'build.CC' + 'import c'", un->op == "&mut" ? "&mut " : "&"))));
            }
            if (un->op == "*") {
                return finalize(emit_error(diag_at(e->line, e->col, "cfire/RAW-POINTER",
                    "'*p' dereferences a raw pointer, which cfire keeps to C++ interop: read a locked value as 'guard.value', "
                    "reach an 'own[T]'/'shared[T]' through its fields, or move raw pointer code into a '.c'/'.cpp' helper via 'build.CC' + 'import c'")));
            }
            if (auto r = check_unary_expr(*un, e->line, e->col); !r) return finalize(std::move(r));
            if (un->op == "!" || un->op == "not") return finalize(check_bool_condition(un->operand, "operand of '!'"));
            return finalize({});
        }
        if (const auto* bin = std::get_if<BinaryExpr>(&e->node)) {
            return finalize(check_binary_expr(*bin, e->line, e->col));
        }
        if (auto* mem = std::get_if<MemberExpr>(&e->node); mem && mem->field == "value" && mem->object) {
            TypeId un_ot = unwrap_receiver_type(infer_expr_type_id_sema(mem->object), /*unwrap_opt=*/true);
            std::string ot = un_ot.is_valid() && !un_ot.is_unknown() ? cf_.type_table.to_string(un_ot) : type_name_of(mem->object);
            if (ot.starts_with("sync.MutexGuard[") || ot.starts_with("MutexGuard[")) cf_.guard_value_members.insert(mem);
        }
        if (auto* mem = std::get_if<MemberExpr>(&e->node)) {
            if (auto r = check_member_expr(*mem, e->line, e->col); !r) return finalize(std::move(r));
            mem->resolution = resolve_member(*mem);
            if (const auto* oid = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                oid && !is_ident_in_scope_sema(oid->name)) {
                if (oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) ||
                    is_vendor_alias_sema(oid->name) || is_namespace_ident_sema(oid->name)) {
                    cf_.mark_qualifier_used(path_, oid->name);
                }
                if (const auto* qen = resolve_enum_by_prefix_sema(oid->name + "." + mem->field)) {
                    cf_.mark_qualifier_used(path_, oid->name);
                    cf_.mark_type_used(qen->package_name, qen->name);
                    cf_.mark_package_import_used(path_, pkg_name_, qen->package_name);
                    check_cross_package_decl(qen->package_name, qen->is_pub, "enum",
                        CheckedFile::strip_pkg_mangle(qen->name), qen->source_path, qen->line, e->line, e->col);
                }
                if (mem->resolution && !mem->resolution->package_name.empty()) {
                    cf_.mark_qualifier_used(path_, oid->name);
                }
            }
            if (mem->resolution) {
                const auto& res = *mem->resolution;
                if (res.kind == SymbolKind::Function) {
                    const FnDecl* sig = nullptr;
                    if (!res.package_name.empty()) {
                        if (auto pit = cf_.fn_sigs.find(res.package_name + "." + mem->field); pit != cf_.fn_sigs.end()) sig = &pit->second;
                    }
                    if (!sig) {
                        if (auto it = cf_.fn_sigs.find(mem->field); it != cf_.fn_sigs.end()) sig = &it->second;
                    }
                    if (sig && !sig->receiver) {
                        cf_.mark_package_import_used(path_, pkg_name_, sig->package_name);
                        check_cross_package_decl(sig->package_name, sig->is_pub, "fn", sig->name,
                            sig->source_path, sig->line, e->line, e->col);
                        if (sig->name != fn_name_ || cf_.normalize_pkg(sig->package_name) != cf_.normalize_pkg(pkg_name_)) {
                            cf_.mark_fn_used(sig->package_name, sig->name);
                        }
                    }
                } else if (res.kind == SymbolKind::Global) {
                    for (const auto& gv : cf_.ast.global_vars) {
                        if (gv.name == mem->field && cf_.normalize_pkg(gv.package_name) == cf_.normalize_pkg(res.package_name)) {
                            cf_.mark_global_used(gv.package_name, gv.name);
                            cf_.mark_package_import_used(path_, pkg_name_, gv.package_name);
                            check_cross_package_decl(gv.package_name, gv.is_pub, "global", gv.name,
                                gv.source_path, gv.line, e->line, e->col);
                            break;
                        }
                    }
                } else if (res.kind == SymbolKind::EnumVariant) {
                    if (const DeclVisInfo* dv = cf_.lookup_type_vis(res.owner_type, pkg_name_)) {
                        cf_.mark_type_used(dv->package_name, dv->name);
                        cf_.mark_package_import_used(path_, pkg_name_, dv->package_name);
                        check_cross_package_decl(dv->package_name, dv->is_pub, dv->kind, dv->name,
                            dv->source_path, dv->line, e->line, e->col);
                    }
                } else if ((res.kind == SymbolKind::Method || res.kind == SymbolKind::Field) &&
                           !res.owner_type.empty() && res.owner_type != "builtin") {
                    if (const DeclVisInfo* dv = cf_.lookup_type_vis(res.owner_type, pkg_name_)) {
                        bool is_own_receiver_access = false;
                        if (!receiver_name_.empty() && dv->name == receiver_type_base_) {
                            if (const auto* oid = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr) {
                                if (oid->name == receiver_name_) {
                                    is_own_receiver_access = true;
                                }
                            }
                        }
                        if (!is_own_receiver_access) {
                            cf_.mark_type_used(dv->package_name, dv->name);
                        }
                        check_cross_package_decl(dv->package_name, dv->is_pub, dv->kind, dv->name,
                            dv->source_path, dv->line, e->line, e->col);
                    }
                    if (res.kind == SymbolKind::Method) {
                        cf_.mark_method_used(res.owner_type, mem->field);
                    }
                } else if (res.kind == SymbolKind::Method && res.owner_type.empty()) {
                    if (auto mit = cf_.method_owners.find(mem->field); mit != cf_.method_owners.end()) {
                        for (const auto& ow : mit->second) {
                            cf_.mark_method_used(ow, mem->field);
                        }
                    }
                }
            }
            return finalize({});
        }
        if (const auto* idx = std::get_if<IndexExpr>(&e->node)) {
            return finalize(check_index_expr(*idx, e->line, e->col));
        }
        if (const auto* sl = std::get_if<SliceExpr>(&e->node)) {
            if (auto r = check_expr(sl->object); !r) return finalize(std::move(r));
            if (sl->start) if (auto r = check_expr(sl->start); !r) return finalize(std::move(r));
            if (sl->end) if (auto r = check_expr(sl->end); !r) return finalize(std::move(r));
            if (sl->object) {
                TypeId obj_t = infer_expr_type_id_sema(sl->object);
                if (!obj_t.is_unknown() && !obj_t.is_error() && !obj_t.is_foreign() && !obj_t.is_never()) {
                    if (cf_.type_table.is_optional(obj_t)) {
                        return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNWRAPPED-OPTIONAL",
                            std::format("cannot slice optional value '{}' without unwrapping; use 'or' first", cf_.type_table.to_string(obj_t)))));
                    }
                    if (cf_.type_table.is_fallible(obj_t)) {
                        return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNHANDLED-RESULT",
                            std::format("cannot slice fallible result '{}' without unwrapping with 'try' or 'or'", cf_.type_table.to_string(obj_t)))));
                    }
                    TypeId uo = unwrap_receiver_type(obj_t, false);
                    const auto& od = cf_.type_table.get(uo);
                    if (!uo.is_foreign() && uo != TypeId::Str() && od.kind != TypeKind::Slice && od.kind != TypeKind::Array) {
                        return finalize(emit_error(diag_at(e->line, e->col, "cfire/TYPE-MISMATCH",
                            std::format("cannot slice value of non-sliceable type '{}'", cf_.type_table.to_string(obj_t)))));
                    }
                }
            }
            for (const auto& bound_e : {sl->start, sl->end}) {
                if (!bound_e) continue;
                TypeId bt = infer_expr_type_id_sema(bound_e);
                if (bt.is_unknown() || bt.is_error() || bt.is_foreign() || bt.is_never()) continue;
                if (cf_.type_table.is_optional(bt)) {
                    return finalize(emit_error(diag_at(bound_e->line, bound_e->col, "cfire/UNWRAPPED-OPTIONAL",
                        std::format("slice bound has optional type '{}' and must be unwrapped with 'or'", cf_.type_table.to_string(bt)))));
                }
                if (cf_.type_table.is_fallible(bt)) {
                    return finalize(emit_error(diag_at(bound_e->line, bound_e->col, "cfire/UNHANDLED-RESULT",
                        std::format("slice bound has fallible type '{}' and must be unwrapped with 'try' or 'or'", cf_.type_table.to_string(bt)))));
                }
                if (!cf_.type_table.is_integer_or_constrained(bt)) {
                    return finalize(emit_error(diag_at(bound_e->line, bound_e->col, "cfire/TYPE-MISMATCH",
                        std::format("slice bound must be an integer, got '{}'", cf_.type_table.to_string(bt)))));
                }
            }
            return finalize({});
        }
        if (const auto* tr = std::get_if<TryExpr>(&e->node)) {
            if (tr->inner) unwrapped_exprs_.insert(tr->inner);
            return finalize(check_try_expr(*tr, e->line, e->col));
        }
        if (const auto* or_ex = std::get_if<OrExpr>(&e->node)) {
            if (or_ex->inner) unwrapped_exprs_.insert(or_ex->inner);
            if (unwrapped_exprs_.contains(e) && or_ex->fallback_val) {
                unwrapped_exprs_.insert(or_ex->fallback_val);
            }
            return finalize(check_or_expr(*or_ex, e->line, e->col, e));
        }
        if (const auto* st = std::get_if<StructLitExpr>(&e->node)) {
            auto dot = st->type_name.find('.');
            auto dcol = st->type_name.find("::");
            std::size_t sep = std::min(dot, dcol);
            if (sep != std::string::npos) {
                std::string prefix = st->type_name.substr(0, sep);
                cf_.mark_qualifier_used(path_, prefix);
                if (auto r = check_stdlib_ns_imported(prefix, e->line, e->col); !r) return finalize(std::move(r));
            }
            {
                std::string mp = CheckedFile::extract_mangled_pkg(st->type_name);
                if (!mp.empty() && mp != cf_.normalize_pkg(pkg_name_)) {
                    cf_.mark_qualifier_used(path_, mp);
                }
                if (std::string leaf = CheckedFile::extract_mangled_stdlib_leaf(st->type_name); !leaf.empty()) {
                    cf_.mark_qualifier_used(path_, leaf);
                }
                if (const DeclVisInfo* dv = cf_.lookup_type_vis(st->type_name, pkg_name_)) {
                    cf_.mark_type_used(dv->package_name, dv->name);
                    cf_.mark_package_import_used(path_, pkg_name_, dv->package_name);
                    check_cross_package_decl(dv->package_name, dv->is_pub, dv->kind, dv->name,
                        dv->source_path, dv->line, e->line, e->col);
                }
            }
            for (const auto& ta : st->type_args) {
                record_typeref_use_and_check_visibility(ta, e->line, e->col);
                if (auto r = check_type_ref_separators(ta, e->line, e->col, /*local_decl=*/true); !r) return finalize(std::move(r));
            }
            if (sep == std::string::npos && !st->type_name.empty()) {
                if (!cf_.struct_defs.contains(st->type_name) &&
                    !cf_.struct_tags.contains(st->type_name) &&
                    !cf_.type_aliases.contains(st->type_name)) {
                    if (std::string why = bare_type_name_problem(st->type_name, cf_.declared_type_names, fn_type_params_); !why.empty()) {
                        return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNDECLARED-TYPE", why, {{"name", st->type_name}})));
                    }
                }
            }
            if (dcol != std::string::npos && (dot == std::string::npos || dcol < dot)) {
                std::string qual = st->type_name.substr(0, dcol);
                if (!cf_.enums.contains(qual) &&
                    (qual == "cpp" || is_cpp_qualifier_sema(qual) || is_vendor_alias_sema(qual) ||
                     is_namespace_ident_sema(qual) || cf_.shadowed_default_qualifiers.contains(qual))) {
                    std::string rest = st->type_name.substr(dcol + 2);
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/DEPRECATED-SEPARATOR", std::format("use '{}.{}' instead of '{}::{}'", qual, rest, qual, rest), {{"kind", "qualifier"}})));
                }
            }
            if (dot != std::string::npos) {
                std::string qual = st->type_name.substr(0, dot);
                if (cf_.shadowed_default_qualifiers.contains(qual)) {
                    std::string active_alias = lookup_or_empty(cf_.shadowed_default_qualifiers, qual);
                    std::string rest = st->type_name.substr(dot + 1);
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNDECLARED-IDENT", std::format("module '{}' is imported as '{}'; use '{}.{}'", qual, active_alias, active_alias, rest))));
                }
                if (!is_cpp_qualifier_sema(qual) && !is_vendor_alias_sema(qual)) {
                    const ResolvedQualifier rq = resolve_qualifier_sema(qual);
                    const std::string rest = st->type_name.substr(dot + 1);
                    if (!rq.stdlib_ns.empty()) {
                        if (rq.stdlib_ns == "build") {
                            if (auto rh = cfire::build::schema::retired_build_type_hint(rest); !rh.empty()) {
                                return finalize(emit_error(diag_at(e->line, e->col, "cfire/RETIRED-API",
                                    std::format("'build.{}' has been retired; {}", rest, rh))));
                            }
                        }
                        const bool manifest = std::filesystem::path(cf_.ast.path).filename() == "build.cf" || cf_.ast.package_name == "build";
                        if (std::string why = stdlib_type_name_problem(rq.stdlib_ns, rest, manifest); !why.empty()) {
                            return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNKNOWN-STDLIB-TYPE", why)));
                        }
                    } else if (!rq.pkg_name.empty()) {
                        const bool is_pkg_type =
                            cf_.type_visibility.contains(cf_.normalize_pkg(rq.pkg_name) + "." + rest) ||
                            cf_.type_aliases.contains(rest) ||
                            cf_.type_aliases.contains(rq.pkg_name + "." + rest) ||
                            cf_.struct_defs.contains(rest) ||
                            cf_.struct_defs.contains(rq.pkg_name + "." + rest);
                        if (!is_pkg_type) {
                            return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNDECLARED-TYPE",
                                std::format("unknown type '{}.{}' in package '{}'", qual, rest, rq.pkg_name),
                                {{"name", st->type_name}})));
                        }
                    } else if (!is_unresolved_local_pkg_alias_sema(qual)) {
                        return finalize(emit_error(diag_at(e->line, e->col, "cfire/UNDECLARED-TYPE",
                            std::format("unknown qualified type '{}'", st->type_name),
                            {{"name", st->type_name}})));
                    }
                }
            }
            const StdlibStruct* eff_stdlib_st = !st->type_name.empty()
                ? lookup_stdlib_struct(st->type_name)
                : active_stdlib_struct_ctx_;
            const StdlibStruct* saved_stdlib_st_ctx = active_stdlib_struct_ctx_;
            active_stdlib_struct_ctx_ = nullptr;
            const auto eff_stdlib_fields = eff_stdlib_st
                ? stdlib_struct_fields(*eff_stdlib_st)
                : std::vector<StdlibStructField>{};
            for (const auto& f : st->fields) {
                TypeId f_exp = TypeId::Unknown();
                if (eff_stdlib_st) {
                    auto fit = std::find_if(eff_stdlib_fields.begin(), eff_stdlib_fields.end(),
                        [&](const StdlibStructField& sf) { return sf.name == f.name; });
                    if (fit != eff_stdlib_fields.end()) {
                        f_exp = (fit->type == "any") ? TypeId::Foreign() : type_id_of(fit->type);
                    }
                }
                if (auto r = check_expr(f.value, f_exp); !r) {
                    active_stdlib_struct_ctx_ = saved_stdlib_st_ctx;
                    return finalize(std::move(r));
                }
                if (auto r = reject_void_value(f.value, std::format("struct field '{}'", f.name), e->line, e->col); !r) {
                    active_stdlib_struct_ctx_ = saved_stdlib_st_ctx;
                    return finalize(std::move(r));
                }
            }
            active_stdlib_struct_ctx_ = saved_stdlib_st_ctx;
            if (st->fields.empty() && !st->type_name.empty() && is_collections_type_name(st->type_name)) {
                emit_warning_once(diag_at(e->line, e->col, "cfire/PREFER-MAKE",
                    std::format("construct '{}' with 'make(...)' instead of empty braces '{{}}'", st->type_name),
                    {{"rewrite", "container_brace_to_make"}}));
            }
            if (auto r = check_struct_literal_fields(*st, e->line, e->col); !r) return finalize(std::move(r));
            for (const auto& f : st->fields) {
                if (f.value) {
                    if (auto r = check_move_only_copy(f.value, std::format("field '{}'", f.name), f.value->line, f.value->col); !r) return finalize(std::move(r));
                }
            }
            if (st->type_name.empty() && e->resolved_type_id == 0 && expected == TypeId::Foreign()) {
                e->resolved_type_id = TypeId::Foreign().index;
            }
            return finalize({});
        }
        if (const auto* arr = std::get_if<ArrayLitExpr>(&e->node)) {
            const bool allow_heterogeneous = (expected == TypeId::Foreign());
            TypeId elem_exp = TypeId::Unknown();
            if (allow_heterogeneous) {
                elem_exp = TypeId::Foreign();
            } else if (expected.is_valid() && !expected.is_unknown()) {
                const auto& ed = cf_.type_table.get(expected);
                if (ed.kind == TypeKind::Slice || ed.kind == TypeKind::Array) {
                    elem_exp = ed.elem_type;
                }
            }
            for (const auto& el : arr->elements) {
                if (auto r = check_expr(el, elem_exp); !r) return finalize(std::move(r));
                if (auto r = reject_void_value(el, "array literal element", e->line, e->col); !r) return finalize(std::move(r));
            }
            if (allow_heterogeneous) {
                arr->resolved_elem_type_id = TypeId::Foreign().index;
            } else if (!elem_exp.is_unknown()) {
                arr->resolved_elem_type_id = elem_exp.index;
            } else if (!arr->elements.empty()) {
                TypeId elem_t = TypeId::Unknown();
                for (const auto& el : arr->elements) {
                    TypeId ct = infer_expr_type_id_sema(el);
                    if (ct.is_unknown() || ct.is_error() || ct.is_never() || ct.is_foreign()) continue;
                    if (elem_t.is_unknown()) {
                        elem_t = ct;
                        continue;
                    }
                    // Let concrete numeric type beat an untyped numeric literal (`[1, u8(2)]` / `[1, 2.5]`).
                    if (cf_.type_table.is_numeric(ct) && is_numeric_literal_expr(arr->elements.front()) &&
                        !is_numeric_literal_expr(el)) {
                        elem_t = ct;
                    }
                }
                if (elem_t.is_valid() && !elem_t.is_unknown()) {
                    arr->resolved_elem_type_id = elem_t.index;
                    for (const auto& el : arr->elements) {
                        if (!el) continue;
                        TypeId ct = infer_expr_type_id_sema(el);
                        if (auto r = check_type_compatible(elem_t, ct, el, "array literal element", el->line, el->col); !r) {
                            return finalize(std::move(r));
                        }
                    }
                }
            }
            return finalize({});
        }
        if (const auto* tup = std::get_if<TupleExpr>(&e->node)) {
            const auto& exp_desc = cf_.type_table.get(expected);
            for (std::size_t i = 0; i < tup->elements.size(); ++i) {
                TypeId elem_exp = (exp_desc.kind == TypeKind::Tuple && i < exp_desc.param_types.size())
                    ? exp_desc.param_types[i] : TypeId::Unknown();
                if (auto r = check_expr(tup->elements[i], elem_exp); !r) return finalize(std::move(r));
                if (auto r = reject_void_value(tup->elements[i], "tuple literal element", e->line, e->col); !r) return finalize(std::move(r));
            }
            return finalize({});
        }
        if (const auto* cl = std::get_if<ClosureExpr>(&e->node)) {
            if (auto r = check_closure_common(*cl, expected, false, e->line, e->col, &e); !r) return finalize(std::move(r));
            return finalize({});
        }
        if (auto* call = std::get_if<CallExpr>(&e->node)) {
            if (auto r = check_call_expr(*call, e->line, e->col, e); !r) return finalize(std::move(r));
            if (call->callee) {
                if (const auto* cid = std::get_if<IdentExpr>(&call->callee->node)) {
                    call->resolution = cid->resolution;
                } else if (const auto* cmem = std::get_if<MemberExpr>(&call->callee->node)) {
                    call->resolution = cmem->resolution;
                }
            }
            return finalize({});
        }
        if (const auto* olde = std::get_if<OldExpr>(&e->node)) {
            if (!in_ensures_) {
                return finalize(emit_error(diag_at(e->line, e->col, "cfire/CONTRACT-ERROR",
                    "'old(...)' is only valid inside 'ensures' contract clauses")));
            }
            if (in_old_) {
                return finalize(emit_error(diag_at(e->line, e->col, "cfire/CONTRACT-ERROR",
                    "nested 'old(...)' expressions are not allowed")));
            }
            const bool prev_old = in_old_;
            in_old_ = true;
            auto old_guard = cfire::scope_exit([this, prev_old] { in_old_ = prev_old; });
            if (auto r = check_expr(olde->inner); !r) return finalize(std::move(r));
            TypeId ot = infer_expr_type_id_sema(olde->inner);
            if (ot.is_valid()) olde->resolved_type_id = ot.index;
            if (ot.is_valid() && !ot.is_unknown() && !ot.is_error()) {
                auto caps = compute_type_capabilities(cf_, ot);
                if (!caps.cloneable || is_move_only_type(ot)) {
                    std::string hint = caps.non_cloneable_reason.empty()
                        ? std::format("move-only type '{}' cannot be snapshotted in 'old(...)'", cf_.type_table.to_string(ot))
                        : caps.non_cloneable_reason;
                    return finalize(emit_error(diag_at(e->line, e->col, "cfire/CONTRACT-ERROR",
                        std::format("{}; project a cloneable field or scalar property (e.g. '.length()') instead", hint))));
                }
                if (!caps.trivially_copyable) {
                    emit_warning(diag_at(e->line, e->col, "cfire/EXPENSIVE-OLD-CAPTURE",
                        std::format("'old(...)' captures heap-allocated '{}' and will clone it on function entry; consider projecting a scalar property like '.length()'",
                            cf_.type_table.to_string(ot))));
                }
            }
            return finalize({});
        }
        if (const auto* qe = std::get_if<QuantifierExpr>(&e->node)) {
            if (auto r = check_expr(qe->start); !r) return finalize(std::move(r));
            if (auto r = check_expr(qe->end); !r) return finalize(std::move(r));
            TypeId st = infer_expr_type_id_sema(qe->start);
            TypeId et = infer_expr_type_id_sema(qe->end);
            if (st.is_valid() && !st.is_unknown() && !st.is_error() && !cf_.type_table.is_integer(st)) {
                return finalize(emit_error(diag_at(qe->start->line, qe->start->col, "cfire/CONTRACT-ERROR",
                    std::format("quantifier range start must be an integer type, got '{}'", cf_.type_table.to_string(st)))));
            }
            if (et.is_valid() && !et.is_unknown() && !et.is_error() && !cf_.type_table.is_integer(et)) {
                return finalize(emit_error(diag_at(qe->end->line, qe->end->col, "cfire/CONTRACT-ERROR",
                    std::format("quantifier range end must be an integer type, got '{}'", cf_.type_table.to_string(et)))));
            }
            TypeId idx_tid = (st.is_valid() && cf_.type_table.is_integer(st)) ? st : TypeId::Int64();
            qe->resolved_var_type_id = idx_tid.index;
            ScopeGuard qsg(*this);
            bind_scoped_var(qe->var_name, false, qe->line, qe->col);
            var_type_ids_[qe->var_name] = idx_tid;
            var_types_[qe->var_name] = cf_.type_table.to_string(idx_tid);
            if (auto r = check_expr(qe->body, TypeId::Bool()); !r) return finalize(std::move(r));
            if (auto r = check_bool_condition(qe->body, qe->is_forall ? "'forall' body" : "'exists' body"); !r) {
                return finalize(std::move(r));
            }
            return finalize({});
        }
        if (const auto* me = std::get_if<MatchExpr>(&e->node)) {
            if (auto r = check_match_common(me->target, me->is_move, me->arms, me->line, me->col, true); !r) return finalize(std::move(r));
            if (me->is_if && if_exprs_checked_.insert(me).second) {
                if (auto r = check_if_expr_branches(*me); !r) return finalize(std::move(r));
            } else if (!me->is_if && if_exprs_checked_.insert(me).second) {
                TypeId acc = TypeId::Unknown();
                bool first_lit = false;
                for (const auto& arm : me->arms) {
                    if (arm.body.empty() || !arm.body.back()) continue;
                    const auto* es = std::get_if<ExprStmt>(&arm.body.back()->node);
                    if (!es || !es->expr) continue;
                    TypeId t = infer_expr_type_id_sema(es->expr);
                    if (t.is_unknown() || t.is_error() || t.is_never() || t.is_foreign()) continue;
                    const bool is_lit = is_numeric_literal_expr(es->expr);
                    if (acc.is_unknown()) {
                        acc = t;
                        first_lit = is_lit;
                        continue;
                    }
                    if (first_lit && cf_.type_table.is_numeric(t) && !is_lit) {
                        acc = t;
                        first_lit = false;
                        continue;
                    }
                    if (is_lit && cf_.type_table.is_numeric(acc)) {
                        if (cf_.type_table.is_integer(acc)) {
                            if (auto r = check_value_for(acc, es->expr, first_lit); !r) return finalize(std::move(r));
                            first_lit = false;
                        }
                        continue;
                    }
                    if (!cf_.type_table.is_assignable(acc, t) && !cf_.type_table.is_assignable(t, acc)) {
                        return finalize(emit_error(diag_at(es->expr->line, es->expr->col, "cfire/TYPE-MISMATCH",
                            std::format("'match' arm yields '{}', incompatible with earlier arm type '{}'",
                                cf_.type_table.to_string(t), cf_.type_table.to_string(acc)))));
                    }
                }
            }
            me->result_type = unified_match_result_type(*me);
            TypeId mt = !me->result_type.empty() ? type_id_of(me->result_type) : infer_expr_type_id_sema(e);
            if (mt.is_valid()) me->resolved_type_id = mt.index;
            return finalize({});
        }
        return finalize({});
    }
  // an initializer can be checked twice

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_contract_purity_call(const CallExpr& call, const FnDecl* target_sig, int line, int col) -> std::expected<void, std::string> {
        if (!in_contract_) return {};
        for (const auto& a : call.args) {
            if (a.intent == "mut") {
                return emit_error(diag_at(a.line, a.col, "cfire/IMPURE-CONTRACT",
                    "mutating 'mut' argument is not allowed inside a contract clause"));
            }
            if (a.intent == "move") {
                return emit_error(diag_at(a.line, a.col, "cfire/IMPURE-CONTRACT",
                    "'move' argument is not allowed inside a contract clause"));
            }
        }
        if (target_sig) {
            if (target_sig->is_extern_c) {
                return emit_error(diag_at(line, col, "cfire/IMPURE-CONTRACT",
                    std::format("extern C function '{}' cannot be called inside a contract clause", target_sig->name)));
            }
            if (target_sig->receiver && target_sig->receiver->intent == "mut") {
                return emit_error(diag_at(line, col, "cfire/IMPURE-CONTRACT",
                    std::format("mutating method '{}' cannot be called inside a contract clause", target_sig->name)));
            }
            for (const auto& p : target_sig->params) {
                if (p.intent == "mut") {
                    return emit_error(diag_at(line, col, "cfire/IMPURE-CONTRACT",
                        std::format("function '{}' taking 'mut' parameter '{}' cannot be called inside a contract clause", target_sig->name, p.name)));
                }
            }
            if (!target_sig->body.empty()) {
                bool body_impure = false;
                visit_exprs(target_sig->body, [&](const ExprPtr& be) -> bool {
                    if (!be) return false;
                    if (const auto* bc = std::get_if<CallExpr>(&be->node); bc && bc->callee) {
                        if (const auto* cid = std::get_if<IdentExpr>(&bc->callee->node)) {
                            if (cid->name == "println" || cid->name == "print" ||
                                cid->name == "eprintln" || cid->name == "eprint" ||
                                cid->name == "panic") {
                                body_impure = true;
                                return false;
                            }
                        } else if (const auto* cm = std::get_if<MemberExpr>(&bc->callee->node); cm && cm->object) {
                            if (const auto* oid = std::get_if<IdentExpr>(&cm->object->node)) {
                                if (oid->name == "fs" || oid->name == "os" || oid->name == "http" ||
                                    oid->name == "sqlite" || oid->name == "net" || oid->name == "process") {
                                    body_impure = true;
                                    return false;
                                }
                            }
                        }
                    }
                    return true;
                });
                if (body_impure) {
                    return emit_error(diag_at(line, col, "cfire/IMPURE-CONTRACT",
                        std::format("function '{}' performs I/O or panics and cannot be called inside a contract clause", target_sig->name)));
                }
            }
        }
        if (call.callee) {
            if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node)) {
                if (cid->name == "println" || cid->name == "print" ||
                    cid->name == "eprintln" || cid->name == "eprint" ||
                    cid->name == "panic" || cid->name == "assert" ||
                    cid->name == "assert_eq" || cid->name == "assert_ne") {
                    return emit_error(diag_at(line, col, "cfire/IMPURE-CONTRACT",
                        std::format("'{}' is not allowed inside a contract clause", cid->name)));
                }
            } else if (const auto* cm = std::get_if<MemberExpr>(&call.callee->node)) {
                static const std::unordered_set<std::string_view> kImpureMethods = {
                    "push", "pop", "clear", "remove", "insert", "set", "append",
                    "push_front", "pop_front", "push_back", "pop_back", "reserve",
                    "resize", "sort", "sort_by", "reverse", "swap", "write", "flush", "close",
                    "exec", "query", "delete", "put", "update"
                };
                if (kImpureMethods.contains(cm->field)) {
                    return emit_error(diag_at(line, col, "cfire/IMPURE-CONTRACT",
                        std::format("mutating or I/O method '.{}()' is not allowed inside a contract clause", cm->field)));
                }
                if (cm->object) {
                    if (const auto* oid = std::get_if<IdentExpr>(&cm->object->node)) {
                        if (oid->name == "fs" || oid->name == "os" || oid->name == "http" ||
                            oid->name == "sqlite" || oid->name == "net" || oid->name == "process" ||
                            oid->name == "time" || oid->name == "rand" || oid->name == "crypto") {
                            return emit_error(diag_at(line, col, "cfire/IMPURE-CONTRACT",
                                std::format("I/O or non-deterministic call '{}.{}()' is not allowed inside a contract clause", oid->name, cm->field)));
                        }
                    }
                }
            }
        }
        return {};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_contract_expr(const ContractClause& clause, std::string_view kind, bool is_ensures, bool require_int) -> std::expected<void, std::string> {
        if (!clause.cond) return {};
        const bool prev_contract = in_contract_;
        const bool prev_ensures = in_ensures_;
        const bool prev_old = in_old_;
        in_contract_ = true;
        in_ensures_ = is_ensures;
        in_old_ = false;
        auto guard = cfire::scope_exit([&] {
            in_contract_ = prev_contract;
            in_ensures_ = prev_ensures;
            in_old_ = prev_old;
        });
        if (require_int) {
            if (auto r = check_expr(clause.cond); !r) return r;
            TypeId dt = infer_expr_type_id_sema(clause.cond);
            if (dt.is_valid() && !dt.is_unknown() && !dt.is_error() && !cf_.type_table.is_integer(dt)) {
                return emit_error(diag_at(clause.line, clause.col, "cfire/CONTRACT-ERROR",
                    std::format("'{}' clause must be an integer type, got '{}'", kind, cf_.type_table.to_string(dt))));
            }
            return {};
        }
        if (auto r = check_expr(clause.cond, TypeId::Bool()); !r) return r;
        return check_bool_condition(clause.cond, std::format("'{}' clause", kind));
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_fn_contracts(const FnDecl& fn) -> std::expected<void, std::string> {
        for (const auto& c : fn.requires_clauses) {
            if (auto r = check_contract_expr(c, "requires", false, false); !r) return r;
        }
        for (const auto& c : fn.decreases_clauses) {
            if (auto r = check_contract_expr(c, "decreases", false, true); !r) return r;
        }
        for (const auto& c : fn.ensures_clauses) {
            if (!c.binder.empty()) {
                if (fn.return_type.name.empty() || fn.return_type.name == "void") {
                    if (auto r = emit_error(diag_at(c.line, c.col, "cfire/CONTRACT-ERROR",
                        std::format("'ensures |{}|' cannot bind a return value on a 'void' function", c.binder))); !r) return r;
                    continue;
                }
                ScopeGuard esg(*this);
                bind_scoped_var(c.binder, false, c.line, c.col);
                TypeId rt = resolve_typeref_in_pkg(fn.return_type, fn.package_name);
                if (rt.is_valid() && !rt.is_unknown()) {
                    var_type_ids_[c.binder] = rt;
                    var_types_[c.binder] = cf_.type_table.to_string(rt);
                } else {
                    var_types_[c.binder] = fn.return_type.name;
                }
                std::string prev_binder = std::move(ensures_ret_binder_);
                ensures_ret_binder_ = c.binder;
                auto bguard = cfire::scope_exit([&] { ensures_ret_binder_ = std::move(prev_binder); });
                if (auto r = check_contract_expr(c, "ensures", true, false); !r) return r;
            } else {
                if (auto r = check_contract_expr(c, "ensures", true, false); !r) return r;
            }
        }
        return {};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_struct_invariants(const StructDecl& st) -> std::expected<void, std::string> {
        for (const auto& c : st.invariant_clauses) {
            std::string b = c.binder.empty() ? "self" : c.binder;
            ScopeGuard isg(*this);
            bind_scoped_var(b, false, c.line, c.col);
            TypeRef self_tr;
            self_tr.name = st.name;
            TypeId self_tid = resolve_typeref_in_pkg(self_tr, st.package_name);
            if (self_tid.is_valid() && !self_tid.is_unknown()) {
                var_type_ids_[b] = self_tid;
                var_types_[b] = cf_.type_table.to_string(self_tid);
            } else {
                var_types_[b] = st.name;
            }
            if (auto r = check_contract_expr(c, "invariant", false, false); !r) return r;
        }
        return {};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_if_expr_branches(const MatchExpr& me) -> std::expected<void, std::string> {
        struct Branch { TypeId t; bool num_literal = false; int line = 0; int col = 0; };
        std::vector<Branch> branches;
        for (const auto& arm : me.arms) {
            if (arm.body.empty()) return {};
            const auto* es = std::get_if<ExprStmt>(&arm.body.back()->node);
            if (!es || !es->expr) return {};
            const Expr* v = es->expr;
            if (const auto* un = std::get_if<UnaryExpr>(&v->node); un && un->op == "-" && un->operand) v = un->operand;
            const auto* lit = std::get_if<LiteralExpr>(&v->node);
            bool num_lit = lit && (lit->kind == TokenKind::Int || lit->kind == TokenKind::Float);
            branches.push_back({infer_expr_type_id_sema(es->expr), num_lit, es->expr->line, es->expr->col});
        }
        if (branches.size() != 2) return {};
        const auto& a = branches[0];
        const auto& b = branches[1];
        if (!a.t.is_valid() || !b.t.is_valid() || a.t.is_unknown() || b.t.is_unknown()) return {};
        if (cf_.type_table.is_assignable(a.t, b.t) || cf_.type_table.is_assignable(b.t, a.t)) return {};
        auto is_num = [&](TypeId t) {
            std::string n = cf_.type_table.to_string(t);
            return n == "i8" || n == "i16" || n == "i32" || n == "i64" || n == "u8" || n == "u16" || n == "u32" || n == "u64" ||
                   n == "isize" || n == "usize" || n == "f32" || n == "f64" || n == "byte";
        };
        if ((a.num_literal && is_num(b.t)) || (b.num_literal && is_num(a.t))) return {};
        return emit_error(diag_at(b.line, b.col, "cfire/TYPE-MISMATCH",
            std::format("the branches of an 'if' expression have different types: '{}' and '{}'",
                        cf_.type_table.to_string(a.t), cf_.type_table.to_string(b.t))));
    }


    // Primitive type shared by all arms of a match expression, treating bare literal arms as adaptable.
    CFIRE_SEMA_INLINE auto SemaFnChecker::unified_match_result_type(const MatchExpr& me) const -> std::string {
        std::string result;
        for (const auto& arm : me.arms) {
            if (arm.body.empty()) continue;
            const auto* es = std::get_if<ExprStmt>(&arm.body.back()->node);
            if (!es || !es->expr) return "";
            bool is_literal = std::holds_alternative<LiteralExpr>(es->expr->node);
            if (const auto* un = std::get_if<UnaryExpr>(&es->expr->node); un && un->op == "-" && un->operand &&
                std::holds_alternative<LiteralExpr>(un->operand->node)) {
                is_literal = true;
            }
            if (is_literal) continue;
            TypeId t = infer_expr_type_id_sema(es->expr);
            if (t.is_unknown() || ((t.index < TypeId::Bool().index || t.index > TypeId::Str().index) && t != TypeId::Char())) return "";
            std::string n = cf_.type_table.to_string(t);
            if (!result.empty() && result != n) return "";
            result = n;
        }
        return result;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_try_expr(const TryExpr& tr, int line, int col) -> std::expected<void, std::string> {
        if (in_defer_depth_ > 0) {
            if (auto r = emit_error(diag_at(line, col, "cfire/TRY-IN-DEFER", std::format("cannot use 'try' inside a 'defer' block; handle errors explicitly with 'or'"))); !r) return r;
        } else if (!fn_is_fallible_ && in_closure_depth_ == 0) {
            std::string ret_desc = fn_ret_str_.empty() ? "void" : fn_ret_str_;
            if (auto r = emit_error(diag_at(line, col, "cfire/TRY-IN-NON-FALLIBLE-FN", std::format("cannot use 'try' in non-fallible function '{}' (returns '{}'); mark return type with '!' or handle error with 'or'", fn_name_.empty() ? "<anonymous>" : fn_name_, ret_desc))); !r) return r;
        }
        if (in_invalid_unwrap_context_ > 0) {
            if (auto r = emit_error(diag_at(line, col, "cfire/INVALID-TRY-CONTEXT", std::format("cannot use 'try' inside short-circuit operand or 'for' loop condition; hoist into a statement or use 'or fallback'"))); !r) return r;
        }
        std::size_t errors_before = errors_.size();
        if (auto r = check_expr(tr.inner); !r) return r;
        if (errors_.size() == errors_before) {
            if (!is_expr_fallible_for_unwrap_sema(tr.inner)) {
                if (is_expr_optional_for_unwrap_sema(tr.inner)) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/TRY-ON-OPTIONAL", std::format("cannot use 'try' on optional 'T?' value; 'try' only propagates fallible 'T!' errors — use 'or fallback' or 'or {{ ... }}' instead"))); !r) return r;
                } else if (!is_expr_type_unresolved_for_redundancy_sema(tr.inner)) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/REDUNDANT-TRY", std::format("'try' used on non-fallible expression; remove 'try'"))); !r) return r;
                }
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_likely_interpolation_placeholder(std::string_view sv, const InterpPlaceholder& ph) -> bool {
        if (ph.start_pos + 1 >= sv.size()) return false;
        char first_raw = sv[ph.start_pos + 1];
        if (std::isspace(static_cast<unsigned char>(first_raw))) return false;
        if (!(std::isalnum(static_cast<unsigned char>(first_raw)) || first_raw == '_' || first_raw == '(' || first_raw == '*')) {
            return false;
        }
        // Exclude JSON/CSS/code blocks containing ';' or single ':'
        bool in_q = false;
        for (std::size_t i = 0; i < ph.expr_text.size(); ++i) {
            char c = ph.expr_text[i];
            if (c == '"' && (i == 0 || ph.expr_text[i - 1] != '\\')) in_q = !in_q;
            else if (!in_q) {
                if (c == ';') return false;
                if (c == ':') {
                    bool is_dcol = (i + 1 < ph.expr_text.size() && ph.expr_text[i + 1] == ':') ||
                                   (i > 0 && ph.expr_text[i - 1] == ':');
                    if (!is_dcol) return false;
                }
            }
        }
        // Exclude pure integer regex quantifiers like `\d{4}`
        bool all_digits = !ph.expr_text.empty() && std::ranges::all_of(ph.expr_text, [](unsigned char c) {
            return std::isdigit(c) || c == ',';
        });
        if (all_digits) return false;
        return true;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::has_double_brace_outside_placeholders(
        std::string_view sv,
        const std::vector<InterpPlaceholder>& phs
    ) -> bool {
        auto seg_has_double_brace = [](std::string_view seg) -> bool {
            for (std::size_t i = 0; i < seg.size();) {
                if (seg[i] == '\\' && i + 1 < seg.size()) {
                    if (seg[i + 1] == 'u' && i + 2 < seg.size() && seg[i + 2] == '{') {
                        std::size_t k = i + 3;
                        while (k < seg.size() && seg[k] != '}') ++k;
                        i = (k < seg.size()) ? (k + 1) : (i + 2);
                    } else {
                        i += 2;
                    }
                    continue;
                }
                if ((seg[i] == '{' || seg[i] == '}') && i + 1 < seg.size() && seg[i + 1] == seg[i]) {
                    return true;
                }
                ++i;
            }
            return false;
        };
        std::size_t cursor = 0;
        for (const auto& ph : phs) {
            if (ph.start_pos > cursor && seg_has_double_brace(sv.substr(cursor, ph.start_pos - cursor))) {
                return true;
            }
            cursor = std::max(cursor, ph.end_pos + 1);
        }
        return cursor < sv.size() && seg_has_double_brace(sv.substr(cursor));
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_literal_expr(const LiteralExpr& lit, int line, int col) -> std::expected<void, std::string> {
        if (lit.kind == TokenKind::RawString &&
            (std::filesystem::path(cf_.ast.path).filename() == "build.cf" || cf_.ast.package_name == "build") &&
            cfire::build::schema::contains_retired_build_placeholder(lit.value)) {
            return emit_error(diag_at(line, col, "cfire/RETIRED-API",
                "backtick `${...}` placeholders in build.cf have been retired; "
                "use `build.env(...)`, `build.out(...)`, `build.manifest_dir()`, or `build.cfire_bin()` with native `\"{expr}\"` string interpolation"));
        }
        if (lit.kind == TokenKind::String && lit.value.contains('{')) {
            lit.interp_snippets.clear();
            auto placeholders = scan_interpolation_placeholders(lit.value);
            std::vector<InterpPlaceholder> active_phs;
            for (const auto& ph : placeholders) {
                if (!is_likely_interpolation_placeholder(lit.value, ph)) continue;
                active_phs.push_back(ph);
                int expr_col = std::max(1, col) + 1 + static_cast<int>(ph.expr_offset);
                auto parsed = parse_expr_snippet(path_, ph.expr_text, line, expr_col);
                if (!parsed) {
                    if (auto r = emit_error(diag_at(line, expr_col, "cfire/INVALID-INTERPOLATION", std::format("invalid expression '{}' in string interpolation", ph.expr_text))); !r) return r;
                    continue;
                }
                if (!ph.expr_text.empty() && std::isdigit(static_cast<unsigned char>(ph.expr_text.front()))) {
                    if (auto r = emit_error(diag_at(line, expr_col, "cfire/AMBIGUOUS-INTERPOLATION", std::format("ambiguous string interpolation '{{{}}}'; expressions starting with a number literal must be parenthesized as '{{({})}}' to distinguish from positional format arguments", ph.expr_text, ph.expr_text))); !r) return r;
                    continue;
                }
                lit.interp_snippets.push_back(std::move(*parsed));
                if (auto r = check_expr(lit.interp_snippets.back().expr); !r) return r;
                TypeId it = infer_expr_type_id_sema(lit.interp_snippets.back().expr);
                if (it.is_valid() && !it.is_unknown() && !it.is_error() && !it.is_foreign()) {
                    if (cf_.type_table.is_optional(it)) {
                        return emit_error(diag_at(line, expr_col, "cfire/UNWRAPPED-OPTIONAL",
                            std::format("cannot interpolate optional value '{}' without unwrapping with 'or'", cf_.type_table.to_string(it))));
                    }
                    if (cf_.type_table.is_fallible(it)) {
                        return emit_error(diag_at(line, expr_col, "cfire/UNHANDLED-RESULT",
                            std::format("cannot interpolate fallible value '{}' without unwrapping with 'try' or 'or'", cf_.type_table.to_string(it))));
                    }
                    if (it.is_void()) {
                        return emit_error(diag_at(line, expr_col, "cfire/TYPE-MISMATCH",
                            "cannot interpolate 'void' expression in string"));
                    }
                    if (!cf_.type_table.contains_foreign(it) && !cf_.type_table.contains_type_param(it)) {
                        TypeCapabilities icaps = compute_type_capabilities(cf_, it);
                        if (!icaps.formattable) {
                            return emit_error(diag_at(line, expr_col, "cfire/NOT-FORMATTABLE",
                                icaps.non_formattable_reason.empty()
                                    ? std::format("cannot interpolate value of type '{}'", cf_.type_table.to_string(it))
                                    : icaps.non_formattable_reason));
                        }
                    }
                }
            }
            if (!lit.interp_snippets.empty() && has_double_brace_outside_placeholders(lit.value, active_phs)) {
                return emit_error(diag_at(line, col, "cfire/INVALID-INTERPOLATION",
                    "double braces '{{' / '}}' are not brace escapes in cfire; use '\\{' and '\\}' for literal braces, or a raw backtick string `...`"));
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_unary_expr(const UnaryExpr& un, int line, int col) -> std::expected<void, std::string> {
        if (auto r = check_expr(un.operand); !r) return r;
        if (un.op != "move") {
            if (auto r = reject_void_value(un.operand, std::format("unary '{}' operand", un.op), line, col); !r) return r;
        }
        if (un.operand && (un.op == "-" || un.op == "+" || un.op == "~")) {
            TypeId ot = infer_expr_type_id_sema(un.operand);
            if (!ot.is_unknown() && !ot.is_error() && !ot.is_foreign() && !ot.is_never()) {
                if (cf_.type_table.is_optional(ot)) {
                    return emit_error(diag_at(un.operand->line, un.operand->col, "cfire/UNWRAPPED-OPTIONAL",
                        std::format("unary operator '{}' cannot be applied to optional '{}'; unwrap with 'or' first", un.op, cf_.type_table.to_string(ot))));
                }
                if (cf_.type_table.is_fallible(ot)) {
                    return emit_error(diag_at(un.operand->line, un.operand->col, "cfire/UNHANDLED-RESULT",
                        std::format("unary operator '{}' cannot be applied to fallible result '{}'; unwrap with 'try' or 'or'", un.op, cf_.type_table.to_string(ot))));
                }
                if (un.op == "~") {
                    if (!cf_.type_table.is_integer_or_constrained(ot)) {
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("bitwise NOT '~' requires integer operand, got '{}'", cf_.type_table.to_string(ot))));
                    }
                } else {
                    if (!cf_.type_table.is_numeric_or_constrained(ot)) {
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("unary operator '{}' requires numeric operand, got '{}'", un.op, cf_.type_table.to_string(ot))));
                    }
                }
            }
        }
        if (un.op == "move") {
            if (auto r = validate_move_operand(un.operand, false, line, col); !r) return r;
            if (auto pi = extract_path_info(un.operand)) {
                if (auto r = check_not_iterated_collection(pi->root, line, col); !r) return r;
                moved_at_line_[pi->root] = line;
                invalidate_loans_for_owner(
                    pi->root,
                    std::format("underlying owner '{}' was moved at line {}", pi->root, line),
                    line);
            }
        } else if (un.op == "*" && un.operand) {
            // `*` on a value (e.g. `*line[1..]`) used to reach clang as "indirection requires pointer operand".
            // Only slices and literals: inference reports a pointer field or call result as its pointee type.
            const bool certain = std::holds_alternative<SliceExpr>(un.operand->node) || std::holds_alternative<LiteralExpr>(un.operand->node);
            if (TypeId ot = infer_expr_type_id_sema(un.operand); certain && is_concrete_checkable_type(ot)) {
                const auto& od = cf_.type_table.get(ot);
                const bool str_view = od.kind == TypeKind::Borrow && od.elem_type == TypeId::Str();
                if (str_view || ot == TypeId::Str()) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH", "cannot dereference a 'str' value with '*'; remove the '*' (a 'str' slice is copied automatically where owned text is needed)")); !r) return r;
                } else if (cf_.type_table.is_numeric(ot) || ot == TypeId::Bool() || ot == TypeId::Byte() ||
                           ot == TypeId::Char() ||
                           od.kind == TypeKind::Slice || od.kind == TypeKind::Array || od.kind == TypeKind::Map) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH", std::format("cannot dereference a value of type '{}' with '*'; only pointers, borrows and own/shared handles can be dereferenced", cf_.type_table.to_string(ot)))); !r) return r;
                }
            }
            if (const auto* id = std::get_if<IdentExpr>(&un.operand->node)) {
                if (auto it = ptr_null_state_.find(id->name); it != ptr_null_state_.end()) {
                    if (it->second == NullState::Null) {
                        if (auto r = emit_error(diag_at(line, col, "cfire/NULL-DEREF", std::format("dereference of null pointer '{}'", id->name), {{"ptr", id->name}})); !r) return r;
                    } else if (it->second == NullState::MaybeNull) {
                        if (auto r = emit_error(diag_at(line, col, "cfire/NULL-DEREF", std::format("dereference of potentially null pointer '{}' without '!= none' guard", id->name), {{"ptr", id->name}})); !r) return r;
                    }
                }
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_binary_expr(const BinaryExpr& bin, int line, int col) -> std::expected<void, std::string> {
        if (auto r = check_expr(bin.left); !r) return r;
        if (auto r = reject_void_value(bin.left, std::format("left operand of '{}'", bin.op), line, col); !r) return r;
        if (bin.op == "&&" || bin.op == "||") {
            ++in_invalid_unwrap_context_;
            auto guard = cfire::scope_exit([this] { --in_invalid_unwrap_context_; });
            const std::size_t eb_left = errors_.size();
            if (auto r = check_expr(bin.right); !r) return r;
            const std::size_t eb_right = errors_.size();
            if (auto r = reject_void_value(bin.right, std::format("right operand of '{}'", bin.op), line, col); !r) return r;
            if (errors_.size() == eb_left) {
                if (auto r = check_bool_condition(bin.left, std::format("left operand of '{}'", bin.op)); !r) return r;
            }
            if (errors_.size() == eb_right) {
                if (auto r = check_bool_condition(bin.right, std::format("right operand of '{}'", bin.op)); !r) return r;
            }
        } else {
            if (auto r = check_expr(bin.right); !r) return r;
            if (auto r = reject_void_value(bin.right, std::format("right operand of '{}'", bin.op), line, col); !r) return r;
        }
        if (bin.op == "<<" || bin.op == ">>") {
            if (auto r = check_const_shift_count(bin.left, bin.right, line, col); !r) return r;
        }
        // Comparing `char` or `byte` against text `str` is a type error with clear guidance.
        if (bin.op == "==" || bin.op == "!=" || bin.op == "<" || bin.op == "<=" || bin.op == ">" || bin.op == ">=") {
            TypeId lt = infer_expr_type_id_sema(bin.left);
            TypeId rt = infer_expr_type_id_sema(bin.right);
            const TypeId str_view = type_id_of("&str");
            auto is_text = [&](TypeId t) { return t == TypeId::Str() || (str_view.is_valid() && t == str_view); };
            if ((lt == TypeId::Byte() && is_text(rt)) || (rt == TypeId::Byte() && is_text(lt))) {
                const ExprPtr& text_side = lt == TypeId::Byte() ? bin.right : bin.left;
                std::string hint = "compare with a byte literal such as b'a', or convert with byte(...)";
                if (const auto* lit = text_side ? std::get_if<LiteralExpr>(&text_side->node) : nullptr;
                    lit && lit->kind == TokenKind::String && lit->value.size() == 1 && static_cast<unsigned char>(lit->value[0]) < 0x80 && lit->value[0] != '\\') {
                    hint = std::format("use the byte literal b'{}'", lit->value == "'" ? std::string("\\'") : lit->value);
                }
                return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH", std::format("cannot compare 'byte' with '{}' using '{}'; {}", cf_.type_table.to_string(lt == TypeId::Byte() ? rt : lt), bin.op, hint)));
            }
            if ((lt == TypeId::Char() && is_text(rt)) || (rt == TypeId::Char() && is_text(lt))) {
                return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                    std::format("cannot compare 'char' with '{}' using '{}'; compare with another 'char' (e.g. 'a') or convert with 'str(ch)'",
                        cf_.type_table.to_string(lt == TypeId::Char() ? rt : lt), bin.op)));
            }
            if ((lt == TypeId::Char() && rt == TypeId::Byte()) || (rt == TypeId::Char() && lt == TypeId::Byte()) ||
                (lt == TypeId::Char() && cf_.type_table.is_integer(rt)) || (rt == TypeId::Char() && cf_.type_table.is_integer(lt))) {
                const ExprPtr& ch_side = (lt == TypeId::Char()) ? bin.left : bin.right;
                TypeId other_t = (lt == TypeId::Char()) ? rt : lt;
                if (const auto* ch_lit = ch_side ? std::get_if<LiteralExpr>(&ch_side->node) : nullptr;
                    ch_lit && ch_lit->kind == TokenKind::Char && decode_byte_literal("b" + ch_lit->value).has_value() && other_t == TypeId::Byte()) {
                    return emit_error(diag_at(ch_side->line, ch_side->col, "cfire/TYPE-MISMATCH",
                        std::format("cannot compare 'char' and 'byte' with '{}'; use byte literal b{}", bin.op, ch_lit->value),
                        {{"rewrite", "char_lit_to_byte"}, {"from", ch_lit->value}, {"to", "b" + ch_lit->value}}));
                }
                return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                    std::format("cannot compare 'char' with '{}' using '{}'; convert with 'u32(ch)' or 'char(b)'",
                        cf_.type_table.to_string(other_t), bin.op)));
            }
        }
        // arithmetic / ordering on `T?` needs an explicit unwrap (`x or default`); `==`/`!=` stay legal
        // because `x != none` is the idiom.
        if (bin.op != "==" && bin.op != "!=" && bin.op != "&&" && bin.op != "||") {
            for (const auto* side : {&bin.left, &bin.right}) {
                if (*side) {
                    TypeId st = infer_expr_type_id_sema(*side);
                    if (cf_.type_table.is_optional(st) || expr_returns_optional_sema(*side)) {
                        return emit_error(diag_at((*side)->line, (*side)->col, "cfire/UNWRAPPED-OPTIONAL",
                            std::format("operator '{}' cannot be applied to an optional value; unwrap it first with 'or' (e.g. '(x or 0) {} y')", bin.op, bin.op)));
                    }
                    if (cf_.type_table.is_fallible(st)) {
                        return emit_error(diag_at((*side)->line, (*side)->col, "cfire/UNHANDLED-RESULT",
                            std::format("operator '{}' cannot be applied to fallible result '{}'; unwrap it with 'try' or 'or'", bin.op, cf_.type_table.to_string(st))));
                    }
                }
            }
        }
        if ((bin.op == "/" || bin.op == "%") && is_const_zero_expr(bin.right) &&
            infer_expr_type_id_sema(bin.left) != TypeId::Float32() && infer_expr_type_id_sema(bin.left) != TypeId::Float64()) {
            return emit_error(diag_at(line, col, "cfire/DIVIDE-BY-ZERO", std::format("division or modulo by constant zero")));
        }
        // Closed type compatibility check for binary expressions
        {
            TypeId lt = infer_expr_type_id_sema(bin.left);
            TypeId rt = infer_expr_type_id_sema(bin.right);
            auto decay_str_borrow = [this](TypeId t) -> TypeId {
                if (!t.is_valid() || t.is_unknown()) return t;
                const auto& d = cf_.type_table.get(t);
                if ((d.kind == TypeKind::Borrow || d.kind == TypeKind::MutBorrow) && d.elem_type == TypeId::Str()) {
                    return TypeId::Str();
                }
                return t;
            };
            lt = decay_str_borrow(lt);
            rt = decay_str_borrow(rt);
            if (bin.op == "==" || bin.op == "!=") {
                const bool l_none = bin.left && std::holds_alternative<LiteralExpr>(bin.left->node) &&
                                    std::get<LiteralExpr>(bin.left->node).kind == TokenKind::KwNone;
                const bool r_none = bin.right && std::holds_alternative<LiteralExpr>(bin.right->node) &&
                                    std::get<LiteralExpr>(bin.right->node).kind == TokenKind::KwNone;
                if (l_none || r_none) {
                    TypeId other = l_none ? rt : lt;
                    if (!other.is_unknown() && !other.is_error() && !other.is_foreign() && !other.is_never()) {
                        const auto& od = cf_.type_table.get(other);
                        if (od.kind != TypeKind::Optional && od.kind != TypeKind::RawPtr && od.kind != TypeKind::MutPtr) {
                            return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                                std::format("cannot compare '{}' with 'none'", cf_.type_table.to_string(other))));
                        }
                        if (l_none && bin.left) bin.left->resolved_type_id = other.index;
                        if (r_none && bin.right) bin.right->resolved_type_id = other.index;
                    }
                } else if (!lt.is_unknown() && !rt.is_unknown() && !lt.is_error() && !rt.is_error() &&
                           !lt.is_foreign() && !rt.is_foreign() && !lt.is_never() && !rt.is_never()) {
                    if (cf_.type_table.is_fallible(lt) || cf_.type_table.is_fallible(rt)) {
                        return emit_error(diag_at(line, col, "cfire/UNHANDLED-RESULT",
                            std::format("cannot compare fallible result with '{}'; unwrap with 'try' or 'or'", bin.op)));
                    }
                    if (!is_type_comparable_sema(lt) || !is_type_comparable_sema(rt)) {
                        if (lt == rt) {
                            const auto& kd = cf_.type_table.get(lt).kind;
                            if (kd == TypeKind::NominalStruct || kd == TypeKind::GenericInst || kd == TypeKind::NominalEnum) {
                                TypeCapabilities eqc = compute_type_capabilities(cf_, lt);
                                if (!eqc.equatable && !eqc.non_equatable_reason.empty()) {
                                    return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY", eqc.non_equatable_reason));
                                }
                            }
                        }
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("type '{}' cannot be compared with '{}'", cf_.type_table.to_string(lt), bin.op)));
                    }
                    if (lt != rt && !cf_.type_table.is_assignable(lt, rt) && !cf_.type_table.is_assignable(rt, lt)) {
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("cannot compare '{}' and '{}' with '{}'",
                                cf_.type_table.to_string(lt), cf_.type_table.to_string(rt), bin.op)));
                    }
                }
            } else if (!lt.is_unknown() && !rt.is_unknown() && !lt.is_error() && !rt.is_error() &&
                       !lt.is_foreign() && !rt.is_foreign() && !lt.is_never() && !rt.is_never()) {
                const bool l_tp = cf_.type_table.is_type_param(lt);
                const bool r_tp = cf_.type_table.is_type_param(rt);
                const bool tp_lit_compat = (l_tp && is_numeric_literal_expr(bin.right)) ||
                                           (r_tp && is_numeric_literal_expr(bin.left));
                auto check_mixed_sign_arith = [&]() -> std::expected<void, std::string> {
                    if (l_tp || r_tp || const_int_value(bin.left).has_value() || const_int_value(bin.right).has_value()) {
                        return {};
                    }
                    const auto [lb, ls] = cf_.type_table.int_shape(lt);
                    const auto [rb, rs] = cf_.type_table.int_shape(rt);
                    if (lb > 0 && rb > 0 && ls != rs &&
                        !cf_.type_table.int_widens(lt, rt) && !cf_.type_table.int_widens(rt, lt)) {
                        return emit_error(diag_at(line, col, "cfire/MIXED-SIGN-ARITH",
                            std::format("mixed signed/unsigned arithmetic '{}' between '{}' and '{}' can wrap silently; convert explicitly with '{}(...)' or '{}(...)'",
                                bin.op, cf_.type_table.to_string(lt), cf_.type_table.to_string(rt),
                                cf_.type_table.to_string(lt), cf_.type_table.to_string(rt))));
                    }
                    return {};
                };
                if (bin.op == "+") {
                    if (lt == TypeId::Str() || rt == TypeId::Str()) {
                        if (lt != rt) {
                            return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                                std::format("cannot concatenate '{}' and '{}' with '+' without explicit conversion",
                                    cf_.type_table.to_string(lt), cf_.type_table.to_string(rt))));
                        }
                    } else if (!cf_.type_table.is_numeric_or_constrained(lt) ||
                               !cf_.type_table.is_numeric_or_constrained(rt) ||
                               ((l_tp || r_tp) && lt != rt && !tp_lit_compat)) {
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("binary operator '+' cannot be applied to expressions of type '{}' and '{}'",
                                cf_.type_table.to_string(lt), cf_.type_table.to_string(rt))));
                    } else {
                        if (auto r = check_mixed_sign_arith(); !r) return r;
                    }
                } else if (bin.op == "-" || bin.op == "*" || bin.op == "/") {
                    if ((lt == TypeId::Char() && (cf_.type_table.is_integer(rt))) ||
                        (rt == TypeId::Char() && (cf_.type_table.is_integer(lt)))) {
                        const ExprPtr& ch_side = (lt == TypeId::Char()) ? bin.left : bin.right;
                        TypeId other_t = (lt == TypeId::Char()) ? rt : lt;
                        if (const auto* ch_lit = ch_side ? std::get_if<LiteralExpr>(&ch_side->node) : nullptr;
                            ch_lit && ch_lit->kind == TokenKind::Char && decode_byte_literal("b" + ch_lit->value).has_value() && other_t == TypeId::Byte()) {
                            return emit_error(diag_at(ch_side->line, ch_side->col, "cfire/TYPE-MISMATCH",
                                std::format("cannot apply '{}' to 'byte' and 'char'; use byte literal b{}", bin.op, ch_lit->value),
                                {{"rewrite", "char_lit_to_byte"}, {"from", ch_lit->value}, {"to", "b" + ch_lit->value}}));
                        }
                    }
                    if (!cf_.type_table.is_numeric_or_constrained(lt) ||
                        !cf_.type_table.is_numeric_or_constrained(rt) ||
                        ((l_tp || r_tp) && lt != rt && !tp_lit_compat)) {
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("binary operator '{}' cannot be applied to expressions of type '{}' and '{}'",
                                bin.op, cf_.type_table.to_string(lt), cf_.type_table.to_string(rt))));
                    } else {
                        if (auto r = check_mixed_sign_arith(); !r) return r;
                    }
                } else if (bin.op == "%") {
                    const bool float_mod =
                        (cf_.type_table.is_float(lt) && (cf_.type_table.is_float(rt) || is_numeric_literal_expr(bin.right))) ||
                        (cf_.type_table.is_float(rt) && is_numeric_literal_expr(bin.left));
                    if (!float_mod &&
                        (!cf_.type_table.is_integer_or_constrained(lt) ||
                         !cf_.type_table.is_integer_or_constrained(rt) ||
                         ((l_tp || r_tp) && lt != rt && !tp_lit_compat))) {
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("modulo operator '%' requires integer or float operands, got '{}' and '{}'",
                                cf_.type_table.to_string(lt), cf_.type_table.to_string(rt))));
                    } else if (!float_mod) {
                        if (auto r = check_mixed_sign_arith(); !r) return r;
                    }
                } else if (bin.op == "&" || bin.op == "|" || bin.op == "^" || bin.op == "<<" || bin.op == ">>") {
                    const bool enum_flags = (bin.op == "|" || bin.op == "&") &&
                        ((cf_.type_table.get(lt).kind == TypeKind::NominalEnum &&
                          (lt == rt || cf_.type_table.is_integer(rt))) ||
                         (cf_.type_table.get(rt).kind == TypeKind::NominalEnum &&
                          cf_.type_table.is_integer(lt)));
                    if (!enum_flags &&
                        (!cf_.type_table.is_integer_or_constrained(lt) ||
                         !cf_.type_table.is_integer_or_constrained(rt) ||
                         ((l_tp || r_tp) && lt != rt && !tp_lit_compat))) {
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("bitwise operator '{}' requires integer operands, got '{}' and '{}'",
                                bin.op, cf_.type_table.to_string(lt), cf_.type_table.to_string(rt))));
                    } else if (!enum_flags && bin.op != "<<" && bin.op != ">>") {
                        if (auto r = check_mixed_sign_arith(); !r) return r;
                    }
                } else if (bin.op == "<" || bin.op == "<=" || bin.op == ">" || bin.op == ">=") {
                    const bool l_num = cf_.type_table.is_numeric_or_constrained(lt);
                    const bool r_num = cf_.type_table.is_numeric_or_constrained(rt);
                    const bool both_num = l_num && r_num && (!(l_tp || r_tp) || lt == rt || tp_lit_compat);
                    const bool both_str = (lt == TypeId::Str() && rt == TypeId::Str());
                    const bool both_same_ordered = (lt == rt && is_type_ordered_sema(lt));
                    if (!both_num && !both_str && !both_same_ordered) {
                        if (lt == rt) {
                            const auto& kd = cf_.type_table.get(lt).kind;
                            if (kd == TypeKind::NominalStruct || kd == TypeKind::GenericInst || kd == TypeKind::NominalEnum) {
                                TypeCapabilities oc = compute_type_capabilities(cf_, lt);
                                if (!oc.ordered && !oc.non_ordered_reason.empty()) {
                                    return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY", oc.non_ordered_reason));
                                }
                            }
                        }
                        return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("comparison operator '{}' cannot compare expressions of type '{}' and '{}'",
                                bin.op, cf_.type_table.to_string(lt), cf_.type_table.to_string(rt))));
                    }
                    auto check_unsigned_cmp = [&](TypeId u_t, const ExprPtr& u_expr, const ExprPtr& c_expr, bool u_on_left) -> std::expected<void, std::string> {
                        if (cf_.type_table.is_type_param(u_t)) return {};
                        const auto [ub, us] = cf_.type_table.int_shape(u_t);
                        if (ub == 0 || us || const_int_value(u_expr).has_value()) return {};
                        auto cv = const_int_value(c_expr);
                        if (!cv) return {};
                        std::string_view op = bin.op;
                        if (!u_on_left) {
                            if (op == "<") op = ">";
                            else if (op == "<=") op = ">=";
                            else if (op == ">") op = "<";
                            else if (op == ">=") op = "<=";
                        }
                        const bool always_false = (op == "<" && *cv <= 0) || (op == "<=" && *cv < 0);
                        const bool always_true = (op == ">=" && *cv <= 0) || (op == ">" && *cv < 0);
                        if (always_false || always_true) {
                            return emit_error(diag_at(line, col, "cfire/UNSIGNED-COMPARE",
                                std::format("comparison '{}' is always {} because '{}' is unsigned",
                                    bin.op, always_false ? "false" : "true", cf_.type_table.to_string(u_t))));
                        }
                        return {};
                    };
                    if (auto r = check_unsigned_cmp(lt, bin.left, bin.right, true); !r) return r;
                    if (auto r = check_unsigned_cmp(rt, bin.right, bin.left, false); !r) return r;
                }
            }
        }
        return {};
    }


    // "own" / "shared" when `obj` is a smart pointer, "" otherwise.
    CFIRE_SEMA_INLINE auto SemaFnChecker::smart_wrap_of(const ExprPtr& obj) const -> std::string {
        if (!obj) return {};
        TypeId t = infer_expr_type_id_sema(obj);
        if (t.is_valid()) {
            const auto k = cf_.type_table.get(t).kind;
            if (k == TypeKind::Own) return "own";
            if (k == TypeKind::Shared) return "shared";
        }
        if (const auto* id = std::get_if<IdentExpr>(&obj->node); id && smart_ptr_vars_.contains(id->name)) {
            if (shared_ptr_var_names_.contains(id->name)) return "shared";
            if (auto it = var_types_.find(id->name); it != var_types_.end()) {
                if (it->second.starts_with("own[")) return "own";
                if (it->second.starts_with("shared[")) return "shared";
            }
            return "own";
        }
        return {};
    }


    // `own[T].from_raw(p)` — the object is the type expression `own[T]` (parsed as an index).
    CFIRE_SEMA_INLINE auto SemaFnChecker::own_type_prefix(const ExprPtr& obj) -> std::string {
        if (!obj) return {};
        const auto* ix = std::get_if<IndexExpr>(&obj->node);
        if (!ix || !ix->object) return {};
        const auto* base = std::get_if<IdentExpr>(&ix->object->node);
        if (!base || (base->name != "own" && base->name != "shared")) return {};
        const auto* targ = ix->index ? std::get_if<IdentExpr>(&ix->index->node) : nullptr;
        if (!targ) return {};
        return base->name + "[" + targ->name + "]";
    }


    // `p.zz` on a struct declared in this program must name a field or a method.
    CFIRE_SEMA_INLINE auto SemaFnChecker::check_known_member(const MemberExpr& mem, int line, int col) -> std::expected<void, std::string> {
        if (!mem.object || mem.is_namespace) return {};
        // ownership hand-off for C interop.
        if (mem.field == "release") {
            std::string wrap = smart_wrap_of(mem.object);
            if (wrap == "own") return {};
            if (wrap == "shared") {
                return emit_error(diag_at(line, col, "cfire/INVALID-RELEASE", "'release' is only available on 'own[T]'; a 'shared[T]' may have other owners"));
            }
        }
        TypeId raw_recv = builtin_self_type(mem.object);
        if ((cf_.type_table.is_optional(raw_recv) || cf_.type_table.is_fallible(raw_recv)) &&
            (mem.field == "or_error" || mem.field == "ignore_error" ||
             mem.field == "has_value" || mem.field == "value" || mem.field == "value_or" || mem.field == "error")) {
            return {};
        }
        TypeId owner_tid = mem.object ? unwrap_receiver_type(infer_expr_type_id_sema(mem.object), /*unwrap_opt=*/true) : TypeId::Unknown();
        const auto& owner_d = cf_.type_table.get(owner_tid);
        std::string owner = (owner_d.kind == TypeKind::GenericInst) ? owner_d.base_name
            : (owner_tid.is_valid() && !owner_tid.is_unknown() ? owner_d.name : type_name_of(mem.object));
        if (owner == "Error") {
            if (mem.field == "code" || mem.field == "message" || mem.field == "trace" ||
                mem.field == "file" || mem.field == "line") return {};
            return emit_error(diag_at(line, col + 1, "cfire/UNKNOWN-FIELD", std::format("type 'Error' has no field or method '{}' (methods: code, message, trace, file, line)", mem.field)));
        }
        if (owner == "MapEntry") {
            if (mem.field == "key" || mem.field == "value") return {};
            return emit_error(diag_at(line, col + 1, "cfire/UNKNOWN-FIELD",
                std::format("type '{}' has no field '{}' (fields: key, value)", cf_.type_table.to_string(owner_tid), mem.field)));
        }
        if (owner_d.kind == TypeKind::TypeParam) {
            for (const auto& bound : owner_d.constraints) {
                auto iit = cf_.interface_defs.find(bound);
                if (iit == cf_.interface_defs.end()) continue;
                for (const auto& m : iit->second.methods) {
                    if (m.name == mem.field) return {};
                }
            }
            if (auto it = fn_type_param_bounds_.find(owner_d.name); it != fn_type_param_bounds_.end()) {
                for (const auto& bound : it->second) {
                    auto iit = cf_.interface_defs.find(bound);
                    if (iit == cf_.interface_defs.end()) continue;
                    for (const auto& m : iit->second.methods) {
                        if (m.name == mem.field) return {};
                    }
                }
            }
            return emit_error(diag_at(line, col > 0 ? col + 1 : col, "cfire/UNKNOWN-FIELD",
                std::format("type parameter '{}' has no field or method '{}' allowed by its constraints", owner_d.name, mem.field)));
        }
        if (owner == "async.Scope") {
            if (mem.field == "spawn") return {};
            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                std::format("unknown async.Scope method '{}'", mem.field),
                {{"method", mem.field}, {"replacement", ""}}));
        }
        if (owner == "async.Task") {
            if (mem.field == "join") return {};
            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                std::format("unknown async.Task method '{}'", mem.field),
                {{"method", mem.field}, {"replacement", ""}}));
        }
        if (owner_d.kind == TypeKind::Function) {
            if (callee_members_.contains(&mem)) {
                return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                    std::format("unknown function method '{}'", mem.field),
                    {{"method", mem.field}, {"replacement", ""}}));
            }
            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD",
                std::format("function type '{}' has no field or method '{}'", cf_.type_table.to_string(owner_tid), mem.field)));
        }
        if (owner_d.kind == TypeKind::Tuple && callee_members_.contains(&mem)) {
            bool is_valid_idx = !mem.field.empty();
            std::size_t idx = 0;
            for (char ch : mem.field) {
                if (ch < '0' || ch > '9') { is_valid_idx = false; break; }
                idx = idx * 10 + static_cast<std::size_t>(ch - '0');
            }
            if (!is_valid_idx || idx >= owner_d.param_types.size()) {
                return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                    std::format("unknown tuple method '{}'", mem.field),
                    {{"method", mem.field}, {"replacement", ""}}));
            }
            return {};
        }
        if (owner_d.kind == TypeKind::NominalEnum) {
            const auto* oid = std::get_if<IdentExpr>(&mem.object->node);
            const bool is_static_enum = (oid && !is_ident_in_scope_sema(oid->name) && resolve_enum_by_prefix_sema(oid->name) != nullptr) ||
                mem.field == "from_i32" || mem.field == "from_i64" || mem.field == "from_string" || mem.field == "to_string";
            if (!is_static_enum && callee_members_.contains(&mem)) {
                auto oit = cf_.method_owners.find(mem.field);
                const bool has_method =
                    cf_.methods.contains(owner + "::" + mem.field) ||
                    cf_.methods.contains(owner + "." + mem.field) ||
                    (oit != cf_.method_owners.end() && oit->second.contains(owner)) ||
                    resolve_member_call_sig(mem) != nullptr;
                if (!has_method) {
                    return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                        std::format("unknown {} method '{}'", owner, mem.field),
                        {{"method", mem.field}, {"replacement", ""}}));
                }
            }
        }
        auto typeref_uses_abi = [&](auto& self, const TypeRef& tr) -> bool {
            if (tr.raw_name.starts_with("abi.") || tr.raw_name.starts_with("abi::") ||
                tr.name.starts_with("abi.") || tr.name.starts_with("abi::")) {
                return true;
            }
            if (tr.elem_type && self(self, *tr.elem_type)) return true;
            if (tr.key_type && self(self, *tr.key_type)) return true;
            for (const auto& ta : tr.type_args) if (self(self, ta)) return true;
            for (const auto& tt : tr.tuple_types) if (self(self, tt)) return true;
            for (const auto& fp : tr.fn_params) if (self(self, fp)) return true;
            if (tr.fn_ret && self(self, *tr.fn_ret)) return true;
            return false;
        };
        auto check_field_privacy = [&](const StructDecl& sdef) -> std::expected<void, std::string> {
            if (cf_.normalize_pkg(pkg_name_) == cf_.normalize_pkg(sdef.package_name)) return {};
            for (const auto& sf : sdef.fields) {
                if (sf.name == mem.field) {
                    if (typeref_uses_abi(typeref_uses_abi, sf.type)) {
                        return emit_error(diag_at(line, col > 0 ? col + 1 : col, "cfire/STDLIB-ABI-LEAK",
                            std::format("private ABI field '{}.{}' is restricted to package '{}'", sdef.name, sf.name, cf_.normalize_pkg(sdef.package_name))));
                    }
                    if (sf.name.starts_with('_')) {
                        check_cross_package_decl(sdef.package_name, false, "struct field",
                            std::format("{}.{}", sdef.name, sf.name), sdef.source_path, sf.line,
                            line, col > 0 ? col + 1 : col);
                    }
                    break;
                }
            }
            return {};
        };
        auto sit = cf_.struct_tags.find(owner);
        if (sit == cf_.struct_tags.end()) {
            if (auto sdit = cf_.struct_defs.find(owner); sdit != cf_.struct_defs.end()) {
                if (auto r = check_field_privacy(sdit->second); !r) return r;
            }
            if (!owner.empty()) {
                std::string norm_owner = owner;
                for (auto p = norm_owner.find("::"); p != std::string::npos; p = norm_owner.find("::")) norm_owner.replace(p, 2, ".");
                if (auto br = norm_owner.find('['); br != std::string::npos) norm_owner.erase(br);
                if (auto dot = norm_owner.find('.'); dot != std::string::npos && norm_owner.find('.', dot + 1) == std::string::npos) {
                    const std::string raw_ns = norm_owner.substr(0, dot);
                    const std::string base_t = norm_owner.substr(dot + 1);
                    const auto& catalog_idx = StdlibCatalogIndex::instance();
                    std::string ns = resolve_stdlib_ns_sema(raw_ns);
                    if (ns.empty() && catalog_idx.has_namespace(raw_ns)) ns = raw_ns;
                    const std::string canon_owner = ns + "." + base_t;
                    if (!ns.empty() && ns != "build" && catalog_idx.has_closed_methods(canon_owner)) {
                        const bool has_field = catalog_idx.has_type_field(canon_owner, mem.field);
                        const bool has_method =
                            catalog_idx.find_type_method(canon_owner, mem.field) != nullptr ||
                            catalog_idx.find_ns_fn(ns, base_t + "." + mem.field) != nullptr ||
                            cf_.methods.contains(owner + "::" + mem.field) ||
                            cf_.methods.contains(owner + "." + mem.field) ||
                            resolve_member_call_sig(mem) != nullptr;
                        if (!callee_members_.contains(&mem) && !has_field && has_method) {
                            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/INVALID-EXPR",
                                std::format("method '{}.{}' must be called with '()'", canon_owner, mem.field)));
                        }
                        const bool ok = has_field || has_method;
                        if (!ok) {
                            if (callee_members_.contains(&mem)) {
                                const bool is_deprecated_stream =
                                    mem.field == "read_str" || mem.field == "write_str" ||
                                    mem.field == "sftp_read_all" || mem.field == "sftp_write_all" ||
                                    ((canon_owner == "fs.File" || canon_owner == "net.TcpConn" ||
                                      canon_owner == "ipc.Conn" || canon_owner == "ssh.Channel") &&
                                     (mem.field == "read_all" || mem.field == "read" || mem.field == "write"));
                                const bool is_retired_col_method =
                                    ns == "collections" &&
                                    (mem.field == "len" || mem.field == "size" || mem.field == "empty" || mem.field == "at");
                                if (is_deprecated_stream || is_retired_col_method) return {};
                                return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                                    std::format("unknown {} method '{}'", canon_owner, mem.field),
                                    {{"method", mem.field}, {"replacement", ""}}));
                            }
                            const std::string fields = catalog_idx.type_field_list(canon_owner);
                            if (!fields.empty()) {
                                return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD",
                                    std::format("struct '{}' has no field or method '{}' (fields: {})", canon_owner, mem.field, fields)));
                            }
                            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD",
                                std::format("type '{}' has no field or method '{}'", canon_owner, mem.field)));
                        }
                    }
                }
            }
            return {};
        }
        for (const auto& f : sit->second) {
            if (f.field_name == mem.field) {
                if (auto sdit = cf_.struct_defs.find(owner); sdit != cf_.struct_defs.end()) {
                    if (auto r = check_field_privacy(sdit->second); !r) return r;
                }
                return {};
            }
        }
        bool has_method_owner = false;
        if (auto oit = cf_.method_owners.find(mem.field); oit != cf_.method_owners.end()) {
            has_method_owner = oit->second.contains(owner);
        }
        const bool is_method =
            cf_.methods.contains(owner + "::" + mem.field) ||
            cf_.methods.contains(owner + "." + mem.field) ||
            has_method_owner ||
            resolve_member_call_sig(mem) != nullptr;
        if (is_method) {
            if (callee_members_.contains(&mem)) return {};
            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/INVALID-EXPR",
                std::format("method '{}.{}' must be called with '()'", owner, mem.field)));
        }
        if (callee_members_.contains(&mem)) {
            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                std::format("unknown {} method '{}'", owner, mem.field),
                {{"method", mem.field}, {"replacement", ""}}));
        }
        std::string known;
        for (const auto& f : sit->second) known += (known.empty() ? "" : ", ") + f.field_name;
        return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD", std::format("struct '{}' has no field or method '{}' (fields: {})", owner, mem.field, known.empty() ? "none" : known)));
    }


    // struct literal fields must exist and have compatible types.
    // `http.ServerLimits` / `h::ServerLimits` -> the stdlib struct row, resolving import aliases.
    CFIRE_SEMA_INLINE auto SemaFnChecker::lookup_stdlib_struct(std::string_view spelled_in) const -> const StdlibStruct* {
        std::string spelled(spelled_in);
        for (auto p = spelled.find("::"); p != std::string::npos; p = spelled.find("::")) spelled.replace(p, 2, ".");
        auto dot = spelled.find('.');
        if (dot == std::string::npos) return nullptr;
        std::string ns = spelled.substr(0, dot);
        if (is_ident_in_scope_sema(ns)) return nullptr;
        if (std::string canon = resolve_stdlib_ns_sema(ns); !canon.empty()) ns = canon;
        return find_stdlib_struct(ns, std::string_view(spelled).substr(dot + 1));
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_stdlib_struct_fields(const StdlibStruct& sst, const StructLitExpr& st, int line, int col) -> std::expected<void, std::string> {
        const auto fields = stdlib_struct_fields(sst);
        for (const auto& f : st.fields) {
            auto fit = std::find_if(fields.begin(), fields.end(), [&](const StdlibStructField& sf) { return sf.name == f.name; });
            if (fit == fields.end()) {
                if (sst.ns == "build") {
                    if (auto rh = cfire::build::schema::retired_build_field_hint(sst.name, f.name); !rh.empty()) {
                        if (auto r = emit_error(diag_at(f.value ? f.value->line : line, f.value ? f.value->col : col, "cfire/RETIRED-API",
                            std::format("field '{}' on 'build.{}' has been retired; {}", f.name, sst.name, rh), {{"field", f.name}})); !r) return r;
                        continue;
                    }
                }
                std::string names;
                for (const auto& sf : fields) names += (names.empty() ? "" : ", ") + std::string(sf.name);
                if (auto r = emit_error(diag_at(f.value ? f.value->line : line, f.value ? f.value->col : col, "cfire/UNKNOWN-FIELD", std::format("struct '{}.{}' has no field '{}'; fields: {}", sst.ns, sst.name, f.name, names), {{"field", f.name}})); !r) return r;
                continue;
            }
            if (!f.value) continue;
            TypeId want = type_id_of(fit->type);
            if (const auto* lit = std::get_if<LiteralExpr>(&f.value->node);
                lit && lit->kind == TokenKind::KwNone && want.is_valid() && !want.is_unknown() &&
                cf_.type_table.is_optional(want)) {
                f.value->resolved_type_id = want.index;
            }
            TypeId got = infer_expr_type_id_sema(f.value);
            if (f.value->resolved_type_id == 0 && fit->type == "any") {
                f.value->resolved_type_id = (want.is_valid() && !want.is_unknown()) ? want.index : TypeId::Foreign().index;
            }
            if (cf_.type_table.is_numeric(want) && cf_.type_table.is_numeric(got) && is_numeric_literal_expr(f.value)) continue;
            if (auto r = check_type_compatible(want, got, f.value,
                    std::format("field '{}.{}.{}'", sst.ns, sst.name, f.name),
                    f.value->line, f.value->col); !r) {
                return r;
            }
        }
        return {};
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::is_move_only_type(TypeId t) const -> bool {
        if (!t.is_valid() || t.is_unknown()) return false;
        std::unordered_set<std::uint32_t> visited;
        auto check = [&](auto& self, TypeId cur) -> bool {
            if (!cur.is_valid() || cur.is_unknown() || !visited.insert(cur.index).second || visited.size() > 32) return false;
            const auto& d = cf_.type_table.get(cur);
            switch (d.kind) {
                case TypeKind::Own:
                    return true;
                case TypeKind::NominalStruct:
                    if (d.name == "abi.Handle" || d.name == "abi::Handle") return true;
                    if (cf_.move_only_structs.contains(d.name)) return true;
                    if (const StructDecl* mst = json_support::find_struct_decl(cf_, d.name, d.package_name.empty() ? pkg_name_ : d.package_name)) {
                        if (mst->is_move_only || mst->has_drop || cf_.move_only_structs.contains(mst->name)) return true;
                    }
                    if (d.name.size() >= 2 && d.name.front() == '(' && d.name.back() == ')') {
                        std::string_view inner(d.name.data() + 1, d.name.size() - 2);
                        int depth = 0;
                        std::size_t start = 0;
                        for (std::size_t i = 0; i <= inner.size(); ++i) {
                            if (i < inner.size()) {
                                if (inner[i] == '[' || inner[i] == '(') ++depth;
                                else if ((inner[i] == ']' || inner[i] == ')') && depth > 0) --depth;
                                else if (inner[i] != ',' || depth != 0) continue;
                            }
                            if (i == inner.size() || (inner[i] == ',' && depth == 0)) {
                                std::string_view elem = inner.substr(start, i - start);
                                while (!elem.empty() && std::isspace(static_cast<unsigned char>(elem.front()))) elem.remove_prefix(1);
                                while (!elem.empty() && std::isspace(static_cast<unsigned char>(elem.back()))) elem.remove_suffix(1);
                                if (!elem.empty() && self(self, cf_.type_table.from_name(elem))) return true;
                                start = i + 1;
                            }
                        }
                    }
                    return false;
                case TypeKind::Optional:
                case TypeKind::Array:
                case TypeKind::Slice:
                    return self(self, d.elem_type);
                case TypeKind::Map:
                    return self(self, d.key_type) || self(self, d.elem_type);
                case TypeKind::Tuple:
                    return std::any_of(d.param_types.begin(), d.param_types.end(), [&](TypeId e) { return self(self, e); });
                default:
                    return false;
            }
        };
        return check(check, t);
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_move_only_copy(const ExprPtr& rhs, std::string_view target_desc, int line, int col) -> std::expected<void, std::string> {
        if (!rhs) return {};
        std::string expr_desc;
        if (const auto* id = std::get_if<IdentExpr>(&rhs->node)) {
            if (id->name == "none" || cf_.variant_to_enum.contains(id->name)) return {};
            const bool is_var = has_var_type(id->name);
            if (!is_var) return {};
            expr_desc = id->name;
        } else if (const auto* mem = std::get_if<MemberExpr>(&rhs->node)) {
            if (mem->is_namespace || !mem->object) return {};
            expr_desc = mem->field;
            if (auto pi = extract_path_info(rhs); pi && !pi->path.empty()) expr_desc = pi->path;
        } else if (const auto* idx = std::get_if<IndexExpr>(&rhs->node)) {
            if (!idx->object) return {};
            expr_desc = "element";
            if (auto pi = extract_path_info(idx->object); pi && !pi->path.empty()) expr_desc = pi->path + "[...]";
        } else {
            return {};
        }
        if (auto pi = extract_path_info(rhs); pi && moved_at_line_.contains(pi->root)) return {};
        TypeId rt = infer_expr_type_id_sema(rhs);
        if (!is_move_only_type(rt)) return {};
        return emit_error(diag_at(line, col, "cfire/MOVE-REQUIRED", std::format(
            "cannot copy move-only value '{}' of type '{}' into {} without 'move'; write 'move {}'",
            expr_desc, cf_.type_table.to_string(rt), target_desc, expr_desc)));
    }

    CFIRE_SEMA_INLINE auto SemaFnChecker::check_struct_literal_fields(const StructLitExpr& st, int line, int col) -> std::expected<void, std::string> {
        if (const StdlibStruct* sst = lookup_stdlib_struct(st.type_name)) {
            return check_stdlib_struct_fields(*sst, st, line, col);
        }
        auto typeref_uses_abi = [&](auto& self, const TypeRef& tr) -> bool {
            if (tr.raw_name.starts_with("abi.") || tr.raw_name.starts_with("abi::") ||
                tr.name.starts_with("abi.") || tr.name.starts_with("abi::")) {
                return true;
            }
            if (tr.elem_type && self(self, *tr.elem_type)) return true;
            if (tr.key_type && self(self, *tr.key_type)) return true;
            for (const auto& ta : tr.type_args) if (self(self, ta)) return true;
            for (const auto& tt : tr.tuple_types) if (self(self, tt)) return true;
            for (const auto& fp : tr.fn_params) if (self(self, fp)) return true;
            if (tr.fn_ret && self(self, *tr.fn_ret)) return true;
            return false;
        };
        auto check_struct_lit_field_privacy = [&](const StructDecl& sdef) -> std::expected<void, std::string> {
            if (cf_.normalize_pkg(pkg_name_) == cf_.normalize_pkg(sdef.package_name)) return {};
            const StructField* priv_field = nullptr;
            const StructField* abi_field = nullptr;
            for (const auto& sf : sdef.fields) {
                if (!abi_field && typeref_uses_abi(typeref_uses_abi, sf.type)) abi_field = &sf;
                if (!priv_field && sf.name.starts_with('_')) priv_field = &sf;
            }
            if (abi_field) {
                return emit_error(diag_at(line, col, "cfire/STDLIB-ABI-LEAK",
                    std::format("struct '{}' contains internal ABI field '{}' and cannot be constructed outside package '{}'",
                        st.type_name, abi_field->name, cf_.normalize_pkg(sdef.package_name))));
            }
            if (priv_field) {
                check_cross_package_decl(sdef.package_name, false, "private struct field",
                    std::format("{}.{}", sdef.name, priv_field->name), sdef.source_path, priv_field->line, line, col);
            }
            return {};
        };
        if (!st.type_args.empty()) {
            auto sdit = cf_.struct_defs.find(st.type_name);
            if (sdit == cf_.struct_defs.end()) sdit = cf_.struct_defs.find(canonical_nominal_path_sema(st.type_name));
            if (sdit == cf_.struct_defs.end()) return {};
            const auto& sdef = sdit->second;
            if (auto r = check_struct_lit_field_privacy(sdef); !r) return r;
            std::unordered_map<std::string, TypeId> env;
            for (std::size_t i = 0; i < sdef.type_params.size() && i < st.type_args.size(); ++i) {
                env[sdef.type_params[i].name] = resolve_typeref(st.type_args[i]);
            }
            for (const auto& f : st.fields) {
                auto fit = std::find_if(sdef.fields.begin(), sdef.fields.end(), [&](const StructField& sf) { return sf.name == f.name; });
                if (fit == sdef.fields.end()) {
                    if (auto r = emit_error(diag_at(f.value ? f.value->line : line, f.value ? f.value->col : col, "cfire/UNKNOWN-FIELD", std::format("struct '{}' has no field '{}'", st.type_name, f.name))); !r) return r;
                    continue;
                }
                if (!f.value) continue;
                TypeId want = cf_.type_table.from_typeref(canonical_typeref_in_pkg_sema(fit->type, sdef.package_name), &env);
                if (const auto* lit = std::get_if<LiteralExpr>(&f.value->node);
                    lit && lit->kind == TokenKind::KwNone && want.is_valid() && !want.is_unknown() &&
                    cf_.type_table.is_optional(want)) {
                    f.value->resolved_type_id = want.index;
                }
                TypeId got = infer_expr_type_id_sema(f.value);
                if (auto r = check_type_compatible(want, got, f.value,
                        std::format("field '{}.{}'", st.type_name, f.name), f.value->line, f.value->col); !r) {
                    return r;
                }
            }
            return {};
        }
        auto sdit = cf_.struct_defs.find(st.type_name);
        if (sdit == cf_.struct_defs.end()) sdit = cf_.struct_defs.find(canonical_nominal_path_sema(st.type_name));
        if (sdit != cf_.struct_defs.end()) {
            const auto& sdef = sdit->second;
            if (auto r = check_struct_lit_field_privacy(sdef); !r) return r;
            for (const auto& f : st.fields) {
                auto fit = std::find_if(sdef.fields.begin(), sdef.fields.end(), [&](const StructField& sf) { return sf.name == f.name; });
                if (fit == sdef.fields.end()) {
                    if (auto r = emit_error(diag_at(f.value ? f.value->line : line, f.value ? f.value->col : col, "cfire/UNKNOWN-FIELD", std::format("struct '{}' has no field '{}'", st.type_name, f.name))); !r) return r;
                    continue;
                }
                if (!f.value) continue;
                TypeId want = resolve_typeref_in_pkg(fit->type, sdef.package_name);
                if (std::holds_alternative<ArrayLitExpr>(f.value->node)) {
                    bool handled = false;
                    if (auto r = check_value_for(want, f.value, handled); !r) return r;
                    continue;
                }
                if (const auto* lit = std::get_if<LiteralExpr>(&f.value->node);
                    lit && lit->kind == TokenKind::KwNone && want.is_valid() && !want.is_unknown() &&
                    cf_.type_table.is_optional(want)) {
                    f.value->resolved_type_id = want.index;
                }
                TypeId got = infer_expr_type_id_sema(f.value);
                if (auto r = check_type_compatible(want, got, f.value,
                        std::format("field '{}.{}'", st.type_name, f.name), f.value->line, f.value->col); !r) {
                    return r;
                }
            }
            return {};
        }
        auto sit = cf_.struct_tags.find(st.type_name);
        if (sit == cf_.struct_tags.end()) return {};
        for (const auto& f : st.fields) {
            auto fit = std::find_if(sit->second.begin(), sit->second.end(), [&](const StructTagInfo& t) { return t.field_name == f.name; });
            if (fit == sit->second.end()) {
                if (auto r = emit_error(diag_at(f.value ? f.value->line : line, f.value ? f.value->col : col, "cfire/UNKNOWN-FIELD", std::format("struct '{}' has no field '{}'", st.type_name, f.name))); !r) return r;
                continue;
            }
            if (!f.value) continue;
            TypeId want = resolve_typeref(fit->field_type);
            if (std::holds_alternative<ArrayLitExpr>(f.value->node)) {
                bool handled = false;
                if (auto r = check_value_for(want, f.value, handled); !r) return r;
                continue;
            }
            TypeId got = infer_expr_type_id_sema(f.value);
            if (auto r = check_type_compatible(want, got, f.value,
                    std::format("field '{}.{}'", st.type_name, f.name), f.value->line, f.value->col); !r) {
                return r;
            }
        }
        return {};
    }


    // `i32`, `f64`, `bool`, ... used as a value prefix (`i32.MAX`, `f64.parse(s)`).
    CFIRE_SEMA_INLINE auto SemaFnChecker::primitive_type_prefix(const ExprPtr& obj) const -> TypeId {
        if (!obj) return TypeId::Unknown();
        const auto* id = std::get_if<IdentExpr>(&obj->node);
        if (!id || is_ident_in_scope_sema(id->name)) return TypeId::Unknown();
        static constexpr std::array<std::string_view, 13> kPrims = {
            "i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64", "isize", "usize", "f32", "f64", "bool"};
        if (std::find(kPrims.begin(), kPrims.end(), id->name) == kPrims.end()) return TypeId::Unknown();
        return cf_.type_table.from_name(id->name);
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::primitive_bits(TypeId t) const -> std::uint16_t {
        if (t == TypeId::Bool()) return BmBool;
        if (cf_.type_table.is_float(t)) return BmFloat;
        if (cf_.type_table.is_integer(t)) return BmInt;
        return 0;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_member_expr(const MemberExpr& mem, int line, int col) -> std::expected<void, std::string> {
        if (std::string own_t = own_type_prefix(mem.object); !own_t.empty()) {
            auto lb = own_t.find('[');
            auto rb = own_t.rfind(']');
            if (lb != std::string::npos && rb != std::string::npos && rb > lb + 1) {
                std::string inner = own_t.substr(lb + 1, rb - lb - 1);
                if (std::string why = bare_type_name_problem(inner, cf_.declared_type_names, fn_type_params_); !why.empty()) {
                    return emit_error(diag_at(line, col, "cfire/UNDECLARED-TYPE", why, {{"name", inner}}));
                }
            }
            if (mem.field == "from_raw" && own_t.starts_with("own[")) return {};
            return emit_error(diag_at(line, col, "cfire/UNKNOWN-FIELD", std::format("'{}' has no associated function '{}'; the only one is 'own[T].from_raw(p)'", own_t, mem.field)));
        }
        // length is a method on every builtin container; `.len` and `.length` property forms are retired.
        if ((mem.field == "len" || mem.field == "length") && !callee_members_.contains(&mem) && mem.object && (builtin_recv_bits(mem.object) & BmSized)) {
            if (mem.field == "len") {
                return emit_error(diag_at(line, col, "cfire/RETIRED-API", "'.len' has been replaced by '.length()'", {{"from", ".len"}, {"to", ".length()"}, {"rewrite", "len_prop_to_length"}}));
            }
            return emit_error(diag_at(line, col, "cfire/RETIRED-API", "'.length' is a method; write '.length()'", {{"from", ".length"}, {"to", ".length()"}, {"rewrite", "length_call"}}));
        }
        if (mem.object) {
            if (const auto* id = std::get_if<IdentExpr>(&mem.object->node);
                id && !is_ident_in_scope_sema(id->name)) {
                if (id->name == "str" && (mem.field == "from_utf8" || mem.field == "from_utf8_lossy" || mem.field == "from_bytes_unchecked" || mem.field == "join")) return {};
                if (id->name == "char" && mem.field == "from_u32") return {};
            }
        }
        if (TypeId prim = primitive_type_prefix(mem.object); prim.is_valid()) {
            if (mem.field == "parse" || find_builtin_assoc_const(primitive_bits(prim), mem.field)) return {};
            std::string avail;
            for (const auto& c : kBuiltinAssocConsts) {
                if ((c.recv & primitive_bits(prim)) == 0) continue;
                avail += (avail.empty() ? "" : ", ") + std::string(c.name);
            }
            avail += (avail.empty() ? "" : ", ") + std::string("parse");
            std::string tname = cf_.type_table.to_string(prim);
            return emit_error(diag_at(line, col + 1 + static_cast<int>(tname.size()), "cfire/UNKNOWN-FIELD", std::format("type '{}' has no associated item '{}'; available: {}", tname, mem.field, avail), {{"field", std::string(mem.field)}}));
        }
        if (mem.object) {
            if (auto r = check_known_member(mem, line, col); !r) return r;
            if (const auto* un = std::get_if<UnaryExpr>(&mem.object->node)) {
                if (un->op == "*" && un->operand) {
                    if (const auto* id = std::get_if<IdentExpr>(&un->operand->node)) {
                        if (smart_ptr_vars_.contains(id->name)) {
                            return emit_error(diag_at(line, col, "cfire/REDUNDANT-DEREF", std::format("explicit dereference '(*{}).{}' is redundant on smart pointer '{}'; use '{}.{}' directly", id->name, mem.field, id->name, id->name, mem.field)));
                        }
                    }
                }
            }
            if (const auto* obj_id = std::get_if<IdentExpr>(&mem.object->node)) {
                if (cf_.shadowed_default_qualifiers.contains(obj_id->name)) {
                    std::string active_alias = lookup_or_empty(cf_.shadowed_default_qualifiers, obj_id->name);
                    return emit_error(diag_at(line, col, "cfire/UNDECLARED-IDENT", std::format("module '{}' is imported as '{}'; use '{}.{}'", obj_id->name, active_alias, active_alias, mem.field)));
                }
                if (mem.is_namespace) {
                    if (!cf_.enums.contains(obj_id->name) &&
                        (obj_id->name == "cpp" || is_cpp_qualifier_sema(obj_id->name) ||
                         is_vendor_alias_sema(obj_id->name) || is_namespace_ident_sema(obj_id->name))) {
                        return emit_error(diag_at(line, col, "cfire/DEPRECATED-SEPARATOR", std::format("use '{}.{}' instead of '{}::{}'", obj_id->name, mem.field, obj_id->name, mem.field), {{"kind", "qualifier"}}));
                    }
                }
                if (auto r = check_stdlib_ns_imported(obj_id->name, mem.object->line > 0 ? mem.object->line : line, mem.object->col > 0 ? mem.object->col : col); !r) return r;
                if (obj_id->name == "os" && !is_ident_in_scope_sema("os") &&
                    (mem.field == "STDIN" || mem.field == "STDOUT" || mem.field == "STDERR")) {
                    std::string lower_fn = mem.field;
                    for (char& c : lower_fn) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    return emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'os.{}' has been replaced by 'os.{}()' returning an RAII 'fs.File' stream handle", mem.field, lower_fn)));
                }
                if (!mem.is_namespace && !is_ident_in_scope_sema(obj_id->name) && !is_namespace_ident_sema(obj_id->name) &&
                    cf_.fn_sigs.contains(mem.field)) {
                    return {};
                }
                const auto& catalog_idx = StdlibCatalogIndex::instance();
                if (!callee_members_.contains(&mem) && !is_ident_in_scope_sema(obj_id->name) &&
                    !is_vendor_alias_sema(obj_id->name) && obj_id->name != "cpp" && !is_cpp_qualifier_sema(obj_id->name)) {
                    const ResolvedQualifier rq = resolve_qualifier_sema(obj_id->name);
                    if (!rq.stdlib_ns.empty() && catalog_idx.has_namespace(rq.stdlib_ns) &&
                        !catalog_idx.is_known_ns_member(rq.stdlib_ns, mem.field) &&
                        !find_removed_stdlib_type(rq.stdlib_ns, mem.field)) {
                        bool is_pkg_gv = cf_.global_var_types.contains(rq.stdlib_ns + "." + mem.field);
                        if (!is_pkg_gv) {
                            if (auto pit = cf_.pkg_global_var_types.find(rq.stdlib_ns); pit != cf_.pkg_global_var_types.end()) {
                                is_pkg_gv = pit->second.contains(mem.field);
                            }
                        }
                        if (!is_pkg_gv) {
                            std::string sugg = catalog_idx.suggest_closest_fn(rq.stdlib_ns, mem.field);
                            std::string hint = sugg.empty() ? "" : std::format("; did you mean '{}.{}'?", obj_id->name, sugg);
                            return emit_error(diag_at(line, col, "cfire/UNKNOWN-FIELD",
                                std::format("unknown member '{}.{}' in module '{}'{}", obj_id->name, mem.field, catalog_idx.import_path_for(rq.stdlib_ns), hint)));
                        }
                    } else if (!rq.pkg_name.empty()) {
                        const std::string& resolved_pkg = rq.pkg_name;
                        {
                            const bool is_pkg_fn = cf_.fn_sigs.contains(resolved_pkg + "." + mem.field);
                            bool is_pkg_gv = cf_.global_var_types.contains(resolved_pkg + "." + mem.field);
                            if (!is_pkg_gv) {
                                if (auto pit = cf_.pkg_global_var_types.find(resolved_pkg); pit != cf_.pkg_global_var_types.end()) {
                                    is_pkg_gv = pit->second.contains(mem.field);
                                }
                            }
                            if (!is_pkg_gv && cf_.all_global_var_names.contains(mem.field)) {
                                for (const auto& gv : cf_.ast.global_vars) {
                                    if (gv.name == mem.field && gv.package_name == resolved_pkg) {
                                        is_pkg_gv = true;
                                        break;
                                    }
                                }
                            }
                            const bool is_pkg_type =
                                cf_.type_visibility.contains(cf_.normalize_pkg(resolved_pkg) + "." + mem.field) ||
                                cf_.type_aliases.contains(mem.field) ||
                                cf_.type_aliases.contains(resolved_pkg + "." + mem.field);
                            if (!is_pkg_fn && !is_pkg_gv && !is_pkg_type) {
                                return emit_error(diag_at(line, col, "cfire/UNKNOWN-FIELD",
                                    std::format("unknown member '{}.{}' in package '{}'", obj_id->name, mem.field, resolved_pkg)));
                            }
                        }
                    }
                }
                if (!is_ident_in_scope_sema(obj_id->name) && !is_namespace_ident_sema(obj_id->name) &&
                    (cf_.struct_defs.contains(obj_id->name) || cf_.struct_tags.contains(obj_id->name))) {
                    const bool has_static =
                        resolve_member_call_sig(mem) != nullptr ||
                        cf_.methods.contains(obj_id->name + "::" + mem.field) ||
                        cf_.methods.contains(obj_id->name + "." + mem.field);
                    if (!has_static) {
                        if (callee_members_.contains(&mem)) {
                            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                                std::format("unknown {} static method '{}'", obj_id->name, mem.field),
                                {{"method", mem.field}, {"replacement", ""}}));
                        }
                        return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD",
                            std::format("type '{}' has no associated item '{}'", obj_id->name, mem.field)));
                    }
                }
            } else if (const auto* sub_mem = std::get_if<MemberExpr>(&mem.object->node)) {
                if (const auto* ns_id = sub_mem->object ? std::get_if<IdentExpr>(&sub_mem->object->node) : nullptr;
                    ns_id && !is_ident_in_scope_sema(ns_id->name) && !is_vendor_alias_sema(ns_id->name) &&
                    ns_id->name != "cpp" && !is_cpp_qualifier_sema(ns_id->name)) {
                    const auto& catalog_idx = StdlibCatalogIndex::instance();
                    const ResolvedQualifier rq = resolve_qualifier_sema(ns_id->name);
                    const std::string& resolved_ns = rq.stdlib_ns;
                    if (!resolved_ns.empty() && catalog_idx.has_namespace(resolved_ns)) {
                        auto ns_types_it = catalog_idx.ns_types_and_consts.find(resolved_ns);
                        const bool is_type_or_const = (ns_types_it != catalog_idx.ns_types_and_consts.end() && ns_types_it->second.contains(sub_mem->field));
                        if (!is_type_or_const && catalog_idx.find_ns_fn(resolved_ns, sub_mem->field) != nullptr) {
                            if (callee_members_.contains(&mem)) {
                                return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                                    std::format("function '{}.{}' has no method '{}'", ns_id->name, sub_mem->field, mem.field),
                                    {{"method", mem.field}, {"replacement", ""}}));
                            }
                            return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD",
                                std::format("function '{}.{}' has no field or method '{}'", ns_id->name, sub_mem->field, mem.field)));
                        }
                        if (is_type_or_const && !mem.is_namespace) {
                            bool is_ns_const = !catalog_idx.find_ns_const_type(resolved_ns, sub_mem->field).empty() ||
                                cf_.global_var_types.contains(resolved_ns + "." + sub_mem->field);
                            if (!is_ns_const) {
                                if (auto pit = cf_.pkg_global_var_types.find(resolved_ns); pit != cf_.pkg_global_var_types.end()) {
                                    is_ns_const = pit->second.contains(sub_mem->field);
                                }
                            }
                            const bool is_enum_name =
                                cf_.enums.contains(sub_mem->field) ||
                                resolve_enum_by_prefix_sema(ns_id->name + "." + sub_mem->field) != nullptr ||
                                sub_mem->field == "Level" || sub_mem->field == "OpenMode" || sub_mem->field == "Waveform" ||
                                sub_mem->field == "SfxPreset" || sub_mem->field == "SessionMode" ||
                                sub_mem->field == "Align" || sub_mem->field == "Icon" ||
                                sub_mem->field == "FrameMode" || sub_mem->field == "TouchKind" ||
                                sub_mem->field == "SeekWhence" || sub_mem->field == "Provider" ||
                                sub_mem->field == "Format";
                            if (!is_ns_const && !is_enum_name) {
                                const bool has_static =
                                    catalog_idx.find_ns_fn(resolved_ns, sub_mem->field + "." + mem.field) != nullptr ||
                                    resolve_member_call_sig(mem) != nullptr ||
                                    cf_.methods.contains(resolved_ns + "." + sub_mem->field + "::" + mem.field) ||
                                    cf_.methods.contains(resolved_ns + "." + sub_mem->field + "." + mem.field);
                                if (!has_static) {
                                    if (callee_members_.contains(&mem)) {
                                        return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                                            std::format("unknown {}.{} static method '{}'", ns_id->name, sub_mem->field, mem.field),
                                            {{"method", mem.field}, {"replacement", ""}}));
                                    }
                                    return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD",
                                        std::format("type '{}.{}' has no associated item '{}'", ns_id->name, sub_mem->field, mem.field)));
                                }
                            }
                        }
                    } else if (!rq.pkg_name.empty()) {
                        const std::string& resolved_pkg = rq.pkg_name;
                        {
                            const bool is_pkg_fn = cf_.fn_sigs.contains(resolved_pkg + "." + sub_mem->field);
                            auto tvit = cf_.type_visibility.find(cf_.normalize_pkg(resolved_pkg) + "." + sub_mem->field);
                            const bool is_pkg_type = (tvit != cf_.type_visibility.end());
                            bool is_pkg_gv = cf_.global_var_types.contains(resolved_pkg + "." + sub_mem->field);
                            if (!is_pkg_gv) {
                                if (auto pit = cf_.pkg_global_var_types.find(resolved_pkg); pit != cf_.pkg_global_var_types.end()) {
                                    is_pkg_gv = pit->second.contains(sub_mem->field);
                                }
                            }
                            if (!is_pkg_gv && cf_.all_global_var_names.contains(sub_mem->field)) {
                                for (const auto& gv : cf_.ast.global_vars) {
                                    if (gv.name == sub_mem->field && gv.package_name == resolved_pkg) {
                                        is_pkg_gv = true;
                                        break;
                                    }
                                }
                            }
                            if (is_pkg_fn && !is_pkg_type && !is_pkg_gv) {
                                if (callee_members_.contains(&mem)) {
                                    return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                                        std::format("function '{}.{}' has no method '{}'", ns_id->name, sub_mem->field, mem.field),
                                        {{"method", mem.field}, {"replacement", ""}}));
                                }
                                return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD",
                                    std::format("function '{}.{}' has no field or method '{}'", ns_id->name, sub_mem->field, mem.field)));
                            }
                            if (is_pkg_type && !is_pkg_gv && !mem.is_namespace && tvit->second.kind != "enum") {
                                const std::string p_unmangled = resolved_pkg + "." + sub_mem->field;
                                const std::string p_std = "cfire_std_" + resolved_pkg + "__" + sub_mem->field;
                                const std::string p_pkg = "cfire_pkg_" + resolved_pkg + "__" + sub_mem->field;
                                const bool has_static =
                                    resolve_member_call_sig(mem) != nullptr ||
                                    cf_.methods.contains(p_unmangled + "::" + mem.field) ||
                                    cf_.methods.contains(p_unmangled + "." + mem.field) ||
                                    cf_.methods.contains(p_std + "::" + mem.field) ||
                                    cf_.methods.contains(p_std + "." + mem.field) ||
                                    cf_.methods.contains(p_pkg + "::" + mem.field) ||
                                    cf_.methods.contains(p_pkg + "." + mem.field);
                                if (!has_static) {
                                    if (callee_members_.contains(&mem)) {
                                        return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-METHOD",
                                            std::format("unknown {}.{} static method '{}'", ns_id->name, sub_mem->field, mem.field),
                                            {{"method", mem.field}, {"replacement", ""}}));
                                    }
                                    return emit_error(diag_at(line, col > 0 ? col + (mem.is_namespace ? 2 : 1) : col, "cfire/UNKNOWN-FIELD",
                                        std::format("type '{}.{}' has no associated item '{}'", ns_id->name, sub_mem->field, mem.field)));
                                }
                            }
                        }
                    }
                }
            }
            if (callee_members_.contains(&mem)) {
                if (const auto* st_sig = resolve_member_call_sig(mem); st_sig && st_sig->is_static_method) {
                    return {};
                }
            }
        }
        if (mem.object) non_value_ctx_exprs_.insert(mem.object);
        if (auto r = check_expr(mem.object); !r) return r;
        if (mem.is_namespace && mem.object) {
            const EnumDecl* en = nullptr;
            bool is_allowed_ns = cf_.has_cpp_interop;
            std::string eprefix;
            if (const auto* obj_id = std::get_if<IdentExpr>(&mem.object->node)) {
                if (is_cpp_qualifier_sema(obj_id->name) || is_vendor_alias_sema(obj_id->name) ||
                    is_unresolved_local_pkg_alias_sema(obj_id->name)) {
                    is_allowed_ns = true;
                } else if (!is_ident_in_scope_sema(obj_id->name)) {
                    if (const auto* hit = resolve_enum_by_prefix_sema(obj_id->name)) {
                        en = hit;
                        eprefix = obj_id->name;
                    }
                }
            } else if (const auto* sub_mem = std::get_if<MemberExpr>(&mem.object->node)) {
                if (const auto* sid = sub_mem->object ? std::get_if<IdentExpr>(&sub_mem->object->node) : nullptr) {
                    if (is_cpp_qualifier_sema(sid->name) || is_vendor_alias_sema(sid->name) ||
                        is_unresolved_local_pkg_alias_sema(sid->name)) {
                        is_allowed_ns = true;
                    } else if (!is_ident_in_scope_sema(sid->name)) {
                        en = resolve_enum_by_prefix_sema(sid->name + "." + sub_mem->field);
                        if (!en) {
                            if (auto eit = cf_.enums.find(sub_mem->field); eit != cf_.enums.end()) en = &eit->second;
                        }
                        eprefix = sid->name + "." + sub_mem->field;
                        if (!en) {
                            const std::string ns = resolve_stdlib_ns_sema(sid->name);
                            if (!ns.empty() &&
                                (detail::is_stdlib_enum_name(ns + "." + sub_mem->field) ||
                                 sub_mem->field == "Level" || sub_mem->field == "OpenMode" || sub_mem->field == "Waveform" ||
                                 sub_mem->field == "SfxPreset" || sub_mem->field == "SessionMode" ||
                                 sub_mem->field == "Align" || sub_mem->field == "Icon" ||
                                 sub_mem->field == "FrameMode" || sub_mem->field == "TouchKind" ||
                                 sub_mem->field == "SeekWhence" || sub_mem->field == "Provider" ||
                                 sub_mem->field == "Format" || sub_mem->field == "StatusBarStyle" ||
                                 sub_mem->field == "FontRole")) {
                                is_allowed_ns = true;
                            }
                        }
                    }
                }
            }
            if (!en && !is_allowed_ns) {
                return emit_error(diag_at(line, col, "cfire/INVALID-EXPR",
                    "'::' is only valid for enum variants (e.g. 'Enum::Variant')"));
            }
            if (!callee_members_.contains(&mem) && en && mem.field != "from_i32" && mem.field != "from_i64" && mem.field != "from_string") {
                const EnumVariant* found_v = nullptr;
                for (const auto& v : en->variants) {
                    if (v.name == mem.field) { found_v = &v; break; }
                }
                if (!found_v) {
                    return emit_error(diag_at(line, col, "cfire/UNKNOWN-ENUM-VARIANT",
                        std::format("unknown variant '{}' for enum '{}'", mem.field, eprefix)));
                }
                if (!found_v->payload_types.empty()) {
                    return emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                        std::format("enum variant '{}::{}' requires {} payload argument(s)",
                            eprefix, mem.field, found_v->payload_types.size())));
                }
            }
        }
        if (!mem.is_namespace && mem.object) {
            if (const auto* obj_id = std::get_if<IdentExpr>(&mem.object->node)) {
                if (cf_.enums.contains(obj_id->name)) {
                    const FnDecl* static_hit = callee_members_.contains(&mem) ? resolve_member_call_sig(mem) : nullptr;
                    if (!(static_hit && static_hit->is_static_method) &&
                        mem.field != "from_i32" && mem.field != "from_i64" && mem.field != "from_string") {
                        return emit_error(diag_at(line, col, "cfire/DEPRECATED-SEPARATOR", std::format("'.' is not a valid separator for enum variant '{}'; use '::' (e.g. '{}::{}')", mem.field, obj_id->name, mem.field), {{"kind", "enum-variant"}}));
                    }
                }
            } else if (const auto* sub_mem = std::get_if<MemberExpr>(&mem.object->node)) {
                const FnDecl* static_hit = callee_members_.contains(&mem) ? resolve_member_call_sig(mem) : nullptr;
                if (!(static_hit && static_hit->is_static_method) &&
                    (cf_.enums.contains(sub_mem->field) ||
                     sub_mem->field == "Level" || sub_mem->field == "OpenMode" || sub_mem->field == "Waveform" ||
                     sub_mem->field == "SfxPreset" || sub_mem->field == "SessionMode" ||
                     sub_mem->field == "Align" || sub_mem->field == "Icon" ||
                     sub_mem->field == "FrameMode" || sub_mem->field == "TouchKind" ||
                     sub_mem->field == "SeekWhence" || sub_mem->field == "Provider" ||
                     sub_mem->field == "Format")) {
                    std::string pkg = std::holds_alternative<IdentExpr>(sub_mem->object->node) ? std::get<IdentExpr>(sub_mem->object->node).name : "";
                    return emit_error(diag_at(line, col, "cfire/DEPRECATED-SEPARATOR", std::format("'.' is not a valid separator for enum variant '{}'; use '::' (e.g. '{}.{}::{}')", mem.field, pkg, sub_mem->field, mem.field), {{"kind", "enum-variant"}}));
                }
            }
            TypeId raw_mo = builtin_self_type(mem.object);
            if (cf_.type_table.is_optional(raw_mo) || cf_.type_table.is_fallible(raw_mo)) {
                const bool is_opt = cf_.type_table.is_optional(raw_mo);
                const bool is_raw_wrapper = mem.field == "has_value" || mem.field == "value" || mem.field == "value_or" || mem.field == "error";
                const bool is_bridge = mem.field == "or_error" || mem.field == "ignore_error";
                if ((is_raw_wrapper || is_bridge) && callee_members_.contains(&mem)) {
                    return {};
                }
                if (is_raw_wrapper && !callee_members_.contains(&mem)) {
                    return emit_error(diag_at(line, col, "cfire/UNKNOWN-METHOD",
                        std::format("unknown {} method '{}'; raw C++ wrapper members are not part of the cfire API",
                            is_opt ? "optional (`T?`)" : "fallible (`T!`)", mem.field),
                        {{"method", std::string(mem.field)}, {"replacement", ""}}));
                }
            }
            if (const auto* id = std::get_if<IdentExpr>(&mem.object->node)) {
                if (optional_vars_.contains(id->name) && !raw_or_smart_ptr_vars_.contains(id->name) &&
                    (mem.field == "len" || mem.field == "length" || mem.field == "empty" || mem.field == "data")) {
                    return emit_error(diag_at(line, col, "cfire/UNWRAPPED-OPTIONAL", std::format("cannot access '.{}' on optional value '{}' without unwrapping; use 'or' to provide a fallback", mem.field, id->name)));
                }
                if (fallible_vars_.contains(id->name) && !reported_unhandled_vars_.contains(id->name) &&
                    mem.field != "ignore_error" && mem.field != "or_error") {
                    return emit_error(diag_at(line, col, "cfire/UNHANDLED-RESULT", std::format("cannot access '.{}' on fallible result '{}' without unwrapping with 'try' or 'or'", mem.field, id->name)));
                }
                if (scalar_primitive_vars_.contains(id->name) && (mem.field == "len" || mem.field == "length")) {
                    std::string tname = lookup_or(var_types_, id->name, "primitive");
                    return emit_error(diag_at(line, col, "cfire/INVALID-MEMBER", std::format("primitive type '{}' has no member '.{}'", tname, mem.field)));
                }
                if (ptr_or_smart_vars_.contains(id->name) &&
                    mem.field != "reset" && mem.field != "get") {
                    if (auto it = ptr_null_state_.find(id->name); it != ptr_null_state_.end()) {
                        if (it->second == NullState::Null) {
                            return emit_error(diag_at(line, col, "cfire/NULL-DEREF", std::format("member access on '{}', which is none here", id->name), {{"ptr", id->name}}));
                        }
                        if (it->second == NullState::MaybeNull) {
                            return emit_error(diag_at(line, col, "cfire/NULL-DEREF", std::format("member access on '{0}', which may be none, without checking it first ('if {0} != none {{ ... }}' or 'if v := {0} {{ ... }}')", id->name), {{"ptr", id->name}}));
                        }
                    }
                }
            } else if (mem.field != "or_error" && mem.field != "ignore_error") {
                TypeId mo = infer_expr_type_id_sema(mem.object);
                if (cf_.type_table.is_optional(mo) || expr_returns_optional_sema(mem.object)) {
                    return emit_error(diag_at(line, col, "cfire/UNWRAPPED-OPTIONAL",
                        std::format("cannot access '.{}' on optional value without unwrapping; use 'or' to provide a fallback", mem.field)));
                }
                if (cf_.type_table.is_fallible(mo)) {
                    return emit_error(diag_at(line, col, "cfire/UNHANDLED-RESULT",
                        std::format("cannot access '.{}' on fallible result without unwrapping with 'try' or 'or'", mem.field)));
                }
            }
            if (!callee_members_.contains(&mem)) {
                TypeId raw_mo = infer_expr_type_id_sema(mem.object);
                if (raw_mo.is_valid() && !raw_mo.is_unknown() && !raw_mo.is_error() && !raw_mo.is_foreign() &&
                    !cf_.type_table.is_optional(raw_mo) && !cf_.type_table.is_fallible(raw_mo)) {
                    TypeId uo = unwrap_receiver_type(raw_mo, /*unwrap_opt=*/false);
                    if (uo.is_valid() && !uo.is_unknown() && !uo.is_error() && !uo.is_foreign()) {
                        const auto& uod = cf_.type_table.get(uo);
                        bool non_struct_no_fields = false;
                        switch (uod.kind) {
                            case TypeKind::Void:
                            case TypeKind::Never:
                            case TypeKind::Bool:
                            case TypeKind::Int8:
                            case TypeKind::Int16:
                            case TypeKind::Int32:
                            case TypeKind::Int64:
                            case TypeKind::Uint8:
                            case TypeKind::Uint16:
                            case TypeKind::Uint32:
                            case TypeKind::Uint64:
                            case TypeKind::Isize:
                            case TypeKind::Usize:
                            case TypeKind::Float32:
                            case TypeKind::Float64:
                            case TypeKind::Str:
                            case TypeKind::Byte:
                            case TypeKind::Char:
                            case TypeKind::Slice:
                            case TypeKind::SeqView:
                            case TypeKind::Array:
                            case TypeKind::Map:
                            case TypeKind::Tuple:
                            case TypeKind::Function:
                            case TypeKind::NominalEnum:
                            case TypeKind::Interface:
                                non_struct_no_fields = true;
                                break;
                            case TypeKind::GenericInst:
                                non_struct_no_fields = (classify_std_container(uod.base_name) != StdContainerKind::None);
                                break;
                            default:
                                break;
                        }
                        if (non_struct_no_fields) {
                            return emit_error(diag_at(line, col, "cfire/INVALID-MEMBER",
                                std::format("type '{}' has no field '.{}'", cf_.type_table.to_string(uo), mem.field)));
                        }
                    }
                }
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_index_expr(const IndexExpr& idx, int line, int col) -> std::expected<void, std::string> {
        if (auto r = check_expr(idx.object); !r) return r;
        if (auto r = check_expr(idx.index); !r) return r;

        bool is_map_obj = false;
        bool is_json_val = false;
        TypeId map_key_t = TypeId::Unknown();
        const IdentExpr* obj_id = idx.object ? std::get_if<IdentExpr>(&idx.object->node) : nullptr;
        if (obj_id) {
            if (optional_vars_.contains(obj_id->name)) {
                return emit_error(diag_at(line, col, "cfire/UNWRAPPED-OPTIONAL", std::format("cannot index into optional value '{}' without unwrapping; use 'or' to provide a fallback", obj_id->name)));
            }
            if (fallible_vars_.contains(obj_id->name) && !reported_unhandled_vars_.contains(obj_id->name)) {
                return emit_error(diag_at(line, col, "cfire/UNHANDLED-RESULT", std::format("cannot index into fallible result '{}' without unwrapping with 'try' or 'or'", obj_id->name)));
            }
            if (scalar_primitive_vars_.contains(obj_id->name)) {
                std::string tname = lookup_or(var_types_, obj_id->name, "primitive");
                return emit_error(diag_at(line, col, "cfire/INVALID-INDEX", std::format("cannot index into non-indexable primitive type '{}'", tname)));
            }
            if (map_vars_.contains(obj_id->name)) {
                is_map_obj = true;
            }
        } else if (idx.object && expr_returns_optional_sema(idx.object)) {
            return emit_error(diag_at(line, col, "cfire/UNWRAPPED-OPTIONAL", std::format("cannot index into optional value without unwrapping; use 'or' to provide a fallback")));
        }
        if (idx.object) {
            TypeId obj_t = infer_expr_type_id_sema(idx.object);
            if (!obj_t.is_unknown() && !obj_t.is_error() && !obj_t.is_foreign() && !obj_t.is_never()) {
                if (cf_.type_table.is_optional(obj_t)) {
                    return emit_error(diag_at(line, col, "cfire/UNWRAPPED-OPTIONAL",
                        std::format("cannot index into optional value '{}' without unwrapping; use 'or' to provide a fallback", cf_.type_table.to_string(obj_t))));
                }
                if (cf_.type_table.is_fallible(obj_t)) {
                    return emit_error(diag_at(line, col, "cfire/UNHANDLED-RESULT",
                        std::format("cannot index into fallible result '{}' without unwrapping with 'try' or 'or'", cf_.type_table.to_string(obj_t))));
                }
                TypeId uo = unwrap_receiver_type(obj_t, false);
                const auto& uod = cf_.type_table.get(uo);
                if (uod.kind == TypeKind::NominalStruct) {
                    if (uod.name == "json.Value") {
                        is_json_val = true;
                    } else if (auto dot = uod.name.find('.'); dot != std::string::npos) {
                        if (resolve_stdlib_ns_sema(std::string_view(uod.name.data(), dot)) == "json" &&
                            std::string_view(uod.name).substr(dot + 1) == "Value") {
                            is_json_val = true;
                        }
                    }
                }
                if (is_map_like_tid(uo, &map_key_t)) {
                    is_map_obj = true;
                } else if (uod.kind == TypeKind::GenericInst && uod.base_name.ends_with("BTreeMap") && uod.type_args.size() == 2) {
                    is_map_obj = true;
                    map_key_t = uod.type_args[0];
                } else if (!is_json_val && !uo.is_foreign() && uo != TypeId::Str() &&
                           uod.kind != TypeKind::Slice && uod.kind != TypeKind::Array &&
                           uod.kind != TypeKind::RawPtr && uod.kind != TypeKind::MutPtr &&
                           !(uod.kind == TypeKind::GenericInst &&
                             (uod.base_name.ends_with("Deque") || uod.base_name.ends_with("BitSet") || uod.base_name.ends_with("Vector")))) {
                    return emit_error(diag_at(line, col, "cfire/INVALID-INDEX",
                        std::format("cannot index into value of non-indexable type '{}'", cf_.type_table.to_string(obj_t))));
                }
            }
        }
        if (idx.index) {
            TypeId it = infer_expr_type_id_sema(idx.index);
            if (!it.is_unknown() && !it.is_error() && !it.is_foreign() && !it.is_never()) {
                if (cf_.type_table.is_optional(it)) {
                    return emit_error(diag_at(idx.index->line, idx.index->col, "cfire/UNWRAPPED-OPTIONAL",
                        std::format("index has optional type '{}' and must be unwrapped with 'or'", cf_.type_table.to_string(it))));
                }
                if (cf_.type_table.is_fallible(it)) {
                    return emit_error(diag_at(idx.index->line, idx.index->col, "cfire/UNHANDLED-RESULT",
                        std::format("index has fallible type '{}' and must be unwrapped with 'try' or 'or'", cf_.type_table.to_string(it))));
                }
                if (is_json_val) {
                    if (it != TypeId::Str() && cf_.type_table.to_string(it) != "&str" &&
                        !cf_.type_table.is_integer_or_constrained(it)) {
                        return emit_error(diag_at(idx.index->line, idx.index->col, "cfire/TYPE-MISMATCH",
                            std::format("json.Value index must be 'str' or an integer, got '{}'", cf_.type_table.to_string(it))));
                    }
                } else if (is_map_obj && map_key_t.is_valid() && !map_key_t.is_unknown()) {
                    if (auto r = check_type_compatible(map_key_t, it, idx.index, "map key", idx.index->line, idx.index->col); !r) return r;
                } else if (!is_map_obj && !cf_.type_table.is_integer_or_constrained(it)) {
                    return emit_error(diag_at(idx.index->line, idx.index->col, "cfire/TYPE-MISMATCH",
                        std::format("index must be an integer, got '{}'", cf_.type_table.to_string(it))));
                }
            }
        }
        if (!is_map_obj && idx.index) {
            if (const auto* un_idx = std::get_if<UnaryExpr>(&idx.index->node)) {
                if (un_idx->op == "-" && un_idx->operand) {
                    if (const auto* neg_lit = std::get_if<LiteralExpr>(&un_idx->operand->node);
                        neg_lit && neg_lit->kind == TokenKind::Int && neg_lit->value != "0") {
                        if (auto r = emit_error(diag_at(line, col, "cfire/INDEX-OUT-OF-BOUNDS", std::format("negative index -{} is out of bounds", neg_lit->value))); !r) return r;
                    }
                }
            } else if (const auto* idx_lit = std::get_if<LiteralExpr>(&idx.index->node)) {
                if (idx_lit->kind == TokenKind::Int) {
                    if (idx_lit->value.starts_with('-') && idx_lit->value != "-0") {
                        if (auto r = emit_error(diag_at(line, col, "cfire/INDEX-OUT-OF-BOUNDS", std::format("negative index {} is out of bounds", idx_lit->value))); !r) return r;
                    } else if (auto k = cfire::frontend::parse_int_literal<std::size_t>(idx_lit->value)) {
                        if (obj_id) {
                            if (auto fit = fixed_array_lens_.find(obj_id->name); fit != fixed_array_lens_.end()) {
                                if (*k >= fit->second) {
                                    if (auto r = emit_error(diag_at(line, col, "cfire/INDEX-OUT-OF-BOUNDS", std::format("index {} is out of bounds for array '{}' of length {}", *k, obj_id->name, fit->second))); !r) return r;
                                }
                            }
                        } else if (idx.object) {
                            if (const auto* arr_lit = std::get_if<ArrayLitExpr>(&idx.object->node)) {
                                if (*k >= arr_lit->elements.size()) {
                                    if (auto r = emit_error(diag_at(line, col, "cfire/INDEX-OUT-OF-BOUNDS", std::format("index {} is out of bounds for array literal of length {}", *k, arr_lit->elements.size()))); !r) return r;
                                }
                            }
                        }
                    }
                }
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_or_expr(const OrExpr& or_ex, int line, int col, const ExprPtr& self_expr) -> std::expected<void, std::string> {
        std::size_t errors_before = errors_.size();
        if (self_expr && unwrapped_exprs_.contains(self_expr)) {
            if (or_ex.inner) unwrapped_exprs_.insert(or_ex.inner);
            if (or_ex.fallback_val) unwrapped_exprs_.insert(or_ex.fallback_val);
        }
        if (auto r = check_expr(or_ex.inner); !r) return r;
        bool is_opt = is_expr_optional_for_unwrap_sema(or_ex.inner);
        bool is_fall = is_expr_fallible_for_unwrap_sema(or_ex.inner);
        if (!or_ex.err_var.empty() && is_opt && !is_fall) {
            if (auto r = emit_error(diag_at(line, col, "cfire/OPTIONAL-OR-ERR", std::format("cannot bind error variable '{}' on optional 'T?' in 'or' block; use 'or {{ ... }}' or 'or fallback' instead", or_ex.err_var))); !r) return r;
        } else if (errors_.size() == errors_before && !is_fall && !is_opt && !is_expr_type_unresolved_for_redundancy_sema(or_ex.inner)) {
            if (auto r = emit_error(diag_at(line, col, "cfire/REDUNDANT-OR", std::format("'or' used on non-fallible, non-optional expression; remove 'or' fallback"))); !r) return r;
        }
        if (or_ex.fallback_val) {
            TypeId raw_inner_t = infer_expr_type_id_sema(or_ex.inner);
            bool inner_is_opt = cf_.type_table.is_optional(raw_inner_t);
            bool inner_is_fall = cf_.type_table.is_fallible(raw_inner_t);
            TypeId one_unwrap = inner_is_fall ? cf_.type_table.unwrap_fallible(raw_inner_t)
                              : (inner_is_opt ? cf_.type_table.unwrap_optional(raw_inner_t) : raw_inner_t);
            if (auto r = check_expr(or_ex.fallback_val, one_unwrap); !r) return r;
            if (const auto* lit = std::get_if<LiteralExpr>(&or_ex.fallback_val->node);
                lit && lit->kind == TokenKind::KwNone) {
                if (one_unwrap.is_valid() && !one_unwrap.is_unknown() &&
                    !one_unwrap.is_error() && !one_unwrap.is_foreign()) {
                    const auto& ud = cf_.type_table.get(one_unwrap);
                    if (ud.kind == TypeKind::Optional || ud.kind == TypeKind::RawPtr || ud.kind == TypeKind::MutPtr) {
                        or_ex.resolved_type_id = one_unwrap.index;
                        return {};
                    }
                    std::string msg = inner_is_fall
                        ? std::format("'or' fallback expects '{}', got 'none'; to convert '{}' to '{}?', use '.ignore_error()' or 'or {{ return none }}'",
                            cf_.type_table.to_string(one_unwrap), cf_.type_table.to_string(raw_inner_t), cf_.type_table.to_string(one_unwrap))
                        : std::format("'or' fallback expects '{}', got 'none'; '{}' is already optional (remove 'or none' or provide a '{}' fallback)",
                            cf_.type_table.to_string(one_unwrap), cf_.type_table.to_string(raw_inner_t), cf_.type_table.to_string(one_unwrap));
                    return emit_error(diag_at(or_ex.fallback_val->line, or_ex.fallback_val->col, "cfire/TYPE-MISMATCH", std::move(msg)));
                }
            }
            TypeId fb_t = infer_expr_type_id_sema(or_ex.fallback_val);
            const bool chained_fall = inner_is_fall && cf_.type_table.is_fallible(fb_t);
            const bool chained_opt = inner_is_opt && cf_.type_table.is_optional(fb_t);
            if (one_unwrap.is_valid() && !one_unwrap.is_unknown() && !fb_t.is_unknown()) {
                if ((chained_fall || chained_opt) && self_expr && unwrapped_exprs_.contains(self_expr)) {
                    TypeId fb_unwrapped = cf_.type_table.unwrap_optional(cf_.type_table.unwrap_fallible(fb_t));
                    if (auto r = check_type_compatible(one_unwrap, fb_unwrapped, or_ex.fallback_val, "'or' fallback", or_ex.fallback_val->line, or_ex.fallback_val->col); !r) {
                        return r;
                    }
                    or_ex.resolved_type_id = fb_t.index;
                    return {};
                }
                if (auto r = check_type_compatible(one_unwrap, fb_t, or_ex.fallback_val, "'or' fallback", or_ex.fallback_val->line, or_ex.fallback_val->col); !r) {
                    return r;
                }
            }
        }
        if (!or_ex.handler_body.empty()) {
            if (in_invalid_unwrap_context_ > 0) {
                if (auto r = emit_error(diag_at(line, col, "cfire/INVALID-OR-BLOCK-CONTEXT", std::format("cannot use block 'or {{ ... }}' inside short-circuit operand or 'for' loop condition; hoist into a statement or use 'or fallback'"))); !r) return r;
            }
            if ((!self_expr || !discarded_or_exprs_.contains(self_expr)) && !block_diverges(or_ex.handler_body)) {
                if (auto r = emit_error(diag_at(line, col, "cfire/NON-DIVERGING-OR-BLOCK", std::format("block 'or {} {{ ... }}' must definitely diverge with return or panic, otherwise unwrapping empty value causes undefined behavior", or_ex.err_var.empty() ? "err" : or_ex.err_var))); !r) return r;
            }
            ScopeGuard sg(*this);
            if (!or_ex.err_var.empty()) {
                bind_scoped_var(or_ex.err_var, false, line, col);
                var_types_[or_ex.err_var] = "Error";
                var_type_ids_[or_ex.err_var] = type_id_of("Error");
            }
            if (auto r = check_block_stmts(or_ex.handler_body); !r) return r;
        }
        TypeId raw_inner_t = infer_expr_type_id_sema(or_ex.inner);
        TypeId un_t = cf_.type_table.is_fallible(raw_inner_t) ? cf_.type_table.unwrap_fallible(raw_inner_t)
                    : (cf_.type_table.is_optional(raw_inner_t) ? cf_.type_table.unwrap_optional(raw_inner_t) : raw_inner_t);
        if (un_t.is_valid()) or_ex.resolved_type_id = un_t.index;
        return {};
    }


    // parameter types for untyped closure arguments, taken from the callee's `fn(A, B) -> R` parameter
    // (`router.get("/x", |req| ...)` binds `req: http.Request`).
    CFIRE_SEMA_INLINE auto SemaFnChecker::split_fn_type_params(std::string_view fn_type) -> std::vector<std::string> {
        std::vector<std::string> out;
        auto open = fn_type.find('(');
        if (!fn_type.starts_with("fn") || open == std::string_view::npos) return out;
        int depth = 0;
        std::string cur;
        for (std::size_t i = open + 1; i < fn_type.size(); ++i) {
            char c = fn_type[i];
            if ((c == '(' || c == '[') ) ++depth;
            if ((c == ')' || c == ']') && depth-- == 0) { if (!cur.empty()) out.push_back(cur); break; }
            if (c == ',' && depth == 0) { out.push_back(cur); cur.clear(); continue; }
            if (!(cur.empty() && c == ' ')) cur.push_back(c);
        }
        for (auto& t : out) {
            while (!t.empty() && t.back() == ' ') t.pop_back();
            for (std::string_view pre : {"mut ", "move "}) if (t.starts_with(pre)) t = t.substr(pre.size());
        }
        return out;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_closure_common(
        const ClosureExpr& cl,
        TypeId expected,
        bool is_spawn_call,
        int line,
        int col,
        const ExprPtr* owner_expr
    ) -> std::expected<void, std::string> {
        if (is_spawn_call) spawn_closures_.insert(&cl);
        if (auto r = check_slot_captures(cl, line); !r) return r;
        std::unordered_set<std::string> saved_slots = active_slot_captures_;
        for (const auto& sc : cl.slot_captures) active_slot_captures_.insert(sc.first);
        auto slots_guard = cfire::scope_exit([this, saved_slots] { active_slot_captures_ = saved_slots; });
        ++in_closure_depth_;
        closure_ret_stack_.emplace_back(&cl, in_closure_depth_);
        auto ret_guard = cfire::scope_exit([this] { closure_ret_stack_.pop_back(); });
        int saved_defer_depth = in_defer_depth_;
        int saved_loop_depth = loop_depth_;
        int saved_invalid_unwrap = in_invalid_unwrap_context_;
        int saved_escaping_entry_scope = escaping_closure_entry_scope_;
        bool was_escaping = cl.is_escaping || is_spawn_call;
        if (was_escaping) {
            ++in_escaping_closure_depth_;
            escaping_closure_entry_scope_ = scope_depth_;
        }
        int saved_spawn_entry_scope = spawn_entry_scope_;
        if (is_spawn_call) {
            ++in_spawn_closure_depth_;
            spawn_entry_scope_ = scope_depth_;
        }
        in_defer_depth_ = 0;
        loop_depth_ = 0;
        in_invalid_unwrap_context_ = 0;
        auto cl_guard = cfire::scope_exit([this, saved_defer_depth, saved_loop_depth, saved_invalid_unwrap,
                                           was_escaping, saved_escaping_entry_scope, is_spawn_call, saved_spawn_entry_scope] {
            --in_closure_depth_;
            if (is_spawn_call) {
                --in_spawn_closure_depth_;
                spawn_entry_scope_ = saved_spawn_entry_scope;
            }
            if (was_escaping) {
                --in_escaping_closure_depth_;
                escaping_closure_entry_scope_ = saved_escaping_entry_scope;
            }
            in_defer_depth_ = saved_defer_depth;
            loop_depth_ = saved_loop_depth;
            in_invalid_unwrap_context_ = saved_invalid_unwrap;
        });
        ScopeGuard sg(*this);
        auto hint_it = closure_param_hints_.find(&cl);
        const bool has_exp_fn = (expected.is_valid() && cf_.type_table.get(expected).kind == TypeKind::Function);
        TypeId expected_ret = TypeId::Unknown();
        if (cl.return_type.has_value()) {
            record_typeref_use_and_check_visibility(*cl.return_type, line, col);
            TypeId rt = (cl.return_type->name == "void" || cl.return_type->name.empty())
                ? (cl.return_type->is_fallible ? cf_.type_table.make_fallible(TypeId::Void()) : TypeId::Void())
                : resolve_typeref(*cl.return_type);
            if (rt.is_valid() && !rt.is_unknown()) {
                closure_ret_types_[&cl] = cf_.type_table.to_string(rt);
                expected_ret = rt;
            }
        } else if (has_exp_fn) {
            const auto& exp_fn = cf_.type_table.get(expected);
            if (exp_fn.ret_type.is_valid() && !exp_fn.ret_type.is_unknown() &&
                !cf_.type_table.contains_type_param(exp_fn.ret_type)) {
                expected_ret = exp_fn.ret_type;
            }
        }
        closure_expected_ret_stack_.emplace_back(expected_ret, in_closure_depth_);
        auto exp_ret_guard = cfire::scope_exit([this] { closure_expected_ret_stack_.pop_back(); });
        cl.resolved_param_types.clear();
        cl.resolved_param_types.reserve(cl.params.size());
        for (std::size_t i = 0; i < cl.params.size(); ++i) {
            bool is_mut = (i < cl.param_intents.size()) &&
                          cl.param_intents[i] == "mut";
            bind_scoped_var(cl.params[i], is_mut, line, col, /*track=*/false);
            register_tracked_binding(cl.params[i], line, col, /*is_param=*/true, /*is_mut_param=*/is_mut, /*is_self=*/false);
            TypeId pt = TypeId::Unknown();
            bool typed = i < cl.param_types.size() && cl.param_types[i].has_value();
            if (typed) {
                record_typeref_use_and_check_visibility(*cl.param_types[i], line, col);
                pt = resolve_typeref(*cl.param_types[i]);
                var_types_[cl.params[i]] = format_type_ref_sema(*cl.param_types[i]);
            } else if (has_exp_fn) {
                const auto& exp_fn = cf_.type_table.get(expected);
                if (i < exp_fn.param_types.size() && exp_fn.param_types[i].is_valid() &&
                    !exp_fn.param_types[i].is_unknown() &&
                    !cf_.type_table.contains_type_param(exp_fn.param_types[i])) {
                    pt = exp_fn.param_types[i];
                    var_types_[cl.params[i]] = cf_.type_table.to_string(pt);
                } else if (hint_it != closure_param_hints_.end() && i < hint_it->second.size() && !hint_it->second[i].empty()) {
                    pt = type_id_of(hint_it->second[i]);
                    var_types_[cl.params[i]] = hint_it->second[i];
                }
            } else if (hint_it != closure_param_hints_.end() && i < hint_it->second.size() && !hint_it->second[i].empty()) {
                pt = type_id_of(hint_it->second[i]);
                var_types_[cl.params[i]] = hint_it->second[i];
            }
            if (pt.is_valid() && !pt.is_unknown()) {
                var_type_ids_[cl.params[i]] = pt;
                if (cf_.type_table.is_optional(pt)) optional_vars_.insert(cl.params[i]);
                if (cf_.type_table.is_fallible(pt)) fallible_vars_.insert(cl.params[i]);
            }
            cl.resolved_param_types.push_back(pt.index);
        }
        if (auto r = check_block_stmts(cl.body); !r) return r;
        TypeId ret_t = TypeId::Void();
        if (cl.return_type.has_value()) {
            ret_t = (cl.return_type->name == "void" || cl.return_type->name.empty())
                ? (cl.return_type->is_fallible ? cf_.type_table.make_fallible(TypeId::Void()) : TypeId::Void())
                : resolve_typeref(*cl.return_type);
        } else if (auto rit = closure_ret_types_.find(&cl); rit != closure_ret_types_.end() && !rit->second.empty()) {
            ret_t = type_id_of(rit->second);
        } else {
            bool has_err_ret = false;
            for (const auto& s : cl.body) {
                if (!s) continue;
                if (const auto* rs = std::get_if<ReturnStmt>(&s->node); rs && rs->value && type_name_of(rs->value) == "Error") {
                    has_err_ret = true;
                    break;
                }
            }
            if (has_err_ret) {
                if (has_exp_fn) {
                    const auto& exp_fn = cf_.type_table.get(expected);
                    if (exp_fn.ret_type.is_valid() && cf_.type_table.is_fallible(exp_fn.ret_type)) {
                        ret_t = exp_fn.ret_type;
                    } else {
                        ret_t = cf_.type_table.make_fallible(TypeId::Void());
                    }
                } else {
                    ret_t = cf_.type_table.make_fallible(TypeId::Void());
                }
            }
        }
        cl.resolved_return_type_id = ret_t.index;
        if (owner_expr && *owner_expr) {
            std::vector<TypeId> resolved_ps;
            for (uint32_t pi : cl.resolved_param_types) resolved_ps.push_back(TypeId{pi});
            (*owner_expr)->resolved_type_id = cf_.type_table.make_function(std::move(resolved_ps), ret_t).index;
        }
        return {};
    }

    CFIRE_SEMA_INLINE void SemaFnChecker::record_closure_param_hints(const CallExpr& call) {
        std::vector<std::string> param_types;  // declared type text of each callee parameter
        std::vector<std::string> param_names;
        std::string qualifier;
        std::string recv_generic_arg;
        if (const auto* mem = std::get_if<MemberExpr>(&call.callee->node); mem && mem->object) {
            const auto& idx = StdlibCatalogIndex::instance();
            const StdFnSigInfo* sig = nullptr;
            if (const auto* obj_id = std::get_if<IdentExpr>(&mem->object->node); obj_id && !is_ident_in_scope_sema(obj_id->name)) {
                std::string resolved_ns = resolve_stdlib_ns_sema(obj_id->name);
                if (!resolved_ns.empty() && idx.has_namespace(resolved_ns)) {
                    sig = idx.find_ns_fn(resolved_ns, mem->field);
                    qualifier = obj_id->name;
                }
            }
            if (!sig && mem->object) {
                std::string recv = type_name_of(mem->object);
                if (auto lb = recv.find('['); lb != std::string::npos && recv.ends_with(']')) {
                    recv_generic_arg = recv.substr(lb + 1, recv.size() - lb - 2);
                }
                std::string base = recv.substr(0, recv.find('['));
                std::string unqual = base.substr(base.rfind('.') == std::string::npos ? 0 : base.rfind('.') + 1);
                for (const auto& key : {recv + "." + mem->field, base + "." + mem->field, unqual + "." + mem->field}) {
                    if (auto it = idx.receiver_methods.find(key); it != idx.receiver_methods.end()) { sig = &it->second; break; }
                }
                if (sig) qualifier = local_qualifier_for_module_sema(sig->module_import, sig->ns_alias);
            }
            if (sig) {
                for (const auto& p : sig->params) {
                    param_types.push_back(p.type_str);
                    param_names.push_back(p.name);
                }
            }
            if (const FnDecl* user = (sig ? nullptr : resolve_member_call_sig(*mem))) {
                for (const auto& p : user->params) {
                    param_types.push_back(format_type_ref_sema(p.type));
                    param_names.push_back(p.name);
                }
            }
            if (param_types.empty()) {
                if (const BuiltinMethod* bm = lookup_builtin_method(*mem)) {
                    TypeId elem = resolve_builtin_type("T", builtin_self_type(mem->object));
                    if (elem.is_valid() && !elem.is_unknown() && !elem.is_error()) {
                        std::string es = cf_.type_table.to_string(elem);
                        if (bm->params == "fn") {
                            param_types.push_back("fn(" + es + ", " + es + ") -> bool");
                            param_names.push_back("cmp");
                        } else if (bm->params == "fn_pred") {
                            param_types.push_back("fn(" + es + ") -> bool");
                            param_names.push_back("pred");
                        } else if (bm->params == "fn_key" || bm->params == "fn_map") {
                            param_types.push_back("fn(" + es + ") -> unknown");
                            param_names.push_back(bm->params == "fn_key" ? "key" : "fn");
                        } else if (bm->params == "Acc, fn_fold" && !call.args.empty() && call.args[0].value) {
                            TypeId acc_t = infer_expr_type_id_sema(call.args[0].value);
                            std::string acc_s = (acc_t.is_valid() && !acc_t.is_unknown() && !acc_t.is_error())
                                ? cf_.type_table.to_string(acc_t) : std::string("unknown");
                            param_types.push_back(acc_s);
                            param_names.push_back("init");
                            param_types.push_back("fn(" + acc_s + ", " + es + ") -> " + acc_s);
                            param_names.push_back("step");
                        }
                    }
                }
            }
        } else if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node)) {
            if (cid->name == "make" && call.type_args.size() == 1 && !is_ident_in_scope_sema("make")) {
                const TypeRef& target = call.type_args[0];
                if (is_collections_type_name(target.name) && !target.type_args.empty()) {
                    std::string elem_s = cf_.type_table.to_string(resolve_typeref(target.type_args[0]));
                    if (!elem_s.empty() && elem_s != "unknown") {
                        param_names = {"less", "by", "unique_by", "eq", "hash"};
                        param_types = {
                            "fn(" + elem_s + ", " + elem_s + ") -> bool",
                            "fn(" + elem_s + ") -> unknown",
                            "fn(" + elem_s + ") -> unknown",
                            "fn(" + elem_s + ", " + elem_s + ") -> bool",
                            "fn(" + elem_s + ") -> u64",
                        };
                    }
                }
            } else if (auto it = cf_.fn_sigs.find(cid->name); it != cf_.fn_sigs.end()) {
                for (const auto& p : it->second.params) {
                    param_types.push_back(format_type_ref_sema(p.type));
                    param_names.push_back(p.name);
                }
            }
        }
        auto is_generic_placeholder = [](std::string_view sv) {
            return sv == "T" || sv == "U" || sv == "K" || sv == "V" || sv == "R" || sv == "E" || sv == "Out" || sv == "Args";
        };
        auto qualify_impl = [&](auto& self, std::string t) -> std::string {
            if (t.starts_with("[]")) return "[]" + self(self, t.substr(2));
            if (t.ends_with('?') && t.size() > 1) return self(self, t.substr(0, t.size() - 1)) + "?";
            if (t.ends_with('!') && t.size() > 1) return self(self, t.substr(0, t.size() - 1)) + "!";
            // `app.bind[PresetConfig](...) |p|` or `mu.with_lock(|mut v| ...)`: the handler's generic
            // parameter (`fn(T)`, `fn(Args)`) is the call's or receiver's type argument, so builtin methods resolve.
            if (!t.empty() && std::isupper(static_cast<unsigned char>(t[0])) &&
                t.find_first_of(".[") == std::string::npos && (t.size() <= 4 || t == "Args") && !cf_.struct_tags.contains(t)) {
                if (!call.type_args.empty()) return format_type_ref_sema(call.type_args[0]);
                if (!recv_generic_arg.empty() && is_generic_placeholder(t)) return recv_generic_arg;
                if (is_generic_placeholder(t)) return std::string{};
            }
            if (qualifier.empty() || t.empty() || t.find('.') != std::string::npos) return t;
            static const std::unordered_set<std::string> builtin = {"str", "bool", "i8", "i16", "i32", "i64", "u8", "u16",
                "u32", "u64", "usize", "isize", "f32", "f64", "byte", "void"};
            if (builtin.contains(t) || t.starts_with("[") || t.starts_with("map[")) return t;
            return qualifier + "." + t;
        };
        auto qualify = [&](std::string t) { return qualify_impl(qualify_impl, std::move(t)); };
        for (std::size_t i = 0; i < call.args.size(); ++i) {
            const auto* cl = call.args[i].value ? std::get_if<ClosureExpr>(&call.args[i].value->node) : nullptr;
            if (!cl) continue;
            std::size_t slot = i;
            if (!call.args[i].label.empty()) {
                for (std::size_t k = 0; k < param_names.size(); ++k) {
                    if (param_names[k] == call.args[i].label) { slot = k; break; }
                }
            } else if (slot < param_types.size() && split_fn_type_params(param_types[slot]).empty()) {
                for (std::size_t k = slot + 1; k < param_types.size(); ++k) {
                    if (!split_fn_type_params(param_types[k]).empty()) { slot = k; break; }
                }
            }
            if (slot >= param_types.size()) continue;
            auto hinted = split_fn_type_params(param_types[slot]);
            for (auto& h : hinted) h = qualify(h);
            if (!hinted.empty()) closure_param_hints_[cl] = std::move(hinted);
        }
        if (call.block_arg && !param_types.empty()) {
            std::string ptype = param_types.back();
            if (split_fn_type_params(ptype).empty()) {
                for (std::size_t k = 0; k < param_types.size(); ++k) {
                    if (!split_fn_type_params(param_types[k]).empty()) ptype = param_types[k];
                }
            }
            auto hinted = split_fn_type_params(ptype);
            for (auto& h : hinted) h = qualify(h);
            if (!hinted.empty()) closure_param_hints_[&*call.block_arg] = std::move(hinted);
        }
    }


    // the declared constructor `fn (T) make(...)` of a local type, lowered as `cfire_ctor_T`.
    CFIRE_SEMA_INLINE auto SemaFnChecker::find_user_ctor(const TypeRef& t) const -> const FnDecl* {
        std::string full = canonical_nominal_path_sema(t.name);
        for (auto p = full.find("::"); p != std::string::npos; p = full.find("::")) full.replace(p, 2, ".");
        if (auto br = full.find('['); br != std::string::npos) full = full.substr(0, br);
        std::string leaf = full;
        std::string ns;
        if (auto dot = full.rfind('.'); dot != std::string::npos) {
            ns = full.substr(0, dot);
            leaf = full.substr(dot + 1);
        }
        std::vector<std::string> candidates;
        if (!ns.empty()) {
            candidates.push_back(ns + ".cfire_ctor_" + leaf);
            candidates.push_back(std::format("cfire_std_{}__cfire_ctor_{}", ns, leaf));
            candidates.push_back(std::format("cfire_pkg_{}__cfire_ctor_{}", ns, leaf));
            candidates.push_back(ns + ".cfire_ctor_" + std::format("cfire_std_{}__{}", ns, leaf));
            candidates.push_back(ns + ".cfire_ctor_" + std::format("cfire_pkg_{}__{}", ns, leaf));
        }
        if (!pkg_name_.empty()) {
            candidates.push_back(pkg_name_ + ".cfire_ctor_" + leaf);
            candidates.push_back(pkg_name_ + ".cfire_ctor_" + std::format("cfire_std_{}__{}", pkg_name_, leaf));
            candidates.push_back(pkg_name_ + ".cfire_ctor_" + std::format("cfire_pkg_{}__{}", pkg_name_, leaf));
        }
        candidates.push_back("cfire_ctor_" + leaf);
        candidates.push_back("cfire_ctor_" + full);
        for (const auto& k : candidates) {
            if (auto it = cf_.fn_sigs.find(k); it != cf_.fn_sigs.end()) return &it->second;
        }
        return nullptr;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::find_stdlib_ctor(std::string_view spelled_in) const -> const StdlibCtor* {
        std::string spelled_s(spelled_in);
        for (auto p = spelled_s.find("::"); p != std::string::npos; p = spelled_s.find("::")) spelled_s.replace(p, 2, ".");
        std::string_view spelled = spelled_s;
        auto dot = spelled.find('.');
        if (dot == std::string_view::npos) return nullptr;
        std::string ns(spelled.substr(0, dot));
        if (std::string canon = resolve_stdlib_ns_sema(ns); !canon.empty()) ns = canon;
        return find_stdlib_ctor_for(ns, spelled.substr(dot + 1));
    }
