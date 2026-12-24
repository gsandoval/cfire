class EligibilityChecker {
public:
    EligibilityChecker(const ir::IrProgram& hir, const ir::MirProgram& mir, const build::BuildPlan& plan, bool collect_all = false)
        : hir_(hir), mir_(mir), plan_(plan), collect_all_(collect_all) {}

private:
    [[nodiscard]] auto is_col_set_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_col_set_type(tt, tid, mir_.cf_types);
    }
    [[nodiscard]] auto is_col_map_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_col_map_type(tt, tid, mir_.cf_types);
    }
    [[nodiscard]] auto is_col_sorted_set_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_col_sorted_set_type(tt, tid, mir_.cf_types);
    }
    [[nodiscard]] auto is_col_sorted_map_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_col_sorted_map_type(tt, tid, mir_.cf_types);
    }
    [[nodiscard]] auto is_col_pq_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_col_pq_type(tt, tid, mir_.cf_types);
    }
    [[nodiscard]] auto is_col_minq_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_col_minq_type(tt, tid, mir_.cf_types);
    }
    [[nodiscard]] auto is_col_deque_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_col_deque_type(tt, tid, mir_.cf_types);
    }
    [[nodiscard]] auto is_col_container_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_col_container_type(tt, tid, mir_.cf_types);
    }
    [[nodiscard]] auto is_map_entry_type(const frontend::TypeTable& tt, frontend::TypeId tid) const -> bool {
        return c11_detail::is_map_entry_type(tt, tid, mir_.cf_types);
    }

public:

    [[nodiscard]] auto check() -> C11Eligibility {
        if (!hir_.cf || !mir_.cf_types) {
            return {false, "missing CheckedFile for C11 emission", {"missing CheckedFile for C11 emission"}};
        }
        if (mir_.stage != ir::MirStage::Stage3C) {
            return {false, "MIR must reach Stage 3C before C11 emission", {"MIR must reach Stage 3C before C11 emission"}};
        }
        auto record = [&](std::string msg) -> bool {
            if (seen_reasons_.insert(msg).second) {
                reasons_.push_back(std::move(msg));
            }
            return !collect_all_ || reasons_.size() >= 24;
        };
        auto finish = [&]() -> C11Eligibility {
            if (reasons_.empty()) return {true, {}, {}};
            return {false, reasons_.front(), std::move(reasons_)};
        };

        if (mir_.has_cpp_interop || plan_.has_cpp_interop) {
            if (record("uses C++ interop (import cpp)")) return finish();
        }
        if (plan_.uses_objc || !hir_.cf->vendor_aliases.empty()) {
            if (record("uses Objective-C++ or vendor C++ header interop")) return finish();
        }
        for (const auto& imp : hir_.cf->ast.imports) {
            if (imp.is_cpp || imp.path.starts_with("vendor:")) {
                if (record(std::format("imports non-pure module '{}'", imp.path))) return finish();
                continue;
            }
            if (is_header_backed_import(imp.path)) {
                if (record(std::format("imports HeaderBacked C++ stdlib module '{}'", imp.path))) return finish();
            }
        }
        for (const auto& imp_path : plan_.auto_linked) {
            if (is_header_backed_import(imp_path)) {
                if (record(std::format("transitively uses HeaderBacked C++ stdlib module '{}'", imp_path))) return finish();
            }
        }
        if (mir_.test_mode) {
            for (const auto& td : hir_.tests) {
                if (td.ast.is_fuzz || td.ast.is_bench || !td.param_types.empty() || !td.bench_variations.empty()) {
                    if (record("fuzz/bench/parameterized test harnesses require C++ runtime")) return finish();
                    break;
                }
            }
            if (plan_.backend_mode == "auto" && hir_.cf) {
                bool has_json_imp = false;
                for (const auto& imp : hir_.cf->ast.imports) {
                    if (imp.path == "core:json" || imp.path == "core:encoding/json") { has_json_imp = true; break; }
                }
                if (!has_json_imp) {
                    for (const auto& ip : plan_.auto_linked) {
                        if (ip == "core:json" || ip == "core:encoding/json") { has_json_imp = true; break; }
                    }
                }
                if (has_json_imp) {
                    for (const auto& st : hir_.structs) {
                        auto tit = hir_.cf->struct_tags.find(st.ast.name);
                        if (tit == hir_.cf->struct_tags.end()) continue;
                        for (const auto& tg : tit->second) {
                            if (!tg.json_key.empty() || tg.custom_tags.contains("desc") || tg.custom_tags.contains("validate")) {
                                if (record("auto-generated JSON fuzz round-trip tests require C++ test harness")) return finish();
                                break;
                            }
                        }
                    }
                }
            }
        }

        // Verify structs & enums
        for (const auto& sm : mir_.structs) {
            if (sm.is_generic_template || sm.name == "Error") continue;
            for (const auto& f : sm.fields) {
                std::string why;
                if (!type_supported(f.type, why)) {
                    if (record(std::format("struct '{}' field '{}' uses unsupported type: {}", sm.name, f.name, why))) return finish();
                }
            }
        }
        for (const auto& em : mir_.enums) {
            if (em.is_generic_template) continue;
            for (const auto& v : em.variants) {
                for (frontend::TypeId pt : v.payload_types) {
                    std::string why;
                    if (!type_supported(pt, why)) {
                        if (record(std::format("enum '{}::{}' payload uses unsupported type: {}", em.name, v.name, why))) return finish();
                    }
                }
            }
        }
        for (const auto& ce : mir_.closure_envs) {
            for (const auto& f : ce.fields) {
                std::string why;
                if (!type_supported(f.type, why)) {
                    if (record(std::format("closure capture '{}' uses unsupported type: {}", f.name, why))) return finish();
                }
            }
        }
        for (const auto& gv : mir_.globals) {
            std::string why;
            if (!type_supported(gv.type, why)) {
                if (record(std::format("global '{}' uses unsupported type: {}", gv.debug_name, why))) return finish();
            }
        }

        // Verify every reachable non-template concrete function
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template) continue;
            std::string why;
            if (!type_supported(fn.return_type, why)) {
                if (record(std::format("fn '{}' return type unsupported: {}", fn.debug_name, why))) return finish();
            }
            if (fn.is_ptr_return) {
                if (record(std::format("fn '{}' pointer return handled on C++ backend", fn.debug_name))) return finish();
            }
            for (const auto& l : fn.locals) {
                if (l.type.is_unknown()) continue; // cursor/temp inferred per-assign below
                if (!type_supported(l.type, why)) {
                    if (record(std::format("fn '{}' local '{}' unsupported type: {}", fn.debug_name, l.debug_name, why))) return finish();
                }
            }
            for (const auto& bb : fn.blocks) {
                for (const auto& st : bb.stmts) {
                    if (!stmt_supported(fn, st, why)) {
                        if (record(std::format("fn '{}': {}", fn.debug_name, why))) return finish();
                    }
                }
                if (!term_supported(fn, bb.terminator, why)) {
                    if (record(std::format("fn '{}': {}", fn.debug_name, why))) return finish();
                }
            }
        }

        return finish();
    }

private:
    const ir::IrProgram& hir_;
    const ir::MirProgram& mir_;
    const build::BuildPlan& plan_;
    bool collect_all_ = false;
    std::vector<std::string> reasons_{};
    std::unordered_set<std::string> seen_reasons_{};
    std::unordered_set<std::uint32_t> checking_types_{};

    [[nodiscard]] auto type_supported(frontend::TypeId tid, std::string& why) -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return true;
        if (!checking_types_.insert(tid.index).second) return true;
        const auto& tt = mir_.cf_types->type_table;
        const auto& td = tt.get(tid);
        bool ok = false;
        switch (td.kind) {
            case frontend::TypeKind::Void:
            case frontend::TypeKind::Never:
            case frontend::TypeKind::Bool:
            case frontend::TypeKind::Int8:
            case frontend::TypeKind::Int16:
            case frontend::TypeKind::Int32:
            case frontend::TypeKind::Int64:
            case frontend::TypeKind::Uint8:
            case frontend::TypeKind::Uint16:
            case frontend::TypeKind::Uint32:
            case frontend::TypeKind::Uint64:
            case frontend::TypeKind::Isize:
            case frontend::TypeKind::Usize:
            case frontend::TypeKind::Float32:
            case frontend::TypeKind::Float64:
            case frontend::TypeKind::Str:
            case frontend::TypeKind::Byte:
            case frontend::TypeKind::Char:
            case frontend::TypeKind::Error:
                ok = true;
                break;
            case frontend::TypeKind::Slice:
            case frontend::TypeKind::SeqView:
            case frontend::TypeKind::Array:
            case frontend::TypeKind::Optional:
            case frontend::TypeKind::Fallible:
            case frontend::TypeKind::RawPtr:
            case frontend::TypeKind::MutPtr:
            case frontend::TypeKind::Borrow:
            case frontend::TypeKind::MutBorrow:
            case frontend::TypeKind::Own:
            case frontend::TypeKind::Shared:
                ok = type_supported(td.elem_type, why);
                break;
            case frontend::TypeKind::Tuple:
                ok = true;
                for (frontend::TypeId p : td.param_types) {
                    if (!type_supported(p, why)) { ok = false; break; }
                }
                break;
            case frontend::TypeKind::Function:
                ok = type_supported(td.ret_type, why);
                if (ok) {
                    for (frontend::TypeId p : td.param_types) {
                        if (!type_supported(p, why)) { ok = false; break; }
                    }
                }
                break;
            case frontend::TypeKind::Map:
                ok = type_supported(td.key_type, why) && type_supported(td.elem_type, why);
                break;
            case frontend::TypeKind::NominalStruct:
            case frontend::TypeKind::NominalEnum:
            case frontend::TypeKind::GenericInst: {
                if (td.name == "Error" || is_sqlite_conn_type(mir_.cf_types->type_table, tid) ||
                    is_json_value_type(mir_.cf_types->type_table, tid)) {
                    ok = true;
                    break;
                }
                if (is_sync_or_task_handle_type(tt, tid)) {
                    frontend::TypeId arg_t = sync_generic_arg(tt, tid);
                    ok = type_supported(arg_t, why);
                    break;
                }
                if (is_col_container_type(tt, tid)) {
                    ok = type_supported(col_arg0(tt, tid), why);
                    if (ok && (is_col_map_type(tt, tid) || is_col_sorted_map_type(tt, tid))) {
                        ok = type_supported(col_arg1(tt, tid), why);
                    }
                    break;
                }
                if (is_map_entry_type(tt, tid)) {
                    ok = type_supported(col_arg0(tt, tid), why) && type_supported(col_arg1(tt, tid), why);
                    break;
                }
                std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (is_supported_abi_named_type(td.name) ||
                    is_sync_context_type(tt, tid) ||
                    td.name == "path" || qname == "path" || qname == "fs.Path" || qname == "fs::Path" ||
                    is_http_ws_type(tt, tid, mir_.cf_types) ||
                    is_webui_app_type(tt, tid, mir_.cf_types) ||
                    is_ai_type(tt, tid, mir_.cf_types) ||
                    is_tako_type(tt, tid, mir_.cf_types) ||
                    td.name == "any" || td.name == "c_void" || td.name == "c_char" ||
                    td.name == "c_int" || td.name == "c_long" || td.name == "c_ulong" ||
                    td.name == "c_float" || td.name == "c_double") {
                    ok = true;
                } else if (find_concrete_struct(mir_, qname, td.type_args) != nullptr ||
                           find_concrete_enum(mir_, qname, td.type_args) != nullptr) {
                    ok = true;
                } else {
                    std::string resolved = ir::resolve_alias_target_name(mir_.cf_types, qname);
                    if (resolved != qname) {
                        frontend::TypeId rt = tt.from_name(resolved);
                        if (rt.is_valid() && !rt.is_unknown() && rt != tid) {
                            ok = type_supported(rt, why);
                            break;
                        }
                    }
                    why = std::format("external/unlowered type '{}'", td.name);
                }
                break;
            }
            case frontend::TypeKind::Foreign:
                if (mir_.cf_types && mir_.cf_types->has_c_interop && !mir_.cf_types->has_cpp_interop) {
                    ok = true;
                } else {
                    why = std::format("type '{}' requires C++ runtime", td.name);
                }
                break;
            default:
                why = std::format("type '{}' requires C++ runtime", td.name);
                break;
        }
        checking_types_.erase(tid.index);
        return ok;
    }

    [[nodiscard]] static auto place_supported(const ir::MirPlace& p, std::string& why) -> bool {
        for (const auto& pr : p.projections) {
            if (std::holds_alternative<ir::MirProjDowncast>(pr)) continue;
            if (std::holds_alternative<ir::MirProjField>(pr)) continue;
            if (std::holds_alternative<ir::MirProjTupleElem>(pr)) continue;
            if (std::holds_alternative<ir::MirProjIndex>(pr)) continue;
            if (std::holds_alternative<ir::MirProjDeref>(pr)) continue;
            why = "unsupported place projection";
            return false;
        }
        return true;
    }

    [[nodiscard]] auto rvalue_supported(const ir::MirRValue& rv, std::string& why) -> bool {
        return std::visit([&](const auto& r) -> bool {
            using T = std::decay_t<decltype(r)>;
            if constexpr (std::is_same_v<T, ir::MirRvOpaqueForeign>) {
                if (r.is_c_import) return true;
                why = "foreign MIR rvalue";
                return false;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakePendingClosure>) {
                why = "foreign/pending MIR rvalue";
                return false;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeContainer>) {
                const auto& tt = mir_.cf_types->type_table;
                frontend::TypeId ut = (r.target_type.is_valid() && tt.get(r.target_type).kind == frontend::TypeKind::Fallible)
                    ? tt.unwrap_fallible(r.target_type) : r.target_type;
                if ((r.kind == ir::IrMakeKind::UserCtor || r.kind == ir::IrMakeKind::StdlibCtor) &&
                    (is_sync_channel_type(tt, r.target_type) ||
                     is_sync_mutex_type(tt, r.target_type) ||
                     is_sync_atomic_type(tt, r.target_type) ||
                     is_http_router_type(tt, ut, mir_.cf_types) ||
                     is_http_server_type(tt, ut, mir_.cf_types) ||
                     is_ws_server_type(tt, ut, mir_.cf_types) ||
                     is_webui_app_type(tt, ut, mir_.cf_types) ||
                     is_ai_agent_type(tt, ut, mir_.cf_types) ||
                     is_ai_mcp_type(tt, ut, mir_.cf_types))) {
                    return true;
                }
                if (r.kind == ir::IrMakeKind::Set || r.kind == ir::IrMakeKind::Map ||
                    r.kind == ir::IrMakeKind::SortedSet || r.kind == ir::IrMakeKind::SortedMap ||
                    r.kind == ir::IrMakeKind::PriorityQueue || r.kind == ir::IrMakeKind::MinQueue ||
                    r.kind == ir::IrMakeKind::Deque) {
                    return true;
                }
                if (r.kind == ir::IrMakeKind::StdlibCtor && r.args.empty() && ut.is_valid() && !ut.is_unknown()) {
                    const auto& utd = tt.get(ut);
                    std::string_view qn = utd.base_name.empty() ? std::string_view(utd.name) : std::string_view(utd.base_name);
                    if (find_concrete_struct(mir_, qn, utd.type_args) != nullptr) return true;
                }
                if (r.kind != ir::IrMakeKind::Slice && r.kind != ir::IrMakeKind::Array &&
                    r.kind != ir::IrMakeKind::Own && r.kind != ir::IrMakeKind::Shared) {
                    why = "container make requires C++ collection runtime";
                    return false;
                }
                return true;
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeStruct>) {
                (void)r;
                return true;
            } else if constexpr (std::is_same_v<T, ir::MirRvCursorInit> ||
                                 std::is_same_v<T, ir::MirRvCursorNext>) {
                switch (r.kind) {
                    case ir::IrForKind::Slice:
                    case ir::IrForKind::Array:
                    case ir::IrForKind::StrRunes:
                    case ir::IrForKind::Range:
                    case ir::IrForKind::Channel:
                    case ir::IrForKind::MapKV:
                    case ir::IrForKind::Set:
                    case ir::IrForKind::Deque:
                    case ir::IrForKind::WhileCond:
                    case ir::IrForKind::UnwrapOptOrChan:
                        return true;
                    default:
                        why = "collection/channel cursor requires C++ runtime";
                        return false;
                }
            } else if constexpr (std::is_same_v<T, ir::MirRvMakeClosure>) {
                if (r.closure_id >= mir_.closure_envs.size()) {
                    why = "invalid closure id";
                    return false;
                }
                return true;
            } else {
                (void)r;
                return true;
            }
        }, rv);
    }

    [[nodiscard]] auto stmt_supported(const ir::MirFn&, const ir::MirStmt& st, std::string& why) -> bool {
        return std::visit([&](const auto& s) -> bool {
            using T = std::decay_t<decltype(s)>;
            if constexpr (std::is_same_v<T, ir::MirStmtAssign>) {
                return place_supported(s.place, why) && rvalue_supported(s.rvalue, why);
            } else if constexpr (std::is_same_v<T, ir::MirStmtStorageLive> ||
                                 std::is_same_v<T, ir::MirStmtStorageDead> ||
                                 std::is_same_v<T, ir::MirStmtFmtAppendLit> ||
                                 std::is_same_v<T, ir::MirStmtFmtAppendVal> ||
                                 std::is_same_v<T, ir::MirStmtDrop> ||
                                 std::is_same_v<T, ir::MirStmtAsyncScopeOp>) {
                return true;
            } else {
                why = "unsupported statement (foreign / pending)";
                return false;
            }
        }, st);
    }

public:
    [[nodiscard]] auto resolve_method_fn(const ir::MirCallMethod& cm) const -> const ir::MirFn* {
        if (!cm.owner_type.is_valid()) return nullptr;
        frontend::TypeId ot = cm.owner_type;
        const auto& tt = mir_.cf_types->type_table;
        while (ot.is_valid() && !ot.is_unknown()) {
            const auto& k = tt.get(ot).kind;
            if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                k == frontend::TypeKind::Borrow || k == frontend::TypeKind::MutBorrow) {
                ot = tt.get(ot).elem_type;
                continue;
            }
            break;
        }
        if (!ot.is_valid()) return nullptr;
        const auto& od = tt.get(ot);
        std::string_view raw_owner = od.base_name.empty() ? std::string_view(od.name) : std::string_view(od.base_name);
        std::string resolved_owner = ir::resolve_alias_target_name(mir_.cf_types, raw_owner);
        std::string owner_short = frontend::CheckedFile::strip_pkg_mangle(resolved_owner);
        if (auto dot = owner_short.rfind('.'); dot != std::string::npos) {
            owner_short = owner_short.substr(dot + 1);
        }
        std::vector<frontend::TypeId> targs = cm.type_args;
        if (targs.empty() && od.kind == frontend::TypeKind::GenericInst) targs = od.type_args;

        if (!targs.empty()) {
            std::string cand_sym = "cfire_method_" + owner_short + "_" + cm.name;
            for (const auto& inst : mir_.mono_instances) {
                if (!inst.is_fn || inst.type_args != targs) continue;
                std::string_view orig = mir_.sym_name(inst.origin_sym);
                if (orig == cand_sym || orig == (owner_short + "." + cm.name)) {
                    if (const auto* f = find_fn_by_sym(mir_, inst.instance_sym)) return f;
                }
            }
        }
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.debug_name != cm.name || !fn.receiver_local) continue;
            if (*fn.receiver_local < fn.locals.size()) {
                const auto& rd = tt.get(fn.locals[*fn.receiver_local].type);
                std::string_view rn = rd.base_name.empty() ? std::string_view(rd.name) : std::string_view(rd.base_name);
                std::string r_res = ir::resolve_alias_target_name(mir_.cf_types, rn);
                std::string rs = frontend::CheckedFile::strip_pkg_mangle(r_res);
                if (rs == owner_short || r_res == resolved_owner || rn == raw_owner) return &fn;
            }
        }
        return nullptr;
    }

private:
    [[nodiscard]] static auto is_builtin_method_receiver(const frontend::TypeTable& tt, frontend::TypeId t) -> bool {
        if (!t.is_valid() || t.is_unknown()) return false;
        const auto& td = tt.get(t);
        switch (td.kind) {
            case frontend::TypeKind::Bool:
            case frontend::TypeKind::Int8:
            case frontend::TypeKind::Int16:
            case frontend::TypeKind::Int32:
            case frontend::TypeKind::Int64:
            case frontend::TypeKind::Isize:
            case frontend::TypeKind::Uint8:
            case frontend::TypeKind::Uint16:
            case frontend::TypeKind::Uint32:
            case frontend::TypeKind::Uint64:
            case frontend::TypeKind::Usize:
            case frontend::TypeKind::Byte:
            case frontend::TypeKind::Float32:
            case frontend::TypeKind::Float64:
            case frontend::TypeKind::Char:
            case frontend::TypeKind::Str:
            case frontend::TypeKind::Slice:
            case frontend::TypeKind::SeqView:
            case frontend::TypeKind::Array:
            case frontend::TypeKind::Optional:
            case frontend::TypeKind::Fallible:
            case frontend::TypeKind::Error:
            case frontend::TypeKind::RawPtr:
            case frontend::TypeKind::MutPtr:
                return true;
            case frontend::TypeKind::NominalStruct:
                return td.name == "Error" || td.name == "cfire::Error" || td.name == "core::Error" ||
                       td.name == "path" || td.name == "fs.Path" || td.name == "fs::Path";
            default:
                return false;
        }
    }

    [[nodiscard]] auto term_supported(const ir::MirFn& fn, const ir::MirTerminator& tm, std::string& why) -> bool {
        if (std::holds_alternative<ir::MirTermCall>(tm)) {
            const auto& mc = std::get<ir::MirTermCall>(tm);
            return std::visit([&](const auto& c) -> bool {
                using C = std::decay_t<decltype(c)>;
                if constexpr (std::is_same_v<C, ir::MirCallDirect>) {
                    if (const ir::MirFn* dfn = find_fn_by_sym(mir_, c.sym)) {
                        if (dfn->is_generic_template) {
                            why = std::format("direct call to un-monomorphized generic template '{}'", dfn->debug_name);
                            return false;
                        }
                        return true;
                    }
                    std::string_view sn = mir_.sym_name(c.sym);
                    if (is_supported_abi_intrinsic(sn) || is_scalar_ctor_name(sn) ||
                        sn == "cfire::sqlite::open" || sn == "cfire::sqlite::open_encrypted" ||
                        sn == "cfire::json::parse" || sn == "cfire::json::parse_strict" || sn == "cfire::json::stringify" ||
                        sn == "cfire::json::schema" || sn == "cfire::json::parse_dynamic" ||
                        sn == "cfire::json::stringify_dynamic" || sn == "cfire::json::escape_string" ||
                        sn == "cfire::char_from_u32" || sn == "cfire::str_from_utf8" || sn == "cfire::str_from_utf8_lossy" || sn == "cfire::str_from_bytes_unchecked" ||
                        (sn == "cfire::bm::join" && !mc.args.empty()) ||
                        is_http_ws_direct_fn(mir_.cf_types, sn) ||
                        is_webui_direct_fn(mir_.cf_types, sn) ||
                        is_ai_direct_fn(mir_.cf_types, sn) ||
                        is_tako_direct_fn(mir_.cf_types, sn)) return true;
                    why = std::format("direct call to external/C++ symbol '{}'", sn);
                    return false;
                } else if constexpr (std::is_same_v<C, ir::MirCallMethod>) {
                    if (resolve_method_fn(c) != nullptr) return true;
                    const auto& tt = mir_.cf_types->type_table;
                    frontend::TypeId ot = c.owner_type;
                    if ((!ot.is_valid() || ot.is_unknown()) && c.receiver) {
                        ot = std::visit([&](const auto& x) -> frontend::TypeId {
                            using T = std::decay_t<decltype(x)>;
                            if constexpr (std::is_same_v<T, ir::MirOpCopy> || std::is_same_v<T, ir::MirOpMove> ||
                                          std::is_same_v<T, ir::MirOpBorrow> || std::is_same_v<T, ir::MirOpMutBorrow>) {
                                if (x.local < fn.locals.size()) return fn.locals[x.local].type;
                            } else if constexpr (std::is_same_v<T, ir::MirConstStr>) {
                                return frontend::TypeId::Str();
                            } else if constexpr (std::is_same_v<T, ir::MirConstInt>) {
                                if (auto uv = parse_mir_const_int_u64(x.value); uv && *uv > static_cast<std::uint64_t>(INT64_MAX)) {
                                    return frontend::TypeId::Uint64();
                                }
                                return frontend::TypeId::Int64();
                            } else if constexpr (std::is_same_v<T, ir::MirConstFloat>) {
                                return frontend::TypeId::Float64();
                            } else if constexpr (std::is_same_v<T, ir::MirConstChar>) {
                                return frontend::TypeId::Char();
                            } else if constexpr (std::is_same_v<T, ir::MirConstBool>) {
                                return frontend::TypeId::Bool();
                            } else if constexpr (std::is_same_v<T, ir::MirConstByte>) {
                                return frontend::TypeId::Uint8();
                            }
                            return frontend::TypeId::Unknown();
                        }, *c.receiver);
                    }
                    if (ot.is_valid() && !ot.is_unknown() && tt.get(ot).kind == frontend::TypeKind::Own && c.name == "release") {
                        return true;
                    }
                    while (ot.is_valid() && !ot.is_unknown()) {
                        const auto k = tt.get(ot).kind;
                        if (k == frontend::TypeKind::Own || k == frontend::TypeKind::Shared ||
                            k == frontend::TypeKind::Borrow || k == frontend::TypeKind::MutBorrow) {
                            ot = tt.get(ot).elem_type;
                            continue;
                        }
                        break;
                    }
                    if (is_sqlite_conn_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kSqliteMethods = {
                            "close", "exec", "exec_script", "query", "query_scalar_i64", "query_scalar_f64", "query_scalar_str",
                            "user_version", "set_user_version", "load_extension", "has_cipher_support",
                            "apply_key", "rekey"
                        };
                        if (kSqliteMethods.contains(c.name)) return true;
                    }
                    if (is_json_value_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kJsonMethods = {
                            "is_null", "is_bool", "is_int", "is_float", "is_number",
                            "is_string", "is_array", "is_object",
                            "as_bool", "as_int", "as_float", "as_str", "as_array",
                            "get", "at", "size", "length", "keys"
                        };
                        if (kJsonMethods.contains(c.name)) return true;
                    }
                    if (is_sync_channel_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kChanMethods = {
                            "send", "recv", "try_recv", "recv_timeout", "recv_ctx",
                            "length", "len", "size", "close"
                        };
                        if (kChanMethods.contains(c.name)) return true;
                    }
                    if (is_sync_mutex_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kMutexMethods = {
                            "lock", "try_lock", "unlock", "get", "set", "with_lock"
                        };
                        if (kMutexMethods.contains(c.name)) return true;
                    }
                    if (is_sync_mutex_guard_type(tt, ot)) {
                        if (c.name == "get" || c.name == "set") return true;
                    }
                    if (is_sync_atomic_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kAtomicMethods = {
                            "load", "store", "add", "sub", "fetch_add", "fetch_sub", "cas"
                        };
                        if (kAtomicMethods.contains(c.name)) return true;
                    }
                    if (is_async_task_type(tt, ot)) {
                        if (c.name == "join") return true;
                    }
                    if (is_col_set_type(tt, ot) || is_col_sorted_set_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kSetMethods = {
                            "insert", "upsert", "contains", "remove", "length", "len", "size", "is_empty",
                            "clear", "extend", "union", "intersection", "difference", "symmetric_difference",
                            "is_subset", "is_superset", "is_disjoint", "to_slice", "first", "last"
                        };
                        if (kSetMethods.contains(c.name)) return true;
                    }
                    if (is_col_map_type(tt, ot) || is_col_sorted_map_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kMapMethods = {
                            "contains", "get", "insert", "upsert", "remove", "keys", "values", "entries",
                            "length", "len", "size", "is_empty", "clear", "first", "last"
                        };
                        if (kMapMethods.contains(c.name)) return true;
                    }
                    if (is_col_pq_type(tt, ot) || is_col_minq_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kPqMethods = {
                            "push", "peek", "top", "pop", "length", "len", "size", "is_empty", "clear"
                        };
                        if (kPqMethods.contains(c.name)) return true;
                    }
                    if (is_col_deque_type(tt, ot)) {
                        static const std::unordered_set<std::string_view> kDequeMethods = {
                            "push_back", "push_front", "pop_back", "pop_front",
                            "front", "back", "get", "length", "len", "size", "is_empty", "clear"
                        };
                        if (kDequeMethods.contains(c.name)) return true;
                    }
                    if (is_http_request_type(tt, ot, mir_.cf_types)) {
                        if (c.name == "param" || c.name == "query" || c.name == "header") return true;
                    }
                    if (is_http_response_type(tt, ot, mir_.cf_types)) {
                        if (c.name == "set_header" || c.name == "text" || c.name == "json" ||
                            c.name == "html" || c.name == "redirect") return true;
                    }
                    if (is_http_router_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kRouterMethods = {
                            "make", "get", "post", "put", "delete_", "patch", "all",
                            "ws", "dispatch", "use", "not_found"
                        };
                        if (kRouterMethods.contains(c.name)) return true;
                    }
                    if (is_http_server_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kHttpSrvMethods = {
                            "make", "set_limits", "enable_tls_files", "enable_tls_pem",
                            "serve_once", "listen_and_serve", "serve_in_background",
                            "port", "is_tls", "websocket_sessions", "stop"
                        };
                        if (kHttpSrvMethods.contains(c.name)) return true;
                    }
                    if (is_ws_conn_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kWsConnMethods = {
                            "send_text", "send_binary", "recv_text", "recv_binary",
                            "ping", "pong", "set_timeout_ms", "set_max_frame_size",
                            "close", "is_open", "is_tls"
                        };
                        if (kWsConnMethods.contains(c.name)) return true;
                    }
                    if (is_ws_server_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kWsSrvMethods = {
                            "make", "accept", "set_limits", "port", "is_tls",
                            "enable_tls_files", "enable_tls_pem", "sessions",
                            "serve_once", "listen_and_serve", "serve_in_background", "stop"
                        };
                        if (kWsSrvMethods.contains(c.name)) return true;
                    }
                    if (is_webui_app_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kWebuiMethods = {
                            "make", "bind", "bind_async", "bind_action", "bind_action_async", "bind_raw",
                            "on", "emit", "emit_bytes", "clear_history", "set_max_history",
                            "clipboard_set", "clipboard_set_secret", "is_clipboard_concealed",
                            "clipboard_get", "monospace_fonts", "set_icon", "set_tray",
                            "add_tray_item", "tray_shown", "set_tray_item_title",
                            "hide_window", "show_window", "set_hide_on_close", "add_menu_item",
                            "set_state", "get_state", "set_html", "embed_asset", "serve_dir", "eval",
                            "set_title", "set_size", "set_min_size", "set_max_size",
                            "set_frameless", "set_transparent", "set_dark_mode", "set_always_on_top",
                            "set_devtools", "devtools_enabled", "set_context_menu", "context_menu_enabled",
                            "set_browser_keys", "browser_keys_enabled", "set_autofill", "autofill_enabled",
                            "fullscreen", "set_fullscreen", "is_fullscreen", "minimize", "maximize", "center",
                            "open_file_dialog", "save_file_dialog", "allow_navigation_origin", "initial_url",
                            "call_rpc", "dispatch_event", "resolve_asset_mime", "emitted_events_count",
                            "last_emitted_payload", "last_emitted_topic", "run_webview_test",
                            "run", "quit", "close", "handle_ipc", "resolve_asset_content",
                            "title", "icon", "menu_items_count", "has_tray", "tray_tooltip",
                            "tray_items_count", "is_window_hidden", "hide_on_close",
                            "native_window_handle", "native_webview_handle",
                            "native_controller_handle", "native_view_controller_handle"
                        };
                        if (kWebuiMethods.contains(c.name)) return true;
                    }
                    if (is_ai_client_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kAiClientMethods = {
                            "set_model", "model", "ask", "ask_with_file", "chat", "chat_with_tools", "stream",
                            "generate_struct", "generate_struct_once", "generate_struct_from_file",
                            "embed", "embed_image", "ocr", "detect_language"
                        };
                        if (kAiClientMethods.contains(c.name)) return true;
                    }
                    if (is_ai_agent_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kAiAgentMethods = {
                            "make", "add_tool", "register_tool", "register_tool_action", "use_mcp",
                            "set_max_steps", "set_max_retries", "max_steps", "max_retries",
                            "run", "run_messages", "run_struct", "run_struct_validated", "history", "clear_history"
                        };
                        if (kAiAgentMethods.contains(c.name)) return true;
                    }
                    if (is_ai_mcp_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kAiMcpMethods = {
                            "make", "add_tool", "register_tool", "register_tool_action",
                            "handle_jsonrpc", "serve_stdio"
                        };
                        if (kAiMcpMethods.contains(c.name)) return true;
                    }
                    if (is_tako_method_receiver_type(tt, ot, mir_.cf_types)) {
                        static const std::unordered_set<std::string_view> kTakoMethods = {
                            "CreateBucket", "PutObject", "GetObject", "CreateQueue", "SendMessage", "ReceiveMessages",
                            "ctx", "sign_in", "set_secret", "drain", "drain_queues", "set_host", "advance",
                            "advance_cron", "fail_next", "clear_faults", "close", "request",
                            "host", "header", "req_header", "user", "now_unix", "log_info",
                            "path_string", "query_string", "query_bool", "query_i64", "query_f64",
                            "form_string", "header_string",
                            "get", "put", "remove", "del", "delete_entity", "query", "tx",
                            "where", "order_by", "limit", "all",
                            "signed_url", "path", "read_file", "write_file",
                            "publish", "start", "set", "with_lease", "value", "inc", "observe"
                        };
                        if (kTakoMethods.contains(c.name)) return true;
                    }
                    if (ot.is_valid() && !ot.is_unknown() && c.name == "to_string" &&
                        (tt.get(ot).kind == frontend::TypeKind::NominalEnum ||
                         find_concrete_enum(mir_, tt.get(ot).base_name.empty() ? std::string_view(tt.get(ot).name) : std::string_view(tt.get(ot).base_name), tt.get(ot).type_args) != nullptr)) {
                        return true;
                    }
                    if (is_builtin_method_receiver(tt, ot) && is_supported_builtin_method_name(c.name, false)) return true;
                    why = std::format("unsupported method '.{}'", c.name);
                    return false;
                } else if constexpr (std::is_same_v<C, ir::MirCallBuiltin>) {
                    if (is_supported_builtin_op(c)) return true;
                    why = std::format("unsupported builtin '{}'", c.name);
                    return false;
                } else if constexpr (std::is_same_v<C, ir::MirCallClosure>) {
                    return true;
                } else if constexpr (std::is_same_v<C, ir::MirCallForeign>) {
                    if (c.is_c_import) return true;
                    why = "foreign C++ call";
                    return false;
                } else {
                    why = "foreign C++ call";
                    return false;
                }
            }, mc.callee);
        }
        return true;
    }
};

