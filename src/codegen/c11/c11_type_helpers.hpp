    [[nodiscard]] auto find_user_drop_fn_for_struct(const ir::MirStructMeta* sm) const -> const ir::MirFn* {
        if (!sm || !sm->has_drop) return nullptr;
        std::string_view sm_sym = mir_.sym_name(sm->struct_sym);
        std::string sm_stripped = frontend::CheckedFile::strip_pkg_mangle(sm->name);
        const ir::MirFn* fallback = nullptr;
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template || fn.debug_name != "drop" || !fn.receiver_local) continue;
            if (*fn.receiver_local < fn.locals.size()) {
                frontend::TypeId rt = fn.locals[*fn.receiver_local].type;
                const auto& rd = tt_.get(rt);
                std::string rname = (rd.kind == frontend::TypeKind::GenericInst && !rd.base_name.empty())
                                        ? rd.base_name
                                        : rd.name;
                if (rname == sm->name || rname == sm_sym) return &fn;
                std::string rs = frontend::CheckedFile::strip_pkg_mangle(rname);
                if (!fallback && (rs == sm->name || rs == sm_stripped)) fallback = &fn;
            }
        }
        return fallback;
    }

    void emit_drop_stmt_body(std::ostringstream& out, frontend::TypeId tid, const std::string& ptr_expr) {
        if (!tid.is_valid() || tid.is_unknown()) return;
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Str) {
            out << std::format("    cfire_owned_str_free({});\n", ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el = td.elem_type.is_valid() ? td.elem_type : frontend::TypeId::Int64();
            std::string ec = c_type_name(el);
            if (type_needs_drop(el)) {
                std::string edrop = ensure_type_helpers(el);
                out << std::format("    if (({}).ptr && ({}).cap > 0) {{\n", "*" + ptr_expr, "*" + ptr_expr);
                out << std::format("        {}* _elems = ({}*)({})->ptr;\n", ec, ec, ptr_expr);
                out << std::format("        for (size_t _di = 0; _di < ({})->len; ++_di) {{ {}(&_elems[_di]); }}\n", ptr_expr, edrop);
                out << "    }\n";
            }
            out << std::format("    cfire_c11_vec_free_elems({}, sizeof({}), _Alignof({}));\n", ptr_expr, ec, ec);
            return;
        }
        if (td.kind == frontend::TypeKind::Map) {
            out << std::format("    if (*({})) {{ cfire_col_map_free(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_error_type(tid)) {
            out << std::format("    cfire_error_free({});\n", ptr_expr);
            return;
        }
        if (is_sqlite_conn_type(tt_, tid)) {
            out << std::format("    if (({})->db) {{ cfire_sqlite_close(({})->db); ({})->db = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_json_value_type(tt_, tid)) {
            out << std::format("    cfire_json_release({});\n", ptr_expr);
            return;
        }
        if (is_sync_channel_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_chan_release(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_sync_mutex_type(tt_, tid)) {
            frontend::TypeId el = sync_generic_arg(tt_, tid);
            if (el.is_void()) {
                out << std::format("    if (*({})) {{ cfire_mutex_release(*({})); *({}) = NULL; }}\n",
                    ptr_expr, ptr_expr, ptr_expr);
            } else {
                out << std::format("    if (*({})) {{ cfire_mutex_box_release(*({})); *({}) = NULL; }}\n",
                    ptr_expr, ptr_expr, ptr_expr);
            }
            return;
        }
        if (is_sync_mutex_guard_type(tt_, tid)) {
            out << std::format("    if (({})->box) {{ cfire_mutex_box_unlock(({})->box); cfire_mutex_box_release(({})->box); ({})->box = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_sync_atomic_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_atomic_release(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_async_task_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_async_task_release(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_col_set_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_col_set_free(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_col_map_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_col_map_free(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_col_sorted_set_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_col_sorted_set_free(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_col_sorted_map_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_col_sorted_map_free(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_col_pq_type(tt_, tid) || is_col_minq_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_col_pq_free(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_col_deque_type(tt_, tid)) {
            out << std::format("    if (*({})) {{ cfire_col_deque_free(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_http_router_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    if (*({})) {{ cfire_http_router_release(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_http_server_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    if (*({})) {{ cfire_http_server_destroy(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_ws_conn_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    if (*({})) {{ cfire_ws_conn_destroy(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_ws_server_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    if (*({})) {{ cfire_ws_server_destroy(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_webui_app_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    if (*({})) {{ cfire_webui_app_release(*({})); *({}) = NULL; }}\n",
                ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_ai_client_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    if (*({})) {{ cfire_ai_client_release(*({})); *({}) = NULL; }}\n", ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_ai_agent_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    if (*({})) {{ cfire_ai_agent_release(*({})); *({}) = NULL; }}\n", ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_ai_mcp_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    if (*({})) {{ cfire_ai_mcp_release(*({})); *({}) = NULL; }}\n", ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_ai_attachment_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_ai_attachment_val_free({});\n", ptr_expr); return; }
        if (is_ai_tool_call_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_ai_tool_call_val_free({});\n", ptr_expr); return; }
        if (is_ai_message_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_ai_message_val_free({});\n", ptr_expr); return; }
        if (is_ai_tool_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_ai_tool_val_free({});\n", ptr_expr); return; }
        if (is_ai_chat_response_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_ai_chat_response_val_free({});\n", ptr_expr); return; }
        if (is_ai_doc_section_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_ai_doc_section_val_free({});\n", ptr_expr); return; }
        if (is_ai_document_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_ai_document_val_free({});\n", ptr_expr); return; }
        if (is_ai_zip_entry_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_ai_zip_entry_val_free({});\n", ptr_expr); return; }
        if (is_tako_type(tt_, tid, mir_.cf_types)) {
            if (is_tako_named_handle_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->name);\n", ptr_expr); return; }
            if (is_tako_tx_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->entity_name);\n", ptr_expr); return; }
            if (is_tako_query_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_query_free({});\n", ptr_expr); return; }
            if (is_tako_disk_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_disk_free({});\n", ptr_expr); return; }
            if (is_tako_testapp_type(tt_, tid, mir_.cf_types)) { out << std::format("    if (*({})) {{ cfire_tako_testapp_release(*({})); *({}) = NULL; }}\n", ptr_expr, ptr_expr, ptr_expr); return; }
            if (is_tako_s3_type(tt_, tid, mir_.cf_types)) { out << std::format("    if (*({})) {{ cfire_tako_s3_release(*({})); *({}) = NULL; }}\n", ptr_expr, ptr_expr, ptr_expr); return; }
            if (is_tako_sqs_type(tt_, tid, mir_.cf_types)) { out << std::format("    if (*({})) {{ cfire_tako_sqs_release(*({})); *({}) = NULL; }}\n", ptr_expr, ptr_expr, ptr_expr); return; }
            if (is_tako_s3_object_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_s3_object_free({});\n", ptr_expr); return; }
            if (is_tako_sqs_msg_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_sqs_message_free({});\n", ptr_expr); return; }
            if (is_tako_ctx_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_ctx_free({});\n", ptr_expr); return; }
            if (is_tako_user_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_user_free({});\n", ptr_expr); return; }
            if (is_tako_http_req_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_http_req_free({});\n", ptr_expr); return; }
            if (is_tako_http_res_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_http_res_free({});\n", ptr_expr); return; }
            if (is_tako_blob_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_blob_free({});\n", ptr_expr); return; }
            if (is_tako_webhook_req_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_webhook_req_free({});\n", ptr_expr); return; }
            if (is_tako_html_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->raw);\n", ptr_expr); return; }
            if (is_tako_bucket_event_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->key); cfire_owned_str_free(&({})->content_type);\n", ptr_expr, ptr_expr); return; }
            if (is_tako_site_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_site_free({});\n", ptr_expr); return; }
            if (is_tako_service_opts_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_tako_service_opts_free({});\n", ptr_expr); return; }
            if (is_tako_route_opts_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->allow); cfire_owned_str_free(&({})->tool);\n", ptr_expr, ptr_expr); return; }
            if (is_tako_cron_opts_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->timezone);\n", ptr_expr); return; }
            if (is_tako_site_opts_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->build); cfire_owned_str_free(&({})->build_out);\n", ptr_expr, ptr_expr); return; }
            if (is_tako_mount_opts_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->policy);\n", ptr_expr); return; }
            if (is_tako_serve_opts_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->auth_providers); cfire_owned_str_free(&({})->site_dir);\n", ptr_expr, ptr_expr); return; }
            if (is_tako_disk_opts_type(tt_, tid, mir_.cf_types)) { out << std::format("    cfire_owned_str_free(&({})->size_limit);\n", ptr_expr); return; }
            return;
        }
        if (is_http_request_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    cfire_http_request_val_free({});\n", ptr_expr);
            return;
        }
        if (is_http_response_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    cfire_http_response_val_free({});\n", ptr_expr);
            return;
        }
        if (is_http_sse_event_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    cfire_owned_str_free(&({})->event);\n"
                               "    cfire_owned_str_free(&({})->data);\n"
                               "    cfire_owned_str_free(&({})->id);\n", ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_http_ws_tls_config_type(tt_, tid, mir_.cf_types)) {
            out << std::format("    cfire_owned_str_free(&({})->cert_file);\n"
                               "    cfire_owned_str_free(&({})->key_file);\n"
                               "    cfire_owned_str_free(&({})->cert_pem);\n"
                               "    cfire_owned_str_free(&({})->key_pem);\n", ptr_expr, ptr_expr, ptr_expr, ptr_expr);
            return;
        }
        if (is_map_entry_type(tt_, tid)) {
            frontend::TypeId kt = col_arg0(tt_, tid);
            frontend::TypeId vt = col_arg1(tt_, tid);
            if (type_needs_drop(kt)) {
                std::string kh = ensure_type_helpers(kt);
                out << std::format("    {}(&({})->key);\n", kh, ptr_expr);
            }
            if (type_needs_drop(vt)) {
                std::string vh = ensure_type_helpers(vt);
                out << std::format("    {}(&({})->value);\n", vh, ptr_expr);
            }
            return;
        }
        if (td.kind == frontend::TypeKind::Function) {
            out << std::format("    if (({})->drop) ({})->drop(({})->ctx);\n", ptr_expr, ptr_expr, ptr_expr);
            out << std::format("    memset({}, 0, sizeof(*{}));\n", ptr_expr, ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Optional) {
            if (type_needs_drop(td.elem_type)) {
                std::string ih = ensure_type_helpers(td.elem_type);
                out << std::format("    if (({})->has_val) {{ {}(&({})->value); }}\n", ptr_expr, ih, ptr_expr);
            }
            out << std::format("    memset({}, 0, sizeof(*{}));\n", ptr_expr, ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Fallible) {
            out << std::format("    if (({})->is_ok) {{\n", ptr_expr);
            if (td.elem_type.is_valid() && !td.elem_type.is_void() && type_needs_drop(td.elem_type)) {
                std::string oh = ensure_type_helpers(td.elem_type);
                out << std::format("        {}(&({})->data.ok);\n", oh, ptr_expr);
            }
            out << "    } else {\n";
            out << std::format("        cfire_error_free(&({})->data.err);\n", ptr_expr);
            out << "    }\n";
            out << std::format("    memset({}, 0, sizeof(*{}));\n", ptr_expr, ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (type_needs_drop(td.param_types[i])) {
                    std::string fh = ensure_type_helpers(td.param_types[i]);
                    out << std::format("    {}(&({})->_{});\n", fh, ptr_expr, i);
                }
            }
            return;
        }
        if (td.kind == frontend::TypeKind::Array && type_needs_drop(td.elem_type)) {
            std::string eh = ensure_type_helpers(td.elem_type);
            out << std::format("    for (size_t _ai = 0; _ai < {}u; ++_ai) {{ {}(&({})->data[_ai]); }}\n",
                std::max<std::size_t>(1, td.array_len), eh, ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Own) {
            std::string ec = c_type_name(td.elem_type);
            out << std::format("    if (*{}) {{\n", ptr_expr);
            if (td.elem_type.is_valid() && type_needs_drop(td.elem_type)) {
                std::string edrop = ensure_type_helpers(td.elem_type);
                out << std::format("        {}(*{});\n", edrop, ptr_expr);
            }
            out << std::format("        cfire_free(*{}, sizeof({}), _Alignof({}));\n", ptr_expr, ec, ec);
            out << std::format("        *{} = NULL;\n    }}\n", ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::Shared) {
            std::string shs = shared_struct_name(tid);
            out << std::format("    if (*{}) {{\n", ptr_expr);
            out << std::format("        if (cfire_arc_release(&(*{})->rc)) {{\n", ptr_expr);
            if (td.elem_type.is_valid() && type_needs_drop(td.elem_type)) {
                std::string edrop = ensure_type_helpers(td.elem_type);
                out << std::format("            {}(&(*{})->val);\n", edrop, ptr_expr);
            }
            out << std::format("            cfire_free(*{}, sizeof({}), _Alignof({}));\n", ptr_expr, shs, shs);
            out << "        }\n";
            out << std::format("        *{} = NULL;\n    }}\n", ptr_expr);
            return;
        }
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst ||
            td.kind == frontend::TypeKind::NominalEnum) {
            if (td.name == "abi.OwnedStr") { out << std::format("    cfire_owned_str_free({});\n", ptr_expr); return; }
            if (td.name == "abi.OwnedBytes") { out << std::format("    cfire_owned_bytes_free({});\n", ptr_expr); return; }
            if (td.name == "abi.StrViews") {
                out << std::format("    cfire_c11_vec_free_elems({}, sizeof(cfire_str_view), _Alignof(cfire_str_view));\n", ptr_expr);
                return;
            }
            if (td.name == "abi.Error" || td.name == "Error") { out << std::format("    cfire_error_free({});\n", ptr_expr); return; }
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* em = resolve_enum_meta(tid)) {
                if (em->is_tagged_union) {
                    out << std::format("    switch (({})->tag) {{\n", ptr_expr);
                    for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                        const auto& v = em->variants[vi];
                        bool vdrop = false;
                        for (frontend::TypeId pt : v.payload_types) if (type_needs_drop(pt)) vdrop = true;
                        if (!vdrop) continue;
                        out << std::format("        case {}: {{\n", vi);
                        for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                            if (type_needs_drop(v.payload_types[pi])) {
                                std::string ph = ensure_type_helpers(v.payload_types[pi]);
                                out << std::format("            {}(&({})->payload.v{}._{});\n", ph, ptr_expr, vi, pi);
                            }
                        }
                        out << "            break;\n        }\n";
                    }
                    out << "        default: break;\n    }\n";
                }
            } else if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                if (const auto* dfn = find_user_drop_fn_for_struct(sm)) {
                    out << std::format("    {}({});\n", fn_c_name_.at(dfn->sym), ptr_expr);
                }
                for (const auto& f : sm->fields) {
                    if (type_needs_drop(f.type)) {
                        std::string fh = ensure_type_helpers(f.type);
                        out << std::format("    {}(&({})->{});\n", fh, ptr_expr, c_ident(f.name));
                    }
                }
            }
        }
    }

    [[nodiscard]] auto resolve_enum_meta(frontend::TypeId tid) const -> const ir::MirEnumMeta* {
        if (!tid.is_valid() || tid.is_unknown()) return nullptr;
        const auto& td = tt_.get(tid);
        if (td.kind != frontend::TypeKind::NominalEnum &&
            td.kind != frontend::TypeKind::NominalStruct &&
            td.kind != frontend::TypeKind::GenericInst) {
            return nullptr;
        }
        std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
        if (find_concrete_struct(mir_, qn, td.type_args) != nullptr) return nullptr;
        return find_concrete_enum(mir_, qn, td.type_args);
    }

    std::ostringstream deferred_helpers_{};

    [[nodiscard]] auto ensure_fn_closure_wrapper(ir::SymId sym) -> std::string {
        const ir::MirFn* tfn = find_fn_by_sym(mir_, sym);
        std::string fn_c = fn_c_name_.contains(sym) ? fn_c_name_.at(sym) : c_ident(mir_.sym_name(sym));
        if (!tfn) {
            return fn_c;
        }
        if (tfn->is_lifted_closure) {
            return std::format("((cfire_closure_void){{ .fn = (void (*)(void*))({}), .ctx = NULL, .drop = NULL }})", fn_c);
        }
        std::string wname = std::format("cfire_fnwrap_{}", sym);
        if (fn_wrap_emitted_.insert(sym).second) {
            std::string ret_c = c_type_name(tfn->return_type);
            std::vector<std::string> param_decls;
            std::vector<std::string> call_args;
            param_decls.push_back("void* _ctx");
            if (tfn->receiver_local) {
                const auto& rl = tfn->locals[*tfn->receiver_local];
                std::string pt = c_type_name(rl.type) + (rl.is_mut ? "*" : "");
                std::string aname = std::format("_a{}", call_args.size());
                param_decls.push_back(std::format("{} {}", pt, aname));
                call_args.push_back(aname);
            }
            for (ir::LocalId lid : tfn->param_locals) {
                const auto& pl = tfn->locals[lid];
                std::string pt = c_type_name(pl.type) + (pl.is_mut ? "*" : "");
                std::string aname = std::format("_a{}", call_args.size());
                param_decls.push_back(std::format("{} {}", pt, aname));
                call_args.push_back(aname);
            }
            std::ostringstream wb;
            wb << "static " << ret_c << " " << wname << "(";
            for (std::size_t i = 0; i < param_decls.size(); ++i) {
                if (i > 0) wb << ", ";
                wb << param_decls[i];
            }
            wb << ") {\n    (void)_ctx;\n    ";
            if (ret_c != "void") wb << "return ";
            wb << fn_c << "(";
            for (std::size_t i = 0; i < call_args.size(); ++i) {
                if (i > 0) wb << ", ";
                wb << call_args[i];
            }
            wb << ");\n}\n";
            deferred_helpers_ << wb.str();
        }
        return std::format("((cfire_closure_void){{ .fn = (void (*)(void*))({}), .ctx = NULL, .drop = NULL }})", wname);
    }

    auto ensure_type_helpers(frontend::TypeId tid) -> std::string {
        std::string cname = c_type_name(tid);
        std::string tag = c_ident(cname) + "_h" + fnv1a64_hex12(tt_.to_string(tid));
        std::string drop_fn = "cfire_drop_" + tag;
        if (!emitted_helper_types_.insert(tag).second) return drop_fn;

        // First recursively ensure child helpers BEFORE emitting parent helper
        const auto& td = tt_.get(tid);
        if ((td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) && type_needs_drop(td.elem_type)) (void)ensure_type_helpers(td.elem_type);
        else if ((td.kind == frontend::TypeKind::Own || td.kind == frontend::TypeKind::Shared) && type_needs_drop(td.elem_type)) (void)ensure_type_helpers(td.elem_type);
        else if (td.kind == frontend::TypeKind::Optional && type_needs_drop(td.elem_type)) (void)ensure_type_helpers(td.elem_type);
        else if (td.kind == frontend::TypeKind::Fallible && td.elem_type.is_valid() && !td.elem_type.is_void() && type_needs_drop(td.elem_type)) (void)ensure_type_helpers(td.elem_type);
        else if (td.kind == frontend::TypeKind::Tuple) {
            for (frontend::TypeId p : td.param_types) if (type_needs_drop(p)) (void)ensure_type_helpers(p);
        } else if (td.kind == frontend::TypeKind::Array && type_needs_drop(td.elem_type)) {
            (void)ensure_type_helpers(td.elem_type);
        } else if (is_map_entry_type(tt_, tid)) {
            if (type_needs_drop(col_arg0(tt_, tid))) (void)ensure_type_helpers(col_arg0(tt_, tid));
            if (type_needs_drop(col_arg1(tt_, tid))) (void)ensure_type_helpers(col_arg1(tt_, tid));
        } else if (const auto* em = resolve_enum_meta(tid)) {
            if (em->is_tagged_union) {
                for (const auto& v : em->variants) {
                    for (frontend::TypeId pt : v.payload_types) if (type_needs_drop(pt)) (void)ensure_type_helpers(pt);
                }
            }
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                for (const auto& f : sm->fields) if (type_needs_drop(f.type)) (void)ensure_type_helpers(f.type);
            }
        }

        // Prototype in forward section if user drop fn is involved (deferred_helpers_ emitted after forward decls!)
        std::ostringstream hb;
        hb << std::format("static inline void {}({}* p) {{\n", drop_fn, cname);
        hb << "    if (!p) return;\n";
        emit_drop_stmt_body(hb, tid, "p");
        hb << "}\n";

        hb << std::format("static inline {} cfire_move_{}({}* p) {{\n", cname, tag, cname);
        hb << std::format("    {} v = *p;\n", cname);
        hb << "    memset(p, 0, sizeof(*p));\n";
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args); sm && sm->has_drop) {
                for (const auto& ir_st : hir_.structs) {
                    if (ir_st.ast.name == sm->name) {
                        for (std::size_t fi = 0; fi < ir_st.ast.fields.size() && fi < ir_st.field_defaults.size(); ++fi) {
                            if (ir_st.field_defaults[fi]) {
                                const auto& fld = ir_st.ast.fields[fi];
                                if (const auto* lit = std::get_if<ir::IrLiteral>(&ir_st.field_defaults[fi]->node)) {
                                    if (lit->kind == frontend::TokenKind::Int) {
                                        hb << std::format("    p->{} = {};\n", c_ident(fld.name), lit->value);
                                    } else if (lit->kind == frontend::TokenKind::KwFalse) {
                                        hb << std::format("    p->{} = false;\n", c_ident(fld.name));
                                    }
                                } else if (const auto* un = std::get_if<ir::IrUnary>(&ir_st.field_defaults[fi]->node)) {
                                    if (un->op == "-" && un->operand) {
                                        if (const auto* lit2 = std::get_if<ir::IrLiteral>(&un->operand->node)) {
                                            hb << std::format("    p->{} = -{};\n", c_ident(fld.name), lit2->value);
                                        }
                                    }
                                }
                            }
                        }
                        break;
                    }
                }
            }
        }
        hb << "    return v;\n}\n";

        hb << std::format("static inline void cfire_assign_{}({}* dst, {} val) {{\n", tag, cname, cname);
        hb << std::format("    {}(dst);\n", drop_fn);
        hb << "    *dst = val;\n}\n";

        // Clone helper (returns an independent copy for owned resources)
        hb << std::format("static inline {} cfire_clone_{}({} v) {{\n", cname, tag, cname);
        if (td.kind == frontend::TypeKind::Str) {
            hb << "    return cfire_c11_str_copy_if_owned(v);\n";
        } else if (is_json_value_type(tt_, tid)) {
            hb << "    return cfire_json_retain(v);\n";
        } else if (is_sync_channel_type(tt_, tid)) {
            hb << "    if (v) cfire_chan_retain(v);\n";
            hb << "    return v;\n";
        } else if (is_sync_mutex_type(tt_, tid)) {
            if (sync_generic_arg(tt_, tid).is_void()) {
                hb << "    if (v) cfire_mutex_retain(v);\n";
            } else {
                hb << "    if (v) cfire_mutex_box_retain(v);\n";
            }
            hb << "    return v;\n";
        } else if (is_sync_mutex_guard_type(tt_, tid)) {
            hb << "    (void)v;\n";
            hb << "    return ((cfire_mutex_guard_t){ NULL });\n";
        } else if (is_sync_atomic_type(tt_, tid)) {
            hb << "    if (v) cfire_atomic_retain(v);\n";
            hb << "    return v;\n";
        } else if (is_async_task_type(tt_, tid)) {
            hb << "    if (v) cfire_async_task_retain(v);\n";
            hb << "    return v;\n";
        } else if (is_col_set_type(tt_, tid)) {
            hb << "    return cfire_col_set_clone(v);\n";
        } else if (is_col_map_type(tt_, tid)) {
            hb << "    return cfire_col_map_clone(v);\n";
        } else if (is_col_sorted_set_type(tt_, tid)) {
            hb << "    return cfire_col_sorted_set_clone(v);\n";
        } else if (is_col_sorted_map_type(tt_, tid)) {
            hb << "    return cfire_col_sorted_map_clone(v);\n";
        } else if (is_col_pq_type(tt_, tid) || is_col_minq_type(tt_, tid)) {
            hb << "    return cfire_col_pq_clone(v);\n";
        } else if (is_col_deque_type(tt_, tid)) {
            hb << "    return cfire_col_deque_clone(v);\n";
        } else if (is_http_router_type(tt_, tid, mir_.cf_types)) {
            hb << "    return v ? cfire_http_router_retain(v) : NULL;\n";
        } else if (is_webui_app_type(tt_, tid, mir_.cf_types)) {
            hb << "    if (v) { cfire_webui_app_retain(v); }\n    return v;\n";
        } else if (is_ai_client_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_client_clone(v);\n";
        } else if (is_ai_agent_type(tt_, tid, mir_.cf_types)) {
            hb << "    if (v) { cfire_ai_agent_retain(v); }\n    return v;\n";
        } else if (is_ai_mcp_type(tt_, tid, mir_.cf_types)) {
            hb << "    if (v) { cfire_ai_mcp_retain(v); }\n    return v;\n";
        } else if (is_ai_attachment_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_attachment_val_clone(v);\n";
        } else if (is_ai_tool_call_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_tool_call_val_clone(v);\n";
        } else if (is_ai_message_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_message_val_clone(v);\n";
        } else if (is_ai_tool_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_tool_val_clone(v);\n";
        } else if (is_ai_chat_response_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_chat_response_val_clone(v);\n";
        } else if (is_ai_doc_section_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_doc_section_val_clone(v);\n";
        } else if (is_ai_document_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_document_val_clone(v);\n";
        } else if (is_ai_zip_entry_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_ai_zip_entry_val_clone(v);\n";
        } else if (is_tako_type(tt_, tid, mir_.cf_types)) {
            if (is_tako_named_handle_type(tt_, tid, mir_.cf_types)) { hb << "    v.name = cfire_c11_str_copy_if_owned(v.name); return v;\n"; }
            else if (is_tako_tx_type(tt_, tid, mir_.cf_types)) { hb << "    v.entity_name = cfire_c11_str_copy_if_owned(v.entity_name); return v;\n"; }
            else if (is_tako_query_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_query_clone(v);\n"; }
            else if (is_tako_disk_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_disk_clone(v);\n"; }
            else if (is_tako_testapp_type(tt_, tid, mir_.cf_types)) { hb << "    if (v) cfire_tako_testapp_retain(v); return v;\n"; }
            else if (is_tako_s3_type(tt_, tid, mir_.cf_types)) { hb << "    if (v) cfire_tako_s3_retain(v); return v;\n"; }
            else if (is_tako_sqs_type(tt_, tid, mir_.cf_types)) { hb << "    if (v) cfire_tako_sqs_retain(v); return v;\n"; }
            else if (is_tako_s3_object_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_s3_object_clone(v);\n"; }
            else if (is_tako_sqs_msg_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_sqs_message_clone(v);\n"; }
            else if (is_tako_ctx_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_ctx_clone(v);\n"; }
            else if (is_tako_user_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_user_clone(v);\n"; }
            else if (is_tako_http_req_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_http_req_clone(v);\n"; }
            else if (is_tako_http_res_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_http_res_clone(v);\n"; }
            else if (is_tako_blob_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_blob_clone(v);\n"; }
            else if (is_tako_webhook_req_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_webhook_req_clone(v);\n"; }
            else if (is_tako_html_type(tt_, tid, mir_.cf_types)) { hb << "    v.raw = cfire_c11_str_copy_if_owned(v.raw); return v;\n"; }
            else if (is_tako_bucket_event_type(tt_, tid, mir_.cf_types)) { hb << "    v.key = cfire_c11_str_copy_if_owned(v.key); v.content_type = cfire_c11_str_copy_if_owned(v.content_type); return v;\n"; }
            else if (is_tako_site_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_site_clone(v);\n"; }
            else if (is_tako_service_opts_type(tt_, tid, mir_.cf_types)) { hb << "    return cfire_tako_service_opts_clone(v);\n"; }
            else if (is_tako_route_opts_type(tt_, tid, mir_.cf_types)) { hb << "    v.allow = cfire_c11_str_copy_if_owned(v.allow); v.tool = cfire_c11_str_copy_if_owned(v.tool); return v;\n"; }
            else if (is_tako_cron_opts_type(tt_, tid, mir_.cf_types)) { hb << "    v.timezone = cfire_c11_str_copy_if_owned(v.timezone); return v;\n"; }
            else if (is_tako_site_opts_type(tt_, tid, mir_.cf_types)) { hb << "    v.build = cfire_c11_str_copy_if_owned(v.build); v.build_out = cfire_c11_str_copy_if_owned(v.build_out); return v;\n"; }
            else if (is_tako_mount_opts_type(tt_, tid, mir_.cf_types)) { hb << "    v.policy = cfire_c11_str_copy_if_owned(v.policy); return v;\n"; }
            else if (is_tako_serve_opts_type(tt_, tid, mir_.cf_types)) { hb << "    v.auth_providers = cfire_c11_str_copy_if_owned(v.auth_providers); v.site_dir = cfire_c11_str_copy_if_owned(v.site_dir); return v;\n"; }
            else if (is_tako_disk_opts_type(tt_, tid, mir_.cf_types)) { hb << "    v.size_limit = cfire_c11_str_copy_if_owned(v.size_limit); return v;\n"; }
            else { hb << "    return v;\n"; }
        } else if (is_http_server_type(tt_, tid, mir_.cf_types) ||
                   is_ws_conn_type(tt_, tid, mir_.cf_types) ||
                   is_ws_server_type(tt_, tid, mir_.cf_types)) {
            hb << "    return v;\n";
        } else if (is_http_request_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_http_request_val_clone(v);\n";
        } else if (is_http_response_type(tt_, tid, mir_.cf_types)) {
            hb << "    return cfire_http_response_val_clone(v);\n";
        } else if (is_http_sse_event_type(tt_, tid, mir_.cf_types)) {
            hb << "    v.event = cfire_c11_str_copy_if_owned(v.event);\n"
                  "    v.data = cfire_c11_str_copy_if_owned(v.data);\n"
                  "    v.id = cfire_c11_str_copy_if_owned(v.id);\n"
                  "    return v;\n";
        } else if (is_http_ws_tls_config_type(tt_, tid, mir_.cf_types)) {
            hb << "    v.cert_file = cfire_c11_str_copy_if_owned(v.cert_file);\n"
                  "    v.key_file = cfire_c11_str_copy_if_owned(v.key_file);\n"
                  "    v.cert_pem = cfire_c11_str_copy_if_owned(v.cert_pem);\n"
                  "    v.key_pem = cfire_c11_str_copy_if_owned(v.key_pem);\n"
                  "    return v;\n";
        } else if (is_map_entry_type(tt_, tid)) {
            frontend::TypeId kt = col_arg0(tt_, tid);
            frontend::TypeId vt = col_arg1(tt_, tid);
            if (type_needs_drop(kt)) {
                std::string ktag = c_ident(c_type_name(kt)) + "_h" + fnv1a64_hex12(tt_.to_string(kt));
                hb << std::format("    v.key = cfire_clone_{}(v.key);\n", ktag);
            }
            if (type_needs_drop(vt)) {
                std::string vtag = c_ident(c_type_name(vt)) + "_h" + fnv1a64_hex12(tt_.to_string(vt));
                hb << std::format("    v.value = cfire_clone_{}(v.value);\n", vtag);
            }
            hb << "    return v;\n";
        } else if (td.kind == frontend::TypeKind::Shared) {
            hb << "    if (v) { cfire_arc_retain(&v->rc); }\n";
            hb << "    return v;\n";
        } else if (td.kind == frontend::TypeKind::Own) {
            hb << "    return v;\n";
        } else if (td.kind == frontend::TypeKind::Function) {
            hb << "    if (v.ctx && v.drop) { cfire_arc_retain((uint64_t*)v.ctx); }\n";
            hb << "    return v;\n";
        } else if (td.name == "abi.StrViews") {
            hb << "    return cfire_c11_vec_clone(v, sizeof(cfire_str_view), _Alignof(cfire_str_view));\n";
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            frontend::TypeId el = td.elem_type.is_valid() ? td.elem_type : frontend::TypeId::Int64();
            std::string ec = c_type_name(el);
            if (type_needs_drop(el)) {
                std::string el_tag = c_ident(ec) + "_h" + fnv1a64_hex12(tt_.to_string(el));
                hb << std::format("    cfire_owned_vec out = cfire_c11_vec_clone(v, sizeof({}), _Alignof({}));\n", ec, ec);
                hb << std::format("    {}* _el = ({}*)out.ptr;\n", ec, ec);
                hb << std::format("    for (size_t _ci = 0; _ci < out.len; ++_ci) {{ _el[_ci] = cfire_clone_{}(_el[_ci]); }}\n", el_tag);
                hb << "    return out;\n";
            } else {
                hb << std::format("    return cfire_c11_vec_clone(v, sizeof({}), _Alignof({}));\n", ec, ec);
            }
        } else if (is_error_type(tid)) {
            hb << "    cfire_error out = v;\n";
            hb << "    out.message = cfire_c11_str_copy_if_owned(v.message);\n";
            hb << "    out.trace = cfire_error_trace_clone(v.trace);\n";
            hb << "    return out;\n";
        } else if (td.kind == frontend::TypeKind::Optional && type_needs_drop(td.elem_type)) {
            std::string el_c = c_type_name(td.elem_type);
            std::string el_tag = c_ident(el_c) + "_h" + fnv1a64_hex12(tt_.to_string(td.elem_type));
            hb << std::format("    if (v.has_val) {{ v.value = cfire_clone_{}(v.value); }}\n", el_tag);
            hb << "    return v;\n";
        } else if (td.kind == frontend::TypeKind::Fallible) {
            hb << "    if (v.is_ok) {\n";
            if (td.elem_type.is_valid() && !td.elem_type.is_void() && type_needs_drop(td.elem_type)) {
                std::string el_c = c_type_name(td.elem_type);
                std::string el_tag = c_ident(el_c) + "_h" + fnv1a64_hex12(tt_.to_string(td.elem_type));
                hb << std::format("        v.data.ok = cfire_clone_{}(v.data.ok);\n", el_tag);
            }
            hb << "    } else {\n";
            hb << "        v.data.err.message = cfire_c11_str_copy_if_owned(v.data.err.message);\n";
            hb << "        v.data.err.trace = cfire_error_trace_clone(v.data.err.trace);\n";
            hb << "    }\n    return v;\n";
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                if (type_needs_drop(td.param_types[i])) {
                    std::string fc = c_type_name(td.param_types[i]);
                    std::string ftag = c_ident(fc) + "_h" + fnv1a64_hex12(tt_.to_string(td.param_types[i]));
                    hb << std::format("    v._{} = cfire_clone_{}(v._{});\n", i, ftag, i);
                }
            }
            hb << "    return v;\n";
        } else if (const auto* em = resolve_enum_meta(tid)) {
            if (em->is_tagged_union) {
                hb << "    switch (v.tag) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& v = em->variants[vi];
                    bool vdrop = false;
                    for (frontend::TypeId pt : v.payload_types) if (type_needs_drop(pt)) vdrop = true;
                    if (!vdrop) continue;
                    hb << std::format("        case {}: {{\n", vi);
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        if (type_needs_drop(v.payload_types[pi])) {
                            std::string pc = c_type_name(v.payload_types[pi]);
                            std::string ptag = c_ident(pc) + "_h" + fnv1a64_hex12(tt_.to_string(v.payload_types[pi]));
                            hb << std::format("            v.payload.v{}._{} = cfire_clone_{}(v.payload.v{}._{});\n",
                                vi, pi, ptag, vi, pi);
                        }
                    }
                    hb << "            break;\n        }\n";
                }
                hb << "        default: break;\n    }\n";
            }
            hb << "    return v;\n";
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qname = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qname, td.type_args)) {
                for (const auto& f : sm->fields) {
                    if (type_needs_drop(f.type)) {
                        std::string fc = c_type_name(f.type);
                        std::string ftag = c_ident(fc) + "_h" + fnv1a64_hex12(tt_.to_string(f.type));
                        hb << std::format("    v.{} = cfire_clone_{}(v.{});\n", c_ident(f.name), ftag, c_ident(f.name));
                    }
                }
            }
            hb << "    return v;\n";
        } else {
            hb << "    return v;\n";
        }
        hb << "}\n\n";
        deferred_helpers_ << hb.str();
        return drop_fn;
    }

    [[nodiscard]] auto type_helper_tag(frontend::TypeId tid) -> std::string {
        (void)ensure_type_helpers(tid);
        return c_ident(c_type_name(tid)) + "_h" + fnv1a64_hex12(tt_.to_string(tid));
    }

    [[nodiscard]] auto needs_eq_helper(frontend::TypeId tid) const -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        if (const auto* em = resolve_enum_meta(tid)) {
            return em->is_tagged_union;
        }
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Tuple || td.kind == frontend::TypeKind::Optional ||
            td.kind == frontend::TypeKind::Array || td.kind == frontend::TypeKind::Slice ||
            is_map_entry_type(tt_, tid)) {
            return true;
        }
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            return find_concrete_struct(mir_, qn, td.type_args) != nullptr;
        }
        return false;
    }

    auto ensure_eq_helper(frontend::TypeId tid) -> std::string {
        std::string tag = c_ident(c_type_name(tid)) + "_h" + fnv1a64_hex12(tt_.to_string(tid));
        std::string eq_fn = "cfire_eq_" + tag;
        if (!eq_helper_emitted_.insert(tid.index).second) return eq_fn;

        const auto& td = tt_.get(tid);
        std::string ct = c_type_name(tid);
        auto child_eq = [&](frontend::TypeId ft, std::string_view a, std::string_view b) -> std::string {
            return emit_eq_cmp_expr(ft, a, b);
        };

        std::ostringstream hb;
        hb << std::format("static inline bool {}({} a, {} b) {{\n", eq_fn, ct, ct);
        if (td.kind == frontend::TypeKind::Optional) {
            hb << "    if (a.has_val != b.has_val) return false;\n";
            hb << "    if (!a.has_val) return true;\n";
            if (td.elem_type.is_valid() && !td.elem_type.is_void()) {
                hb << std::format("    return {};\n", child_eq(td.elem_type, "a.value", "b.value"));
            } else {
                hb << "    return true;\n";
            }
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                std::string fa = std::format("a._{}", i);
                std::string fb = std::format("b._{}", i);
                hb << std::format("    if (!({})) return false;\n", child_eq(td.param_types[i], fa, fb));
            }
            hb << "    return true;\n";
        } else if (const auto* em = resolve_enum_meta(tid)) {
            if (em->is_tagged_union) {
                hb << "    if (a.tag != b.tag) return false;\n";
                hb << "    switch (a.tag) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& v = em->variants[vi];
                    if (v.payload_types.empty()) continue;
                    hb << std::format("        case {}:\n", vi);
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        std::string va = std::format("a.payload.v{}._{}", vi, pi);
                        std::string vb = std::format("b.payload.v{}._{}", vi, pi);
                        hb << std::format("            if (!({})) return false;\n", child_eq(v.payload_types[pi], va, vb));
                    }
                    hb << "            return true;\n";
                }
                hb << "        default: return true;\n    }\n";
            } else {
                hb << "    return a == b;\n";
            }
        } else if (is_map_entry_type(tt_, tid)) {
            hb << std::format("    if (!({})) return false;\n", child_eq(col_arg0(tt_, tid), "a.key", "b.key"));
            hb << std::format("    return {};\n", child_eq(col_arg1(tt_, tid), "a.value", "b.value"));
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            if (const auto* efn = find_custom_eq_fn(tid)) {
                auto prep_arg = [&](frontend::TypeId pt, std::string_view vn) -> std::string {
                    if (pt.is_valid() && tt_.get(pt).kind == frontend::TypeKind::Borrow) {
                        return std::format("&{}", vn);
                    }
                    if (type_needs_drop(tid) && !is_move_only_or_own_type(tid)) {
                        return std::format("cfire_clone_{}({})", type_helper_tag(tid), vn);
                    }
                    return std::string(vn);
                };
                frontend::TypeId rvt = efn->locals[*efn->receiver_local].type;
                frontend::TypeId p0t = efn->locals[efn->param_locals[0]].type;
                hb << std::format("    return {}({}, {});\n",
                    fn_c_name_.at(efn->sym), prep_arg(rvt, "a"), prep_arg(p0t, "b"));
            } else {
                std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args)) {
                    for (const auto& f : sm->fields) {
                        std::string fnm = c_ident(f.name);
                        hb << std::format("    if (!({})) return false;\n", child_eq(f.type, "a." + fnm, "b." + fnm));
                    }
                    hb << "    return true;\n";
                } else {
                    hb << "    return a == b;\n";
                }
            }
        } else if (td.kind == frontend::TypeKind::Array) {
            hb << std::format("    for (size_t _i = 0; _i < {}u; ++_i) {{\n", td.array_len);
            hb << std::format("        if (!({})) return false;\n", child_eq(td.elem_type, "a.data[_i]", "b.data[_i]"));
            hb << "    }\n    return true;\n";
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            std::string ec = c_type_name(td.elem_type);
            hb << "    if (a.len != b.len) return false;\n";
            hb << "    for (size_t _i = 0; _i < a.len; ++_i) {\n";
            hb << std::format("        if (!({})) return false;\n",
                child_eq(td.elem_type, std::format("((const {}*)a.ptr)[_i]", ec), std::format("((const {}*)b.ptr)[_i]", ec)));
            hb << "    }\n    return true;\n";
        } else {
            hb << "    return a == b;\n";
        }
        hb << "}\n\n";
        deferred_helpers_ << hb.str();
        return eq_fn;
    }

    [[nodiscard]] auto emit_eq_cmp_expr(frontend::TypeId tid, std::string_view a, std::string_view b) -> std::string {
        if (!tid.is_valid() || tid.is_unknown()) return std::format("(({}) == ({}))", a, b);
        const auto& td = tt_.get(tid);
        if (tid == frontend::TypeId::Str()) return std::format("cfire_c11_str_eq({}, {})", a, b);
        if (is_json_value_type(tt_, tid)) return std::format("cfire_json_eq({}, {})", a, b);
        if (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str()) {
            return std::format("cfire_c11_str_eq(cfire_c11_str_borrow_view({}), cfire_c11_str_borrow_view({}))", a, b);
        }
        if (needs_eq_helper(tid)) {
            std::string fn_nm = ensure_eq_helper(tid);
            return std::format("{}({}, {})", fn_nm, a, b);
        }
        return std::format("(({}) == ({}))", a, b);
    }

    [[nodiscard]] auto needs_cmp_helper(frontend::TypeId tid) const -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        if (const auto* em = resolve_enum_meta(tid)) {
            return em->is_tagged_union;
        }
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::Tuple || td.kind == frontend::TypeKind::Optional ||
            td.kind == frontend::TypeKind::Array || td.kind == frontend::TypeKind::Slice ||
            is_map_entry_type(tt_, tid)) {
            return true;
        }
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            return find_concrete_struct(mir_, qn, td.type_args) != nullptr;
        }
        return false;
    }

    [[nodiscard]] auto emit_cmp_expr(frontend::TypeId tid, std::string_view a, std::string_view b) -> std::string {
        if (!tid.is_valid() || tid.is_unknown()) {
            return std::format("((({}) < ({})) ? -1 : ((({}) > ({})) ? 1 : 0))", a, b, a, b);
        }
        const auto& td = tt_.get(tid);
        if (tid == frontend::TypeId::Str()) return std::format("cfire_c11_str_cmp({}, {})", a, b);
        if (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str()) {
            return std::format("cfire_c11_str_cmp(cfire_c11_str_borrow_view({}), cfire_c11_str_borrow_view({}))", a, b);
        }
        if (needs_cmp_helper(tid)) {
            return std::format("{}({}, {})", ensure_cmp_helper(tid), a, b);
        }
        if (td.kind == frontend::TypeKind::Bool) {
            return std::format("((int)(({}) ? 1 : 0) - (int)(({}) ? 1 : 0))", a, b);
        }
        return std::format("((({}) < ({})) ? -1 : ((({}) > ({})) ? 1 : 0))", a, b, a, b);
    }

    auto ensure_cmp_helper(frontend::TypeId tid) -> std::string {
        std::string tag = c_ident(c_type_name(tid)) + "_h" + fnv1a64_hex12(tt_.to_string(tid));
        std::string cmp_fn = "cfire_cmp_" + tag;
        if (!cmp_helper_emitted_.insert(tid.index).second) return cmp_fn;

        const auto& td = tt_.get(tid);
        std::string ct = c_type_name(tid);
        std::ostringstream hb;
        hb << std::format("static inline int {}({} a, {} b) {{\n", cmp_fn, ct, ct);
        if (td.kind == frontend::TypeKind::Optional) {
            hb << "    if (a.has_val != b.has_val) return a.has_val ? 1 : -1;\n";
            hb << "    if (!a.has_val) return 0;\n";
            if (td.elem_type.is_valid() && !td.elem_type.is_void()) {
                hb << std::format("    return {};\n", emit_cmp_expr(td.elem_type, "a.value", "b.value"));
            } else {
                hb << "    return 0;\n";
            }
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                hb << std::format("    {{ int _c = {}; if (_c != 0) return _c; }}\n",
                    emit_cmp_expr(td.param_types[i], std::format("a._{}", i), std::format("b._{}", i)));
            }
            hb << "    return 0;\n";
        } else if (const auto* em = resolve_enum_meta(tid)) {
            if (em->is_tagged_union) {
                hb << "    if (a.tag != b.tag) return a.tag < b.tag ? -1 : 1;\n";
                hb << "    switch (a.tag) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& v = em->variants[vi];
                    if (v.payload_types.empty()) continue;
                    hb << std::format("        case {}: {{\n", vi);
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        hb << std::format("            {{ int _c = {}; if (_c != 0) return _c; }}\n",
                            emit_cmp_expr(v.payload_types[pi],
                                std::format("a.payload.v{}._{}", vi, pi),
                                std::format("b.payload.v{}._{}", vi, pi)));
                    }
                    hb << "            return 0;\n        }\n";
                }
                hb << "        default: return 0;\n    }\n";
            } else {
                hb << "    return (a < b) ? -1 : ((a > b) ? 1 : 0);\n";
            }
        } else if (is_map_entry_type(tt_, tid)) {
            hb << std::format("    {{ int _c = {}; if (_c != 0) return _c; }}\n",
                emit_cmp_expr(col_arg0(tt_, tid), "a.key", "b.key"));
            hb << std::format("    return {};\n", emit_cmp_expr(col_arg1(tt_, tid), "a.value", "b.value"));
        } else if (td.kind == frontend::TypeKind::Array) {
            hb << std::format("    for (size_t _i = 0; _i < {}u; ++_i) {{\n", td.array_len);
            hb << std::format("        int _c = {}; if (_c != 0) return _c;\n",
                emit_cmp_expr(td.elem_type, "a.data[_i]", "b.data[_i]"));
            hb << "    }\n    return 0;\n";
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            std::string ec = c_type_name(td.elem_type);
            hb << "    size_t _n = a.len < b.len ? a.len : b.len;\n";
            hb << "    for (size_t _i = 0; _i < _n; ++_i) {\n";
            hb << std::format("        int _c = {}; if (_c != 0) return _c;\n",
                emit_cmp_expr(td.elem_type, std::format("((const {}*)a.ptr)[_i]", ec), std::format("((const {}*)b.ptr)[_i]", ec)));
            hb << "    }\n    return (a.len < b.len) ? -1 : ((a.len > b.len) ? 1 : 0);\n";
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            if (const auto* cfn = find_custom_cmp_fn(tid)) {
                auto prep_arg = [&](frontend::TypeId pt, std::string_view vn) -> std::string {
                    if (pt.is_valid() && tt_.get(pt).kind == frontend::TypeKind::Borrow) {
                        return std::format("&{}", vn);
                    }
                    if (type_needs_drop(tid) && !is_move_only_or_own_type(tid)) {
                        return std::format("cfire_clone_{}({})", type_helper_tag(tid), vn);
                    }
                    return std::string(vn);
                };
                frontend::TypeId rvt = cfn->locals[*cfn->receiver_local].type;
                frontend::TypeId p0t = cfn->locals[cfn->param_locals[0]].type;
                hb << std::format("    return (int){}({}, {});\n",
                    fn_c_name_.at(cfn->sym), prep_arg(rvt, "a"), prep_arg(p0t, "b"));
            } else {
                std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
                if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args)) {
                    for (const auto& f : sm->fields) {
                        std::string fnm = c_ident(f.name);
                        hb << std::format("    {{ int _c = {}; if (_c != 0) return _c; }}\n",
                            emit_cmp_expr(f.type, "a." + fnm, "b." + fnm));
                    }
                    hb << "    return 0;\n";
                } else {
                    hb << "    return (a < b) ? -1 : ((a > b) ? 1 : 0);\n";
                }
            }
        } else {
            hb << "    return (a < b) ? -1 : ((a > b) ? 1 : 0);\n";
        }
        hb << "}\n\n";
        deferred_helpers_ << hb.str();
        return cmp_fn;
    }

    [[nodiscard]] auto emit_hash_expr(frontend::TypeId tid, std::string_view v) -> std::string {
        if (!tid.is_valid() || tid.is_unknown()) return std::format("cfire_c11_hash_u64((uint64_t)({}))", v);
        const auto& td = tt_.get(tid);
        if (tid == frontend::TypeId::Str() || (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str())) {
            return std::format("cfire_c11_hash_bytes(({}).ptr, ({}).len)", v, v);
        }
        if (td.kind == frontend::TypeKind::Float64) return std::format("cfire_c11_hash_f64((double)({}))", v);
        if (td.kind == frontend::TypeKind::Float32) return std::format("cfire_c11_hash_f32((float)({}))", v);
        if (td.kind == frontend::TypeKind::Bool) return std::format("cfire_c11_hash_u64(({}) ? 1ULL : 0ULL)", v);
        if (needs_cmp_helper(tid)) {
            return std::format("{}({})", ensure_hash_helper(tid), v);
        }
        return std::format("cfire_c11_hash_u64((uint64_t)({}))", v);
    }

    auto ensure_hash_helper(frontend::TypeId tid) -> std::string {
        std::string tag = c_ident(c_type_name(tid)) + "_h" + fnv1a64_hex12(tt_.to_string(tid));
        std::string hash_fn = "cfire_hash_" + tag;
        if (!hash_helper_emitted_.insert(tid.index).second) return hash_fn;

        const auto& td = tt_.get(tid);
        std::string ct = c_type_name(tid);
        std::ostringstream hb;
        hb << std::format("static inline uint64_t {}({} v) {{\n", hash_fn, ct);
        hb << "    uint64_t _h = 0u;\n";
        if (td.kind == frontend::TypeKind::Optional) {
            hb << "    if (!v.has_val) return 0u;\n";
            if (td.elem_type.is_valid() && !td.elem_type.is_void()) {
                hb << std::format("    return cfire_c11_hash_combine(1u, {});\n", emit_hash_expr(td.elem_type, "v.value"));
            } else {
                hb << "    return 1u;\n";
            }
        } else if (td.kind == frontend::TypeKind::Tuple) {
            for (std::size_t i = 0; i < td.param_types.size(); ++i) {
                hb << std::format("    _h = cfire_c11_hash_combine(_h, {});\n",
                    emit_hash_expr(td.param_types[i], std::format("v._{}", i)));
            }
            hb << "    return _h;\n";
        } else if (const auto* em = resolve_enum_meta(tid)) {
            if (em->is_tagged_union) {
                hb << "    _h = cfire_c11_hash_u64((uint64_t)v.tag);\n";
                hb << "    switch (v.tag) {\n";
                for (std::size_t vi = 0; vi < em->variants.size(); ++vi) {
                    const auto& v = em->variants[vi];
                    if (v.payload_types.empty()) continue;
                    hb << std::format("        case {}: {{\n", vi);
                    for (std::size_t pi = 0; pi < v.payload_types.size(); ++pi) {
                        hb << std::format("            _h = cfire_c11_hash_combine(_h, {});\n",
                            emit_hash_expr(v.payload_types[pi], std::format("v.payload.v{}._{}", vi, pi)));
                    }
                    hb << "            break;\n        }\n";
                }
                hb << "        default: break;\n    }\n    return _h;\n";
            } else {
                hb << "    return cfire_c11_hash_u64((uint64_t)v);\n";
            }
        } else if (is_map_entry_type(tt_, tid)) {
            hb << std::format("    _h = cfire_c11_hash_combine(_h, {});\n", emit_hash_expr(col_arg0(tt_, tid), "v.key"));
            hb << std::format("    _h = cfire_c11_hash_combine(_h, {});\n", emit_hash_expr(col_arg1(tt_, tid), "v.value"));
            hb << "    return _h;\n";
        } else if (td.kind == frontend::TypeKind::Array) {
            hb << std::format("    for (size_t _i = 0; _i < {}u; ++_i) {{ _h = cfire_c11_hash_combine(_h, {}); }}\n",
                td.array_len, emit_hash_expr(td.elem_type, "v.data[_i]"));
            hb << "    return _h;\n";
        } else if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::SeqView) {
            std::string ec = c_type_name(td.elem_type);
            hb << std::format("    for (size_t _i = 0; _i < v.len; ++_i) {{ _h = cfire_c11_hash_combine(_h, {}); }}\n",
                emit_hash_expr(td.elem_type, std::format("((const {}*)v.ptr)[_i]", ec)));
            hb << "    return _h;\n";
        } else if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args)) {
                for (const auto& f : sm->fields) {
                    hb << std::format("    _h = cfire_c11_hash_combine(_h, {});\n",
                        emit_hash_expr(f.type, "v." + c_ident(f.name)));
                }
            }
            hb << "    return _h;\n";
        } else {
            hb << "    (void)_h; return cfire_c11_hash_u64((uint64_t)v);\n";
        }
        hb << "}\n\n";
        deferred_helpers_ << hb.str();
        return hash_fn;
    }

    [[nodiscard]] auto ensure_col_hash_tramp(frontend::TypeId tid) -> std::string {
        std::string fn_nm = "_cfire_col_hash_tramp_h" + fnv1a64_hex12(tt_.to_string(tid));
        if (!col_hash_tramp_emitted_.insert(tid.index).second) return fn_nm;
        std::string ct = c_type_name(tid);
        std::string he = emit_hash_expr(tid, std::format("(*(const {}*)_p)", ct));
        deferred_helpers_ << std::format(
            "static uint64_t {}(const void* _p, void* _fn, void* _ctx) {{ (void)_fn; (void)_ctx; return {}; }}\n\n",
            fn_nm, he);
        return fn_nm;
    }

    [[nodiscard]] auto ensure_col_eq_tramp(frontend::TypeId tid) -> std::string {
        std::string fn_nm = "_cfire_col_eq_tramp_h" + fnv1a64_hex12(tt_.to_string(tid));
        if (!col_eq_tramp_emitted_.insert(tid.index).second) return fn_nm;
        std::string ct = c_type_name(tid);
        std::string ee = emit_eq_cmp_expr(tid, std::format("(*(const {}*)_a)", ct), std::format("(*(const {}*)_b)", ct));
        deferred_helpers_ << std::format(
            "static bool {}(const void* _a, const void* _b, void* _fn, void* _ctx) {{ (void)_fn; (void)_ctx; return {}; }}\n\n",
            fn_nm, ee);
        return fn_nm;
    }

    [[nodiscard]] auto ensure_col_less_tramp(frontend::TypeId tid) -> std::string {
        std::string fn_nm = "_cfire_col_less_tramp_h" + fnv1a64_hex12(tt_.to_string(tid));
        if (!col_less_tramp_emitted_.insert(tid.index).second) return fn_nm;
        std::string ct = c_type_name(tid);
        std::string ce = emit_cmp_expr(tid, std::format("(*(const {}*)_a)", ct), std::format("(*(const {}*)_b)", ct));
        deferred_helpers_ << std::format(
            "static bool {}(const void* _a, const void* _b, void* _fn, void* _ctx) {{ (void)_fn; (void)_ctx; return ({}) < 0; }}\n\n",
            fn_nm, ce);
        return fn_nm;
    }

    [[nodiscard]] auto ensure_col_type_ops(frontend::TypeId tid) -> std::string {
        std::string ops_name = "_cfire_col_ops_h" + fnv1a64_hex12(tt_.to_string(tid));
        if (!col_ops_emitted_.insert(tid.index).second) return ops_name;
        std::string ct = c_type_name(tid);
        std::string drop_ptr = "NULL";
        std::string clone_ptr = "NULL";
        std::string default_ptr = "NULL";
        std::ostringstream hb;

        if (tid.is_valid() && !tid.is_unknown() && !tid.is_void() && type_needs_drop(tid)) {
            std::string dfn = ensure_type_helpers(tid);
            std::string dwrap = "_cfire_col_drop_h" + fnv1a64_hex12(tt_.to_string(tid));
            hb << std::format("static void {}(void* _p) {{ if (_p) {}(({}*)_p); }}\n", dwrap, dfn, ct);
            drop_ptr = dwrap;
            if (!is_move_only_or_own_type(tid)) {
                std::string tag = type_helper_tag(tid);
                std::string cwrap = "_cfire_col_clone_h" + fnv1a64_hex12(tt_.to_string(tid));
                if (tid == frontend::TypeId::Str()) {
                    hb << std::format("static void {}(void* _dst, const void* _src) {{ *({}*)_dst = cfire_c11_str_clone_owned(*(const {}*)_src); }}\n",
                        cwrap, ct, ct);
                } else {
                    hb << std::format("static void {}(void* _dst, const void* _src) {{ *({}*)_dst = cfire_clone_{}(*(const {}*)_src); }}\n",
                        cwrap, ct, tag, ct);
                }
                clone_ptr = cwrap;
            }
        }
        if (tid.is_valid() && !tid.is_unknown() && has_col_default_init(tid)) {
            std::string defwrap = "_cfire_col_def_h" + fnv1a64_hex12(tt_.to_string(tid));
            std::string init_expr = emit_col_default_init_expr(tid);
            hb << std::format("static void {}(void* _dst) {{ *({}*)_dst = {}; }}\n", defwrap, ct, init_expr);
            default_ptr = defwrap;
        }
        hb << std::format("static inline cfire_col_type_ops {}(void) {{\n", ops_name);
        hb << std::format("    return ((cfire_col_type_ops){{ sizeof({}), _Alignof({}), {}, {}, {} }});\n}}\n\n",
            ct, ct, drop_ptr, clone_ptr, default_ptr);
        deferred_helpers_ << hb.str();
        return ops_name;
    }

    [[nodiscard]] auto has_col_default_init(
        frontend::TypeId tid,
        std::unordered_set<std::uint32_t>* visiting = nullptr
    ) const -> bool {
        if (!tid.is_valid() || tid.is_unknown()) return false;
        if (is_col_container_type(tt_, tid)) return true;
        std::unordered_set<std::uint32_t> local_vis;
        if (!visiting) visiting = &local_vis;
        if (!visiting->insert(tid.index).second) return false;
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args)) {
                for (const auto& f : sm->fields) {
                    if (has_col_default_init(f.type, visiting)) return true;
                }
            }
        }
        return false;
    }

    [[nodiscard]] auto emit_col_default_init_expr(frontend::TypeId tid) -> std::string {
        if (is_col_container_type(tt_, tid)) return emit_default_container_expr(tid);
        const auto& td = tt_.get(tid);
        if (td.kind == frontend::TypeKind::NominalStruct || td.kind == frontend::TypeKind::GenericInst) {
            std::string_view qn = td.base_name.empty() ? std::string_view(td.name) : std::string_view(td.base_name);
            if (const auto* sm = find_concrete_struct(mir_, qn, td.type_args)) {
                std::ostringstream ls;
                ls << "((" << c_type_name(tid) << "){";
                bool any = false;
                for (const auto& f : sm->fields) {
                    if (!has_col_default_init(f.type)) continue;
                    if (any) ls << ", ";
                    ls << "." << c_ident(f.name) << " = " << emit_col_default_init_expr(f.type);
                    any = true;
                }
                if (!any) ls << "0";
                ls << "})";
                return ls.str();
            }
        }
        return std::format("(({}){{0}})", c_type_name(tid));
    }

    [[nodiscard]] auto emit_default_container_expr(frontend::TypeId tid) -> std::string {
        std::string zero_pred = "((cfire_col_pred){ NULL, { NULL, NULL, NULL } })";
        if (is_col_set_type(tt_, tid)) {
            frontend::TypeId el = col_arg0(tt_, tid);
            std::string ops = ensure_col_type_ops(el);
            std::string htr = ensure_col_hash_tramp(el);
            std::string etr = ensure_col_eq_tramp(el);
            return std::format("cfire_col_set_new({}(), ((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }}), ((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }}))",
                ops, htr, etr);
        }
        if (is_col_map_type(tt_, tid)) {
            frontend::TypeId kt = col_arg0(tt_, tid);
            frontend::TypeId vt = col_arg1(tt_, tid);
            std::string kops = ensure_col_type_ops(kt);
            std::string vops = ensure_col_type_ops(vt);
            std::string htr = ensure_col_hash_tramp(kt);
            std::string etr = ensure_col_eq_tramp(kt);
            return std::format("cfire_col_map_new({}(), {}(), ((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }}), ((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }}))",
                kops, vops, htr, etr);
        }
        if (is_col_sorted_set_type(tt_, tid)) {
            frontend::TypeId el = col_arg0(tt_, tid);
            std::string ops = ensure_col_type_ops(el);
            std::string ltr = ensure_col_less_tramp(el);
            return std::format("cfire_col_sorted_set_new({}(), ((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }}), false, {}, {})",
                ops, ltr, zero_pred, zero_pred);
        }
        if (is_col_sorted_map_type(tt_, tid)) {
            frontend::TypeId kt = col_arg0(tt_, tid);
            frontend::TypeId vt = col_arg1(tt_, tid);
            std::string kops = ensure_col_type_ops(kt);
            std::string vops = ensure_col_type_ops(vt);
            std::string ltr = ensure_col_less_tramp(kt);
            return std::format("cfire_col_sorted_map_new({}(), {}(), ((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }}), false, {}, {})",
                kops, vops, ltr, zero_pred, zero_pred);
        }
        if (is_col_pq_type(tt_, tid) || is_col_minq_type(tt_, tid)) {
            frontend::TypeId el = col_arg0(tt_, tid);
            std::string ops = ensure_col_type_ops(el);
            std::string ltr = ensure_col_less_tramp(el);
            return std::format("cfire_col_pq_new({}(), ((cfire_col_pred){{ (void*){}, {{ NULL, NULL, NULL }} }}), {})",
                ops, ltr, is_col_minq_type(tt_, tid) ? "true" : "false");
        }
        if (is_col_deque_type(tt_, tid)) {
            frontend::TypeId el = col_arg0(tt_, tid);
            std::string ops = ensure_col_type_ops(el);
            return std::format("cfire_col_deque_new({}())", ops);
        }
        return "NULL";
    }

    struct ClosureSigTypes {
        std::vector<frontend::TypeId> params;
        std::vector<bool> param_is_mut;
        frontend::TypeId ret = frontend::TypeId::Unknown();
    };

    [[nodiscard]] auto inspect_closure_op_sig(
        std::size_t fi,
        const ir::MirFn& fn,
        const ir::MirOperand& op
    ) const -> ClosureSigTypes {
        ClosureSigTypes out;
        std::optional<ir::LocalId> cl_lid;
        if (const auto* mv = std::get_if<ir::MirOpMove>(&op)) cl_lid = mv->local;
        else if (const auto* cp = std::get_if<ir::MirOpCopy>(&op)) cl_lid = cp->local;
        if (cl_lid && fn_closure_local_id_[fi].contains(*cl_lid)) {
            ir::ClosureId cid = fn_closure_local_id_[fi].at(*cl_lid);
            if (cid < mir_.closure_envs.size()) {
                if (const auto* cfn = find_fn_by_sym(mir_, mir_.closure_envs[cid].fn_sym)) {
                    out.ret = cfn->return_type;
                    for (ir::LocalId pl : cfn->param_locals) {
                        if (pl < cfn->locals.size() && cfn->locals[pl].debug_name != "_env") {
                            out.params.push_back(cfn->locals[pl].type);
                            out.param_is_mut.push_back(cfn->locals[pl].is_mut);
                        }
                    }
                    return out;
                }
            }
        }
        frontend::TypeId ot = operand_mir_type(fn, fn_locals_[fi], op);
        if (ot.is_valid() && !ot.is_unknown() && tt_.get(ot).kind == frontend::TypeKind::Function) {
            out.params = tt_.get(ot).param_types;
            out.ret = tt_.get(ot).ret_type;
        }
        return out;
    }

    [[nodiscard]] auto col_tramp_param_c_type(frontend::TypeId pt, frontend::TypeId elem_t) -> std::string {
        if (pt.is_valid() && !pt.is_unknown()) return c_type_name(pt);
        return c_type_name(elem_t);
    }

    [[nodiscard]] auto col_tramp_arg_expr(frontend::TypeId pt, frontend::TypeId elem_t, std::string_view ptr_var) -> std::string {
        std::string ec = c_type_name(elem_t);
        if (pt.is_valid() && !pt.is_unknown()) {
            const auto& ptd = tt_.get(pt);
            if (ptd.kind == frontend::TypeKind::Borrow) {
                if (ptd.elem_type == frontend::TypeId::Str()) {
                    if (elem_t == frontend::TypeId::Str()) {
                        return std::format("cfire_c11_str_view_of(*(const cfire_owned_str*){})", ptr_var);
                    }
                    return std::format("(*(const cfire_str_view*){})", ptr_var);
                }
                if (ptd.elem_type.is_valid() && tt_.get(ptd.elem_type).kind == frontend::TypeKind::Slice) {
                    return std::format("(*(const cfire_owned_vec*){})", ptr_var);
                }
                return std::format("((const {}*){})", ec, ptr_var);
            }
        }
        return std::format("(*(const {}*){})", ec, ptr_var);
    }

    [[nodiscard]] auto ensure_closure_pred_tramp(
        std::string_view kind_tag,
        frontend::TypeId elem_t,
        const ClosureSigTypes& sig
    ) -> std::string {
        frontend::TypeId p0 = !sig.params.empty() ? sig.params[0] : elem_t;
        frontend::TypeId p1 = sig.params.size() >= 2 ? sig.params[1] : p0;
        frontend::TypeId rt = sig.ret.is_valid() && !sig.ret.is_unknown() ? sig.ret : frontend::TypeId::Int64();
        std::string key = std::format("{}:{}:{}:{}:{}", kind_tag, elem_t.index, p0.index, p1.index, rt.index);
        std::string fn_nm = std::format("_cfire_ptramp_{}_{}_{}_{}_{}",
            c_ident(kind_tag),
            fnv1a64_hex12(tt_.to_string(elem_t)),
            fnv1a64_hex12(tt_.to_string(p0)),
            fnv1a64_hex12(tt_.to_string(p1)),
            fnv1a64_hex12(tt_.to_string(rt)));
        if (!col_pred_tramp_emitted_.insert(key).second) return fn_nm;

        std::string p0c = col_tramp_param_c_type(p0, elem_t);
        std::string p1c = col_tramp_param_c_type(p1, elem_t);
        std::string a0 = col_tramp_arg_expr(p0, elem_t, "_a");
        std::string a1 = col_tramp_arg_expr(p1, elem_t, "_b");
        std::ostringstream hb;

        if (kind_tag == "less" || kind_tag == "eq") {
            hb << std::format(
                "static bool {}(const void* _a, const void* _b, void* _fn_ptr, void* _ctx) {{\n"
                "    return ((bool (*)(void*, {}, {}))_fn_ptr)(_ctx, {}, {});\n"
                "}}\n\n",
                fn_nm, p0c, p1c, a0, a1);
        } else if (kind_tag == "hash") {
            hb << std::format(
                "static uint64_t {}(const void* _a, void* _fn_ptr, void* _ctx) {{\n"
                "    return ((uint64_t (*)(void*, {}))_fn_ptr)(_ctx, {});\n"
                "}}\n\n",
                fn_nm, p0c, a0);
        } else if (kind_tag == "by") {
            std::string rc = c_type_name(rt);
            std::string cmp_e = emit_cmp_expr(rt, "_ka", "_kb");
            std::string drop_stmts;
            if (type_needs_drop(rt)) {
                std::string dfn = ensure_type_helpers(rt);
                drop_stmts = std::format("    {}(&_ka); {}(&_kb);\n", dfn, dfn);
            }
            hb << std::format(
                "static bool {}(const void* _a, const void* _b, void* _fn_ptr, void* _ctx) {{\n"
                "    {} _ka = (({} (*)(void*, {}))_fn_ptr)(_ctx, {});\n"
                "    {} _kb = (({} (*)(void*, {}))_fn_ptr)(_ctx, {});\n"
                "    bool _r = ({}) < 0;\n"
                "{}"
                "    return _r;\n"
                "}}\n\n",
                fn_nm, rc, rc, p0c, a0, rc, rc, p0c, a1, cmp_e, drop_stmts);
        } else if (kind_tag == "uniq_hash") {
            std::string rc = c_type_name(rt);
            std::string h_e = emit_hash_expr(rt, "_k");
            std::string drop_stmts;
            if (type_needs_drop(rt)) {
                std::string dfn = ensure_type_helpers(rt);
                drop_stmts = std::format("    {}(&_k);\n", dfn);
            }
            hb << std::format(
                "static uint64_t {}(const void* _a, void* _fn_ptr, void* _ctx) {{\n"
                "    {} _k = (({} (*)(void*, {}))_fn_ptr)(_ctx, {});\n"
                "    uint64_t _h = {};\n"
                "{}"
                "    return _h;\n"
                "}}\n\n",
                fn_nm, rc, rc, p0c, a0, h_e, drop_stmts);
        } else if (kind_tag == "uniq_eq") {
            std::string rc = c_type_name(rt);
            std::string eq_e = emit_eq_cmp_expr(rt, "_ka", "_kb");
            std::string drop_stmts;
            if (type_needs_drop(rt)) {
                std::string dfn = ensure_type_helpers(rt);
                drop_stmts = std::format("    {}(&_ka); {}(&_kb);\n", dfn, dfn);
            }
            hb << std::format(
                "static bool {}(const void* _a, const void* _b, void* _fn_ptr, void* _ctx) {{\n"
                "    {} _ka = (({} (*)(void*, {}))_fn_ptr)(_ctx, {});\n"
                "    {} _kb = (({} (*)(void*, {}))_fn_ptr)(_ctx, {});\n"
                "    bool _r = {};\n"
                "{}"
                "    return _r;\n"
                "}}\n\n",
                fn_nm, rc, rc, p0c, a0, rc, rc, p0c, a1, eq_e, drop_stmts);
        }
        deferred_helpers_ << hb.str();
        return fn_nm;
    }

    void emit_ownership_helpers(std::ostringstream&) {
        for (frontend::TypeId tid : ordered_types_) {
            if (type_needs_drop(tid)) (void)ensure_type_helpers(tid);
        }
        for (const auto& dg : mir_.drop_glues) {
            if (shard_.enabled && !visited_types_.contains(dg.type.index)) continue;
            if (type_needs_drop(dg.type)) (void)ensure_type_helpers(dg.type);
        }
    }

    void emit_extern_c_decls(std::ostringstream& out) {
        static const std::unordered_set<std::string_view> kInAbiH = {
            "cfire_alloc", "cfire_realloc", "cfire_free",
            "cfire_arc_retain", "cfire_arc_release",
            "cfire_owned_str_alloc", "cfire_owned_str_copy", "cfire_owned_str_free",
            "cfire_owned_bytes_alloc", "cfire_owned_bytes_copy", "cfire_owned_bytes_free",
            "cfire_owned_vec_free",
            "cfire_error_make", "cfire_error_push_frame", "cfire_error_format_trace",
            "cfire_error_file", "cfire_error_line", "cfire_error_trace_clone", "cfire_error_free",
            "cfire_rt_init", "cfire_rt_set_test_mode", "cfire_rt_is_test_mode",
            "cfire_rt_test_install_crash_handlers", "cfire_rt_test_begin", "cfire_rt_test_end",
            "cfire_rt_count_open_fds",
            "cfire_rt_set_release_build", "cfire_rt_is_release_build",
            "cfire_rt_set_app_icon_path", "cfire_rt_app_icon_path",
            "cfire_fmt_i64", "cfire_fmt_u64", "cfire_fmt_f32", "cfire_fmt_f64", "cfire_fmt_bool", "cfire_fmt_str", "cfire_fmt_ptr",
            "cfire_simd_dot_f32", "cfire_simd_cosine_f32", "cfire_simd_l2_f32",
            "cfire_simd_dot_f32_f64", "cfire_simd_cosine_f32_f64", "cfire_simd_l2_f32_f64",
            "cfire_ct_memeq", "cfire_ct_bytes_eq", "cfire_demangle",
            "cfire_math_atan2", "cfire_math_hypot",
            "cfire_rand_u64", "cfire_rand_f64_unit", "cfire_rand_range_i64", "cfire_rand_bytes",
            "cfire_log_get_level", "cfire_log_set_level", "cfire_log_get_format", "cfire_log_set_format", "cfire_log_write_stderr",
            "cfire_rt_set_process_args", "cfire_cli_argc", "cfire_cli_arg", "cfire_cli_prompt", "cfire_cli_prompt_password"
        };
        std::set<std::string> emitted;
        const bool has_http_ws_hdr = uses_http_ws();
        for (const auto& fn : mir_.functions) {
            if (!fn.is_extern_c) continue;
            if (shard_.is_stdlib_shard && !shard_ref_extern_c_.contains(fn.sym)) continue;
            if (has_http_ws_hdr && (
                    fn.debug_name.starts_with("cfire_tcp_") ||
                    fn.debug_name.starts_with("cfire_net_") ||
                    fn.debug_name.starts_with("cfire_tls_") ||
                    fn.debug_name.starts_with("cfire_close_guard_") ||
                    fn.debug_name.starts_with("cfire_poller_") ||
                    fn.debug_name.starts_with("cfire_http_") ||
                    fn.debug_name.starts_with("cfire_ws_"))) {
                continue;
            }
            if (kInAbiH.contains(fn.debug_name) || !emitted.insert(fn.debug_name).second) continue;
            out << "extern " << c_type_name(fn.return_type) << " " << fn.debug_name << "(";
            if (fn.param_locals.empty()) {
                out << "void";
            } else {
                for (std::size_t i = 0; i < fn.param_locals.size(); ++i) {
                    if (i > 0) out << ", ";
                    const auto& pl = fn.locals[fn.param_locals[i]];
                    out << c_type_name(pl.type) << (pl.is_mut ? "*" : "");
                }
            }
            out << ");\n";
        }
        bool needs_fs_stat = false;
        bool needs_os_pipe = false;
        bool needs_os_signal = false;
        bool needs_ctx_cancel = false;
        bool needs_time_cal = false;
        bool needs_surface_run = false;
        bool needs_surface_eval = false;
        bool needs_sqlite = false;
        for (const auto& imp : hir_.cf->ast.imports) {
            if (imp.path == "ext:db/sqlite") needs_sqlite = true;
        }
        for (const auto& ip : plan_.auto_linked) {
            if (ip == "ext:db/sqlite") needs_sqlite = true;
        }
        for (const auto& fn : mir_.functions) {
            if (fn.is_generic_template) continue;
            for (const auto& loc : fn.locals) {
                if (is_sqlite_conn_type(tt_, loc.type)) needs_sqlite = true;
            }
            for (const auto& bb : fn.blocks) {
                if (!std::holds_alternative<ir::MirTermCall>(bb.terminator)) continue;
                const auto& mc = std::get<ir::MirTermCall>(bb.terminator);
                if (const auto* cd = std::get_if<ir::MirCallDirect>(&mc.callee)) {
                    std::string_view cn = mir_.sym_name(cd->sym);
                    if (cn == "cfire::abi::fs_stat_into") needs_fs_stat = true;
                    else if (cn == "cfire::abi::pipe_open") needs_os_pipe = true;
                    else if (cn == "cfire::abi::register_signal") needs_os_signal = true;
                    else if (cn == "cfire::abi::ctx_on_cancel") needs_ctx_cancel = true;
                    else if (cn == "cfire::abi::time_cal_field") needs_time_cal = true;
                    else if (cn == "cfire::abi::surface_run") needs_surface_run = true;
                    else if (cn == "cfire::abi::surface_set_custom_cpu_fallback") needs_surface_eval = true;
                    else if (cn == "cfire::sqlite::open" || cn == "cfire::sqlite::open_encrypted") needs_sqlite = true;
                } else if (const auto* cb = std::get_if<ir::MirCallBuiltin>(&mc.callee)) {
                    if (cb->op == ir::IrBuiltinOp::SqliteTx) needs_sqlite = true;
                }
            }
        }
        if (needs_sqlite) {
            out << "#include \"abi/cfire_sqlite_abi.h\"\n";
        }
        if (needs_fs_stat) {
            out << "#ifndef CFIRE_FS_STAT_INFO_DEFINED\n"
                   "#define CFIRE_FS_STAT_INFO_DEFINED 1\n"
                   "typedef struct cfire_fs_stat_info {\n"
                   "    uint64_t size;\n"
                   "    int64_t  mtime_ms;\n"
                   "    uint32_t mode;\n"
                   "    uint8_t  is_dir;\n"
                   "    uint8_t  is_symlink;\n"
                   "    uint8_t  _pad[2];\n"
                   "} cfire_fs_stat_info;\n"
                   "#endif\n";
            if (!emitted.contains("cfire_fs_stat")) {
                out << "extern cfire_status_t cfire_fs_stat(cfire_str_view path, cfire_fs_stat_info* out_info, cfire_error* out_err);\n";
            }
        }
        if (needs_os_pipe && !emitted.contains("cfire_os_pipe")) {
            out << "extern cfire_status_t cfire_os_pipe(int32_t out_fds[2], cfire_error* out_err);\n";
        }
        if (needs_os_signal && !emitted.contains("cfire_os_on_signal")) {
            out << "extern void cfire_os_on_signal(int32_t sig, void (*cb)(int32_t, void*), void* userdata, void (*drop)(void*));\n";
        }
        if (needs_ctx_cancel && !emitted.contains("cfire_ctx_on_cancel")) {
            out << "extern uint64_t cfire_ctx_on_cancel(cfire_handle_t ctx, cfire_closure_void cb);\n";
        }
        if (needs_time_cal) {
            out << "#ifndef CFIRE_TIME_CALENDAR_DEFINED\n"
                   "#define CFIRE_TIME_CALENDAR_DEFINED 1\n"
                   "typedef struct cfire_time_calendar {\n"
                   "    int32_t year; int32_t month; int32_t day;\n"
                   "    int32_t hour; int32_t minute; int32_t second;\n"
                   "    int32_t weekday; int32_t day_of_year;\n"
                   "} cfire_time_calendar;\n"
                   "#endif\n";
            if (!emitted.contains("cfire_time_calendar_from_utc")) {
                out << "extern cfire_time_calendar cfire_time_calendar_from_utc(int64_t unix_sec, int32_t offset_sec);\n";
            }
        }
        if (needs_surface_run && !emitted.contains("cfire_surface_run")) {
            out << "extern cfire_status_t cfire_surface_run(cfire_str_view title, int32_t width, int32_t height, "
                   "void (*on_frame)(void*, float), void* frame_ctx, cfire_drop_fn frame_drop, "
                   "void (*on_lifecycle)(void*, bool), void* life_ctx, cfire_drop_fn life_drop, cfire_error* out_err);\n";
        }
        if (needs_surface_eval && !emitted.contains("cfire_surface_set_custom_cpu_fallback_scalars")) {
            out << "extern void cfire_surface_set_custom_cpu_fallback_scalars(int32_t effect_id, "
                   "void (*fn)(void*, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float, float*, float*, float*, float*), "
                   "void* ctx, cfire_drop_fn drop);\n";
        }
        out << "\n";
    }

