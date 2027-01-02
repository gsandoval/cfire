// Generated shard for SemaFnChecker (call)



    // `make(T[, args])`, `make(own[T][, args])`, `make(shared[T][, args])`, `make([]T, len[, cap])`, `make(map[K]V)`.
    CFIRE_SEMA_INLINE auto SemaFnChecker::check_make_call(const CallExpr& call, int line, int col) -> std::expected<void, std::string> {
        if (call.type_args.empty()) {
            return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", "'make' needs a type as its first argument: 'make(T, args...)'"));
        }
        if (!call.make_type_first) {
            return emit_error(diag_at(line, col, "cfire/RETIRED-API", std::format("'make[{0}](...)' has been replaced by 'make({0}, ...)'", format_type_ref_sema(call.type_args[0])), {{"rewrite", "make_bracket"}}));
        }
        const TypeRef& t = call.type_args[0];
        record_typeref_use_and_check_visibility(t, line, col);
        if (auto r = check_type_ref_separators(t, line, col, /*local_decl=*/true); !r) return r;
        if (t.is_map) {
            return emit_error(diag_at(line, col, "cfire/DEPRECATED-MAP-TYPE",
                "raw 'map[K]V' type syntax is not valid in cfire; import \"core:collections\" and use 'collections.Map[K, V]' instead",
                {{"rewrite", "map_to_collections"}}));
        }
        const std::size_t n = call.args.size();
        std::string tname = format_type_ref_sema(t);
        for (auto p = tname.find("::"); p != std::string::npos; p = tname.find("::")) tname.replace(p, 2, ".");
        auto check_ctor_args = [&](const FnDecl& ctor, std::string_view shown, const TypeRef& target_tref) -> std::expected<void, std::string> {
            cf_.mark_fn_used(ctor.package_name, ctor.name);
            cf_.mark_method_used(ctor.ctor_type, ctor.name);
            if (n != ctor.params.size()) {
                return emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", std::format("constructor of '{}' expects {} argument(s), got {}", shown, ctor.params.size(), n)));
            }
            if (!target_tref.type_args.empty()) {
                CallExpr ctor_call = call;
                ctor_call.type_args = target_tref.type_args;
                FnDecl instantiated = ctor;
                if (instantiated.type_params.empty()) {
                    if (!instantiated.owner_type_params.empty()) {
                        instantiated.type_params = instantiated.owner_type_params;
                    } else if (!instantiated.ctor_type.empty()) {
                        if (auto sdit = cf_.struct_defs.find(instantiated.ctor_type); sdit != cf_.struct_defs.end()) {
                            instantiated.type_params = sdit->second.type_params;
                        }
                    }
                }
                return check_call_argument_types(ctor_call, instantiated);
            }
            return check_call_argument_types(call, ctor);
        };
        auto integer_args = [&](std::size_t from) -> std::expected<void, std::string> {
            for (std::size_t i = from; i < n; ++i) {
                TypeId at = infer_expr_type_id_sema(call.args[i].value);
                if (is_concrete_checkable_type(at) && !cf_.type_table.is_integer(at)) {
                    if (cf_.type_table.is_optional(at)) {
                        return emit_error(diag_at(call.args[i].line, call.args[i].col, "cfire/UNWRAPPED-OPTIONAL", std::format("'make({}, ...)' sizes cannot be optional '{}'; unwrap it first ('x or default', 'x or {{ ... }}', or compare with 'none')", tname, cf_.type_table.to_string(at))));
                    }
                    if (cf_.type_table.is_fallible(at)) {
                        return emit_error(diag_at(call.args[i].line, call.args[i].col, "cfire/UNHANDLED-RESULT", std::format("'make({}, ...)' sizes cannot be fallible '{}'; handle it with 'try' or 'or' first", tname, cf_.type_table.to_string(at))));
                    }
                    return emit_error(diag_at(call.args[i].line, call.args[i].col, "cfire/TYPE-MISMATCH", std::format("'make({}, ...)' sizes must be integers, got '{}'", tname, cf_.type_table.to_string(at))));
                }
            }
            return {};
        };
        if (!t.smart_wrap.empty() && t.elem_type) {
            if (n == 1) {
                TypeId want = type_id_of(*t.elem_type);
                TypeId got = infer_expr_type_id_sema(call.args[0].value);
                if (want.is_valid() && got.is_valid() && cf_.type_table.is_assignable(want, got)) {
                    call.make_from_value = true;  // `make(own[T], v)` boxes an existing `T`
                    return {};
                }
            }
            if (const FnDecl* ctor = find_user_ctor(*t.elem_type)) return check_ctor_args(*ctor, format_type_ref_sema(*t.elem_type), *t.elem_type);
            if (n > 1) {
                return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({}, ...)' takes one '{}' value, or the arguments of a constructor 'fn ({}) make(...)', which '{}' does not declare", tname, format_type_ref_sema(*t.elem_type), t.elem_type->name, t.elem_type->name)));
            }
            return {};
        }
        if (t.is_slice) {
            if (n > 2) {
                return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({})', 'make({}, len)', or 'make({}, len, cap)' expects 0, 1, or 2 sizes, got {}", tname, tname, tname, n)));
            }
            return integer_args(0);
        }
        if (t.is_map || t.is_array) {
            if (n != 0) {
                return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({})' takes no further arguments, got {}", tname, n)));
            }
            return {};
        }
        if (const FnDecl* ctor = find_user_ctor(t)) return check_ctor_args(*ctor, tname, t);
        // Foreign C++ / vendor types (`make(cpp.std.pair[i32, str], 1, "x")`) take their C++ constructor's arguments.
        if (auto sep = tname.find('.'); sep != std::string::npos) {
            std::string q = tname.substr(0, sep);
            if (q == "cpp" || is_cpp_qualifier_sema(q) || is_vendor_alias_sema(q)) return {};
        }
        if (const auto* sc = find_stdlib_ctor(t.name)) {
            if (sc->ns == "collections") {
                if (sc->type == "Map" || sc->type == "SortedMap") {
                    if (t.type_args.size() != 2) {
                        return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({})' expects 2 type arguments '[K, V]'", tname)));
                    }
                } else if (t.type_args.size() != 1) {
                    return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({})' expects 1 type argument '[T]'", tname)));
                }
                if (sc->type == "Deque") {
                    if (n != 0) {
                        return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({})' takes no arguments, got {}", tname, n)));
                    }
                    return {};
                }
                const bool is_heap = (sc->type == "PriorityQueue" || sc->type == "MinQueue");
                const bool is_sorted = (sc->type == "SortedSet" || sc->type == "SortedMap");
                bool has_less = false, has_by = false, has_unique_by = false, has_eq = false, has_hash = false;
                for (const auto& a : call.args) {
                    if (a.label.empty()) {
                        return emit_error(diag_at(a.line, a.col, "cfire/INVALID-MAKE",
                            std::format("'make({}, ...)' options must be named labels ({})", tname,
                                is_heap ? "such as 'less:' or 'by:'" : "such as 'less:', 'by:', 'unique_by:', 'eq:', 'hash:'")));
                    }
                    if (!is_sorted && !is_heap && (a.label == "less" || a.label == "by")) {
                        std::string sorted_name = (sc->type == "Set") ? "collections.SortedSet" : "collections.SortedMap";
                        return emit_error(diag_at(a.line, a.col, "cfire/UNKNOWN-ARG-LABEL",
                            std::format("'make({}, ...)' does not accept '{}'; use '{}' for custom ordering", tname, a.label, sorted_name)));
                    }
                    if (is_heap && (a.label == "unique_by" || a.label == "eq" || a.label == "hash")) {
                        return emit_error(diag_at(a.line, a.col, "cfire/UNKNOWN-ARG-LABEL",
                            std::format("'make({}, ...)' only accepts 'less:' or 'by:', not '{}'", tname, a.label)));
                    }
                    if (a.label == "less") {
                        if (has_less) return emit_error(diag_at(a.line, a.col, "cfire/INVALID-MAKE", "'make(..., less: ...)' specified more than once"));
                        has_less = true;
                    } else if (a.label == "by") {
                        if (has_by) return emit_error(diag_at(a.line, a.col, "cfire/INVALID-MAKE", "'make(..., by: ...)' specified more than once"));
                        has_by = true;
                    } else if (a.label == "unique_by") {
                        if (has_unique_by) return emit_error(diag_at(a.line, a.col, "cfire/INVALID-MAKE", "'make(..., unique_by: ...)' specified more than once"));
                        has_unique_by = true;
                    } else if (a.label == "eq") {
                        if (has_eq) return emit_error(diag_at(a.line, a.col, "cfire/INVALID-MAKE", "'make(..., eq: ...)' specified more than once"));
                        has_eq = true;
                    } else if (a.label == "hash") {
                        if (has_hash) return emit_error(diag_at(a.line, a.col, "cfire/INVALID-MAKE", "'make(..., hash: ...)' specified more than once"));
                        has_hash = true;
                    } else {
                        std::string allowed = is_heap ? "less, by" : (is_sorted ? "less, by, unique_by, eq, hash" : "unique_by, eq, hash");
                        return emit_error(diag_at(a.line, a.col, "cfire/UNKNOWN-ARG-LABEL",
                            std::format("'make({}, ...)' has no parameter named '{}'; allowed labels: {}", tname, a.label, allowed)));
                    }
                }
                if (has_less && has_by) {
                    return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({}, ...)' cannot specify both 'less:' and 'by:'", tname)));
                }
                if (has_unique_by && (has_eq || has_hash)) {
                    return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({}, ...)' cannot combine 'unique_by:' with 'eq:' or 'hash:'", tname)));
                }
                if (has_hash && !has_eq) {
                    return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({}, hash: ...)' requires 'eq:' as well", tname)));
                }
                TypeId key_tid = resolve_typeref(t.type_args[0]);
                if (is_concrete_checkable_type(key_tid) && !cf_.type_table.contains_type_param(key_tid) &&
                    !cf_.type_table.contains_unknown(key_tid) && !cf_.type_table.contains_error(key_tid)) {
                    TypeCapabilities kcaps = compute_type_capabilities(cf_, key_tid);
                    if (is_sorted || is_heap) {
                        if (!has_less && !has_by && !kcaps.ordered) {
                            std::string reason = kcaps.non_ordered_reason.empty()
                                ? std::format("key type '{}' is not ordered; pass 'by: |x| ...' or 'less: |a, b| ...'", cf_.type_table.to_string(key_tid))
                                : kcaps.non_ordered_reason;
                            return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY",
                                std::format("'make({})': {}", tname, reason)));
                        }
                    } else {
                        if (!has_unique_by && !has_hash && !kcaps.hashable) {
                            std::string reason = kcaps.non_hashable_reason.empty()
                                ? std::format("key type '{}' is not hashable; pass 'unique_by: |x| ...' or 'hash:' + 'eq:'", cf_.type_table.to_string(key_tid))
                                : kcaps.non_hashable_reason;
                            return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY",
                                std::format("'make({})': {}", tname, reason)));
                        }
                        if (!has_unique_by && !has_eq && !kcaps.equatable) {
                            std::string reason = kcaps.non_equatable_reason.empty()
                                ? std::format("key type '{}' is not equatable; pass 'unique_by: |x| ...' or 'eq:' + 'hash:'", cf_.type_table.to_string(key_tid))
                                : kcaps.non_equatable_reason;
                            return emit_error(diag_at(line, col, "cfire/TYPE-CAPABILITY",
                                std::format("'make({})': {}", tname, reason)));
                        }
                    }
                }
                return {};
            }
            if (sc->type == "Mutex" && !t.type_args.empty() && t.type_args[0].name == "void") {
                if (n != 0) return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("'make({})' is a pure lock and takes no initial value", tname)));
                return {};
            }
            const auto& idx = StdlibCatalogIndex::instance();
            if (const auto* sig = idx.find_ns_fn(sc->ns, std::string(sc->type) + ".make")) {
                if (n < sig->min_args || n > sig->max_args) {
                    std::string expected = sig->min_args == sig->max_args ? std::to_string(sig->min_args) : std::format("{} to {}", sig->min_args, sig->max_args);
                    return emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", std::format("'make({}, ...)' expects {} argument(s), got {}", tname, expected, n)));
                }
                for (const auto& a : call.args) {
                    if (a.label.empty()) continue;
                    if (std::none_of(sig->params.begin(), sig->params.end(), [&](const StdParamInfo& p) { return p.name == a.label; })) {
                        std::string names;
                        for (const auto& p : sig->params) names += (names.empty() ? "" : ", ") + p.name;
                        return emit_error(diag_at(a.line, a.col, "cfire/UNKNOWN-ARG-LABEL", std::format("'make({}, ...)' has no parameter named '{}'; parameters: {}", tname, a.label, names)));
                    }
                }
            }
            return {};
        }
        if (n != 0) {
            return emit_error(diag_at(line, col, "cfire/INVALID-MAKE", std::format("type '{}' declares no constructor, so 'make({})' takes no arguments; declare 'fn ({}) make(...) -> {}' or use a struct literal", tname, tname, t.name, t.name)));
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_call_expr(const CallExpr& call, int line, int col, const ExprPtr& self_expr) -> std::expected<void, std::string> {
        // `.data` / `.data_ptr` / `.byte_ptr` handed out raw pointers. A slice or `str` passed to an
        // `import cpp` function lowers to its buffer pointer by itself.
        if (const auto* pm = call.callee ? std::get_if<MemberExpr>(&call.callee->node) : nullptr;
            pm && pm->object && (pm->field == "data" || pm->field == "data_ptr" || pm->field == "byte_ptr" || pm->field == "byte_ptr_at")) {
            std::string rt = type_name_of(pm->object);
            if (rt.starts_with("mut ")) rt.erase(0, 4);
            if (builtin_recv_bits_for_type_name(rt) != 0) {
                return emit_error(diag_at(line, col, "cfire/RAW-POINTER", std::format(
                    "'.{}()' returned a raw pointer, which cfire keeps to C/C++ interop: pass the slice or 'str' itself to the "
                    "'import c'/'import cpp' function (it lowers to the buffer pointer), or move pointer manipulation into a '.c'/'.cpp' helper via 'build.CC' + 'import c'", pm->field)));
            }
        }
        if (call.callee) {
            if (const auto* cm = std::get_if<MemberExpr>(&call.callee->node)) {
                callee_members_.insert(cm);
                if (cm->object) {
                    if (cm->field == "ignore_error" ||
                        ((cm->field == "has_value" || cm->field == "value" || cm->field == "value_or" || cm->field == "error") &&
                         cf_.type_table.is_fallible(builtin_self_type(cm->object)))) {
                        unwrapped_exprs_.insert(cm->object);
                    }
                }
            }
        }
        // Go-style free `len(x)` / `cap(x)` are reserved names but not functions; they used to reach clang.
        if (const auto* cid = call.callee ? std::get_if<IdentExpr>(&call.callee->node) : nullptr;
            cid && (cid->name == "len" || cid->name == "cap") && !is_ident_in_scope_sema(cid->name) && !cf_.fn_sigs.contains(cid->name)) {
            std::string recv = "x";
            if (call.args.size() == 1 && call.args[0].value) {
                if (const auto* aid = std::get_if<IdentExpr>(&call.args[0].value->node)) recv = aid->name;
            }
            std::string_view mname = cid->name == "len" ? "length" : cid->name.c_str();
            return emit_error(diag_at(line, col, "cfire/UNDECLARED-IDENT", std::format("'{0}' is a method, not a function; use '{1}.{2}()'", cid->name, recv, mname)));
        }
        const std::size_t errors_before_callee = errors_.size();
        if (call.callee) non_value_ctx_exprs_.insert(call.callee);
        if (auto r = check_expr(call.callee); !r) return r;
        record_closure_param_hints(call);
        const FnDecl* target_sig = nullptr;
        const InterfaceMethodSig* iface_sig = nullptr;
        const StdFnSigInfo* std_sig = nullptr;
        const StdlibStruct* build_cfg_st = nullptr;
        bool retired_call_reported = false;
        const auto& catalog_idx = StdlibCatalogIndex::instance();

        const bool is_make_call = [&]() {
            const auto* id = call.callee ? std::get_if<IdentExpr>(&call.callee->node) : nullptr;
            return id && id->name == "make" && !is_ident_in_scope_sema("make");
        }();
        const bool is_foreign_ta_call = [&]() {
            if (!call.callee) return false;
            if (const auto* cm = std::get_if<MemberExpr>(&call.callee->node); cm && cm->object) {
                if (const auto* oid = std::get_if<IdentExpr>(&cm->object->node)) {
                    return oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) || is_vendor_alias_sema(oid->name);
                }
            }
            return false;
        }();
        for (const auto& ta : call.type_args) {
            record_typeref_use_and_check_visibility(ta, line, col);
            if (!is_make_call && !is_foreign_ta_call) {
                if (auto r = check_type_ref_separators(ta, line, col, /*local_decl=*/true); !r) return r;
            }
            if (auto iface = find_interface_in_slice(ta, cf_.interfaces)) {
                if (auto r = emit_error(diag_at(line, col, "cfire/DYNAMIC-INTERFACE-UNSUPPORTED", std::format("dynamic slice or array of interface '{}' is unsupported; structural interfaces lower to C++ concepts and cannot be stored dynamically", *iface))); !r) return r;
            }
        }

        if (const auto* conv = std::get_if<IdentExpr>(&call.callee->node);
            conv && call.args.size() == 1 && !is_ident_in_scope_sema(conv->name)) {
            if (auto r = check_int_literal_fits(call.args[0].value, conv->name, line, col); !r) return r;
            // `usize(x)` on an optional (`s.index_of(":")` is `usize?`) must unwrap first; clang used to report it.
            if (primitive_type_prefix(call.callee).is_valid() && conv->name != "bool") {
                TypeId at = infer_expr_type_id_sema(call.args[0].value);
                if (cf_.type_table.is_optional(at) || expr_returns_optional_sema(call.args[0].value)) {
                    if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/UNWRAPPED-OPTIONAL", std::format("cannot convert an optional value to '{}'; unwrap it first ('x or default', 'x or {{ ... }}')", conv->name))); !r) return r;
                }
            }
            if (conv->name == "char") {
                if (auto r = check_expr(call.args[0].value); !r) return r;
                TypeId at = infer_expr_type_id_sema(call.args[0].value);
                if (cf_.type_table.is_optional(at) || expr_returns_optional_sema(call.args[0].value)) {
                    if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/UNWRAPPED-OPTIONAL", "cannot convert an optional value to 'char'; unwrap it first")); !r) return r;
                } else if (cf_.type_table.is_fallible(at)) {
                    if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/UNHANDLED-RESULT", "cannot convert an unhandled fallible value to 'char'")); !r) return r;
                } else if (is_concrete_checkable_type(at) && at != TypeId::Byte() && at != TypeId::Uint8() && at != TypeId::Char()) {
                    if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-MISMATCH",
                        std::format("'char(...)' only widens 'byte'/'u8' to 'char', got '{}'; use 'char.from_u32(n)' (returns 'char?') for Unicode code points",
                            cf_.type_table.to_string(at)))); !r) return r;
                }
                return {};
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node); id && id->name == "make" && !is_ident_in_scope_sema("make")) {
            if (auto r = check_make_call(call, line, col); !r) return r;
        }
        // an optional has no text form; `println("{}", s.index_of("z"))` must unwrap (`x or default`) first.
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node);
            id && (id->name == "println" || id->name == "print" || id->name == "eprintln" || id->name == "eprint" || id->name == "format") &&
            !is_ident_in_scope_sema(id->name)) {
            for (std::size_t i = call.args.size() > 1 ? 1 : 0; i < call.args.size(); ++i) {
                const auto& a = call.args[i];
                if (!a.value || std::holds_alternative<LiteralExpr>(a.value->node)) continue;
                TypeId at = infer_expr_type_id_sema(a.value);
                if (at.is_void()) {
                    if (auto r = emit_error(diag_at(a.line, a.col, "cfire/TYPE-MISMATCH", std::format("'{}' cannot format a 'void' expression", id->name))); !r) return r;
                } else if (cf_.type_table.is_optional(at) || expr_returns_optional_sema(a.value)) {
                    if (auto r = emit_error(diag_at(a.line, a.col, "cfire/UNWRAPPED-OPTIONAL", std::format("'{}' cannot format an optional value; unwrap it first ('x or default', 'x or {{ ... }}', or compare with 'none')", id->name))); !r) return r;
                } else if (cf_.type_table.is_fallible(at) && !std::holds_alternative<CallExpr>(a.value->node)) {
                    if (auto r = emit_error(diag_at(a.line, a.col, "cfire/UNHANDLED-RESULT", std::format("'{}' cannot format an unhandled fallible value '{}'; handle it with 'try' or 'or' first", id->name, cf_.type_table.to_string(at)))); !r) return r;
                } else if (is_concrete_checkable_type(at) && !cf_.type_table.is_optional(at) &&
                           !cf_.type_table.is_fallible(at) && !cf_.type_table.contains_type_param(at)) {
                    TypeCapabilities fcaps = compute_type_capabilities(cf_, at);
                    if (!fcaps.formattable) {
                        std::string reason = fcaps.non_formattable_reason.empty()
                            ? std::format("value of type '{}' cannot be formatted directly", cf_.type_table.to_string(at))
                            : fcaps.non_formattable_reason;
                        if (auto r = emit_error(diag_at(a.line, a.col, "cfire/NOT-FORMATTABLE",
                            std::format("'{}': {}", id->name, reason))); !r) return r;
                    }
                }
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node);
            id && (id->name == "println" || id->name == "print" || id->name == "eprintln" || id->name == "eprint" || id->name == "format") &&
            !is_ident_in_scope_sema(id->name) && !call.args.empty() && call.args[0].value) {
            if (const auto* first_lit = std::get_if<LiteralExpr>(&call.args[0].value->node);
                first_lit && first_lit->kind == TokenKind::String && first_lit->value.contains('{')) {
                auto phs = scan_interpolation_placeholders(first_lit->value);
                std::vector<InterpPlaceholder> likely;
                for (const auto& ph : phs) {
                    if (is_likely_interpolation_placeholder(first_lit->value, ph)) likely.push_back(ph);
                }
                if (has_double_brace_outside_placeholders(first_lit->value, likely)) {
                    if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/INVALID-INTERPOLATION",
                        "double braces '{{' / '}}' are not brace escapes in cfire; use '\\{' and '\\}' for literal braces, or a raw backtick string `...`")); !r) return r;
                }
            }
        }
        // `println(a, b)`: with more than one argument the first is the format string (clang used to report this).
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node);
            id && (id->name == "println" || id->name == "print" || id->name == "eprintln" || id->name == "eprint" || id->name == "format") &&
            !is_ident_in_scope_sema(id->name) && call.args.size() > 1) {
            TypeId ft = infer_expr_type_id_sema(call.args[0].value);
            if (cf_.type_table.is_optional(ft) || expr_returns_optional_sema(call.args[0].value)) {
                if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/UNWRAPPED-OPTIONAL", std::format("'{}' format string cannot be an optional value; unwrap it first ('x or default', 'x or {{ ... }}')", id->name))); !r) return r;
            } else if (is_concrete_checkable_type(ft) && ft != TypeId::Str()) {
                if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-MISMATCH", std::format("the first argument of '{}' with several arguments is the format string, got '{}'; write '{}(\"{{}} {{}}\", a, b)'", id->name, cf_.type_table.to_string(ft), id->name))); !r) return r;
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node);
            id && (id->name == "assert_eq" || id->name == "assert_ne") &&
            !is_ident_in_scope_sema(id->name)) {
            if (call.args.size() < 2 || call.args.size() > 3) {
                if (auto r = emit_error(diag_at(line, col, "cfire/WRONG-ARG-COUNT",
                    std::format("'{}' requires 2 or 3 arguments (actual, expected [, message]); got {}", id->name, call.args.size()))); !r) return r;
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node);
            id && (id->name == "assert" || id->name == "assert_true" || id->name == "assert_false" ||
                   id->name == "assert_ok" || id->name == "assert_err") &&
            !is_ident_in_scope_sema(id->name)) {
            if (call.args.empty() || call.args.size() > 2) {
                if (auto r = emit_error(diag_at(line, col, "cfire/WRONG-ARG-COUNT",
                    std::format("'{}' requires 1 or 2 arguments (condition [, message]); got {}", id->name, call.args.size()))); !r) return r;
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node);
            id && id->name == "panic" && !is_ident_in_scope_sema(id->name)) {
            if (call.args.size() > 1) {
                if (auto r = emit_error(diag_at(line, col, "cfire/WRONG-ARG-COUNT",
                    std::format("'panic' requires 0 or 1 argument ([message]); got {}", call.args.size()))); !r) return r;
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node);
            id && id->name == "black_box" && !is_ident_in_scope_sema(id->name)) {
            if (call.args.size() != 1) {
                if (auto r = emit_error(diag_at(line, col, "cfire/WRONG-ARG-COUNT",
                    std::format("'black_box' requires exactly 1 argument; got {}", call.args.size()))); !r) return r;
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node);
            id && (id->name == "assert_eq" || id->name == "assert_ne") &&
            !is_ident_in_scope_sema(id->name) && call.args.size() >= 2) {
            auto is_none_lit = [](const ExprPtr& ex) -> bool {
                if (!ex) return false;
                const auto* lit = std::get_if<LiteralExpr>(&ex->node);
                return lit && lit->kind == TokenKind::KwNone;
            };
            const bool a0_none = is_none_lit(call.args[0].value);
            const bool a1_none = is_none_lit(call.args[1].value);
            if (a0_none && a1_none) {
                TypeId def_opt = cf_.type_table.make_optional(TypeId::Int64());
                call.args[0].value->resolved_type_id = def_opt.index;
                call.args[1].value->resolved_type_id = def_opt.index;
            } else if (a0_none || a1_none) {
                const std::size_t none_i = a0_none ? 0 : 1;
                const std::size_t peer_i = a0_none ? 1 : 0;
                TypeId peer_t = infer_expr_type_id_sema(call.args[peer_i].value);
                if (cf_.type_table.is_optional(peer_t)) {
                    call.args[none_i].value->resolved_type_id = peer_t.index;
                } else if (is_concrete_checkable_type(peer_t) && !cf_.type_table.contains_type_param(peer_t)) {
                    if (auto r = emit_error(diag_at(call.args[none_i].line, call.args[none_i].col, "cfire/TYPE-MISMATCH",
                        std::format("'{}' cannot compare non-optional type '{}' with 'none'", id->name, cf_.type_table.to_string(peer_t)))); !r) return r;
                }
            }
            for (std::size_t i = 0; i < 2; ++i) {
                const auto& a = call.args[i];
                if (!a.value) continue;
                if (is_none_lit(a.value)) {
                    continue;
                }
                TypeId at = infer_expr_type_id_sema(a.value);
                if (at.is_void()) {
                    if (auto r = emit_error(diag_at(a.line, a.col, "cfire/TYPE-MISMATCH", std::format("'{}' cannot compare a 'void' expression", id->name))); !r) return r;
                } else if (cf_.type_table.is_fallible(at) && !std::holds_alternative<CallExpr>(a.value->node)) {
                    if (auto r = emit_error(diag_at(a.line, a.col, "cfire/UNHANDLED-RESULT", std::format("'{}' cannot compare an unhandled fallible value '{}'; handle it with 'try' or 'or' first", id->name, cf_.type_table.to_string(at)))); !r) return r;
                } else if (is_concrete_checkable_type(at) && !cf_.type_table.contains_type_param(at) && !cf_.type_table.contains_foreign(at)) {
                    TypeCapabilities eqc = compute_type_capabilities(cf_, at);
                    if (!eqc.equatable) {
                        std::string reason = eqc.non_equatable_reason.empty()
                            ? std::format("type '{}' is not equatable", cf_.type_table.to_string(at))
                            : eqc.non_equatable_reason;
                        if (auto r = emit_error(diag_at(a.line, a.col, "cfire/TYPE-CAPABILITY",
                            std::format("'{}': {}", id->name, reason))); !r) return r;
                    }
                }
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node)) {
            if ((id->name == "error" || id->name == "Err") && !is_ident_in_scope_sema(id->name)) {
                if (call.args.empty() || call.args.size() > 2) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/WRONG-ARG-COUNT", std::format("'error' requires 1 or 2 arguments (message [, code]); got {}", call.args.size()))); !r) return r;
                }
            }
            if ((id->name == "readln" || id->name == "input") && !is_ident_in_scope_sema(id->name)) {
                if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("builtin '{}' has been removed; use 'cli.prompt(...)' for interactive prompts or 'os.stdin().read_line()' for stdin streams", id->name))); !r) return r;
            }
            if ((id->name == "embed_bytes" || id->name == "embed_str") && !is_ident_in_scope_sema(id->name)) {
                if (call.args.size() != 1) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/WRONG-ARG-COUNT",
                        std::format("'{}' requires exactly 1 constant string path argument; got {}", id->name, call.args.size()))); !r) return r;
                } else {
                    const auto* lit = call.args[0].value
                        ? std::get_if<LiteralExpr>(&call.args[0].value->node)
                        : nullptr;
                    if (!lit || (lit->kind != TokenKind::String && lit->kind != TokenKind::RawString)) {
                        if (auto r = emit_error(diag_at(line, col, "cfire/EMBED-NON-CONSTANT-PATH",
                            std::format("'{}' requires a string literal file path known at compile time", id->name))); !r) return r;
                    } else {
                        std::string raw_path = lit->value;
                        std::string decoded;
                        if (lit->kind == TokenKind::RawString) {
                            decoded = raw_path;
                        } else {
                            for (std::size_t pi = 0; pi < raw_path.size(); ++pi) {
                                if (raw_path[pi] == '\\' && pi + 1 < raw_path.size()) {
                                    char nc = raw_path[++pi];
                                    if (nc == '\\') decoded.push_back('\\');
                                    else if (nc == '"') decoded.push_back('"');
                                    else if (nc == '/') decoded.push_back('/');
                                    else { decoded.push_back('\\'); decoded.push_back(nc); }
                                } else {
                                    decoded.push_back(raw_path[pi]);
                                }
                            }
                        }
                        std::filesystem::path ep(decoded);
                        if (ep.is_relative() && !path_.empty()) {
                            ep = std::filesystem::path(path_).parent_path() / ep;
                        }
                        std::error_code ec;
                        if (decoded.empty() || !std::filesystem::is_regular_file(ep, ec) || ec) {
                            if (auto r = emit_error(diag_at(line, col, "cfire/EMBED-FILE-NOT-FOUND",
                                std::format("'{}': file not found: '{}'", id->name, decoded))); !r) return r;
                        } else {
                            auto sz = std::filesystem::file_size(ep, ec);
                            constexpr std::uintmax_t kMaxEmbedBytes = 64ULL * 1024ULL * 1024ULL;
                            if (ec || sz > kMaxEmbedBytes) {
                                if (auto r = emit_error(diag_at(line, col, "cfire/EMBED-FILE-TOO-LARGE",
                                    std::format("'{}': file '{}' exceeds 64 MiB limit ({} bytes)", id->name, decoded, sz))); !r) return r;
                            } else {
                                auto canon = std::filesystem::weakly_canonical(ep, ec);
                                std::string cs = (!ec && !canon.empty()) ? canon.generic_string() : ep.lexically_normal().generic_string();
                                if (std::find(cf_.embedded_files.begin(), cf_.embedded_files.end(), cs) == cf_.embedded_files.end()) {
                                    cf_.embedded_files.push_back(std::move(cs));
                                }
                            }
                        }
                    }
                }
            }
            if ((id->name == "shared" || id->name == "own") && !is_ident_in_scope_sema(id->name)) {
                if (auto r = emit_error(diag_at(line, col, "cfire/INVALID-SMART-PTR-CTOR", std::format("cannot call '{}' directly as a constructor; use 'make({}[T], ...)' instead", id->name, id->name))); !r) return r;
            }
            const bool is_builtin_scalar_cast =
                id->name == "i8" || id->name == "i16" || id->name == "i32" || id->name == "i64" ||
                id->name == "u8" || id->name == "byte" || id->name == "char" ||
                id->name == "u16" || id->name == "u32" || id->name == "u64" ||
                id->name == "usize" || id->name == "isize" ||
                id->name == "f32" || id->name == "f64" || id->name == "bool" || id->name == "str";
            if (!is_builtin_scalar_cast) {
                if (!pkg_name_.empty()) {
                    if (auto pit = cf_.fn_sigs.find(pkg_name_ + "." + id->name); pit != cf_.fn_sigs.end()) {
                        target_sig = &pit->second;
                    }
                }
                if (!target_sig) {
                    if (auto it = cf_.fn_sigs.find(id->name); it != cf_.fn_sigs.end()) {
                        target_sig = &it->second;
                    }
                }
            }
        } else if (const auto* mem = std::get_if<MemberExpr>(&call.callee->node)) {
            const auto* obj_id = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
            if (obj_id && obj_id->name == "ai" && !is_ident_in_scope_sema("ai") &&
                (mem->field == "embed" || mem->field == "embed_image" || mem->field == "ocr" || mem->field == "detect_language")) {
                if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'ai.{}' is a stateful Client method; construct a client first (e.g. 'client := ai.local()') and call 'client.{}(...)'", mem->field, mem->field))); !r) return r;
            }
            if (obj_id && obj_id->name == "fs" && !is_ident_in_scope_sema("fs")) {
                if (mem->field == "read_all") {
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'fs.read_all' has been renamed to 'fs.read_bytes' (or 'fs.read_text' for UTF-8 strings)"), {{"from", "fs.read_all"}, {"to", "fs.read_bytes"}})); !r) return r;
                } else if (mem->field == "write_all") {
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'fs.write_all' has been renamed to 'fs.write_bytes' (or 'fs.write_text' for UTF-8 strings)"), {{"from", "fs.write_all"}, {"to", "fs.write_bytes"}})); !r) return r;
                }
            }
            if (obj_id && obj_id->name == "os" && !is_ident_in_scope_sema("os")) {
                if (mem->field == "read_stdin" || mem->field == "read_stdin_bytes" || mem->field == "read_stdin_lines") {
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'os.{}' has been replaced by 'os.stdin().read_text()', 'os.stdin().read_bytes()', or 'os.stdin().read_lines()'", mem->field), {{"from", "os." + std::string(mem->field)},
                        {"to", mem->field == "read_stdin_lines" ? "try os.stdin().read_lines"
                             : mem->field == "read_stdin_bytes" ? "try os.stdin().read_bytes" : "try os.stdin().read_text"}})); !r) return r;
                } else if (mem->field == "fd_read" || mem->field == "fd_read_bytes" || mem->field == "fd_write" ||
                           mem->field == "fd_close" || mem->field == "poll_fd") {
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'os.{}' has been removed; use methods on 'fs.File' ('os.stdin()', 'os.stdout()', 'os.stderr()', 'os.pipe()') or 'net.TcpConn'", mem->field))); !r) return r;
                } else if (mem->field == "socketpair") {
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'os.socketpair' has been moved to 'net.socketpair() -> (net.TcpConn, net.TcpConn)!'"))); !r) return r;
                } else if (mem->field == "is_tty" && !call.args.empty()) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'os.is_tty(fd)' no longer accepts a raw FD; use 'os.is_tty()' for stdin or call '.is_tty()' on an 'fs.File' handle (e.g. 'os.stdout().is_tty()')"))); !r) return r;
                }
            }
            // `o.release` moves ownership out as a raw pointer; `own[T].from_raw(p)` adopts one.
            if (mem->field == "release" && smart_wrap_of(mem->object) == "own") {
                if (!call.args.empty()) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", "'release' takes no arguments")); !r) return r;
                }
                if (auto pi = extract_path_info(mem->object)) moved_at_line_[pi->root] = line;
                return {};
            }
            if (std::string own_t = own_type_prefix(mem->object); !own_t.empty() && mem->field == "from_raw") {
                if (call.args.size() != 1) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", std::format("'{}.from_raw' expects 1 argument (a raw pointer), got {}", own_t, call.args.size()))); !r) return r;
                } else {
                    if (auto r = check_expr(call.args[0].value); !r) return r;
                    TypeId at = infer_expr_type_id_sema(call.args[0].value);
                    if (is_concrete_checkable_type(at)) {
                        const auto k = cf_.type_table.get(at).kind;
                        if (k != TypeKind::RawPtr && k != TypeKind::MutPtr) {
                            if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-MISMATCH", std::format("'{}.from_raw' expects a raw pointer, got '{}'", own_t, cf_.type_table.to_string(at)))); !r) return r;
                        }
                    }
                }
                return {};
            }
            if (obj_id && !is_ident_in_scope_sema(obj_id->name) &&
                ((obj_id->name == "str" && (mem->field == "join" || mem->field == "from_utf8" || mem->field == "from_utf8_lossy" || mem->field == "from_bytes_unchecked")) ||
                 obj_id->name == "char")) {
                if (obj_id->name == "str" && mem->field == "join") {
                    if (call.args.empty() || call.args.size() > 2) {
                        return emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                            std::format("'str.join' expects 1 or 2 arguments (items, sep = \"\"), got {}", call.args.size())));
                    }
                    for (std::size_t ai = 0; ai < call.args.size(); ++ai) {
                        if (auto r = check_expr(call.args[ai].value, ai == 1 ? TypeId::Str() : TypeId{}); !r) return r;
                    }
                    TypeId seq_t = infer_expr_type_id_sema(call.args[0].value);
                    if (is_concrete_checkable_type(seq_t)) {
                        TypeId base_seq = seq_t;
                        while (base_seq.is_valid()) {
                            const auto& bd = cf_.type_table.get(base_seq);
                            if ((bd.kind == TypeKind::Borrow || bd.kind == TypeKind::MutBorrow) && bd.elem_type.is_valid()) {
                                base_seq = bd.elem_type;
                            } else {
                                break;
                            }
                        }
                        const auto& sd = cf_.type_table.get(base_seq);
                        if (sd.kind != TypeKind::Slice && sd.kind != TypeKind::Array && sd.kind != TypeKind::SeqView) {
                            return emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-MISMATCH",
                                std::format("'str.join' expects a slice, fixed array, or SeqView[T] as its first argument, got '{}'", cf_.type_table.to_string(seq_t))));
                        }
                        TypeId elem_t = sd.elem_type;
                        if (is_concrete_checkable_type(elem_t) &&
                            !cf_.type_table.contains_type_param(elem_t) &&
                            !cf_.type_table.contains_foreign(elem_t)) {
                            TypeCapabilities fc = compute_type_capabilities(cf_, elem_t);
                            if (!fc.formattable) {
                                std::string reason = fc.non_formattable_reason.empty()
                                    ? std::format("element type '{}' is not formattable", cf_.type_table.to_string(elem_t))
                                    : fc.non_formattable_reason;
                                return emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-CAPABILITY",
                                    std::format("'str.join': {}", reason)));
                            }
                        }
                    }
                    if (call.args.size() == 2) {
                        TypeId sep_t = infer_expr_type_id_sema(call.args[1].value);
                        if (auto r = check_type_compatible(TypeId::Str(), sep_t, call.args[1].value, "argument 2 of 'str.join'", call.args[1].line, call.args[1].col); !r) {
                            return r;
                        }
                    }
                    return {};
                }
                for (const auto& a : call.args) {
                    if (auto r = check_expr(a.value); !r) return r;
                }
                if (obj_id->name == "str") {
                    if (call.args.size() != 1) {
                        return emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                            std::format("'str.{}' expects 1 argument ('[]byte'), got {}", mem->field, call.args.size())));
                    }
                    TypeId at = infer_expr_type_id_sema(call.args[0].value);
                    if (is_concrete_checkable_type(at)) {
                        const auto& ad = cf_.type_table.get(at);
                        if (!((ad.kind == TypeKind::Slice || ad.kind == TypeKind::Array) &&
                              (ad.elem_type == TypeId::Byte() || ad.elem_type == TypeId::Uint8()))) {
                            return emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-MISMATCH",
                                std::format("'str.{}' expects '[]byte', got '{}'", mem->field, cf_.type_table.to_string(at))));
                        }
                    }
                    if (mem->field == "from_utf8" && self_expr && !unwrapped_exprs_.contains(self_expr)) {
                        auto [start_ln, start_col] = expr_start_loc(self_expr);
                        return emit_error(diag_at(start_ln, start_col, "cfire/UNHANDLED-RESULT",
                            "fallible call to 'str.from_utf8' returns 'str!' and must be handled with 'try' or 'or'"));
                    }
                } else {
                    if (mem->field != "from_u32") {
                        return emit_error(diag_at(line, col, "cfire/UNKNOWN-FIELD",
                            std::format("type 'char' has no associated function '{}'; use 'char.from_u32(n)'", mem->field)));
                    }
                    if (call.args.size() != 1) {
                        return emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                            std::format("'char.from_u32' expects 1 argument ('u32'), got {}", call.args.size())));
                    }
                    TypeId at = infer_expr_type_id_sema(call.args[0].value);
                    if (is_concrete_checkable_type(at)) {
                        bool lit_ok = false;
                        if (auto cv = const_int_value(call.args[0].value)) {
                            lit_ok = (*cv >= 0 && *cv <= 0xFFFFFFFFLL);
                        }
                        if (!lit_ok && !cf_.type_table.is_integer(at)) {
                            return emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-MISMATCH",
                                std::format("'char.from_u32' expects 'u32' or an integer code point, got '{}'", cf_.type_table.to_string(at))));
                        }
                    }
                }
                return {};
            }
            if (TypeId prim = primitive_type_prefix(mem->object); prim.is_valid()) {
                std::string tname = cf_.type_table.to_string(prim);
                for (std::size_t ai = 0; ai < call.args.size(); ++ai) {
                    if (auto r = check_expr(call.args[ai].value, ai == 0 ? TypeId::Str() : TypeId{}); !r) return r;
                }
                if (mem->field != "parse") {
                    if (auto r = emit_error(diag_at(line, col, "cfire/UNKNOWN-FIELD", std::format("type '{}' has no associated function '{}'; use '{}.parse(s)'", tname, mem->field, tname))); !r) return r;
                } else if (call.args.size() != 1) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", std::format("'{}.parse' expects 1 argument, got {}", tname, call.args.size()))); !r) return r;
                } else {
                    TypeId at = infer_expr_type_id_sema(call.args[0].value);
                    if (auto r = check_type_compatible(TypeId::Str(), at, call.args[0].value, std::format("argument 1 of '{}.parse'", tname), call.args[0].line, call.args[0].col); !r) return r;
                    if (self_expr && !unwrapped_exprs_.contains(self_expr)) {
                        auto [start_ln, start_col] = expr_start_loc(self_expr);
                        if (auto r = emit_error(diag_at(start_ln, start_col, "cfire/UNHANDLED-RESULT",
                                std::format("fallible call to '{}.parse' returns '{}!' and must be handled with 'try' or 'or'", tname, tname))); !r) return r;
                    }
                }
                return {};
            }
            if (obj_id && obj_id->name == "abi" && !is_ident_in_scope_sema("abi")) {
                for (const auto& a : call.args) {
                    if (auto* cl = a.value ? std::get_if<ClosureExpr>(&a.value->node) : nullptr) {
                        cl->is_escaping = true;
                    }
                    if (auto r = check_expr(a.value); !r) return r;
                }
                if (call.block_arg) {
                    const_cast<ClosureExpr&>(*call.block_arg).is_escaping = true;
                    if (auto r = check_closure_common(*call.block_arg, TypeId{}, false, line, col, nullptr); !r) return r;
                }
                if (!CheckedFile::is_stdlib_source_path(path_)) {
                    return emit_error(diag_at(line, col, "cfire/STDLIB-ABI-LEAK",
                        std::format("'abi.{}' is restricted to 'runtime/std/' internals", mem->field)));
                }
                return {};
            }
            if (obj_id && !is_ident_in_scope_sema(obj_id->name)) {
                std::string ns = resolve_stdlib_ns_sema(obj_id->name);
                if (ns.empty()) ns = obj_id->name;
                if (const StdlibCtor* sc = find_stdlib_ctor_by_old_fn(ns, mem->field)) {
                    // library constructors are `make(ns.Type, args...)`. Generic ones need the type argument,
                    // taken from `[T]` when spelled or from the initial value otherwise.
                    std::string to_type = obj_id->name + "." + std::string(sc->type);
                    if (sc->generic) {
                        if (mem->field == "new_mutex") {
                            to_type += "[void]";
                        } else if (call.type_args.empty() && !call.args.empty()) {
                            TypeId at = infer_expr_type_id_sema(call.args[0].value);
                            to_type += "[" + (is_concrete_checkable_type(at) ? cf_.type_table.to_string(at) : std::string("T")) + "]";
                        }
                    }
                    std::string shown = to_type.find('[') == std::string::npos && !call.type_args.empty()
                        ? to_type + "[" + format_type_ref_sema(call.type_args[0]) + "]" : to_type;
                    retired_call_reported = true;
                    if (auto r = emit_error(diag_at(line, col, "cfire/RETIRED-API", std::format("'{}.{}(...)' has been replaced by 'make({}, ...)'", obj_id->name, mem->field, shown), {{"rewrite", "ctor_to_make"}, {"from", obj_id->name + "." + std::string(mem->field)}, {"to_type", to_type}})); !r) return r;
                }
                if (const ApiMigration* mig = find_api_migration(ns, mem->field)) {
                    std::string from = obj_id->name + "." + mem->field;
                    std::string msg;
                    std::unordered_map<std::string, std::string> facts;
                    switch (mig->kind) {
                        case ApiMigrationKind::CallToMethod:
                            msg = std::format("'{}(x, ...)' has been removed; call the method 'x.{}(...)' instead", from, mig->to);
                            facts = {{"rewrite", "call_to_method"}, {"from", from}, {"method", std::string(mig->to)}};
                            break;
                        case ApiMigrationKind::Rename:
                            msg = std::format("'{}' has been removed; use '{}'", from, mig->to);
                            facts = {{"from", from + "("}, {"to", std::string(mig->to) + "("}};
                            break;
                        case ApiMigrationKind::CallToConst:
                            msg = std::format("'{}()' has been removed; use the constant '{}'", from, mig->to);
                            facts = {{"from", from + "()"}, {"to", std::string(mig->to)}};
                            break;
                        case ApiMigrationKind::RenameFn:
                            msg = std::format("'{}' has been renamed to '{}.{}'", from, obj_id->name, mig->to);
                            facts = {{"from", from + "("}, {"to", obj_id->name + "." + std::string(mig->to) + "("}};
                            break;
                        case ApiMigrationKind::SwapToFn:
                            msg = std::format("'{}(host, port)' has been replaced by '{}.{}(port, host)'", from, obj_id->name, mig->to);
                            facts = {{"rewrite", "swap_to_fn"}, {"from", from}, {"to", obj_id->name + "." + std::string(mig->to)}};
                            break;
                        case ApiMigrationKind::TlsServerFiles:
                        case ApiMigrationKind::TlsServerPem: {
                            const bool pem = mig->kind == ApiMigrationKind::TlsServerPem;
                            msg = std::format("'{}' has been replaced by 'make({}.Server, port, tls: {}.TlsConfig{{{}: ..., {}: ...}})'", from, obj_id->name, obj_id->name, pem ? "cert_pem" : "cert_file", pem ? "key_pem" : "key_file");
                            facts = {{"rewrite", "tls_server"}, {"from", from}, {"ns", obj_id->name}, {"pem", pem ? "1" : ""}};
                            break;
                        }
                        case ApiMigrationKind::AppendVerifyOff:
                            msg = std::format("'{}' has been removed; pass 'verify_peer: false' to '{}.{}' instead", from, obj_id->name, mig->to);
                            facts = {{"rewrite", "append_verify_off"}, {"from", from}, {"to", obj_id->name + "." + std::string(mig->to)}};
                            break;
                        case ApiMigrationKind::CliTryParse:
                            msg = std::format("'{}' has been retired; use '{}.{}(...).ignore_error()' or 'try {}.parse(...)'", from, obj_id->name, mig->to, obj_id->name);
                            facts = {{"rewrite", "cli_try_parse"}, {"from", from}, {"to", obj_id->name + "." + std::string(mig->to)}};
                            break;
                    }
                    if (auto r = emit_error(diag_at(line, col, "cfire/RETIRED-API", std::move(msg), std::move(facts))); !r) return r;
                    retired_call_reported = true;
                }
                if (!retired_call_reported && ns == "os" && mem->field == "getenv" && call.args.size() == 2) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/RETIRED-API",
                            std::format("two-argument '{0}.getenv(key, fallback)' has been removed; use '{0}.getenv(key) or fallback' (note: '{0}.getenv(key)' returns 'str?')", obj_id->name),
                            {{"rewrite", "getenv_fallback"}, {"from", obj_id->name + ".getenv"}})); !r) return r;
                    retired_call_reported = true;
                }
            }
            if (!retired_call_reported && obj_id && !is_ident_in_scope_sema(obj_id->name)) {
                if (obj_id->name == "str") {
                    if (auto r = emit_error(diag_at(line, col, "cfire/UNKNOWN-FIELD",
                            std::format("type 'str' has no associated function '{}'; available: from_utf8, from_utf8_lossy, from_bytes_unchecked, join", mem->field),
                            {{"field", mem->field}})); !r) return r;
                    return {};
                }
                if (is_builtin_ident_sema(obj_id->name) && obj_id->name != "char" && obj_id->name != "async" && obj_id->name != "abi" &&
                    !primitive_type_prefix(mem->object).is_valid()) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/UNKNOWN-METHOD",
                            std::format("cannot call method '{}' on builtin '{}'", mem->field, obj_id->name),
                            {{"method", mem->field}, {"replacement", ""}})); !r) return r;
                    return {};
                }
            }
            if (mem->field == "find" || mem->field == "rfind") {
                bool is_str_ns = (obj_id && obj_id->name == "str" && !is_ident_in_scope_sema(obj_id->name));
                if (!is_str_ns && mem->object && type_name_of(mem->object) == "str") {
                    std::string_view canonical = (mem->field == "rfind") ? "last_index_of" : "index_of";
                    if (auto r = emit_error(diag_at(line, col, "cfire/UNKNOWN-METHOD", std::format("unknown str method '{}'; use '{}' instead (returns 'i64?')", mem->field, canonical))); !r) return r;
                }
            }
            if (errors_.size() == errors_before_callee && mem->object) {
                std::string std_ns = (obj_id && !is_ident_in_scope_sema(obj_id->name))
                    ? resolve_stdlib_ns_sema(obj_id->name)
                    : std::string{};
                if (std_ns.empty() || !catalog_idx.has_namespace(std_ns)) {
                    if (auto r = check_builtin_method_surface(*mem, line, col); !r) return r;
                    if (auto r = check_builtin_method_call(call, *mem, line, col); !r) return r;
                }
            }
            target_sig = resolve_member_call_sig(*mem);
            if (!target_sig) {
                iface_sig = resolve_interface_method_sig_sema(*mem);
            }
            bool deprecated_call_reported = false;
            std::string dep_ns = (obj_id && !is_ident_in_scope_sema(obj_id->name))
                ? resolve_stdlib_ns_sema(obj_id->name)
                : std::string{};
            if (!target_sig && !iface_sig && (dep_ns.empty() || !catalog_idx.has_namespace(dep_ns))) {
                if (mem->field == "read_str") {
                    deprecated_call_reported = true;
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'.read_str' has been renamed to '.read_text'"), {{"from", ".read_str"}, {"to", ".read_text"}})); !r) return r;
                } else if (mem->field == "write_str") {
                    deprecated_call_reported = true;
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'.write_str' has been renamed to '.write_text'"), {{"from", ".write_str"}, {"to", ".write_text"}})); !r) return r;
                } else if (mem->field == "sftp_read_all") {
                    deprecated_call_reported = true;
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'.sftp_read_all' has been renamed to '.sftp_read_text' or '.sftp_read_bytes'"))); !r) return r;
                } else if (mem->field == "sftp_write_all") {
                    deprecated_call_reported = true;
                    if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'.sftp_write_all' has been renamed to '.sftp_write_text' or '.sftp_write_bytes'"))); !r) return r;
                }
                std::string recv_t = mem->object ? type_name_of(mem->object) : "";
                bool is_stream_handle = (recv_t == "File" || recv_t == "fs.File" || recv_t == "fs::File" ||
                                         recv_t == "TcpConn" || recv_t == "net.TcpConn" || recv_t == "net::TcpConn" ||
                                         recv_t == "ipc.Conn" || recv_t == "ipc::Conn" ||
                                         recv_t == "ssh.Channel" || recv_t == "ssh::Channel" ||
                                         (recv_t == "Channel" && is_stdlib_ns_imported("ssh")));
                if (is_stream_handle) {
                    if (mem->field == "read_all") {
                        deprecated_call_reported = true;
                        if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'.read_all' on File has been replaced by '.read_bytes()' or '.read_text()'"))); !r) return r;
                    } else if (mem->field == "read") {
                        deprecated_call_reported = true;
                        if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'.read' has been replaced by explicit '.read_bytes', '.read_text', or '.read_into'"))); !r) return r;
                    } else if (mem->field == "write") {
                        deprecated_call_reported = true;
                        if (auto r = emit_error(diag_at(line, col, "cfire/DEPRECATED-API", std::format("'.write' has been replaced by explicit '.write_bytes' or '.write_text'"))); !r) return r;
                    }
                }
            }
            if (!target_sig && obj_id) {
                std::string resolved_ns = resolve_stdlib_ns_sema(obj_id->name);
                if (!resolved_ns.empty() && catalog_idx.has_namespace(resolved_ns) && !is_ident_in_scope_sema(obj_id->name)) {
                    if (resolved_ns == "build") {
                        if (auto rh = cfire::build::schema::retired_build_call_hint(mem->field); !rh.empty()) {
                            retired_call_reported = true;
                            if (auto r = emit_error(diag_at(line, col, "cfire/RETIRED-API",
                                std::format("'build.{}(...)' has been retired; {}", mem->field, rh))); !r) return r;
                        }
                    }
                    std_sig = catalog_idx.find_ns_fn(resolved_ns, mem->field);
                    if (std_sig && resolved_ns == "build" && mem->field != "os" && mem->field != "arch") {
                        const bool manifest = std::filesystem::path(cf_.ast.path).filename() == "build.cf" || cf_.ast.package_name == "build";
                        if (!manifest) {
                            if (auto r = emit_error(diag_at(line, col, "cfire/UNKNOWN-STDLIB-FN", std::format("'{}.{}' is a build.cf manifest function and cannot be called in a program; only 'build.os()' and 'build.arch()' are available outside build.cf", obj_id->name, mem->field))); !r) return r;
                        }
                    }
                    if (!std_sig && !retired_call_reported && !is_vendor_alias_sema(obj_id->name) && obj_id->name != "cpp" && !is_cpp_qualifier_sema(obj_id->name) &&
                        !catalog_idx.is_known_ns_member(resolved_ns, mem->field)) {
                        std::string sugg = catalog_idx.suggest_closest_fn(resolved_ns, mem->field);
                        std::string hint = sugg.empty() ? "" : std::format("; did you mean '{}.{}'?", obj_id->name, sugg);
                        if (auto r = emit_error(diag_at(line, col, "cfire/UNKNOWN-STDLIB-FN", std::format("unknown function '{}.{}' in module '{}'{}", obj_id->name, mem->field, catalog_idx.import_path_for(resolved_ns), hint))); !r) return r;
                    }
                } else if (auto dot = obj_id->name.find('.'); dot != std::string::npos) {
                    std::string ns_part = obj_id->name.substr(0, dot);
                    std::string type_part = obj_id->name.substr(dot + 1);
                    if (catalog_idx.has_namespace(ns_part) && !is_ident_in_scope_sema(ns_part)) {
                        std_sig = catalog_idx.find_ns_fn(ns_part, type_part + "." + mem->field);
                    }
                }
            }
            if (!target_sig && !std_sig && mem->object) {
                std::string recv_t = type_name_of(mem->object);
                std::string canon_recv = canonical_nominal_path_sema(recv_t);
                if (auto dot = canon_recv.find('.'); dot != std::string::npos) {
                    if (std::string cns = resolve_stdlib_ns_sema(canon_recv.substr(0, dot)); !cns.empty()) {
                        canon_recv = cns + canon_recv.substr(dot);
                    }
                }
                std::string canon_base = canon_recv;
                if (auto br = canon_base.find('['); br != std::string::npos) {
                    canon_base.erase(br);
                }
                if (!canon_base.empty() && canon_base.find('.') == std::string::npos) {
                    for (const auto& [ns, _] : catalog_idx.ns_to_import) {
                        if (is_stdlib_ns_imported(ns) && catalog_idx.has_closed_methods(ns + "." + canon_base)) {
                            canon_base = ns + "." + canon_base;
                            break;
                        }
                    }
                    if (canon_base.find('.') == std::string::npos) {
                        if (canon_base == "File") canon_base = "fs.File";
                        else if (canon_base == "TcpConn") canon_base = "net.TcpConn";
                        else if (canon_base == "Database" || canon_base == "Db") canon_base = "sqlite.Db";
                    }
                }
                const StdContainerKind sc_kind = classify_std_container(canon_base);
                const bool is_std_value_container = (sc_kind != StdContainerKind::None && sc_kind != StdContainerKind::Channel);
                if (is_std_value_container) {
                    if (mem->field == "len") {
                        if (auto r = emit_error(diag_at(line, col, "cfire/RETIRED-API", "'.len()' has been retired; use '.length()' instead", {{"from", ".len("}, {"to", ".length("}})); !r) return r;
                        retired_call_reported = true;
                    } else if (mem->field == "size") {
                        if (auto r = emit_error(diag_at(line, col, "cfire/RETIRED-API", "'.size()' has been retired; use '.length()' instead", {{"from", ".size("}, {"to", ".length("}})); !r) return r;
                        retired_call_reported = true;
                    } else if (mem->field == "empty") {
                        if (auto r = emit_error(diag_at(line, col, "cfire/RETIRED-API", "'.empty()' has been retired; use '.is_empty()' instead", {{"from", ".empty("}, {"to", ".is_empty("}})); !r) return r;
                        retired_call_reported = true;
                    } else if (sc_kind == StdContainerKind::Deque && mem->field == "at") {
                        std::string at_tok = std::string(".") + "at(";
                        if (auto r = emit_error(diag_at(line, col, "cfire/RETIRED-API", "'Deque' method 'at()' has been retired; use 'Deque.get()' instead (returns 'T?')", {{"from", std::move(at_tok)}, {"to", ".get("}})); !r) return r;
                        retired_call_reported = true;
                    }
                }
                std_sig = catalog_idx.find_type_method(canon_base, mem->field);
                if (!std_sig) {
                    if (auto mit = catalog_idx.receiver_methods.find(canon_base + "." + mem->field); mit != catalog_idx.receiver_methods.end()) {
                        std_sig = &mit->second;
                    }
                }
                if (!target_sig && !iface_sig && !std_sig && !retired_call_reported && !deprecated_call_reported &&
                    !find_builtin_method(builtin_recv_bits(mem->object), mem->field) &&
                    !((builtin_recv_bits(mem->object) & BmMap) != 0 &&
                      (mem->field == "upsert" || ((sc_kind == StdContainerKind::SortedMap) && (mem->field == "first" || mem->field == "last")))) &&
                    catalog_idx.has_closed_methods(canon_base)) {
                    std::string repl = catalog_idx.suggest_closest_method(canon_base, mem->field);
                    std::string hint;
                    if (canon_base == "collections.Deque" && repl == "push_back") {
                        hint = "; use '.push_back()' or '.push_front()' instead";
                    } else if (canon_base == "collections.Deque" && repl == "pop_front") {
                        hint = "; use '.pop_front()' or '.pop_back()' instead";
                    } else if (!repl.empty()) {
                        hint = std::format("; use '.{}()' instead", repl);
                    }
                    if (auto r = emit_error(diag_at(line, col, "cfire/UNKNOWN-METHOD",
                            std::format("unknown {} method '{}'{}", canon_base, mem->field, hint),
                            {{"method", mem->field}, {"replacement", repl}})); !r) return r;
                }
                if (is_std_value_container && std_sig && std_sig->has_receiver && std_sig->receiver_intent == "mut") {
                    if (auto r = check_mutable_place(mem->object, "cfire/MUT-RECEIVER", std::format("call mutating method '{}'", mem->field), line, col); !r) return r;
                }
                if (is_std_value_container && std_sig && std_sig->has_receiver && std_sig->receiver_intent == "mut") {
                    if (auto pi = extract_path_info(mem->object)) {
                        if (slot_captured_vars_.contains(pi->root) && !active_slot_captures_.contains(pi->root)) {
                            if (auto r = emit_error(diag_at(line, col, "cfire/SLOT-CAPTURE", std::format(
                                    "'{}' cannot change while tasks write its elements; call '.{}()' after the 'async.scope' ends", pi->root, mem->field))); !r) return r;
                        }
                        if (auto r = check_not_iterated_collection(pi->root, line, col); !r) return r;
                        invalidate_loans_for_owner(
                            pi->root,
                            std::format("underlying container '{}' was mutated at line {}", pi->root, line),
                            line);
                    }
                }
            }
            if (target_sig) {
                if (!CheckedFile::is_stdlib_source_path(path_)) {
                    auto uses_abi_tr = [](const auto& self, const TypeRef& tr) -> bool {
                        if (tr.raw_name.starts_with("abi.") || tr.raw_name.starts_with("abi::") ||
                            tr.name.starts_with("abi.") || tr.name.starts_with("abi::")) return true;
                        if (tr.elem_type && self(self, *tr.elem_type)) return true;
                        if (tr.key_type && self(self, *tr.key_type)) return true;
                        for (const auto& a : tr.type_args) if (self(self, a)) return true;
                        for (const auto& t : tr.tuple_types) if (self(self, t)) return true;
                        for (const auto& fp : tr.fn_params) if (self(self, fp)) return true;
                        if (tr.fn_ret && self(self, *tr.fn_ret)) return true;
                        return false;
                    };
                    bool leaks_abi = uses_abi_tr(uses_abi_tr, target_sig->return_type);
                    for (const auto& p : target_sig->params) {
                        if (uses_abi_tr(uses_abi_tr, p.type)) { leaks_abi = true; break; }
                    }
                    if (leaks_abi) {
                        return emit_error(diag_at(line, col, "cfire/STDLIB-ABI-LEAK",
                            std::format("stdlib ABI helper '{}' is restricted to 'runtime/std/' internals", mem->field)));
                    }
                }
                if (target_sig->receiver || target_sig->is_static_method) {
                    std::string owner_type = target_sig->receiver ? target_sig->receiver->type.name : target_sig->ctor_type;
                    if (const DeclVisInfo* dv = cf_.lookup_type_vis(owner_type, pkg_name_)) {
                        cf_.mark_type_used(dv->package_name, dv->name);
                        cf_.mark_package_import_used(path_, pkg_name_, dv->package_name);
                        check_cross_package_decl(dv->package_name, dv->is_pub, dv->kind, dv->name,
                            dv->source_path, dv->line, line, col);
                    }
                    cf_.mark_method_used(owner_type, target_sig->name);
                } else {
                    cf_.mark_package_import_used(path_, pkg_name_, target_sig->package_name);
                    check_cross_package_decl(target_sig->package_name, target_sig->is_pub, "fn", target_sig->name,
                        target_sig->source_path, target_sig->line, line, col);
                    if (target_sig->name != fn_name_ ||
                        cf_.normalize_pkg(target_sig->package_name) != cf_.normalize_pkg(pkg_name_)) {
                        cf_.mark_fn_used(target_sig->package_name, target_sig->name);
                    }
                }
            }
            if (target_sig && target_sig->receiver && target_sig->receiver->intent == "mut") {
                if (auto r = check_mutable_place(mem->object, "cfire/MUT-RECEIVER", std::format("call mutating method '{}'", mem->field), line, col); !r) return r;
            } else if (iface_sig && iface_sig->is_mut_receiver) {
                if (auto r = check_mutable_place(mem->object, "cfire/MUT-RECEIVER", std::format("call mutating interface method '{}'", mem->field), line, col); !r) return r;
            }
            if (mem->field == "push" && !call.args.empty() && is_byte_slice_expr(mem->object)) {
                if (is_non_byte_int_or_u8_expr(call.args[0].value)) {
                    if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/TYPE-MISMATCH", std::format("cannot push a wider integer into '[]byte' without an explicit 'byte(...)' conversion"))); !r) return r;
                }
            }
            const BuiltinMethod* mut_bm = lookup_builtin_method(*mem);
            if ((mut_bm && mut_bm->mutates) ||
                mem->field == "push" || mem->field == "pop" || mem->field == "clear" ||
                mem->field == "erase" || mem->field == "remove") {
                if (auto pi = extract_path_info(mem->object); pi && slot_captured_vars_.contains(pi->root) && !active_slot_captures_.contains(pi->root)) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/SLOT-CAPTURE", std::format(
                            "'{}' cannot change while tasks write its elements; call '.{}()' after the 'async.scope' ends", pi->root, mem->field))); !r) return r;
                }
                if (auto pi = extract_path_info(mem->object)) {
                    if (auto r = check_not_iterated_collection(pi->root, line, col); !r) return r;
                    invalidate_loans_for_owner(
                        pi->root,
                        std::format("underlying container '{}' was mutated at line {}", pi->root, line),
                        line);
                }
            }
            if (!call.args.empty() && !is_constant_string_expr(call.args[0].value)) {
                // an error, not a warning, and it follows data through locals and helper calls.
                const auto* recv_id = mem->object ? std::get_if<IdentExpr>(&mem->object->node) : nullptr;
                if (recv_id && recv_id->name == "os" && !is_ident_in_scope_sema("os") &&
                    (mem->field == "exec" || mem->field == "exec_output")) {
                    if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/SHELL-INJECTION-RISK", std::format("shell command passed to 'os.{}' is not a constant string, so runtime data can inject shell syntax; use 'os.command(binary, args)' with separate arguments", mem->field))); !r) return r;
                } else if ((!recv_id || recv_id->name != "os") && (mem->field == "exec" || mem->field == "query") &&
                           is_sql_receiver(mem->object)) {
                    if (auto r = emit_error(diag_at(call.args[0].line, call.args[0].col, "cfire/SQL-INJECTION-RISK", std::format("SQL passed to '{}' is not a constant string, so runtime data can inject SQL; keep the statement constant and bind values with '?1', '?2' parameters (or use 'exec_script' for trusted multi-statement DDL/migrations)", mem->field))); !r) return r;
                }
            }
        }

        auto resolve_std_param_type = [&](const StdFnSigInfo& sig, std::string_view raw_type_str) -> TypeId {
            auto trim_sv = [](std::string_view sv) -> std::string_view {
                while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
                while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
                return sv;
            };
            std::string_view t = trim_sv(raw_type_str);
            if (t.starts_with("mut ")) t = trim_sv(t.substr(4));
            else if (t.starts_with("move ")) t = trim_sv(t.substr(5));
            else if (t.starts_with("out ")) t = trim_sv(t.substr(4));
            else if (t.starts_with("in ")) t = trim_sv(t.substr(3));
            if (t.empty() || t.starts_with("...") || t == "any" || t == "any?" || t == "any!" ||
                t == "Fn" || t == "Self" || t.find('|') != std::string_view::npos) {
                return {};
            }

            std::unordered_map<std::string, TypeId> std_bindings;
            if (!call.type_args.empty()) {
                TypeId ta0 = resolve_typeref(call.type_args[0]);
                if (ta0.is_valid() && !ta0.is_unknown()) {
                    std_bindings["T"] = ta0;
                    std_bindings["K"] = ta0;
                }
                if (call.type_args.size() >= 2) {
                    TypeId ta1 = resolve_typeref(call.type_args[1]);
                    if (ta1.is_valid() && !ta1.is_unknown()) {
                        std_bindings["U"] = ta1;
                        std_bindings["V"] = ta1;
                    }
                }
            }
            if (const auto* mem = call.callee ? std::get_if<MemberExpr>(&call.callee->node) : nullptr; mem && mem->object) {
                const auto* oid = std::get_if<IdentExpr>(&mem->object->node);
                const bool is_ns = oid && catalog_idx.has_namespace(resolve_stdlib_ns_sema(oid->name)) && !is_ident_in_scope_sema(oid->name);
                if (!is_ns) {
                    TypeId recv_t = unwrap_receiver_type(infer_expr_type_id_sema(mem->object), true);
                    const auto& rd = cf_.type_table.get(recv_t);
                    if (rd.kind == TypeKind::GenericInst) {
                        if (!rd.type_args.empty()) {
                            std_bindings.try_emplace("T", rd.type_args[0]);
                            std_bindings.try_emplace("K", rd.type_args[0]);
                        }
                        if (rd.type_args.size() >= 2) {
                            std_bindings.try_emplace("U", rd.type_args[1]);
                            std_bindings.try_emplace("V", rd.type_args[1]);
                        }
                    } else if (rd.kind == TypeKind::Slice || rd.kind == TypeKind::Array) {
                        if (rd.elem_type.is_valid()) std_bindings.try_emplace("T", rd.elem_type);
                    } else if (rd.kind == TypeKind::Map) {
                        if (rd.key_type.is_valid()) std_bindings.try_emplace("K", rd.key_type);
                        if (rd.elem_type.is_valid()) std_bindings.try_emplace("V", rd.elem_type);
                    }
                }
            }

            auto is_ident_char = [](char c) {
                return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
            };
            auto is_builtin_scalar = [](std::string_view id) {
                return id == "void" || id == "bool" || id == "str" || id == "cstr" ||
                       id == "i8" || id == "i16" || id == "i32" || id == "i64" || id == "isize" ||
                       id == "u8" || id == "u16" || id == "u32" || id == "u64" || id == "usize" ||
                       id == "byte" || id == "char" || id == "f32" || id == "f64" ||
                       id == "Error" || id == "fn" || id == "mut" ||
                       id == "own" || id == "shared" || id == "sync";
            };
            auto is_tpl_param = [](std::string_view id) {
                return id == "T" || id == "U" || id == "K" || id == "V" ||
                       id == "R" || id == "E" || id == "Out" || id == "Args" || id == "F";
            };
            const auto ns_types_it = catalog_idx.ns_types_and_consts.find(sig.ns_alias);
            std::string local_qual = local_qualifier_for_module_sema(sig.module_import, sig.ns_alias);
            if (local_qual.empty()) local_qual = sig.ns_alias;

            std::unordered_map<std::string, TypeId> pat_env;
            std::string normalized;
            normalized.reserve(t.size() + 16);
            std::size_t pos = 0;
            while (pos < t.size()) {
                char c = t[pos];
                if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                    bool preceded_by_dot = (!normalized.empty() && normalized.back() == '.');
                    std::size_t end = pos + 1;
                    while (end < t.size() && is_ident_char(t[end])) ++end;
                    std::string_view ident = t.substr(pos, end - pos);
                    std::size_t after = end;
                    while (after < t.size() && std::isspace(static_cast<unsigned char>(t[after]))) ++after;
                    bool followed_by_colon = (after < t.size() && t[after] == ':');
                    bool followed_by_dot = (end < t.size() && t[end] == '.');
                    if (followed_by_colon && ident != "mut") {
                        pos = after + 1;
                        while (pos < t.size() && std::isspace(static_cast<unsigned char>(t[pos]))) ++pos;
                        continue;
                    }
                    if (ident == "any" || ident == "Fn" || ident == "Self") return {};
                    if (!preceded_by_dot && followed_by_dot && catalog_idx.has_namespace(ident)) {
                        std::string imp = catalog_idx.import_path_for(ident);
                        std::string q = local_qualifier_for_module_sema(imp, ident);
                        normalized += q.empty() ? std::string(ident) : q;
                    } else if (!preceded_by_dot && is_tpl_param(ident)) {
                        std::string k(ident);
                        pat_env.try_emplace(k, cf_.type_table.make_type_param(k, {}));
                        normalized += k;
                    } else if (!preceded_by_dot && !is_builtin_scalar(ident)) {
                        if (ns_types_it != catalog_idx.ns_types_and_consts.end() &&
                            ns_types_it->second.contains(std::string(ident))) {
                            normalized += local_qual;
                            normalized.push_back('.');
                            normalized += ident;
                        } else if (!cf_.struct_defs.contains(std::string(ident)) &&
                                   !cf_.enums.contains(std::string(ident)) &&
                                   !cf_.interfaces.contains(std::string(ident))) {
                            // Unrecognized doc-only placeholder type name (skip safely).
                            return {};
                        } else {
                            normalized += ident;
                        }
                    } else {
                        normalized += ident;
                    }
                    pos = end;
                } else {
                    normalized.push_back(c);
                    ++pos;
                }
            }
            TypeId parsed = cf_.type_table.from_name(normalized, &pat_env);
            if (!std_bindings.empty() && parsed.is_valid()) {
                parsed = cf_.type_table.substitute(parsed, std_bindings);
            }
            if (!parsed.is_valid() || parsed.is_unknown() || parsed.is_error() || parsed.is_foreign() ||
                cf_.type_table.contains_unknown(parsed) || cf_.type_table.contains_error(parsed) ||
                cf_.type_table.contains_foreign(parsed) || cf_.type_table.contains_type_param(parsed)) {
                return {};
            }
            return parsed;
        };

        TypeId callee_fn_type = {};
        if (!target_sig && !iface_sig && !std_sig && call.callee) {
            if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node)) {
                if (is_ident_in_scope_sema(cid->name)) {
                    TypeId ct = infer_expr_type_id_sema(call.callee);
                    const auto& cd = cf_.type_table.get(ct);
                    if (cd.kind == TypeKind::Function) {
                        callee_fn_type = ct;
                    } else if (cd.kind == TypeKind::Optional && cd.elem_type.is_valid() &&
                               cf_.type_table.get(cd.elem_type).kind == TypeKind::Function) {
                        if (auto r = emit_error(diag_at(line, col, "cfire/UNWRAPPED-OPTIONAL",
                            std::format("cannot call optional function '{}' without unwrapping it first", cf_.type_table.to_string(ct)))); !r) return r;
                    } else if (cd.kind == TypeKind::Fallible) {
                        if (auto r = emit_error(diag_at(line, col, "cfire/UNHANDLED-RESULT",
                            std::format("cannot call unhandled fallible value '{}' as a function", cf_.type_table.to_string(ct)))); !r) return r;
                    } else if (is_concrete_checkable_type(ct)) {
                        if (auto r = emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                            std::format("cannot call value of type '{}' as a function", cf_.type_table.to_string(ct)))); !r) return r;
                    }
                }
            } else if (const auto* cmem = std::get_if<MemberExpr>(&call.callee->node)) {
                const auto* oid = cmem->object ? std::get_if<IdentExpr>(&cmem->object->node) : nullptr;
                const bool is_ns_or_ffi = oid && (oid->name == "cpp" || is_cpp_qualifier_sema(oid->name) ||
                    is_vendor_alias_sema(oid->name) ||
                    (catalog_idx.has_namespace(resolve_stdlib_ns_sema(oid->name)) && !is_ident_in_scope_sema(oid->name)));
                if (!is_ns_or_ffi && !primitive_type_prefix(cmem->object).is_valid() &&
                    !lookup_builtin_method(*cmem) && cmem->object) {
                    TypeId obj_t = unwrap_receiver_type(infer_expr_type_id_sema(cmem->object), false);
                    const auto& od = cf_.type_table.get(obj_t);
                    std::string sname = (od.kind == TypeKind::GenericInst) ? od.base_name : od.name;
                    if (auto sit = cf_.struct_defs.find(sname); sit != cf_.struct_defs.end()) {
                        for (const auto& fd : sit->second.fields) {
                            if (fd.name == cmem->field) {
                                TypeId ft = infer_expr_type_id_sema(call.callee);
                                const auto& ftd = cf_.type_table.get(ft);
                                if (ftd.kind == TypeKind::Function) {
                                    callee_fn_type = ft;
                                } else if (ftd.kind == TypeKind::Optional && ftd.elem_type.is_valid() &&
                                           cf_.type_table.get(ftd.elem_type).kind == TypeKind::Function) {
                                    if (auto r = emit_error(diag_at(line, col, "cfire/UNWRAPPED-OPTIONAL",
                                        std::format("cannot call optional function field '{}.{}' without unwrapping", sname, cmem->field))); !r) return r;
                                } else if (is_concrete_checkable_type(ft)) {
                                    if (auto r = emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                                        std::format("field '{}.{}' has type '{}' and is not callable", sname, cmem->field, cf_.type_table.to_string(ft)))); !r) return r;
                                }
                                break;
                            }
                        }
                    }
                }
            } else {
                TypeId ct = infer_expr_type_id_sema(call.callee);
                const auto& cd = cf_.type_table.get(ct);
                if (cd.kind == TypeKind::Function) {
                    callee_fn_type = ct;
                } else if (cd.kind == TypeKind::Optional && cd.elem_type.is_valid() &&
                           cf_.type_table.get(cd.elem_type).kind == TypeKind::Function) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/UNWRAPPED-OPTIONAL",
                        std::format("cannot call optional function '{}' without unwrapping it first", cf_.type_table.to_string(ct)))); !r) return r;
                } else if (cd.kind == TypeKind::Fallible) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/UNHANDLED-RESULT",
                        std::format("cannot call unhandled fallible value '{}' as a function", cf_.type_table.to_string(ct)))); !r) return r;
                } else if (is_concrete_checkable_type(ct)) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                        std::format("cannot call value of type '{}' as a function", cf_.type_table.to_string(ct)))); !r) return r;
                }
            }
        }

        const EnumDecl* enum_decl = nullptr;
        const EnumVariant* enum_variant = nullptr;
        std::string enum_display_prefix;
        std::string enum_variant_name;
        bool is_enum_static_factory = false;
        if (!target_sig && !iface_sig && !std_sig && !callee_fn_type.is_valid() && call.callee) {
            if (const auto* mem = std::get_if<MemberExpr>(&call.callee->node)) {
                const bool is_static_factory_name =
                    (mem->field == "from_i32" || mem->field == "from_i64" || mem->field == "from_string");
                if (mem->object && (mem->is_namespace || is_static_factory_name)) {
                    if (const auto* id = std::get_if<IdentExpr>(&mem->object->node);
                        id && !is_ident_in_scope_sema(id->name)) {
                        if (auto eit = cf_.enums.find(id->name); eit != cf_.enums.end()) {
                            enum_decl = &eit->second;
                            enum_display_prefix = id->name;
                            enum_variant_name = mem->field;
                        }
                    } else if (const auto* sub_mem = std::get_if<MemberExpr>(&mem->object->node)) {
                        if (const auto* sid = sub_mem->object ? std::get_if<IdentExpr>(&sub_mem->object->node) : nullptr;
                            sid && !is_ident_in_scope_sema(sid->name)) {
                            if (const auto* en = resolve_enum_by_prefix_sema(sid->name + "." + sub_mem->field)) {
                                enum_decl = en;
                                enum_display_prefix = sid->name + "." + sub_mem->field;
                                enum_variant_name = mem->field;
                            } else if (auto eit = cf_.enums.find(sub_mem->field); eit != cf_.enums.end()) {
                                enum_decl = &eit->second;
                                enum_display_prefix = sid->name + "." + sub_mem->field;
                                enum_variant_name = mem->field;
                            }
                        }
                    }
                }
            } else if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node);
                       cid && !is_ident_in_scope_sema(cid->name)) {
                if (auto pos = cid->name.find("::"); pos != std::string::npos) {
                    std::string prefix = cid->name.substr(0, pos);
                    std::string tail = cid->name.substr(pos + 2);
                    if (const auto* en = resolve_enum_by_prefix_sema(prefix)) {
                        enum_decl = en;
                        enum_display_prefix = prefix;
                        enum_variant_name = tail;
                    }
                } else if (auto vit = cf_.variant_to_enum.find(cid->name); vit != cf_.variant_to_enum.end()) {
                    if (auto eit = cf_.enums.find(vit->second); eit != cf_.enums.end()) {
                        enum_decl = &eit->second;
                        enum_display_prefix = vit->second;
                        enum_variant_name = cid->name;
                    }
                }
            }
        }
        if (enum_decl) {
            cf_.mark_type_used(enum_decl->package_name, enum_decl->name);
            cf_.mark_package_import_used(path_, pkg_name_, enum_decl->package_name);
            check_cross_package_decl(enum_decl->package_name, enum_decl->is_pub, "enum", enum_decl->name,
                enum_decl->source_path, enum_decl->line, line, col);
            if (enum_variant_name == "from_i32" || enum_variant_name == "from_i64" || enum_variant_name == "from_string") {
                is_enum_static_factory = true;
            } else {
                for (const auto& v : enum_decl->variants) {
                    if (v.name == enum_variant_name) {
                        enum_variant = &v;
                        break;
                    }
                }
                if (!enum_variant) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/UNKNOWN-ENUM-VARIANT",
                        std::format("unknown variant '{}' for enum '{}'", enum_variant_name, enum_display_prefix))); !r) return r;
                }
            }
        }

        if (!target_sig && !iface_sig && !std_sig && !callee_fn_type.is_valid() && !enum_decl &&
            errors_.size() == errors_before_callee && call.callee) {
            if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node);
                cid && !is_ident_in_scope_sema(cid->name)) {
                auto is_callable_builtin = [](std::string_view n) -> bool {
                    return n == "println" || n == "print" || n == "eprintln" || n == "eprint" ||
                           n == "format" || n == "embed_bytes" || n == "embed_str" || n == "readln" || n == "input" || n == "black_box" ||
                           n == "panic" || n == "assert" || n == "assert_eq" || n == "assert_ne" ||
                           n == "assert_true" || n == "assert_false" || n == "assert_ok" || n == "assert_err" ||
                           n == "error" || n == "Err" || n == "make" || n == "len" || n == "cap" ||
                           n == "append" || n == "copy" || n == "delete" || n == "close" || n == "exit" ||
                           n == "some" || n == "ok" || n == "err" || n == "own" || n == "shared" || n == "async";
                };
                auto is_builtin_conv = [](std::string_view n) -> bool {
                    return n == "[]byte" || n == "[]u8" || n == "str" ||
                           n == "i8" || n == "i16" || n == "i32" || n == "i64" ||
                           n == "u8" || n == "byte" || n == "u16" || n == "u32" || n == "u64" ||
                           n == "usize" || n == "isize" || n == "f32" || n == "f64" ||
                           n == "bool" || n == "char" || n == "c_int" || n == "c_char" ||
                           n == "c_long" || n == "c_ulong" || n == "c_float" || n == "c_double";
                };
                const bool is_foreign =
                    cf_.cpp_fn_params.contains(cid->name) || cf_.cpp_fn_returns.contains(cid->name) ||
                    is_cpp_qualifier_sema(cid->name) || is_vendor_alias_sema(cid->name) ||
                    foreign_vars_.contains(cid->name);
                const bool is_compound = cid->name.contains('.') || cid->name.contains("::");
                if (!is_callable_builtin(cid->name) && !is_builtin_conv(cid->name) && !is_foreign && !is_compound) {
                    if (is_namespace_ident_sema(cid->name)) {
                        return emit_error(diag_at(line, col, "cfire/INVALID-EXPR",
                            std::format("module namespace '{}' cannot be called; access a member with '{}.<fn>(...)'", cid->name, cid->name)));
                    }
                    bool is_struct = cf_.struct_tags.contains(cid->name);
                    if (!is_struct) {
                        for (const auto& st : cf_.ast.structs) {
                            if (st.name == cid->name) { is_struct = true; break; }
                        }
                    }
                    if (is_struct) {
                        return emit_error(diag_at(line, col, "cfire/INVALID-EXPR",
                            std::format("cannot call struct type '{}' as a function; use a struct literal '{}{{ ... }}' or 'make({}, ...)'", cid->name, cid->name, cid->name)));
                    }
                    if (cf_.enums.contains(cid->name) || cf_.type_aliases.contains(cid->name) || cf_.interfaces.contains(cid->name)) {
                        return emit_error(diag_at(line, col, "cfire/INVALID-EXPR",
                            std::format("type '{}' cannot be called as a function", cid->name)));
                    }
                    return emit_error(diag_at(line, col, "cfire/INVALID-EXPR",
                        std::format("'{}' cannot be called as a function", cid->name)));
                }
            } else if (std::holds_alternative<LiteralExpr>(call.callee->node)) {
                return emit_error(diag_at(line, col, "cfire/TYPE-MISMATCH",
                    "cannot call literal as a function"));
            }
        }

        std::vector<const ParamDecl*> matched_target_params(call.args.size(), nullptr);
        if (target_sig) {
            const bool has_variadic = !target_sig->params.empty() && target_sig->params.back().is_variadic;
            const std::size_t fixed_count = has_variadic ? (target_sig->params.size() - 1) : target_sig->params.size();
            std::vector<bool> filled(target_sig->params.size(), false);
            bool seen_named = false;
            std::size_t next_pos = 0;
            for (std::size_t i = 0; i < call.args.size(); ++i) {
                const auto& a = call.args[i];
                if (!a.label.empty()) {
                    seen_named = true;
                    std::size_t found = target_sig->params.size();
                    for (std::size_t k = 0; k < target_sig->params.size(); ++k) {
                        if (target_sig->params[k].name == a.label) { found = k; break; }
                    }
                    if (found >= target_sig->params.size()) {
                        std::string names;
                        for (const auto& pd : target_sig->params) names += (names.empty() ? "" : ", ") + pd.name;
                        if (auto r = emit_error(diag_at(a.line, a.col, "cfire/UNKNOWN-ARG-LABEL",
                            std::format("'{}' has no parameter named '{}'; parameters: {}", target_sig->name, a.label, names))); !r) return r;
                    } else if (target_sig->params[found].is_variadic) {
                        if (auto r = emit_error(diag_at(a.line, a.col, "cfire/UNKNOWN-ARG-LABEL",
                            std::format("variadic parameter '{}' of '{}' cannot be passed by name", a.label, target_sig->name))); !r) return r;
                    } else if (filled[found]) {
                        if (auto r = emit_error(diag_at(a.line, a.col, "cfire/ARITY-MISMATCH",
                            std::format("duplicate argument for parameter '{}' in call to '{}'", a.label, target_sig->name))); !r) return r;
                    } else {
                        filled[found] = true;
                        matched_target_params[i] = &target_sig->params[found];
                    }
                } else {
                    while (next_pos < fixed_count && filled[next_pos]) ++next_pos;
                    if (seen_named && !(has_variadic && next_pos >= fixed_count)) {
                        if (auto r = emit_error(diag_at(a.line, a.col, "cfire/ARITY-MISMATCH",
                            std::format("positional argument cannot follow named argument in call to '{}'", target_sig->name))); !r) return r;
                    } else if (next_pos < fixed_count) {
                        filled[next_pos] = true;
                        matched_target_params[i] = &target_sig->params[next_pos++];
                    } else if (has_variadic) {
                        filled[fixed_count] = true;
                        matched_target_params[i] = &target_sig->params.back();
                    } else {
                        if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                            std::format("call to '{}' expects at most {} argument(s), got {}", target_sig->name, fixed_count, call.args.size() + (call.block_arg ? 1 : 0)))); !r) return r;
                        break;
                    }
                }
            }
            if (call.block_arg) {
                while (next_pos < fixed_count && filled[next_pos]) ++next_pos;
                if (next_pos < fixed_count) {
                    filled[next_pos++] = true;
                } else if (!has_variadic) {
                    if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                        std::format("call to '{}' expects at most {} argument(s), got {}", target_sig->name, fixed_count, call.args.size() + 1))); !r) return r;
                }
            }
            for (std::size_t k = 0; k < fixed_count; ++k) {
                if (!filled[k] && !target_sig->params[k].default_val) {
                    const std::size_t min_req = static_cast<std::size_t>(std::count_if(
                        target_sig->params.begin(), target_sig->params.begin() + static_cast<std::ptrdiff_t>(fixed_count),
                        [](const ParamDecl& pd) { return !pd.default_val; }));
                    std::string exp_s = (min_req == fixed_count && !has_variadic)
                        ? std::format("{}", fixed_count)
                        : (has_variadic ? std::format("at least {}", min_req) : std::format("{}..{}", min_req, fixed_count));
                    if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                        std::format("call to '{}' expects {} argument(s), got {} (missing '{}')",
                            target_sig->name, exp_s, call.args.size() + (call.block_arg ? 1 : 0), target_sig->params[k].name))); !r) return r;
                    break;
                }
            }
        } else if (iface_sig) {
            std::size_t actual_args = call.args.size() + (call.block_arg ? 1 : 0);
            if (actual_args != iface_sig->param_types.size()) {
                if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", std::format("call to interface method '{}' expects {} argument(s), got {}", iface_sig->name, iface_sig->param_types.size(), actual_args))); !r) return r;
            }
        } else if (std_sig && !retired_call_reported) {
            std::size_t actual_args = call.args.size() + (call.block_arg ? 1 : 0);
            if (actual_args < std_sig->min_args || actual_args > std_sig->max_args) {
                std::string exp_str = (std_sig->min_args == std_sig->max_args)
                    ? std::format("{}", std_sig->min_args)
                    : (std_sig->max_args >= 512
                        ? std::format("at least {}", std_sig->min_args)
                        : std::format("{}..{}", std_sig->min_args, std_sig->max_args));
                if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", std::format("call to '{}.{}' expects {} argument(s), got {}", std_sig->ns_alias, std_sig->name, exp_str, actual_args))); !r) return r;
            }
            for (const auto& a : call.args) {
                if (a.label.empty()) continue;
                if (std::none_of(std_sig->params.begin(), std_sig->params.end(), [&](const StdParamInfo& p) { return p.name == a.label; })) {
                    std::string names;
                    for (const auto& p : std_sig->params) names += (names.empty() ? "" : ", ") + p.name;
                    if (auto r = emit_error(diag_at(a.line, a.col, "cfire/UNKNOWN-ARG-LABEL", std::format("'{}.{}' has no parameter named '{}'; parameters: {}", std_sig->ns_alias, std_sig->name, a.label, names))); !r) return r;
                }
            }
            if (std_sig->ns_alias == "json" &&
                (std_sig->name == "stringify" || std_sig->name == "parse" || std_sig->name == "parse_strict" || std_sig->name == "schema")) {
                TypeId check_tid = TypeId::Unknown();
                int diag_line = line;
                int diag_col = col;
                bool allow_top_borrow = false;
                if (std_sig->name == "stringify" && !call.args.empty() && call.args[0].value) {
                    check_tid = infer_expr_type_id_sema(call.args[0].value);
                    if (call.args[0].line > 0) diag_line = call.args[0].line;
                    if (call.args[0].col > 0) diag_col = call.args[0].col;
                    allow_top_borrow = true;
                } else if ((std_sig->name == "parse" || std_sig->name == "parse_strict" || std_sig->name == "schema") && !call.type_args.empty()) {
                    check_tid = resolve_typeref(call.type_args[0]);
                }
                if (check_tid.is_valid()) {
                    std::unordered_set<std::string> visiting;
                    json_support::JsonSupportError jerr;
                    if (!json_support::check_json_type_id(cf_, check_tid, "", allow_top_borrow, visiting, &jerr)) {
                        std::string tdesc = cf_.type_table.to_string(check_tid);
                        std::string msg = jerr.field_path.empty()
                            ? std::format("cannot use type '{}' with 'json.{}': {}", tdesc, std_sig->name, jerr.reason)
                            : std::format("cannot use type '{}' with 'json.{}': field '{}' has unsupported type ({}){}",
                                tdesc, std_sig->name, jerr.field_path, jerr.reason,
                                jerr.suggest_json_ignore ? "; add `json:\"-\"` tag to skip it" : "");
                        if (auto r = emit_error(diag_at(diag_line, diag_col, "cfire/JSON-UNSUPPORTED-TYPE", std::move(msg))); !r) return r;
                    }
                }
            }
        } else if (enum_variant) {
            std::size_t actual_args = call.args.size() + (call.block_arg ? 1 : 0);
            if (actual_args != enum_variant->payload_types.size()) {
                if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                    std::format("enum variant '{}::{}' expects {} argument(s), got {}",
                        enum_display_prefix, enum_variant->name, enum_variant->payload_types.size(), actual_args))); !r) return r;
            }
            for (const auto& a : call.args) {
                if (!a.label.empty()) {
                    if (auto r = emit_error(diag_at(a.line, a.col, "cfire/UNKNOWN-ARG-LABEL",
                        std::format("enum variant '{}::{}' takes positional arguments, not labeled argument '{}:'",
                            enum_display_prefix, enum_variant->name, a.label))); !r) return r;
                }
            }
        } else if (is_enum_static_factory) {
            std::size_t actual_args = call.args.size() + (call.block_arg ? 1 : 0);
            if (actual_args != 1) {
                if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH",
                    std::format("'{}.{}' expects 1 argument(s), got {}",
                        enum_display_prefix, enum_variant_name, actual_args))); !r) return r;
            }
        } else if (callee_fn_type.is_valid()) {
            const auto& fdesc = cf_.type_table.get(callee_fn_type);
            std::size_t actual_args = call.args.size() + (call.block_arg ? 1 : 0);
            std::size_t min_p = (fdesc.fn_min_params <= fdesc.param_types.size()) ? fdesc.fn_min_params : fdesc.param_types.size();
            if (actual_args < min_p || actual_args > fdesc.param_types.size()) {
                std::string exp_str = (min_p == fdesc.param_types.size())
                    ? std::format("{}", fdesc.param_types.size())
                    : std::format("{}..{}", min_p, fdesc.param_types.size());
                if (auto r = emit_error(diag_at(line, col, "cfire/ARITY-MISMATCH", std::format("call to function value of type '{}' expects {} argument(s), got {}", cf_.type_table.to_string(callee_fn_type), exp_str, actual_args))); !r) return r;
            }
        }

        if (self_expr && !unwrapped_exprs_.contains(self_expr)) {
            std::string fallible_callee;
            std::string fallible_ret;
            if (expr_returns_fallible_sema(self_expr, &fallible_callee, &fallible_ret)) {
                auto [start_ln, start_col] = expr_start_loc(self_expr);
                if (auto r = emit_error(diag_at(start_ln, start_col, "cfire/UNHANDLED-RESULT", std::format("fallible call to '{}' returns '{}' and must be handled with 'try' or 'or'", fallible_callee, fallible_ret))); !r) return r;
            }
        }

        struct SeenArgPath {
            PathInfo info;
            bool is_mut_or_out;
        };
        std::vector<SeenArgPath> seen_paths;

        if (const auto* mem = std::get_if<MemberExpr>(&call.callee->node)) {
            if (auto p = extract_path_info(mem->object)) {
                bool is_mut = (target_sig && target_sig->receiver && target_sig->receiver->intent == "mut") ||
                              (iface_sig && iface_sig->is_mut_receiver);
                seen_paths.push_back({*p, is_mut});
            }
        }

        std::vector<const StdParamInfo*> matched_std_params(call.args.size(), nullptr);
        const std::size_t std_total_args = call.args.size() + (call.block_arg ? 1 : 0);
        const bool ai_leading_model_overload = std_sig && std_sig->ns_alias == "ai" &&
            (std_sig->name == "Client.ask" || std_sig->name == "Client.ask_with_file" ||
             std_sig->name == "Client.chat" || std_sig->name == "Client.chat_with_tools" ||
             std_sig->name == "Client.generate_struct" ||
             std_sig->name == "Client.generate_struct_from_file" ||
             std_sig->name == "Client.embed" || std_sig->name == "Client.embed_image" ||
             std_sig->name == "Client.stream") &&
            std_total_args > std_sig->params.size();
        if (std_sig) {
            std::size_t next_pos = 0;
            for (std::size_t i = 0; i < call.args.size(); ++i) {
                const auto& arg = call.args[i];
                if (!arg.label.empty()) {
                    for (const auto& sp : std_sig->params) {
                        if (sp.name == arg.label) { matched_std_params[i] = &sp; break; }
                    }
                } else {
                    if (ai_leading_model_overload && i == 0) {
                        continue;
                    }
                    const bool arg_is_fn = arg.value && (std::holds_alternative<ClosureExpr>(arg.value->node) ||
                        cf_.type_table.get(infer_expr_type_id_sema(arg.value)).kind == TypeKind::Function);
                    if (arg_is_fn && next_pos < std_sig->params.size() &&
                        std_sig->params[next_pos].has_default && !std_sig->params[next_pos].type_str.starts_with("fn(")) {
                        std::size_t k = next_pos + 1;
                        while (k < std_sig->params.size() && std_sig->params[k].has_default &&
                               !std_sig->params[k].type_str.starts_with("fn(")) {
                            ++k;
                        }
                        if (k < std_sig->params.size() && std_sig->params[k].type_str.starts_with("fn(")) {
                            next_pos = k;
                        }
                    }
                    if (next_pos < std_sig->params.size()) {
                        matched_std_params[i] = &std_sig->params[next_pos++];
                    } else if (!std_sig->params.empty() && std_sig->params.back().is_variadic) {
                        matched_std_params[i] = &std_sig->params.back();
                    }
                }
            }
        }

        bool is_spawn_call = false;
        if (call.callee) {
            if (const auto* mem = std::get_if<MemberExpr>(&call.callee->node)) {
                if (mem->field == "spawn") is_spawn_call = true;
            }
        }
        if (is_spawn_call) {
            const auto* sm = std::get_if<MemberExpr>(&call.callee->node);
            const auto* sid = sm && sm->object ? std::get_if<IdentExpr>(&sm->object->node) : nullptr;
            auto vit = sid ? value_scope_spawns_.find(sid->name) : value_scope_spawns_.end();
            for (const auto& a : call.args) {
                if (a.value) {
                    if (auto* cl = std::get_if<ClosureExpr>(&a.value->node)) {
                        cl->is_escaping = true;
                        spawn_closures_.insert(cl);
                        if (vit != value_scope_spawns_.end()) {
                            if (in_closure_depth_ != 0) {
                                return emit_error(diag_at(line, 0, "cfire/SCOPE-RESULT", std::format(
                                    "tasks of a value-producing 'async.scope' are spawned from its body, not from inside another closure ('{}.spawn')", sid->name)));
                            }
                            vit->second.push_back(cl);
                        }
                    }
                }
            }
        }

        std::unordered_map<std::string, TypeId> target_tp_map;
        std::unordered_map<std::string, TypeId> target_sub_map;
        if (target_sig) {
            const auto eff_tps = effective_call_type_params(*target_sig);
            const auto eff_targs = effective_call_type_args(call);
            for (std::size_t ti = 0; ti < eff_tps.size(); ++ti) {
                const auto& tp = eff_tps[ti];
                target_tp_map[tp.name] = cf_.type_table.make_type_param(tp.name, tp.constraints);
                if (ti < eff_targs.size()) {
                    TypeId ta = resolve_typeref(eff_targs[ti]);
                    if (ta.is_valid() && !ta.is_unknown()) target_sub_map[tp.name] = ta;
                }
            }
            if (target_sig->receiver) {
                for (const auto& rta : target_sig->receiver->type.type_args) {
                    if (!rta.name.empty() && !target_tp_map.contains(rta.name)) {
                        target_tp_map[rta.name] = cf_.type_table.make_type_param(rta.name, {});
                    }
                }
                if (const auto* mem = call.callee ? std::get_if<MemberExpr>(&call.callee->node) : nullptr; mem && mem->object) {
                    TypeId un_rt = unwrap_receiver_type(infer_expr_type_id_sema(mem->object), true);
                    const auto& rd = cf_.type_table.get(un_rt);
                    if (rd.kind == TypeKind::GenericInst) {
                        for (std::size_t ri = 0; ri < target_sig->receiver->type.type_args.size() && ri < rd.type_args.size(); ++ri) {
                            if (!target_sig->receiver->type.type_args[ri].name.empty()) {
                                target_tp_map.try_emplace(target_sig->receiver->type.type_args[ri].name,
                                    cf_.type_table.make_type_param(target_sig->receiver->type.type_args[ri].name, {}));
                                target_sub_map[target_sig->receiver->type.type_args[ri].name] = rd.type_args[ri];
                            }
                        }
                        if (auto sit = cf_.struct_defs.find(rd.base_name); sit != cf_.struct_defs.end()) {
                            for (std::size_t si = 0; si < sit->second.type_params.size() && si < rd.type_args.size(); ++si) {
                                target_tp_map.try_emplace(sit->second.type_params[si].name,
                                    cf_.type_table.make_type_param(sit->second.type_params[si].name, sit->second.type_params[si].constraints));
                                target_sub_map[sit->second.type_params[si].name] = rd.type_args[si];
                            }
                        }
                    }
                }
            }
        }

        std::unordered_map<std::string, TypeId> enum_tp_map;
        std::unordered_map<std::string, TypeId> enum_sub_map;
        if (enum_decl && !enum_decl->type_params.empty()) {
            for (std::size_t ti = 0; ti < enum_decl->type_params.size(); ++ti) {
                const auto& tp = enum_decl->type_params[ti];
                enum_tp_map[tp.name] = cf_.type_table.make_type_param(tp.name, tp.constraints);
                if (ti < call.type_args.size()) {
                    TypeId ta = resolve_typeref(call.type_args[ti]);
                    if (ta.is_valid() && !ta.is_unknown()) enum_sub_map[tp.name] = ta;
                }
            }
        }

        const StdParamInfo* block_std_param = nullptr;
        if (std_sig && call.block_arg && !std_sig->params.empty()) {
            std::size_t next_pos = call.args.size();
            if (next_pos < std_sig->params.size() && !std_sig->params[next_pos].type_str.starts_with("fn(")) {
                for (std::size_t k = next_pos; k < std_sig->params.size(); ++k) {
                    if (std_sig->params[k].type_str.starts_with("fn(")) { next_pos = k; break; }
                }
            }
            if (next_pos < std_sig->params.size()) {
                block_std_param = &std_sig->params[next_pos];
            } else if (std_sig->params.back().type_str.starts_with("fn(")) {
                block_std_param = &std_sig->params.back();
            }
        }

        auto expected_arg_type_for = [&](std::size_t idx, const CallArg& arg, bool is_block_arg = false) -> TypeId {
            if (target_sig) {
                const ParamDecl* param = (idx < matched_target_params.size()) ? matched_target_params[idx] : nullptr;
                if (!param && !arg.label.empty()) {
                    for (const auto& pd : target_sig->params) {
                        if (pd.name == arg.label) { param = &pd; break; }
                    }
                } else if (!param && idx < target_sig->params.size()) {
                    param = &target_sig->params[idx];
                }
                if (param) {
                    if (param->is_variadic && (param->type.name == "Formattable" || param->type.name == "any")) {
                        return {};
                    }
                    TypeId want = !target_tp_map.empty()
                        ? cf_.type_table.substitute(cf_.type_table.from_typeref(canonical_typeref_in_pkg_sema(param->type, target_sig->package_name), &target_tp_map), target_sub_map)
                        : resolve_typeref_in_pkg(param->type, target_sig->package_name);
                    if (is_block_arg && cf_.type_table.get(want).kind == TypeKind::Function) return want;
                    return cf_.type_table.contains_type_param(want) ? TypeId{} : want;
                }
            } else if (iface_sig && idx < iface_sig->param_types.size()) {
                return resolve_typeref(iface_sig->param_types[idx]);
            } else if (std_sig) {
                if (is_block_arg && block_std_param) {
                    return resolve_std_param_type(*std_sig, block_std_param->type_str);
                }
                if (ai_leading_model_overload && idx == 0) {
                    return TypeId::Str();
                }
                if (idx < matched_std_params.size() && matched_std_params[idx]) {
                    return resolve_std_param_type(*std_sig, matched_std_params[idx]->type_str);
                }
            } else if (callee_fn_type.is_valid()) {
                const auto& fdesc = cf_.type_table.get(callee_fn_type);
                if (idx < fdesc.param_types.size()) return fdesc.param_types[idx];
            } else if (enum_variant && !is_block_arg && idx < enum_variant->payload_types.size()) {
                const TypeRef& pt = enum_variant->payload_types[idx];
                TypeId want = !enum_tp_map.empty()
                    ? cf_.type_table.substitute(cf_.type_table.from_typeref(canonical_typeref_in_pkg_sema(pt, enum_decl->package_name), &enum_tp_map), enum_sub_map)
                    : resolve_typeref_in_pkg(pt, enum_decl->package_name);
                return cf_.type_table.contains_type_param(want) ? TypeId{} : want;
            } else if (is_enum_static_factory && !is_block_arg && idx == 0) {
                if (enum_variant_name == "from_i32") return TypeId::Int32();
                if (enum_variant_name == "from_i64") return TypeId::Int64();
                if (enum_variant_name == "from_string") return TypeId::Str();
            } else if (call.callee) {
                if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node);
                    cid && cid->name == "make" && call.type_args.size() == 1 && !is_ident_in_scope_sema("make") &&
                    is_collections_type_name(call.type_args[0].name) && !call.type_args[0].type_args.empty()) {
                    TypeId elem = resolve_typeref(call.type_args[0].type_args[0]);
                    if (elem.is_valid() && !elem.is_unknown()) {
                        if (arg.label == "less" || arg.label == "eq") {
                            return cf_.type_table.make_function({elem, elem}, TypeId::Bool());
                        }
                        if (arg.label == "by" || arg.label == "unique_by" || arg.label == "hash") {
                            return {};
                        }
                    }
                }
                if (const auto* mem = std::get_if<MemberExpr>(&call.callee->node)) {
                    if (const BuiltinMethod* bm = lookup_builtin_method(*mem)) {
                        if ((bm->params == "fn" || bm->params == "fn_pred") && idx == 0) {
                            return resolve_builtin_type(bm->params, builtin_self_type(mem->object));
                        }
                        if ((bm->params == "fn_key" || bm->params == "fn_map") && idx == 0) {
                            return {};
                        }
                        if (bm->params == "Acc, fn_fold" && idx == 1 && !call.args.empty() && call.args[0].value) {
                            TypeId acc_t = infer_expr_type_id_sema(call.args[0].value);
                            TypeId elem = resolve_builtin_type("T", builtin_self_type(mem->object));
                            if (acc_t.is_valid() && !acc_t.is_unknown() && elem.is_valid() && !elem.is_unknown()) {
                                return cf_.type_table.make_function({acc_t, elem}, acc_t);
                            }
                        }
                    }
                }
            }
            return {};
        };

        std::vector<TypeId> expected_arg_types(call.args.size());
        for (std::size_t i = 0; i < call.args.size(); ++i) {
            const auto& arg = call.args[i];
            expected_arg_types[i] = expected_arg_type_for(i, arg);
            if (arg.value && (cf_.type_table.is_fallible(expected_arg_types[i]) ||
                              (target_sig && i < target_sig->params.size() && target_sig->params[i].type.is_fallible))) {
                unwrapped_exprs_.insert(arg.value);
            }
            if (const auto* cid = call.callee ? std::get_if<IdentExpr>(&call.callee->node) : nullptr;
                cid && cid->name == "make" && call.type_args.size() == 1 && !is_ident_in_scope_sema("make") &&
                is_collections_type_name(call.type_args[0].name) && !call.type_args[0].type_args.empty() && !arg.label.empty()) {
                if (auto* cl = arg.value ? std::get_if<ClosureExpr>(&arg.value->node) : nullptr) {
                    cl->is_escaping = true;
                }
                if (!expected_arg_types[i].is_valid() || expected_arg_types[i].is_unknown()) {
                    TypeId elem = resolve_typeref(call.type_args[0].type_args[0]);
                    if (is_concrete_checkable_type(elem)) {
                        if (arg.label == "less" || arg.label == "eq") {
                            expected_arg_types[i] = cf_.type_table.make_function({elem, elem}, TypeId::Bool());
                        } else if (arg.label == "by" || arg.label == "unique_by" || arg.label == "hash") {
                            expected_arg_types[i] = cf_.type_table.make_function({elem}, TypeId::Unknown());
                        }
                    }
                }
            }
            const StdlibStruct* saved_stdlib_st_ctx = active_stdlib_struct_ctx_;
            if (build_cfg_st && arg.value) {
                if (const auto* st = std::get_if<StructLitExpr>(&arg.value->node); st && st->type_name.empty()) {
                    active_stdlib_struct_ctx_ = build_cfg_st;
                }
            }
            auto arg_chk = check_expr(arg.value, expected_arg_types[i]);
            active_stdlib_struct_ctx_ = saved_stdlib_st_ctx;
            if (!arg_chk) return arg_chk;
            if (target_sig && !target_tp_map.empty() && arg.value) {
                const ParamDecl* param = (i < matched_target_params.size()) ? matched_target_params[i] : nullptr;
                if (param && !(param->is_variadic && (param->type.name == "Formattable" || param->type.name == "any"))) {
                    TypeId pat = cf_.type_table.from_typeref(canonical_typeref_in_pkg_sema(param->type, target_sig->package_name), &target_tp_map);
                    TypeId got = infer_expr_type_id_sema(arg.value);
                    (void)cf_.type_table.unify(pat, got, target_sub_map);
                }
            }
            if (enum_variant && !enum_tp_map.empty() && arg.value && i < enum_variant->payload_types.size()) {
                TypeId pat = cf_.type_table.from_typeref(canonical_typeref_in_pkg_sema(enum_variant->payload_types[i], enum_decl->package_name), &enum_tp_map);
                TypeId got = infer_expr_type_id_sema(arg.value);
                (void)cf_.type_table.unify(pat, got, enum_sub_map);
            }
            if (build_cfg_st && arg.value) {
                if (const auto* st = std::get_if<StructLitExpr>(&arg.value->node); st && st->type_name.empty()) {
                    if (auto r = check_stdlib_struct_fields(*build_cfg_st, *st, arg.value->line, arg.value->col); !r) return r;
                    if (arg.value->resolved_type_id == 0) {
                        TypeId bt = type_id_of(std::format("{}.{}", build_cfg_st->ns, build_cfg_st->name));
                        if (bt.is_valid() && !bt.is_unknown()) {
                            arg.value->resolved_type_id = bt.index;
                        } else {
                            arg.value->resolved_type_id = TypeId::Foreign().index;
                        }
                    }
                }
            }
            bool expected_is_move = false;
            if (target_sig && i < matched_target_params.size() && matched_target_params[i]) {
                const auto& mparam = *matched_target_params[i];
                const auto& expected = mparam.intent;
                expected_is_move = (expected == "move");
                if ((expected == "mut" || expected == "move") && arg.intent != expected) {
                    std::string_view rule = (expected == "move" ? "cfire/MOVE-CALLSITE" : "cfire/MUT-CALLSITE");
                    if (auto r = emit_error(diag_at(arg.line, arg.col, rule, std::format("parameter '{}' of {} requires explicit '{}' annotation at call-site", mparam.name, target_sig->name, expected), {{"keyword", expected}})); !r) return r;
                } else if (expected == "in" && arg.intent == "mut") {
                    if (auto r = emit_error(diag_at(arg.line, arg.col, "cfire/REDUNDANT-CALLSITE-INTENT", std::format("parameter '{}' of '{}' has 'in' intent; remove redundant '{}' annotation at call-site", mparam.name, target_sig->name, arg.intent), {{"keyword", arg.intent}})); !r) return r;
                }
                const auto& pt = mparam.type;
                if ((pt.is_slice || pt.is_array) && pt.name == "byte") {
                    if (const auto* arr_lit = std::get_if<ArrayLitExpr>(&arg.value->node)) {
                        for (const auto& el : arr_lit->elements) {
                            if (is_non_byte_int_or_u8_expr(el)) {
                                if (auto r = emit_error(diag_at(el->line, el->col, "cfire/TYPE-MISMATCH", std::format("a '[]byte' literal element must be 0..=255 or a 'byte'; convert wider integers with 'byte(...)'"))); !r) return r;
                            }
                        }
                    }
                }
            } else if (iface_sig && i < iface_sig->param_types.size()) {
                const std::string expected = (i < iface_sig->param_intents.size() && !iface_sig->param_intents[i].empty())
                    ? iface_sig->param_intents[i] : std::string("in");
                const std::string pname = (i < iface_sig->param_names.size() && !iface_sig->param_names[i].empty())
                    ? iface_sig->param_names[i] : std::format("#{}", i + 1);
                expected_is_move = (expected == "move");
                if ((expected == "mut" || expected == "move") && arg.intent != expected) {
                    std::string_view rule = (expected == "move" ? "cfire/MOVE-CALLSITE" : "cfire/MUT-CALLSITE");
                    if (auto r = emit_error(diag_at(arg.line, arg.col, rule, std::format("parameter '{}' of {} requires explicit '{}' annotation at call-site", pname, iface_sig->name, expected), {{"keyword", expected}})); !r) return r;
                } else if (expected == "in" && arg.intent == "mut") {
                    if (auto r = emit_error(diag_at(arg.line, arg.col, "cfire/REDUNDANT-CALLSITE-INTENT", std::format("parameter '{}' of '{}' has 'in' intent; remove redundant '{}' annotation at call-site", pname, iface_sig->name, arg.intent), {{"keyword", arg.intent}})); !r) return r;
                }
            } else if (std_sig && i < matched_std_params.size() && matched_std_params[i]) {
                const auto& expected = matched_std_params[i]->intent;
                expected_is_move = (expected == "move");
                if ((expected == "mut" || expected == "move") && arg.intent != expected) {
                    std::string_view rule = (expected == "move" ? "cfire/MOVE-CALLSITE" : "cfire/MUT-CALLSITE");
                    if (auto r = emit_error(diag_at(arg.line, arg.col, rule, std::format("parameter '{}' of {}.{} requires explicit '{}' annotation at call-site", matched_std_params[i]->name, std_sig->ns_alias, std_sig->name, expected), {{"keyword", expected}})); !r) return r;
                } else if (expected == "in" && arg.intent == "mut") {
                    if (auto r = emit_error(diag_at(arg.line, arg.col, "cfire/REDUNDANT-CALLSITE-INTENT", std::format("parameter '{}' of '{}.{}' has 'in' intent; remove redundant '{}' annotation at call-site", matched_std_params[i]->name, std_sig->ns_alias, std_sig->name, arg.intent))); !r) return r;
                }
            } else if (arg.intent == "mut" && call.callee) {
                if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node)) {
                    if (!is_ident_in_scope_sema(cid->name) &&
                        (cid->name == "print" || cid->name == "println" || cid->name == "assert" ||
                         cid->name == "len" || cid->name == "cap" || cid->name == "str" ||
                         cid->name == "i8" || cid->name == "i16" ||
                         cid->name == "i32" || cid->name == "i64" || cid->name == "isize" ||
                         cid->name == "u8" || cid->name == "u16" || cid->name == "u32" ||
                         cid->name == "u64" || cid->name == "usize" || cid->name == "byte" || cid->name == "char" ||
                         cid->name == "f32" || cid->name == "f64" || cid->name == "bool" ||
                         cid->name == "make" || cid->name == "panic" || cid->name == "exit")) {
                        if (auto r = emit_error(diag_at(arg.line, arg.col, "cfire/REDUNDANT-CALLSITE-INTENT", std::format("builtin '{}' takes read-only 'in' arguments; remove redundant '{}' annotation at call-site", cid->name, arg.intent), {{"keyword", arg.intent}})); !r) return r;
                    }
                }
            }
            if (arg.intent == "move") {
                if (auto r = validate_move_operand(arg.value, expected_is_move, arg.line, arg.col); !r) return r;
            } else {
                if (const auto* mem_c = call.callee ? std::get_if<MemberExpr>(&call.callee->node) : nullptr;
                    mem_c && i == 0 && (mem_c->field == "push" || mem_c->field == "push_back" || mem_c->field == "push_front" || mem_c->field == "insert")) {
                    if (auto r = check_move_only_copy(arg.value, std::format("collection '{}'", mem_c->field), arg.line, arg.col); !r) return r;
                } else if (const auto* id_c = call.callee ? std::get_if<IdentExpr>(&call.callee->node) : nullptr;
                           id_c && id_c->name == "append" && i == 1) {
                    if (auto r = check_move_only_copy(arg.value, "'append'", arg.line, arg.col); !r) return r;
                }
            }
            const bool is_mut_or_out = (arg.intent == "mut");
            if (is_mut_or_out) {
                if (auto r = check_mutable_place(arg.value, "cfire/IMMUTABLE-MUT-ARG", std::format("pass as '{}' argument", arg.intent), arg.line, arg.col); !r) return r;
            }
            if (auto pi = extract_path_info(arg.value)) {
                for (const auto& prev : seen_paths) {
                    if (prev.info.root == pi->root && (prev.is_mut_or_out || is_mut_or_out)) {
                        if (paths_conflict(prev.info.path, pi->path)) {
                            std::string entity = (pi->path == pi->root && prev.info.path == prev.info.root)
                                ? std::format("variable '{}'", pi->root)
                                : std::format("projection '{}'", pi->path);
                            if (auto r = emit_error(diag_at(arg.line, arg.col, "cfire/MUT-ALIAS", std::format("cannot alias {} with a mut/out parameter in the same call", entity))); !r) return r;
                        }
                    }
                }
                seen_paths.push_back({*pi, is_mut_or_out});

                if (is_mut_or_out) {
                    if (pi->path == pi->root) {
                        if (auto r = check_not_iterated_collection(pi->root, arg.line, arg.col); !r) return r;
                    }
                }
                if (arg.intent == "move") {
                    if (auto r = check_not_iterated_collection(pi->root, arg.line, arg.col); !r) return r;
                    moved_at_line_[pi->root] = arg.line;
                    invalidate_loans_for_owner(
                        pi->root,
                        std::format("underlying owner '{}' was moved at line {}", pi->root, arg.line),
                        arg.line);
                }
            }
        }
        if (call.block_arg) {
            if (const auto* sm = call.callee ? std::get_if<MemberExpr>(&call.callee->node) : nullptr; is_spawn_call && sm && sm->object) {
                if (const auto* sid = std::get_if<IdentExpr>(&sm->object->node)) {
                    if (auto vit = value_scope_spawns_.find(sid->name); vit != value_scope_spawns_.end()) {
                        if (in_closure_depth_ != 0) {
                            return emit_error(diag_at(line, 0, "cfire/SCOPE-RESULT", std::format(
                                "tasks of a value-producing 'async.scope' are spawned from its body, not from inside another closure ('{}.spawn')", sid->name)));
                        }
                        vit->second.push_back(&*call.block_arg);
                    }
                }
            }
            TypeId expected_cb = expected_arg_type_for(call.args.size(), CallArg{}, true);
            if (auto r = check_closure_common(*call.block_arg, expected_cb, is_spawn_call, line, col); !r) return r;
        }
        if (target_sig) {
            if (auto r = check_call_argument_types(call, *target_sig); !r) return r;
            if (auto r = check_interface_constraints(call, *target_sig, line, col); !r) return r;
        } else if (iface_sig) {
            for (std::size_t i = 0; i < call.args.size() && i < iface_sig->param_types.size(); ++i) {
                TypeId want = resolve_typeref(iface_sig->param_types[i]);
                if (!is_concrete_checkable_type(want)) continue;
                TypeId got = infer_expr_type_id_sema(call.args[i].value);
                std::string ctx = std::format("argument {} of '{}'", i + 1, iface_sig->name);
                if (cf_.type_table.get(want).kind == TypeKind::Function) {
                    const auto* cl = call.args[i].value ? std::get_if<ClosureExpr>(&call.args[i].value->node) : nullptr;
                    if (auto r = check_fn_arg_compatible(want, got, call.args[i].value, cl, ctx, call.args[i].line, call.args[i].col); !r) return r;
                } else if (auto r = check_type_compatible(want, got, call.args[i].value, ctx, call.args[i].line, call.args[i].col); !r) return r;
            }
            if (call.block_arg && call.args.size() < iface_sig->param_types.size()) {
                TypeId want = resolve_typeref(iface_sig->param_types[call.args.size()]);
                if (is_concrete_checkable_type(want) && cf_.type_table.get(want).kind == TypeKind::Function) {
                    TypeId got = infer_closure_type_id_sema(*call.block_arg);
                    std::string ctx = std::format("argument {} of '{}'", call.args.size() + 1, iface_sig->name);
                    if (auto r = check_fn_arg_compatible(want, got, nullptr, &*call.block_arg, ctx, line, col); !r) return r;
                }
            }
        } else if (std_sig && !retired_call_reported) {
            for (std::size_t i = 0; i < call.args.size(); ++i) {
                TypeId want = expected_arg_types[i];
                if (!want.is_valid() || !is_concrete_checkable_type(want)) continue;
                TypeId got = infer_expr_type_id_sema(call.args[i].value);
                const auto& wd = cf_.type_table.get(want);
                if (wd.kind == TypeKind::Slice && (wd.elem_type == TypeId::Byte() || wd.elem_type == TypeId::Uint8()) &&
                    (got == TypeId::Str() || cf_.type_table.to_string(got) == "&str")) {
                    continue;
                }
                if (want == TypeId::Str() && cf_.type_table.to_string(got) == "path" &&
                    (std_sig->ns_alias == "fs" ||
                     (i < matched_std_params.size() && matched_std_params[i] &&
                      (matched_std_params[i]->name == "path" || matched_std_params[i]->name.ends_with("path") ||
                       matched_std_params[i]->name == "file" || matched_std_params[i]->name == "dir")))) {
                    continue;
                }
                if (cf_.type_table.to_string(want) == "context.Context" &&
                    cf_.type_table.to_string(got) == "cfire_std_core_sync_context__Context") {
                    continue;
                }
                if (std_sig->ns_alias == "ai" && std_sig->name == "Client.stream" &&
                    i < matched_std_params.size() && matched_std_params[i] &&
                    matched_std_params[i]->name == "messages" &&
                    (got == TypeId::Str() || cf_.type_table.to_string(got) == "&str")) {
                    continue;
                }
                std::string ctx = std::format("argument {} of '{}.{}'", i + 1, std_sig->ns_alias, std_sig->name);
                if (wd.kind == TypeKind::Function) {
                    const auto* cl = call.args[i].value ? std::get_if<ClosureExpr>(&call.args[i].value->node) : nullptr;
                    TypeId effective_want = want;
                    const auto& gd_fn = cf_.type_table.get(got);
                    if (gd_fn.kind == TypeKind::Function) {
                        if (std_sig->ns_alias == "http" && std_sig->name == "Router.use" &&
                            cf_.type_table.is_integer(gd_fn.ret_type)) {
                            effective_want = cf_.type_table.make_function(wd.param_types, gd_fn.ret_type);
                        } else if (std_sig->ns_alias == "sqlite" &&
                                   (std_sig->name == "Conn.tx" || std_sig->name == "Db.tx" || std_sig->name == "Database.tx") &&
                                   gd_fn.param_types.empty()) {
                            effective_want = cf_.type_table.make_function({}, wd.ret_type);
                        }
                    }
                    if (auto r = check_fn_arg_compatible(effective_want, got, call.args[i].value, cl, ctx, call.args[i].line, call.args[i].col); !r) return r;
                } else if (auto r = check_type_compatible(want, got, call.args[i].value, ctx, call.args[i].line, call.args[i].col); !r) return r;
            }
            if (call.block_arg && !is_spawn_call && block_std_param) {
                TypeId want = resolve_std_param_type(*std_sig, block_std_param->type_str);
                if (want.is_valid() && cf_.type_table.get(want).kind == TypeKind::Function) {
                    TypeId got = infer_closure_type_id_sema(*call.block_arg);
                    const auto& wd_fn = cf_.type_table.get(want);
                    const auto& gd_fn = cf_.type_table.get(got);
                    if (std_sig->ns_alias == "http" && std_sig->name == "Router.use" &&
                        gd_fn.kind == TypeKind::Function && cf_.type_table.is_integer(gd_fn.ret_type)) {
                        want = cf_.type_table.make_function(wd_fn.param_types, gd_fn.ret_type);
                    } else if (std_sig->ns_alias == "sqlite" &&
                               (std_sig->name == "Conn.tx" || std_sig->name == "Db.tx" || std_sig->name == "Database.tx") &&
                               call.block_arg->params.empty()) {
                        want = cf_.type_table.make_function({}, wd_fn.ret_type);
                    }
                    std::string ctx = std::format("argument {} of '{}.{}'", call.args.size() + 1, std_sig->ns_alias, std_sig->name);
                    if (auto r = check_fn_arg_compatible(want, got, nullptr, &*call.block_arg, ctx, line, col); !r) return r;
                }
            }
        } else if (callee_fn_type.is_valid()) {
            const auto& fdesc = cf_.type_table.get(callee_fn_type);
            for (std::size_t i = 0; i < call.args.size() && i < fdesc.param_types.size(); ++i) {
                TypeId want = fdesc.param_types[i];
                if (!is_concrete_checkable_type(want)) continue;
                TypeId got = infer_expr_type_id_sema(call.args[i].value);
                std::string ctx = std::format("argument {} of function call", i + 1);
                if (cf_.type_table.get(want).kind == TypeKind::Function) {
                    const auto* cl = call.args[i].value ? std::get_if<ClosureExpr>(&call.args[i].value->node) : nullptr;
                    if (auto r = check_fn_arg_compatible(want, got, call.args[i].value, cl, ctx, call.args[i].line, call.args[i].col); !r) return r;
                } else if (auto r = check_type_compatible(want, got, call.args[i].value, ctx, call.args[i].line, call.args[i].col); !r) return r;
            }
            if (call.block_arg && call.args.size() < fdesc.param_types.size()) {
                TypeId want = fdesc.param_types[call.args.size()];
                if (is_concrete_checkable_type(want) && cf_.type_table.get(want).kind == TypeKind::Function) {
                    TypeId got = infer_closure_type_id_sema(*call.block_arg);
                    std::string ctx = std::format("argument {} of function call", call.args.size() + 1);
                    if (auto r = check_fn_arg_compatible(want, got, nullptr, &*call.block_arg, ctx, line, col); !r) return r;
                }
            }
        } else if (enum_variant) {
            if (call.args.size() + (call.block_arg ? 1 : 0) == enum_variant->payload_types.size()) {
                for (std::size_t i = 0; i < call.args.size() && i < enum_variant->payload_types.size(); ++i) {
                const TypeRef& pt = enum_variant->payload_types[i];
                TypeId want = !enum_tp_map.empty()
                    ? cf_.type_table.substitute(cf_.type_table.from_typeref(canonical_typeref_in_pkg_sema(pt, enum_decl->package_name), &enum_tp_map), enum_sub_map)
                    : resolve_typeref_in_pkg(pt, enum_decl->package_name);
                if (!want.is_valid() || cf_.type_table.contains_type_param(want) || !is_concrete_checkable_type(want)) continue;
                TypeId got = infer_expr_type_id_sema(call.args[i].value);
                std::string ctx = std::format("argument {} of enum variant '{}::{}'", i + 1, enum_display_prefix, enum_variant->name);
                if (cf_.type_table.get(want).kind == TypeKind::Function) {
                    const auto* cl = call.args[i].value ? std::get_if<ClosureExpr>(&call.args[i].value->node) : nullptr;
                    if (auto r = check_fn_arg_compatible(want, got, call.args[i].value, cl, ctx, call.args[i].line, call.args[i].col); !r) return r;
                } else if (auto r = check_type_compatible(want, got, call.args[i].value, ctx, call.args[i].line, call.args[i].col); !r) return r;
                }
            }
        } else if (is_enum_static_factory && !call.args.empty() && call.args[0].value) {
            TypeId want = (enum_variant_name == "from_string") ? TypeId::Str()
                        : (enum_variant_name == "from_i32" ? TypeId::Int32() : TypeId::Int64());
            TypeId got = infer_expr_type_id_sema(call.args[0].value);
            std::string ctx = std::format("argument 1 of '{}.{}'", enum_display_prefix, enum_variant_name);
            if (auto r = check_type_compatible(want, got, call.args[0].value, ctx, call.args[0].line, call.args[0].col); !r) return r;
        } else if (call.callee) {
            if (const auto* mem = std::get_if<MemberExpr>(&call.callee->node)) {
                if (const BuiltinMethod* bm = lookup_builtin_method(*mem);
                    bm && (bm->params == "fn" || bm->params == "fn_key" || bm->params == "fn_pred" ||
                           bm->params == "fn_map" || bm->params == "Acc, fn_fold")) {
                    if (auto r = check_builtin_callback_arg(call, *mem, *bm, line, col); !r) return r;
                }
            }
        }
        if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node);
                   cid && cid->name == "make" && call.type_args.size() == 1 && !is_ident_in_scope_sema("make") &&
                   is_collections_type_name(call.type_args[0].name) && !call.type_args[0].type_args.empty()) {
            TypeId elem = resolve_typeref(call.type_args[0].type_args[0]);
            for (const auto& arg : call.args) {
                if (!arg.value || arg.label.empty()) continue;
                TypeId got = infer_expr_type_id_sema(arg.value);
                const auto& gd = cf_.type_table.get(got);
                if (got.is_unknown() || got.is_error() || got.is_foreign()) continue;
                if (gd.kind != TypeKind::Function) {
                    return emit_error(diag_at(arg.line, arg.col, "cfire/TYPE-MISMATCH",
                        std::format("'make(..., {}: ...)' expects a function, got '{}'", arg.label, cf_.type_table.to_string(got))));
                }
                const bool pair_fn = (arg.label == "less" || arg.label == "eq");
                const std::size_t want_arity = pair_fn ? 2 : 1;
                if (gd.param_types.size() != want_arity) {
                    return emit_error(diag_at(arg.line, arg.col, "cfire/TYPE-MISMATCH",
                        std::format("'make(..., {}: ...)' function must take {} parameter(s), got {}", arg.label, want_arity, gd.param_types.size())));
                }
                if (is_concrete_checkable_type(elem)) {
                    for (std::size_t pi = 0; pi < gd.param_types.size(); ++pi) {
                        if (is_concrete_checkable_type(gd.param_types[pi]) && !cf_.type_table.is_assignable(gd.param_types[pi], elem)) {
                            return emit_error(diag_at(arg.line, arg.col, "cfire/TYPE-MISMATCH",
                                std::format("'make(..., {}: ...)' parameter {} expects '{}', got '{}'",
                                    arg.label, pi + 1, cf_.type_table.to_string(elem), cf_.type_table.to_string(gd.param_types[pi]))));
                        }
                    }
                }
                if (pair_fn && is_concrete_checkable_type(gd.ret_type) && gd.ret_type != TypeId::Bool()) {
                    return emit_error(diag_at(arg.line, arg.col, "cfire/TYPE-MISMATCH",
                        std::format("'make(..., {}: ...)' must return 'bool', got '{}'", arg.label, cf_.type_table.to_string(gd.ret_type))));
                }
                if (arg.label == "hash" && is_concrete_checkable_type(gd.ret_type) && !cf_.type_table.is_integer(gd.ret_type)) {
                    return emit_error(diag_at(arg.line, arg.col, "cfire/TYPE-MISMATCH",
                        std::format("'make(..., hash: ...)' must return an integer hash, got '{}'", cf_.type_table.to_string(gd.ret_type))));
                }
                if ((arg.label == "by" || arg.label == "unique_by") && gd.ret_type == TypeId::Void()) {
                    return emit_error(diag_at(arg.line, arg.col, "cfire/TYPE-MISMATCH",
                        std::format("'make(..., {}: ...)' cannot return 'void'", arg.label)));
                }
            }
        }
        if (const auto* id = std::get_if<IdentExpr>(&call.callee->node)) {
            if (id->name == "assert" && !call.args.empty()) {
                if (auto nc = extract_null_check(call.args[0].value); nc && nc->second) {
                    ptr_null_state_[nc->first] = NullState::NonNull;
                }
            }
        }
        bool is_foreign_call = false;
        if (const auto* cid = std::get_if<IdentExpr>(&call.callee->node)) {
            const bool is_cfire_fn = cf_.fn_sigs.contains(cid->name) ||
                (!pkg_name_.empty() && cf_.fn_sigs.contains(pkg_name_ + "." + cid->name));
            if (cid->name.starts_with("cpp.") || is_cpp_qualifier_sema(cid->name) || is_vendor_alias_sema(cid->name) ||
                (!is_cfire_fn && cf_.cpp_fn_params.contains(cid->name))) {
                is_foreign_call = true;
            }
        } else if (const auto* cmem = std::get_if<MemberExpr>(&call.callee->node)) {
            const auto* obj_id = cmem->object ? std::get_if<IdentExpr>(&cmem->object->node) : nullptr;
            if (obj_id && (obj_id->name == "cpp" || is_cpp_qualifier_sema(obj_id->name) || is_vendor_alias_sema(obj_id->name))) {
                is_foreign_call = true;
            }
        }
        if (is_foreign_call) {
            // foreign C++ calls invalidate loans and null facts of arguments passed
            for (const auto& a : call.args) {
                if (!a.value) continue;
                if (auto pi = extract_path_info(a.value)) {
                    invalidate_loans_for_owner(pi->root, "invalidated by foreign C++ call", line);
                    if (auto it = ptr_null_state_.find(pi->root); it != ptr_null_state_.end()) {
                        it->second = NullState::MaybeNull;
                    }
                    if (borrow_origin_.contains(pi->root)) {
                        invalidated_loans_[pi->root] = InvalidatedLoan{"loan invalidated by foreign C++ call", line};
                    }
                }
            }
        }
        if (in_escaping_closure_depth_ > 0 && call.callee) {
            if (const auto* mem = std::get_if<MemberExpr>(&call.callee->node)) {
                const BuiltinMethod* esc_bm = lookup_builtin_method(*mem);
                if ((esc_bm && esc_bm->mutates) || mem->field == "push" || mem->field == "pop" || mem->field == "clear" ||
                    mem->field == "insert" || mem->field == "erase" || mem->field == "remove") {
                    std::string root = get_root_variable_name(mem->object);
                    if (!root.empty() && root != "_") {
                        auto sit = var_scope_depth_.find(root);
                        if (sit != var_scope_depth_.end() && sit->second <= escaping_closure_entry_scope_) {
                            std::string r_ty;
                            if (auto tit = var_types_.find(root); tit != var_types_.end()) r_ty = tit->second;
                            if (!is_concurrency_safe_type(r_ty)) {
                                return emit_error(diag_at(line, 0, "cfire/ESCAPING-CAPTURE-MUT", std::format("cannot mutate captured outer variable '{}' inside escaping closure; wrap shared mutable state in 'sync.Mutex[T]', 'sync.Atomic[T]', or communicate via 'sync.Channel[T]'", root)));
                            }
                        }
                    }
                }
            }
        }
        if (in_contract_) {
            if (auto pr = check_contract_purity_call(call, target_sig, line, col); !pr) return pr;
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_match_common(
        const ExprPtr& target,
        bool is_move,
        const std::vector<MatchArm>& arms,
        int line,
        int col,
        bool is_expr_match
    ) -> std::expected<void, std::string> {
        bool has_result_pat = false;
        for (const auto& arm : arms) {
            if (arm.is_ok || arm.is_err) { has_result_pat = true; break; }
            std::vector<MatchPattern> pats = arm.patterns.empty()
                ? std::vector<MatchPattern>{arm.to_pattern()}
                : arm.patterns;
            for (const auto& pat : pats) {
                if (pat.is_ok || pat.is_err || pat.variant_name == "_" || pat.variant_name == "Ok" || pat.variant_name == "Err") {
                    has_result_pat = true;
                    break;
                }
            }
            if (has_result_pat) break;
        }
        if (target && has_result_pat) unwrapped_exprs_.insert(target);
        if (auto r = check_expr(target); !r) return r;
        if (auto r = reject_void_value(target, "'match' target", line, col); !r) return r;
        if (is_move && target) {
            if (auto r = validate_move_operand(target, false, line, col); !r) return r;
            if (auto pi = extract_path_info(target)) {
                if (auto r = check_not_iterated_collection(pi->root, line, col); !r) return r;
                moved_at_line_[pi->root] = line;
                invalidate_loans_for_owner(
                    pi->root,
                    std::format("underlying owner '{}' was moved at line {}", pi->root, line),
                    line);
            }
        }
        if (auto r = check_match_arms_reachability(arms, line, col); !r) return r;
        TypeId target_tid = target ? infer_expr_type_id_sema(target) : TypeId::Unknown();
        TypeId base_tid = target_tid;
        for (int g = 0; g < 4 && base_tid.is_valid(); ++g) {
            const auto k = cf_.type_table.get(base_tid).kind;
            if (k == TypeKind::Borrow || k == TypeKind::MutBorrow) {
                base_tid = cf_.type_table.get(base_tid).elem_type;
                continue;
            }
            break;
        }
        const auto& base_desc = cf_.type_table.get(base_tid);
        const bool target_known = base_tid.is_valid() && is_concrete_checkable_type(base_tid) && !cf_.type_table.is_type_param(base_tid);
        std::string enum_name;
        const EnumDecl* target_enum = nullptr;
        std::string target_t;
        if (target) {
            target_t = type_name_of(target);
            target_enum = resolve_enum_by_prefix_sema(target_t);
            if (!target_enum && target_known &&
                (base_desc.kind == TypeKind::NominalEnum || base_desc.kind == TypeKind::NominalStruct || base_desc.kind == TypeKind::GenericInst)) {
                std::string lookup_n = (base_desc.kind == TypeKind::GenericInst) ? base_desc.base_name : base_desc.name;
                target_enum = json_support::find_enum_decl(cf_, lookup_n, base_desc.package_name);
            }
            if (target_enum) {
                enum_name = target_enum->name;
            }
        }
        bool is_slice_match = false;
        bool is_primitive_match = false;
        for (const auto& a : arms) {
            if (a.is_slice_pattern) is_slice_match = true;
            if (!a.literal_val.empty() || a.is_range) is_primitive_match = true;
        }

        const bool is_opt = (target_known && base_desc.kind == TypeKind::Optional) || target_t.ends_with('?') || target_t.starts_with("std::optional");
        const bool is_res = (target_known && base_desc.kind == TypeKind::Fallible) || target_t.ends_with('!') || target_t.starts_with("cfire::Result");
        auto is_global_const = [&](std::string_view n) -> bool {
            return std::any_of(cf_.ast.global_vars.begin(), cf_.ast.global_vars.end(), [&](const GlobalVarDecl& gv) {
                return !gv.is_mut && gv.name == n;
            });
        };

        std::unordered_set<std::string> covered;
        std::unordered_set<const MatchPattern*> mismatched_enum_pats;
        bool has_wildcard = false;
        bool pattern_type_error = false;

        for (const auto& arm : arms) {
            std::vector<MatchPattern> pats = arm.patterns.empty()
                ? std::vector<MatchPattern>{arm.to_pattern()}
                : arm.patterns;
            for (const auto& pat : pats) {
                auto is_char_pat = [](std::string_view v) { return v.size() >= 3 && v.front() == '\'' && v.back() == '\''; };
                auto is_byte_pat = [](std::string_view v) { return v.size() >= 4 && v.starts_with("b'") && v.back() == '\''; };
                auto is_str_pat = [](std::string_view v) { return (v.size() >= 2 && v.front() == '"' && v.back() == '"') || v.starts_with("R\"("); };
                if (target_known) {
                    if (pat.is_slice_pattern) {
                        const bool sliceable = (base_desc.kind == TypeKind::Slice || base_desc.kind == TypeKind::Array ||
                                                base_desc.kind == TypeKind::SeqView || base_tid == TypeId::Str());
                        if (!sliceable) {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("slice pattern cannot match target of type '{}'", target_t))); !r) return r;
                        }
                    } else if (pat.is_range) {
                        if (is_char_pat(pat.range_start) && base_tid != TypeId::Char()) {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("'char' range pattern cannot match target of type '{}'", target_t))); !r) return r;
                        } else if (is_byte_pat(pat.range_start) && base_tid != TypeId::Byte() && base_tid != TypeId::Uint8()) {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("'byte' range pattern cannot match target of type '{}'", target_t))); !r) return r;
                        } else if (!is_char_pat(pat.range_start) && !is_byte_pat(pat.range_start) &&
                                   !cf_.type_table.is_numeric_or_constrained(base_tid)) {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("numeric range pattern cannot match target of type '{}'", target_t))); !r) return r;
                        }
                    } else if (!pat.literal_val.empty()) {
                        if (is_char_pat(pat.literal_val)) {
                            if (base_tid != TypeId::Char()) {
                                pattern_type_error = true;
                                if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                    std::format("'char' literal pattern cannot match target of type '{}'", target_t))); !r) return r;
                            }
                        } else if (is_byte_pat(pat.literal_val)) {
                            if (base_tid != TypeId::Byte() && base_tid != TypeId::Uint8()) {
                                pattern_type_error = true;
                                if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                    std::format("'byte' literal pattern cannot match target of type '{}'", target_t))); !r) return r;
                            }
                        } else if (is_str_pat(pat.literal_val)) {
                            if (base_tid != TypeId::Str()) {
                                pattern_type_error = true;
                                if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                    std::format("'str' literal pattern cannot match target of type '{}'", target_t))); !r) return r;
                            }
                        } else if (pat.literal_val == "true" || pat.literal_val == "false") {
                            if (base_tid != TypeId::Bool()) {
                                pattern_type_error = true;
                                if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                    std::format("'bool' literal pattern cannot match target of type '{}'", target_t))); !r) return r;
                            }
                        } else if (!cf_.type_table.is_numeric_or_constrained(base_tid)) {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("numeric literal pattern '{}' cannot match target of type '{}'", pat.literal_val, target_t))); !r) return r;
                        }
                    } else if (pat.is_some || pat.is_none) {
                        if (!is_opt) {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("optional pattern '{}' cannot match non-optional target of type '{}'", pat.variant_name, target_t))); !r) return r;
                        }
                    } else if (pat.is_ok || pat.is_err) {
                        if (!is_res) {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("result pattern '{}' cannot match non-fallible target of type '{}'", pat.variant_name, target_t))); !r) return r;
                        }
                    } else if (!pat.enum_prefix.empty()) {
                        if (!target_enum) {
                            bool stdlib_enum_match = false;
                            if (auto pdot = pat.enum_prefix.find('.'); pdot != std::string::npos) {
                                std::string qual = pat.enum_prefix.substr(0, pdot);
                                std::string ename = pat.enum_prefix.substr(pdot + 1);
                                std::string ns = resolve_stdlib_ns_sema(qual);
                                if (!ns.empty()) {
                                    const auto& idx = StdlibCatalogIndex::instance();
                                    if (auto nit = idx.ns_types_and_consts.find(ns);
                                        nit != idx.ns_types_and_consts.end() && nit->second.contains(ename)) {
                                        std::string tbase = target_t;
                                        if (auto td = tbase.rfind('.'); td != std::string::npos) tbase = tbase.substr(td + 1);
                                        if (auto tc = tbase.rfind("::"); tc != std::string::npos) tbase = tbase.substr(tc + 2);
                                        if (tbase == ename) stdlib_enum_match = true;
                                    }
                                }
                            }
                            if (!stdlib_enum_match) {
                                pattern_type_error = true;
                                mismatched_enum_pats.insert(&pat);
                                if (is_opt) {
                                    if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                        std::format("cannot match optional '{}' directly against enum variant '{}::{}'; unwrap it first or match 'Some(v)' / 'none'",
                                            target_t, pat.enum_prefix, pat.variant_name))); !r) return r;
                                } else if (is_res) {
                                    if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                        std::format("cannot match fallible '{}' directly against enum variant '{}::{}'; handle it with 'try' or match 'Ok(v)' / 'Err(e)'",
                                            target_t, pat.enum_prefix, pat.variant_name))); !r) return r;
                                } else {
                                    if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                        std::format("enum variant pattern '{}::{}' cannot match target of type '{}'",
                                            pat.enum_prefix, pat.variant_name, target_t))); !r) return r;
                                }
                            }
                        } else {
                            const EnumDecl* pat_en = resolve_enum_by_prefix_sema(pat.enum_prefix);
                            if (!pat_en || pat_en->name != target_enum->name) {
                                pattern_type_error = true;
                                mismatched_enum_pats.insert(&pat);
                                if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                    std::format("variant pattern '{}::{}' does not match target enum '{}'",
                                        pat.enum_prefix, pat.variant_name, enum_name))); !r) return r;
                            }
                        }
                    } else if (!pat.variant_name.empty() && pat.variant_name != "_" &&
                               !target_enum &&
                               (!pat.bindings.empty() || (!is_global_const(pat.variant_name) && cf_.variant_to_enum.contains(pat.variant_name)))) {
                        pattern_type_error = true;
                        mismatched_enum_pats.insert(&pat);
                        if (is_opt) {
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("cannot match optional '{}' directly against variant '{}'; unwrap it first or match 'Some(v)' / 'none'",
                                    target_t, pat.variant_name))); !r) return r;
                        } else if (is_res) {
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("cannot match fallible '{}' directly against variant '{}'; handle it with 'try' or match 'Ok(v)' / 'Err(e)'",
                                    target_t, pat.variant_name))); !r) return r;
                        } else {
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("enum variant pattern '{}' cannot match target of type '{}'",
                                    pat.variant_name, target_t))); !r) return r;
                        }
                    }
                } else if (!target_t.empty() && target_t != "unknown") {
                    if (pat.is_range) {
                        if (is_char_pat(pat.range_start) && target_t != "char") {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("'char' range pattern cannot match target of type '{}'", target_t))); !r) return r;
                        }
                        if (is_byte_pat(pat.range_start) && target_t != "byte" && target_t != "u8") {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("'byte' range pattern cannot match target of type '{}'", target_t))); !r) return r;
                        }
                    } else if (!pat.literal_val.empty()) {
                        if (is_char_pat(pat.literal_val) && target_t != "char") {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("'char' literal pattern cannot match target of type '{}'", target_t))); !r) return r;
                        }
                        if (is_byte_pat(pat.literal_val) && target_t != "byte" && target_t != "u8") {
                            pattern_type_error = true;
                            if (auto r = emit_error(diag_at(pat.line, 1, "cfire/TYPE-MISMATCH",
                                std::format("'byte' literal pattern cannot match target of type '{}'", target_t))); !r) return r;
                        }
                    }
                }
                if (pat.variant_name == "_") {
                    if (!arm.guard) has_wildcard = true;
                } else {
                    if (!arm.guard) covered.insert(pat.variant_name);
                    if (!pat.enum_prefix.empty()) {
                        if (auto dot = pat.enum_prefix.find('.'); dot != std::string::npos) {
                            cf_.mark_qualifier_used(path_, pat.enum_prefix.substr(0, dot));
                        }
                        std::string mp = CheckedFile::extract_mangled_pkg(pat.enum_prefix);
                        if (!mp.empty() && mp != cf_.normalize_pkg(pkg_name_)) {
                            cf_.mark_qualifier_used(path_, mp);
                        }
                        if (std::string leaf = CheckedFile::extract_mangled_stdlib_leaf(pat.enum_prefix); !leaf.empty()) {
                            cf_.mark_qualifier_used(path_, leaf);
                        }
                        if (const auto* en = resolve_enum_by_prefix_sema(pat.enum_prefix)) {
                            cf_.mark_type_used(en->package_name, en->name);
                            cf_.mark_package_import_used(path_, pkg_name_, en->package_name);
                            check_cross_package_decl(en->package_name, en->is_pub, "enum",
                                CheckedFile::strip_pkg_mangle(en->name), en->source_path, en->line, pat.line, 1);
                            if (!target_known && enum_name.empty()) enum_name = en->name;
                        }
                    } else if (!pat.variant_name.empty() && !pat.is_some && !pat.is_none && !pat.is_ok && !pat.is_err &&
                               !cf_.ambiguous_variants.contains(pat.variant_name)) {
                        if (auto vit = cf_.variant_to_enum.find(pat.variant_name); vit != cf_.variant_to_enum.end()) {
                            if (auto eit = cf_.enums.find(vit->second); eit != cf_.enums.end()) {
                                const auto& en = eit->second;
                                cf_.mark_type_used(en.package_name, en.name);
                                cf_.mark_package_import_used(path_, pkg_name_, en.package_name);
                                check_cross_package_decl(en.package_name, en.is_pub, "enum",
                                    CheckedFile::strip_pkg_mangle(en.name), en.source_path, en.line, pat.line, 1);
                            }
                        }
                    }
                }
            }
            if (enum_name.empty() && !is_opt && !is_res && !target_t.empty() && target_t != "unknown" &&
                pats.size() == 1 && !arm.is_slice_pattern && !pats[0].is_range &&
                pats[0].enum_prefix.empty() && pats[0].literal_val.empty() && pats[0].bindings.empty() &&
                !pats[0].variant_name.empty() && pats[0].variant_name != "_" &&
                !pats[0].is_some && !pats[0].is_none && !pats[0].is_ok && !pats[0].is_err &&
                !is_global_const(pats[0].variant_name) && !cf_.variant_to_enum.contains(pats[0].variant_name)) {
                cf_.match_catchall_bindings.insert(&arm);
                if (!arm.guard) has_wildcard = true;
            }
            ScopeGuard sg(*this);
            bind_match_arm_vars(arm, target_t);
            if (arm.guard) {
                if (auto r = check_expr(arm.guard); !r) return r;
                if (auto r = check_bool_condition(arm.guard, "match guard"); !r) return r;
            }
            if (auto r = check_block_stmts(arm.body, is_expr_match); !r) return r;
        }

        if (!is_expr_match && is_slice_match) {
            return {};
        }

        if (pattern_type_error) {
            return {};
        }

        if (is_opt && !has_wildcard) {
            bool has_some = covered.contains("Some");
            bool has_none = covered.contains("none");
            if (!has_some || !has_none) {
                if (auto r = emit_error(diag_at(line, col, "cfire/NON-EXHAUSTIVE-MATCH", std::format("non-exhaustive match on optional '{}': missing '{}'", target_t, !has_some ? "Some" : "none"))); !r) return r;
            }
        } else if (is_res && !has_wildcard) {
            bool has_ok = covered.contains("Ok");
            bool has_err = covered.contains("Err");
            if (!has_ok || !has_err) {
                if (auto r = emit_error(diag_at(line, col, "cfire/NON-EXHAUSTIVE-MATCH", std::format("non-exhaustive match on fallible '{}': missing '{}'", target_t, !has_ok ? "Ok" : "Err"))); !r) return r;
            }
        } else if (!enum_name.empty()) {
            if (auto eit = cf_.enums.find(enum_name); eit != cf_.enums.end()) {
                cf_.mark_type_used(eit->second.package_name, eit->second.name);
                for (const auto& arm : arms) {
                    std::vector<MatchPattern> pats = arm.patterns.empty()
                        ? std::vector<MatchPattern>{arm.to_pattern()}
                        : arm.patterns;
                    for (const auto& pat : pats) {
                        if (pat.variant_name != "_" && pat.literal_val.empty() && !pat.is_slice_pattern) {
                            if (!pat.enum_prefix.empty()) {
                                const EnumDecl* pat_en = resolve_enum_by_prefix_sema(pat.enum_prefix);
                                if (!pat_en || pat_en->name != enum_name) {
                                    if (!mismatched_enum_pats.contains(&pat)) {
                                        if (auto r = emit_error(diag_at(pat.line, 0, "cfire/TYPE-MISMATCH", std::format("variant pattern '{}::{}' does not match target enum '{}'", pat.enum_prefix, pat.variant_name, enum_name))); !r) return r;
                                    }
                                    continue;
                                }
                            }
                            const EnumVariant* matched_var = nullptr;
                            for (const auto& v : eit->second.variants) {
                                if (v.name == pat.variant_name) {
                                    matched_var = &v;
                                    break;
                                }
                            }
                            if (!matched_var) {
                                if (auto r = emit_error(diag_at(pat.line, 1, "cfire/UNKNOWN-ENUM-VARIANT", std::format("unknown variant '{}' for enum '{}'", pat.variant_name, enum_name))); !r) return r;
                            } else if (!pat.bindings.empty() && pat.bindings.size() != matched_var->payload_types.size()) {
                                if (auto r = emit_error(diag_at(pat.line, 1, "cfire/ARITY-MISMATCH", std::format("enum variant pattern '{}::{}' expects {} binding(s), got {}", enum_name, pat.variant_name, matched_var->payload_types.size(), pat.bindings.size()))); !r) return r;
                            }
                        }
                    }
                }
                if (!has_wildcard) {
                    for (const auto& v : eit->second.variants) {
                        if (!covered.contains(v.name)) {
                            if (auto r = emit_error(diag_at(line, col, "cfire/NON-EXHAUSTIVE-MATCH", std::format("non-exhaustive match on enum '{}': missing variant '{}'", enum_name, v.name), {{"enum", enum_name}, {"missing", v.name}})); !r) return r;
                        }
                    }
                }
            }
        } else if ((is_primitive_match || is_scalar_primitive_type_name(target_t) || target_t == "str") && !has_wildcard) {
            if (auto r = emit_error(diag_at(line, col, "cfire/NON-EXHAUSTIVE-MATCH", std::format("match on '{}' must have an exhaustive wildcard '_' fallback arm", target_t.empty() ? "primitive scalar" : target_t))); !r) return r;
        } else if (is_expr_match && !has_wildcard) {
            if (!is_slice_match || !is_slice_exhaustively_covered(arms)) {
                if (auto r = emit_error(diag_at(line, col, "cfire/NON-EXHAUSTIVE-MATCH", std::format("match expression must have a wildcard '_' fallback arm"))); !r) return r;
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::is_slice_exhaustively_covered(const std::vector<MatchArm>& arms) -> bool {
        std::unordered_set<std::size_t> exact_covered;
        std::optional<std::size_t> min_variadic_covered;
        for (const auto& arm : arms) {
            if (arm.guard) continue;
            if (arm.variant_name == "_" && !arm.is_slice_pattern && arm.literal_val.empty()) {
                return true;
            }
            if (arm.is_slice_pattern) {
                std::size_t min_sz = arm.slice_head.size() + arm.slice_tail.size();
                if (!arm.slice_has_rest) {
                    exact_covered.insert(min_sz);
                } else {
                    if (!min_variadic_covered || min_sz < *min_variadic_covered) {
                        min_variadic_covered = min_sz;
                    }
                }
            }
        }
        if (!min_variadic_covered) return false;
        for (std::size_t k = 0; k < *min_variadic_covered; ++k) {
            if (!exact_covered.contains(k)) return false;
        }
        return true;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::check_match_arms_reachability(
        const std::vector<MatchArm>& arms,
        int match_line,
        int match_col
    ) -> std::expected<void, std::string> {
        bool seen_wildcard = false;
        std::unordered_set<std::string> seen_variants;
        std::unordered_set<std::string> seen_literals;
        std::unordered_set<std::size_t> exact_slice_sizes;
        std::optional<std::size_t> min_variadic_slice;

        auto is_size_covered = [&](std::size_t n) -> bool {
            if (exact_slice_sizes.contains(n)) return true;
            if (min_variadic_slice && n >= *min_variadic_slice) return true;
            return false;
        };

        auto all_sizes_from_covered = [&](std::size_t m) -> bool {
            if (!min_variadic_slice) return false;
            for (std::size_t k = m; k < *min_variadic_slice; ++k) {
                if (!exact_slice_sizes.contains(k)) return false;
            }
            return true;
        };

        for (std::size_t idx = 0; idx < arms.size(); ++idx) {
            const auto& arm = arms[idx];
            if (seen_wildcard) {
                return emit_error(diag_at(arm.line > 1 ? arm.line : match_line, arm.line > 1 ? 0 : match_col, "cfire/UNREACHABLE-MATCH-ARM", std::format("unreachable match arm #{}: previous wildcard '_' arm already matches all remaining cases", idx + 1)));
            }
            if (arm.guard != nullptr) {
                // Guarded arms are conditional; they do not fully cover the pattern and cannot be statically proven unreachable
                continue;
            }
            if (arm.is_slice_pattern) {
                std::size_t min_sz = arm.slice_head.size() + arm.slice_tail.size();
                if (!arm.slice_has_rest) {
                    if (is_size_covered(min_sz)) {
                        return emit_error(diag_at(arm.line > 1 ? arm.line : match_line, arm.line > 1 ? 0 : match_col, "cfire/UNREACHABLE-MATCH-ARM", std::format("unreachable slice match arm #{} (exact length {} is already matched by an earlier arm)", idx + 1, min_sz)));
                    }
                    exact_slice_sizes.insert(min_sz);
                } else {
                    if (all_sizes_from_covered(min_sz)) {
                        return emit_error(diag_at(arm.line > 1 ? arm.line : match_line, arm.line > 1 ? 0 : match_col, "cfire/UNREACHABLE-MATCH-ARM", std::format("unreachable slice match arm #{} (slices of length >= {} are already matched by earlier arms)", idx + 1, min_sz)));
                    }
                    if (!min_variadic_slice || min_sz < *min_variadic_slice) {
                        min_variadic_slice = min_sz;
                    }
                }
                continue;
            }
            if (arm.variant_name == "_" && arm.literal_val.empty()) {
                if (min_variadic_slice && all_sizes_from_covered(0)) {
                    return emit_error(diag_at(arm.line > 1 ? arm.line : match_line, arm.line > 1 ? 0 : match_col, "cfire/UNREACHABLE-MATCH-ARM", std::format("unreachable wildcard '_' match arm #{}: all slice lengths are already covered by earlier arms", idx + 1)));
                }
                seen_wildcard = true;
                continue;
            }
            std::vector<MatchPattern> pats = arm.patterns.empty()
                ? std::vector<MatchPattern>{arm.to_pattern()}
                : arm.patterns;
            for (const auto& pat : pats) {
                if (!pat.literal_val.empty()) {
                    if (seen_literals.contains(pat.literal_val)) {
                        return emit_error(diag_at(arm.line > 1 ? arm.line : match_line, arm.line > 1 ? 0 : match_col, "cfire/UNREACHABLE-MATCH-ARM", std::format("unreachable match arm #{}: duplicate literal pattern '{}'", idx + 1, pat.literal_val)));
                    }
                    seen_literals.insert(pat.literal_val);
                } else if (!pat.variant_name.empty() && pat.variant_name != "_") {
                    if (seen_variants.contains(pat.variant_name)) {
                        return emit_error(diag_at(arm.line > 1 ? arm.line : match_line, arm.line > 1 ? 0 : match_col, "cfire/UNREACHABLE-MATCH-ARM", std::format("unreachable match arm #{}: duplicate variant pattern '{}'", idx + 1, pat.variant_name)));
                    }
                    seen_variants.insert(pat.variant_name);
                }
            }
        }
        return {};
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::stmt_has_break(const StmtPtr& s) -> bool {
        if (!s) return false;
        if (std::holds_alternative<BreakStmt>(s->node)) return true;
        if (const auto* es = std::get_if<ExprStmt>(&s->node)) {
            if (es->expr) {
                if (const auto* id = std::get_if<IdentExpr>(&es->expr->node)) {
                    if (id->name == "break") return true;
                }
            }
        }
        if (const auto* ifs = std::get_if<IfStmt>(&s->node)) {
            if (block_has_break(ifs->then_body) || block_has_break(ifs->else_body)) return true;
        }
        if (const auto* ms = std::get_if<MatchStmt>(&s->node)) {
            for (const auto& arm : ms->arms) {
                if (block_has_break(arm.body)) return true;
            }
        }
        return false;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::block_has_break(const std::vector<StmtPtr>& body) -> bool {
        for (const auto& s : body) {
            if (stmt_has_break(s)) return true;
        }
        return false;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::stmt_diverges(const StmtPtr& s, const CheckedFile* cf) -> bool {
        if (!s) return false;
        if (std::holds_alternative<ReturnStmt>(s->node)) return true;
        if (std::holds_alternative<BreakStmt>(s->node) || std::holds_alternative<ContinueStmt>(s->node)) return true;
        if (const auto* as = std::get_if<AsyncScopeStmt>(&s->node)) {
            return as->result_return || block_diverges(as->body, cf);  // `return async.scope ...`
        }
        if (const auto* es = std::get_if<ExprStmt>(&s->node)) {
            if (es->expr) {
                if (const auto* id = std::get_if<IdentExpr>(&es->expr->node)) {
                    if (id->name == "break" || id->name == "continue") return true;
                }
                if (const auto* call = std::get_if<CallExpr>(&es->expr->node)) {
                    if (const auto* id = std::get_if<IdentExpr>(&call->callee->node)) {
                        if (id->name == "panic" || id->name == "exit") return true;
                    } else if (const auto* mem = std::get_if<MemberExpr>(&call->callee->node)) {
                        if (mem->field == "exit" && mem->object) {
                            if (const auto* obj_id = std::get_if<IdentExpr>(&mem->object->node)) {
                                if (obj_id->name == "os") return true;
                            }
                        }
                    }
                }
            }
        }
        if (const auto* ifs = std::get_if<IfStmt>(&s->node)) {
            if (!ifs->else_body.empty() && block_diverges(ifs->then_body, cf) && block_diverges(ifs->else_body, cf)) {
                return true;
            }
        }
        if (const auto* fs = std::get_if<ForStmt>(&s->node)) {
            bool is_infinite = false;
            if (fs->item_var.empty()) {
                if (!fs->iter_expr) {
                    is_infinite = true;
                } else if (const auto* lit = std::get_if<LiteralExpr>(&fs->iter_expr->node)) {
                    if (lit->kind == TokenKind::KwTrue) is_infinite = true;
                }
            }
            if (is_infinite && !block_has_break(fs->body)) {
                return true;
            }
        }
        if (const auto* ms = std::get_if<MatchStmt>(&s->node)) {
            if (!ms->arms.empty()) {
                bool all_diverge = true;
                bool has_wildcard = false;
                std::unordered_set<std::string> arm_variants;
                for (const auto& arm : ms->arms) {
                    if (!arm.guard) {
                        if (arm.variant_name == "_" || (cf && cf->match_catchall_bindings.contains(&arm))) {
                            has_wildcard = true;
                        } else {
                            arm_variants.insert(arm.variant_name);
                        }
                    }
                    if (!block_diverges(arm.body, cf)) {
                        all_diverge = false;
                    }
                }
                if (all_diverge) {
                    if (has_wildcard) return true;
                    if (arm_variants.contains("Some") && arm_variants.contains("none")) return true;
                    if (arm_variants.contains("Ok") && arm_variants.contains("Err")) return true;
                    if (cf) {
                        for (const auto& [ename, edef] : cf->enums) {
                            if (edef.variants.empty()) continue;
                            bool all_found = true;
                            for (const auto& v : edef.variants) {
                                if (!arm_variants.contains(v.name)) {
                                    all_found = false;
                                    break;
                                }
                            }
                            if (all_found) return true;
                        }
                    }
                }
            }
        }
        return false;
    }


    CFIRE_SEMA_INLINE auto SemaFnChecker::block_diverges(const std::vector<StmtPtr>& body, const CheckedFile* cf) -> bool {
        for (const auto& s : body) {
            if (stmt_diverges(s, cf)) return true;
        }
        return false;
    }
