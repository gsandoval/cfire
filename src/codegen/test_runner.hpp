#pragma once
// src/codegen/test_runner.hpp — Test, Fuzz & Benchmark Runner Code Generation

namespace cfire::frontend {

namespace {

[[nodiscard]] inline auto should_check_test_fd_leak(
    const FileAST& ast,
    const cfire::ir::IrProgram* prog,
    const cfire::ir::IrTestDecl* ir_td
) -> bool {
    for (const auto& imp : ast.imports) {
        if (imp.is_foreign() || imp.path == "ext:gfx/surface") return false;
    }
    for (const auto& imp : ast.file_imports) {
        if (imp.is_foreign() || imp.path == "ext:gfx/surface") return false;
    }
    if (!ir_td) return true;
    if (prog && prog->mir) {
        for (const auto& md : prog->mir->tests) {
            if (md.test_name == ir_td->ast.name && !md.check_fd_leak) {
                return false;
            }
        }
    }
    if (Emitter::stmts_reference_ident(ir_td->body, "InitWindow") ||
        Emitter::stmts_reference_ident(ir_td->body, "run_webview_test") ||
        Emitter::stmts_reference_ident(ir_td->body, "keychain")) {
        return false;
    }
    if (prog) {
        for (const auto& fn : prog->functions) {
            if (!fn.ast.receiver && Emitter::stmts_reference_ident(ir_td->body, fn.ast.name)) {
                if (Emitter::stmts_reference_ident(fn.body, "InitWindow") ||
                    Emitter::stmts_reference_ident(fn.body, "run_webview_test") ||
                    Emitter::stmts_reference_ident(fn.body, "keychain")) {
                    return false;
                }
            }
        }
    }
    return true;
}

inline void emit_fd_canary_check(Emitter& em, const std::string& td_file, int td_line) {
    em.writeln("const std::size_t fds_after = cfire::testing_detail::count_open_fds();");
    em.writeln("if (!cfire::testing_detail::current_test_failed && fds_before > 0 && fds_after > fds_before) {");
    em.writeln("    cfire::testing_detail::current_test_failed = true;");
    em.writeln(std::format("    cfire::testing_detail::failure_file = \"{}\";", td_file));
    em.writeln(std::format("    cfire::testing_detail::failure_line = {};", td_line));
    em.writeln("    cfire::testing_detail::failure_expr = \"resource leak canary\";");
    em.writeln("    cfire::testing_detail::failure_msg = cfire::rt_fmt::Buf{}.lit(\"test leaked \").val(fds_after - fds_before).lit(\" open file descriptor(s) (missing 'defer file.close()' or 'defer db.close()'?)\").str();");
    em.writeln("}");
}

inline void emit_test_record_outcome(Emitter& em, std::string_view label_cpp_expr) {
    em.writeln("double dur_ms = std::chrono::duration<double, std::milli>(end_t - start_t).count();");
    em.writeln("bool test_pass = !cfire::testing_detail::current_test_failed;");
    em.writeln("if (test_pass) {");
    em.writeln("    passed_count++;");
    em.writeln(std::format("    if (!json_mode) cfire::rt_fmt::Buf{{}}.lit(\"--- PASS: \").val({}).println();", label_cpp_expr));
    em.writeln(std::format("    records.push_back({{{}, true, dur_ms, \"\", 0, \"\"}});", label_cpp_expr));
    em.writeln("} else {");
    em.writeln("    failed_count++;");
    em.writeln("    std::string fail_detail;");
    em.writeln("    if (!cfire::testing_detail::failure_expr.empty() && !cfire::testing_detail::failure_msg.empty()) {");
    em.writeln("        fail_detail = cfire::testing_detail::failure_expr + \" (\" + cfire::testing_detail::failure_msg + \")\";");
    em.writeln("    } else if (!cfire::testing_detail::failure_expr.empty()) {");
    em.writeln("        fail_detail = cfire::testing_detail::failure_expr;");
    em.writeln("    } else {");
    em.writeln("        fail_detail = cfire::testing_detail::failure_msg;");
    em.writeln("    }");
    em.writeln(std::format("    if (!json_mode) {{ cfire::rt_fmt::Buf{{}}.lit(\"--- FAIL: \").val({}).lit(\" (\").lit(cfire::testing_detail::failure_file).push(':').val(cfire::testing_detail::failure_line).lit(\": \").lit(fail_detail).push(')').println(); if (!cfire::testing_detail::failure_trace.empty()) {{ std::string_view _tr = cfire::testing_detail::failure_trace; if (_tr.starts_with('\\n')) _tr.remove_prefix(1); cfire::rt_fmt::println_lit(_tr); }} }}", label_cpp_expr));
    em.writeln(std::format("    records.push_back({{{}, false, dur_ms, cfire::testing_detail::failure_file, cfire::testing_detail::failure_line, fail_detail + cfire::testing_detail::failure_trace}});", label_cpp_expr));
    em.writeln("}");
}

inline void emit_prep_failure_record(
    Emitter& em,
    bool is_bench,
    const std::string& td_file,
    int td_line,
    const std::string& base_name,
    const std::string& msg_cpp_expr,
    bool has_records_out
) {
    if (is_bench) {
        em.writeln("cfire::testing_detail::current_test_failed = true;");
        em.writeln(std::format("cfire::testing_detail::failure_file = \"{}\";", td_file));
        em.writeln(std::format("cfire::testing_detail::failure_line = {};", td_line));
        em.writeln("cfire::testing_detail::failure_expr = \"parameter\";");
        em.writeln(std::format("cfire::testing_detail::failure_msg = {};", msg_cpp_expr));
        em.writeln("return;");
        return;
    }
    if (has_records_out) {
        em.writeln("failed_count++;");
        em.writeln(std::format("std::string _prep_err = {};", msg_cpp_expr));
        em.writeln(std::format("if (!json_mode) cfire::rt_fmt::Buf{{}}.lit(\"--- FAIL: {} ({}:{}: \").lit(_prep_err).push(')').println();",
            base_name, td_file, td_line));
        em.writeln(std::format("records.push_back({{\"{}\", false, 0.0, \"{}\", {}, _prep_err}});",
            base_name, td_file, td_line));
        em.writeln("return;");
    }
}

[[nodiscard]] inline auto emit_test_expr_eval(
    Emitter& em,
    const cfire::ir::IrExprPtr& expr,
    int line
) -> std::string {
    if (!expr) return "{}";
    if (const auto* try_ex = std::get_if<cfire::ir::IrTry>(&expr->node)) {
        em.hoist_subexpr_tries(try_ex->inner, false, line, false);
        int id = ++em.try_count_;
        std::string tmp = std::format("_try_hdr_{}", id);
        std::string tmp_t = em.lower_type_id(
            try_ex->inner ? try_ex->inner->type : TypeId::Unknown(),
            Emitter::LowerContext::Value
        ).value_or("auto");
        em.writeln(std::format("{} {} = {};", tmp_t, tmp, em.emit_expr(try_ex->inner)));
        em.emit_try_unwrap_check(tmp, line, false);
        return std::format("std::move(*{})", tmp);
    }
    em.hoist_subexpr_tries(expr, false, line, false);
    return em.emit_expr(expr);
}

inline void emit_variation_setup(
    Emitter& em,
    const cfire::ir::IrTestDecl& ir_td,
    std::size_t v,
    const std::string& base_name,
    const std::string& td_file
) {
    const TestDecl& td = ir_td.ast;
    const auto& bv = td.bench_variations[v];
    std::string elem_t = (bv.resolved_elem_type_id != 0)
        ? em.lower_type_id(TypeId{bv.resolved_elem_type_id}, Emitter::LowerContext::Value).value_or("")
        : "";
    if (elem_t.empty()) {
        elem_t = em.lower_owning_type(bv.inferred_type);
    }
    if (elem_t.empty()) elem_t = "std::int64_t";

    em.writeln(std::format("std::vector<{}> _bv_{};", elem_t, v));
    em.writeln(std::format("if (auto _cit = cli.named_args.find(\"{}\"); _cit != cli.named_args.end() && !_cit->second.empty()) {{", bv.name));
    ++em.indent_;
    em.writeln(std::format("if constexpr (cfire::testing_detail::is_test_cli_parseable_v<{}>) {{", elem_t));
    ++em.indent_;
    em.writeln(std::format("auto _pres = cfire::testing_detail::parse_test_param_list<{}>(_cit->second, \"{}\");", elem_t, bv.name));
    em.writeln("if (!_pres) {");
    ++em.indent_;
    emit_prep_failure_record(em, td.is_bench, td_file, bv.line, base_name, "_pres.error()", !td.is_bench);
    --em.indent_;
    em.writeln("}");
    em.writeln(std::format("_bv_{} = std::move(*_pres);", v));
    --em.indent_;
    em.writeln("} else {");
    ++em.indent_;
    emit_prep_failure_record(em, td.is_bench, td_file, bv.line, base_name,
        std::format("std::string(\"variation '{}' cannot be overridden via --arg\")", bv.name), !td.is_bench);
    --em.indent_;
    em.writeln("}");
    --em.indent_;
    em.writeln("} else {");
    ++em.indent_;
    em.writeln("cfire::testing_detail::current_test_failed = false;");
    em.writeln("cfire::testing_detail::failure_file.clear();");
    em.writeln("cfire::testing_detail::failure_line = 0;");
    em.writeln("cfire::testing_detail::failure_expr.clear();");
    em.writeln("cfire::testing_detail::failure_msg.clear();");
    em.writeln(std::format("if (!cfire::testing_detail::run_test_guarded([&]() {{"));
    ++em.indent_;
    const cfire::ir::IrTestDecl::BenchVariation* ir_bv = (v < ir_td.bench_variations.size()) ? &ir_td.bench_variations[v] : nullptr;
    if (ir_bv && ir_bv->source_expr) {
        std::string rhs = emit_test_expr_eval(em, ir_bv->source_expr, bv.line);
        if (em.is_seq_view_expr(ir_bv->source_expr)) {
            rhs = std::format("cfire::bm::collect({})", rhs);
        } else if (bv.resolved_elem_type_id == TypeId::Char().index && ir_bv->source_expr->type.is_valid()) {
            TypeId src_tid = ir_bv->source_expr->type;
            const auto& sd = em.cf_.type_table.get(src_tid);
            if (src_tid == TypeId::Str() || (sd.kind == TypeKind::Borrow && sd.elem_type == TypeId::Str())) {
                rhs = std::format("cfire::bm::chars({})", rhs);
            }
        }
        em.writeln(std::format("auto&& _src_seq_{} = {};", v, rhs));
        em.writeln(std::format("using _SrcSeqT_{} = std::decay_t<decltype(_src_seq_{})>;", v, v));
        em.writeln(std::format("if constexpr (std::is_same_v<_SrcSeqT_{}, std::vector<{}>>) {{", v, elem_t));
        em.writeln(std::format("    _bv_{} = std::move(_src_seq_{});", v, v));
        em.writeln("} else {");
        em.writeln(std::format("    for (const auto& _el : _src_seq_{}) _bv_{}.push_back(_el);", v, v));
        em.writeln("}");
    } else if (ir_bv && ir_bv->range_start && ir_bv->range_end) {
        std::string rs = emit_test_expr_eval(em, ir_bv->range_start, bv.line);
        std::string re = emit_test_expr_eval(em, ir_bv->range_end, bv.line);
        em.writeln(std::format("auto _r_start_{} = static_cast<{}>({});", v, elem_t, rs));
        em.writeln(std::format("auto _r_end_{} = static_cast<{}>({});", v, elem_t, re));
        em.writeln(std::format("for ({0} _rv = _r_start_{1}; _rv {2} _r_end_{1}; ++_rv) {{ _bv_{1}.push_back(_rv); }}",
            elem_t, v, bv.range_inclusive ? "<=" : "<"));
    } else if (ir_bv) {
        for (const auto& vx : ir_bv->values) {
            std::string val_cpp = emit_test_expr_eval(em, vx, bv.line);
            em.writeln(std::format("_bv_{}.push_back({});", v, val_cpp));
        }
    }
    --em.indent_;
    em.writeln("})) {");
    ++em.indent_;
    if (td.is_bench) {
        em.writeln("return;");
    } else {
        em.writeln("failed_count++;");
        em.writeln("std::string fail_detail = cfire::testing_detail::failure_msg.empty() ? cfire::testing_detail::failure_expr : (cfire::testing_detail::failure_expr + \" (\" + cfire::testing_detail::failure_msg + \")\") ;");
        em.writeln(std::format("if (!json_mode) cfire::rt_fmt::Buf{{}}.lit(\"--- FAIL: {} (\").lit(cfire::testing_detail::failure_file).push(':').val(cfire::testing_detail::failure_line).lit(\": \").lit(fail_detail).push(')').println();", base_name));
        em.writeln(std::format("records.push_back({{\"{}\", false, 0.0, cfire::testing_detail::failure_file, cfire::testing_detail::failure_line, fail_detail}});", base_name));
        em.writeln("return;");
    }
    --em.indent_;
    em.writeln("}");
    --em.indent_;
    em.writeln("}");
}

inline void emit_typed_param_setup(
    Emitter& em,
    const cfire::ir::IrTestDecl& ir_td,
    std::size_t p,
    const std::string& base_name,
    const std::string& td_file
) {
    const TestDecl& td = ir_td.ast;
    const auto& param = td.params[p];
    std::string elem_t = em.lower_owning_type(param.type);
    if (elem_t.empty()) elem_t = "std::int64_t";

    em.writeln(std::format("std::vector<{}> _bp_{};", elem_t, p));
    if (td.is_fuzz) {
        em.writeln(std::format("bool _bp_fuzz_{} = false;", p));
    }
    em.writeln(std::format("if constexpr (cfire::testing_detail::is_test_cli_parseable_v<{}>) {{", elem_t));
    ++em.indent_;
    em.writeln(std::format("auto _pres = cfire::testing_detail::resolve_test_param_values<{}>(cli, \"{}\", {}, {}, {});",
        elem_t, param.name, p, td.params.size(), td.is_fuzz ? "false" : "true"));
    em.writeln("if (!_pres) {");
    ++em.indent_;
    emit_prep_failure_record(em, td.is_bench, td_file, param.line, base_name, "_pres.error()", !td.is_bench);
    --em.indent_;
    em.writeln("}");
    em.writeln("if (_pres->has_value()) {");
    em.writeln(std::format("    _bp_{} = std::move(**_pres);", p));
    em.writeln("}");
    --em.indent_;
    em.writeln("} else {");
    ++em.indent_;
    em.writeln(std::format("if (cli.named_args.contains(\"{}\")) {{", param.name));
    ++em.indent_;
    emit_prep_failure_record(em, td.is_bench, td_file, param.line, base_name,
        std::format("std::string(\"parameter '{}' cannot be supplied from CLI/build.cf arguments\")", param.name), !td.is_bench);
    --em.indent_;
    em.writeln("}");
    --em.indent_;
    em.writeln("}");

    const cfire::ir::IrExprPtr* ir_def = (p < ir_td.param_defaults.size() && ir_td.param_defaults[p])
        ? &ir_td.param_defaults[p]
        : nullptr;
    em.writeln(std::format("if (_bp_{}.empty()) {{", p));
    ++em.indent_;
    if (td.is_fuzz) {
        em.writeln(std::format("_bp_fuzz_{} = true;", p));
        em.writeln(std::format("_bp_{}.push_back({}{{}});", p, elem_t));
    } else if (ir_def) {
        em.writeln("cfire::testing_detail::current_test_failed = false;");
        em.writeln("cfire::testing_detail::failure_file.clear();");
        em.writeln("cfire::testing_detail::failure_line = 0;");
        em.writeln("cfire::testing_detail::failure_expr.clear();");
        em.writeln("cfire::testing_detail::failure_msg.clear();");
        em.writeln("if (!cfire::testing_detail::run_test_guarded([&]() {");
        ++em.indent_;
        std::string def_cpp = emit_test_expr_eval(em, *ir_def, param.line);
        if (em.is_seq_view_expr(*ir_def) && em.type_ref_unwrapped_is_slice(&param.type)) {
            def_cpp = std::format("cfire::bm::collect({})", def_cpp);
        }
        em.writeln(std::format("_bp_{}.push_back({});", p, def_cpp));
        --em.indent_;
        em.writeln("})) {");
        ++em.indent_;
        if (td.is_bench) {
            em.writeln("return;");
        } else {
            em.writeln("failed_count++;");
            em.writeln("std::string fail_detail = cfire::testing_detail::failure_msg.empty() ? cfire::testing_detail::failure_expr : (cfire::testing_detail::failure_expr + \" (\" + cfire::testing_detail::failure_msg + \")\") ;");
            em.writeln(std::format("if (!json_mode) cfire::rt_fmt::Buf{{}}.lit(\"--- FAIL: {} (\").lit(cfire::testing_detail::failure_file).push(':').val(cfire::testing_detail::failure_line).lit(\": \").lit(fail_detail).push(')').println();", base_name));
            em.writeln(std::format("records.push_back({{\"{}\", false, 0.0, cfire::testing_detail::failure_file, cfire::testing_detail::failure_line, fail_detail}});", base_name));
            em.writeln("return;");
        }
        --em.indent_;
        em.writeln("}");
    } else if (td.is_bench) {
        if (param.type.name == "str") {
            em.writeln(std::format("_bp_{} = std::vector<std::string>{{\"tiny\", \"medium_payload_string_64_bytes\", std::string(512, 'x')}};", p));
        } else if (elem_t == "std::int8_t" || elem_t == "std::int16_t" || elem_t == "std::int32_t" || elem_t == "std::int64_t" ||
                   elem_t == "std::uint8_t" || elem_t == "std::uint16_t" || elem_t == "std::uint32_t" || elem_t == "std::uint64_t" ||
                   elem_t == "float" || elem_t == "double") {
            em.writeln(std::format("_bp_{} = std::vector<{}>{{8, 64, 512, 4096}};", p, elem_t));
        } else {
            em.writeln("cfire::testing_detail::FuzzRng _sweep_rng(0x9E3779B97F4A7C15ULL);");
            em.writeln(std::format("_bp_{}.push_back(cfire::testing_detail::Arbitrary<{}>::generate(_sweep_rng, 0));", p, elem_t));
        }
    } else {
        std::string miss_msg = std::format(
            "missing required test parameter '{}'; pass '--arg {}=<value>', '-- <value>', or set Params in build.cf",
            param.name, param.name);
        emit_prep_failure_record(em, false, td_file, param.line, base_name,
            std::format("std::string(\"{}\")", Emitter::escape_line_path(miss_msg)), true);
    }
    --em.indent_;
    em.writeln("}");
}

inline void emit_auto_json_and_main_harness(
    Emitter& em,
    const cfire::ir::IrProgram& prog,
    const std::vector<Emitter::ShardedTestEntry>& entries,
    const std::vector<std::pair<std::string, int>>& auto_json_structs
) {
    const FileAST& ast = em.cf_.ast;
    for (std::size_t j = 0; j < auto_json_structs.size(); ++j) {
        const auto& [sname, sline] = auto_json_structs[j];
        em.writeln(std::format("inline void __cfire_auto_json_{}(std::uint64_t seed) {{", j));
        ++em.indent_;
        em.writeln("cfire::testing_detail::FuzzRng rng(seed);");
        em.writeln("for (std::size_t iter = 0; iter < 16; ++iter) {");
        ++em.indent_;
        em.writeln(std::format("auto val = cfire::testing_detail::Arbitrary<{}>::generate(rng, iter);", sname));
        em.writeln("std::string encoded = cfire::json::stringify(val);");
        em.writeln(std::format("auto decoded = cfire::json::parse<{}>(encoded);", sname));
        em.writeln(std::format("cfire::assert_true_at(decoded.has_value(), \"auto JSON round-trip parse failed for '{}'\", \"{}\", {}, \"json.parse(json.stringify(val))\");",
            sname, Emitter::escape_line_path(em.display_source_path()), sline));
        em.writeln("if (decoded.has_value()) {");
        ++em.indent_;
        em.writeln("std::string reencoded = cfire::json::stringify(*decoded);");
        em.writeln(std::format("cfire::assert_binop_at(reencoded, encoded, [](const auto& _l, const auto& _r) {{ return _l == _r; }}, \"==\", \"auto JSON round-trip mismatch for '{}'\", \"{}\", {}, \"json.stringify(decoded) == json.stringify(val)\");",
            sname, Emitter::escape_line_path(em.display_source_path()), sline));
        --em.indent_;
        em.writeln("}");
        --em.indent_;
        em.writeln("}");
        em.writeln(std::format("auto bad = cfire::json::parse<{}>(\"{{malformed_json\");", sname));
        em.writeln(std::format("cfire::assert_true_at(!bad.has_value(), \"expected malformed JSON to return Err for '{}'\", \"{}\", {}, \"!json.parse(\\\"{{malformed\\\").has_value()\");",
            sname, Emitter::escape_line_path(em.display_source_path()), sline));
        --em.indent_;
        em.writeln("}");
        em.writeln();
    }

    em.writeln("auto main(int argc, char** argv) -> int {");
    ++em.indent_;
    em.writeln("cfire_rt_init();");
    em.writeln("cfire_rt_set_test_mode(1);");
    em.writeln("#ifdef CFIRE_RELEASE_BUILD");
    em.writeln("cfire_rt_set_release_build(1);");
    em.writeln("#endif");
    em.writeln("#ifdef CFIRE_APP_ICON_PATH");
    em.writeln("cfire_rt_set_app_icon_path(CFIRE_APP_ICON_PATH);");
    em.writeln("#endif");
    em.writeln("std::setvbuf(stdout, nullptr, _IONBF, 0);");
    em.writeln("cfire::testing_detail::TestCliState cli_state;");
    em.writeln("bool json_mode = false;");
    em.writeln("bool bench_mode = false;");
    em.writeln("double bench_time_ms = 200.0;");
    em.writeln("std::size_t fuzz_runs = 100;");
    em.writeln("std::uint64_t fuzz_seed = 0x9E3779B97F4A7C15ULL;");
    em.writeln("std::string filter;");
    em.writeln("for (int i = 1; i < argc; ++i) {");
    em.writeln("    std::string_view a = argv[i];");
    em.writeln("    if (a == \"--cfire-test-json\") json_mode = true;");
    em.writeln("    else if (a == \"--cfire-bench\") bench_mode = true;");
    em.writeln("    else if (a.starts_with(\"--cfire-test-filter=\")) filter = a.substr(20);");
    em.writeln("    else if (a.starts_with(\"--cfire-fuzz-runs=\")) {");
    em.writeln("        std::size_t v = 100;");
    em.writeln("        auto sv = a.substr(18);");
    em.writeln("        std::from_chars(sv.data(), sv.data() + sv.size(), v);");
    em.writeln("        if (v > 0) fuzz_runs = v;");
    em.writeln("    } else if (a.starts_with(\"--cfire-seed=\")) {");
    em.writeln("        std::uint64_t s = 0;");
    em.writeln("        auto sv = a.substr(13);");
    em.writeln("        std::from_chars(sv.data(), sv.data() + sv.size(), s);");
    em.writeln("        if (s > 0) fuzz_seed = s;");
    em.writeln("    } else if (a.starts_with(\"--cfire-bench-time=\")) {");
    em.writeln("        std::uint64_t ms = 200;");
    em.writeln("        auto sv = a.substr(19);");
    em.writeln("        std::from_chars(sv.data(), sv.data() + sv.size(), ms);");
    em.writeln("        if (ms > 0) bench_time_ms = static_cast<double>(ms);");
    em.writeln("    } else if (a.starts_with(\"--cfire-arg=\")) {");
    em.writeln("        std::string_view kv = a.substr(12);");
    em.writeln("        auto eq = kv.find('=');");
    em.writeln("        if (eq != std::string_view::npos && eq > 0) {");
    em.writeln("            cli_state.named_args[std::string(kv.substr(0, eq))].emplace_back(kv.substr(eq + 1));");
    em.writeln("        }");
    em.writeln("    } else {");
    em.writeln("        cli_state.pos_args.emplace_back(a);");
    em.writeln("    }");
    em.writeln("}");
    em.writeln("cfire::detail::set_filtered_process_args(argc, argv);");
    em.emit_register_display_path_prefixes();
    em.writeln("(void)bench_mode; (void)bench_time_ms; (void)fuzz_runs; (void)fuzz_seed; (void)cli_state;");
    em.writeln("cfire::testing_detail::in_test_harness = true;");
    em.writeln("cfire::testing_detail::install_crash_handlers();");
    if (em.used_core_.contains("sqlite")) {
        em.writeln("(void)cfire_sqlite_warmup();");
    }
    if (em.used_core_.contains("sodium")) {
        em.writeln("(void)cfire_sodium_warmup();");
    }
    if (em.used_core_.contains("tako")) {
        em.writeln("#if defined(CFIRE_HAS_LIBTAKO)");
        em.writeln("tako_c_warmup();");
        em.writeln("#endif");
    }
    em.writeln("int passed_count = 0;");
    em.writeln("int failed_count = 0;");
    em.writeln("std::vector<cfire::testing_detail::TestResultRecord> records;");
    em.writeln("std::vector<cfire::testing_detail::BenchStats> bench_records;");
    for (const auto& entry : entries) {
        const auto& ir_td = prog.tests[entry.ast_test_idx];
        const auto& td = ir_td.ast;
        const std::string& sfx = entry.sym_suffix;
        std::string t_name = Emitter::escape_line_path(td.name);
        if (td.is_bench) {
            em.writeln(std::format("__cfire_bench_runner_{}(!bench_mode, bench_time_ms, json_mode, filter, bench_records, passed_count, failed_count, records, cli_state);", sfx));
            continue;
        }
        if (td.is_fuzz) {
            em.writeln("if (!bench_mode) {");
            em.writeln(std::format("    __cfire_fuzz_runner_{}(fuzz_runs, fuzz_seed, filter, json_mode, passed_count, failed_count, records, cli_state);", sfx));
            em.writeln("}");
            continue;
        }
        if (!td.bench_variations.empty() || !td.params.empty()) {
            em.writeln("if (!bench_mode) {");
            em.writeln(std::format("    __cfire_test_runner_{}(filter, json_mode, passed_count, failed_count, records, cli_state);", sfx));
            em.writeln("}");
            continue;
        }

        em.writeln("if (!bench_mode) {");
        ++em.indent_;
        em.writeln(std::format("if (filter.empty() || std::string_view(\"{}\").find(filter) != std::string_view::npos) {{", t_name));
        ++em.indent_;
        em.writeln(std::format("if (!json_mode) cfire::rt_fmt::println_lit(\"=== RUN   {}\");", t_name));
        em.writeln(std::format("cfire::testing_detail::begin_test(\"{}\", \"{}\", {});", t_name,
            Emitter::escape_line_path(em.display_source_path(td.source_path)), td.line));
        em.writeln("cfire::testing_detail::current_test_failed = false;");
        em.writeln("cfire::testing_detail::failure_file.clear();");
        em.writeln("cfire::testing_detail::failure_line = 0;");
        em.writeln("cfire::testing_detail::failure_expr.clear();");
        em.writeln("cfire::testing_detail::failure_msg.clear();");
        em.writeln("cfire::testing_detail::failure_trace.clear();");
        const bool check_fd_leak = should_check_test_fd_leak(ast, &prog, &ir_td);
        if (check_fd_leak) {
            em.writeln("const std::size_t fds_before = cfire::testing_detail::count_open_fds();");
        }
        em.writeln("auto start_t = std::chrono::steady_clock::now();");
        em.writeln(std::format("(void)cfire::testing_detail::run_test_guarded([&] {{ __cfire_test_{}(); }});", sfx));
        em.writeln("auto end_t = std::chrono::steady_clock::now();");
        em.writeln("cfire::testing_detail::end_test();");
        if (check_fd_leak) {
            std::string td_file = Emitter::escape_line_path(em.display_source_path(td.source_path));
            emit_fd_canary_check(em, td_file, td.line);
        }
        emit_test_record_outcome(em, std::format("\"{}\"", t_name));
        --em.indent_;
        em.writeln("}");
        --em.indent_;
        em.writeln("}");
    }
    for (std::size_t j = 0; j < auto_json_structs.size(); ++j) {
        const auto& [sname, sline] = auto_json_structs[j];
        std::string auto_name = std::format("[auto] json round-trip: {}", sname);
        em.writeln("if (!bench_mode) {");
        ++em.indent_;
        em.writeln(std::format("if (filter.empty() || std::string_view(\"{}\").find(filter) != std::string_view::npos) {{", auto_name));
        ++em.indent_;
        em.writeln(std::format("if (!json_mode) cfire::rt_fmt::println_lit(\"=== RUN   {}\");", auto_name));
        em.writeln(std::format("cfire::testing_detail::begin_test(\"{}\", \"{}\", {});", auto_name,
            Emitter::escape_line_path(em.display_source_path()), sline));
        em.writeln("cfire::testing_detail::current_test_failed = false;");
        em.writeln("cfire::testing_detail::failure_file.clear();");
        em.writeln("cfire::testing_detail::failure_line = 0;");
        em.writeln("cfire::testing_detail::failure_expr.clear();");
        em.writeln("cfire::testing_detail::failure_msg.clear();");
        em.writeln("cfire::testing_detail::failure_trace.clear();");
        em.writeln("auto start_t = std::chrono::steady_clock::now();");
        em.writeln(std::format("(void)cfire::testing_detail::run_test_guarded([&] {{ __cfire_auto_json_{}(fuzz_seed); }});", j));
        em.writeln("auto end_t = std::chrono::steady_clock::now();");
        em.writeln("cfire::testing_detail::end_test();");
        em.writeln("double dur_ms = std::chrono::duration<double, std::milli>(end_t - start_t).count();");
        em.writeln("if (!cfire::testing_detail::current_test_failed) {");
        em.writeln("    passed_count++;");
        em.writeln(std::format("    if (!json_mode) cfire::rt_fmt::println_lit(\"--- PASS: {}\");", auto_name));
        em.writeln(std::format("    records.push_back({{\"{}\", true, dur_ms, \"\", 0, \"\"}});", auto_name));
        em.writeln("} else {");
        em.writeln("    failed_count++;");
        em.writeln("    std::string fail_detail = cfire::testing_detail::failure_expr + \" (\" + cfire::testing_detail::failure_msg + \")\";");
        em.writeln("    if (!json_mode) cfire::rt_fmt::Buf{}.lit(\"--- FAIL: " + auto_name + " (\").lit(cfire::testing_detail::failure_file).push(':').val(cfire::testing_detail::failure_line).lit(\": \").lit(fail_detail).push(')').println();");
        em.writeln(std::format("    records.push_back({{\"{}\", false, dur_ms, cfire::testing_detail::failure_file, cfire::testing_detail::failure_line, fail_detail}});", auto_name));
        em.writeln("}");
        --em.indent_;
        em.writeln("}");
        --em.indent_;
        em.writeln("}");
    }
    em.writeln("if (json_mode) {");
    em.writeln("    auto escape_json = [](std::string_view s) -> std::string {");
    em.writeln("        std::string out;");
    em.writeln("        for (char c : s) {");
    em.writeln("            if (c == '\"') out += \"\\\\\\\"\";");
    em.writeln("            else if (c == '\\\\') out += \"\\\\\\\\\";");
    em.writeln("            else if (c == '\\n') out += \"\\\\n\";");
    em.writeln("            else out += c;");
    em.writeln("        }");
    em.writeln("        return out;");
    em.writeln("    };");
    em.writeln("    constexpr cfire::rt_fmt::Spec _sp_f2{' ', '\\0', '\\0', 'f', false, false, -1, 2};");
    em.writeln("    constexpr cfire::rt_fmt::Spec _sp_f1{' ', '\\0', '\\0', 'f', false, false, -1, 1};");
    em.writeln("    cfire::rt_fmt::Buf _jout;");
    em.writeln("    _jout.lit(\"{\\\"success\\\": \").lit(failed_count == 0 ? \"true\" : \"false\").lit(\", \\\"passed\\\": \").val(passed_count).lit(\", \\\"failed\\\": \").val(failed_count).lit(\", \\\"tests\\\": [\");");
    em.writeln("    for (std::size_t r = 0; r < records.size(); ++r) {");
    em.writeln("        if (r > 0) _jout.lit(\", \");");
    em.writeln("        const auto& rec = records[r];");
    em.writeln("        _jout.lit(\"{\\\"name\\\": \\\"\").lit(escape_json(rec.name)).lit(\"\\\", \\\"status\\\": \\\"\").lit(rec.passed ? \"pass\" : \"fail\").lit(\"\\\", \\\"duration_ms\\\": \").fmt(rec.duration_ms, _sp_f2).lit(\", \\\"file\\\": \\\"\").lit(escape_json(rec.file)).lit(\"\\\", \\\"line\\\": \").val(rec.line).lit(\", \\\"error\\\": \\\"\").lit(escape_json(rec.error)).lit(\"\\\"}\");");
    em.writeln("    }");
    em.writeln("    _jout.lit(\"], \\\"benchmarks\\\": [\");");
    em.writeln("    for (std::size_t b = 0; b < bench_records.size(); ++b) {");
    em.writeln("        if (b > 0) _jout.lit(\", \");");
    em.writeln("        const auto& br = bench_records[b];");
    em.writeln("        _jout.lit(\"{\\\"name\\\": \\\"\").lit(escape_json(br.name)).lit(\"\\\", \\\"iters\\\": \").val(br.total_iters).lit(\", \\\"min_ns\\\": \").fmt(br.min_ns, _sp_f2).lit(\", \\\"p50_ns\\\": \").fmt(br.p50_ns, _sp_f2).lit(\", \\\"mean_ns\\\": \").fmt(br.mean_ns, _sp_f2).lit(\", \\\"p99_ns\\\": \").fmt(br.p99_ns, _sp_f2).lit(\", \\\"stddev_pct\\\": \").fmt(br.stddev_pct, _sp_f2).lit(\", \\\"ops_per_sec\\\": \").fmt(br.ops_per_sec, _sp_f1).push('}');");
    em.writeln("    }");
    em.writeln("    _jout.lit(\"]}\").println();");
    em.writeln("} else {");
    em.writeln("    if (failed_count == 0) {");
    em.writeln("        cfire::rt_fmt::Buf{}.lit(\"PASS (\").val(passed_count).lit(\" cfire tests succeeded)\").println();");
    em.writeln("    } else {");
    em.writeln("        cfire::rt_fmt::Buf{}.lit(\"FAIL (\").val(failed_count).lit(\" of \").val(passed_count + failed_count).lit(\" cfire tests failed)\").println();");
    em.writeln("    }");
    em.writeln("}");
    em.writeln("return failed_count > 0 ? 1 : 0;");
    --em.indent_;
    em.writeln("}");
}

} // namespace

CFIRE_CG_INLINE auto Emitter::collect_auto_json_structs(const cfire::ir::IrProgram& prog) const
    -> std::vector<std::pair<std::string, int>> {
    std::vector<std::pair<std::string, int>> auto_json_structs;
    if (test_mode_ && used_core_.contains("json")) {
        for (const auto& ir_st : prog.structs) {
            const auto& st = ir_st.ast;
            auto it = cf_.struct_tags.find(st.name);
            if (it == cf_.struct_tags.end()) continue;
            bool has_json_or_desc = false;
            for (const auto& t : it->second) {
                if (!t.json_key.empty() || t.custom_tags.contains("desc") || t.custom_tags.contains("validate")) {
                    has_json_or_desc = true;
                    break;
                }
            }
            if (!has_json_or_desc) continue;
            bool supported = st.type_params.empty() && json_support::can_emit_json_struct(cf_, st);
            if (supported) {
                for (const auto& fld : st.fields) {
                    if (is_non_value_field_type(fld.type, 0)) {
                        supported = false;
                        break;
                    }
                }
            }
            if (supported) {
                auto_json_structs.emplace_back(st.name, st.line);
            }
        }
    }
    return auto_json_structs;
}

CFIRE_CG_INLINE void Emitter::emit_test_runner(const cfire::ir::IrProgram& prog, bool has_user_main) {
    auto auto_json_structs = collect_auto_json_structs(prog);

    std::vector<ShardedTestEntry> entries;
    entries.reserve(prog.tests.size());
    for (std::size_t i = 0; i < prog.tests.size(); ++i) {
        std::string sfx = std::to_string(i);
        emit_test_decl(prog.tests[i], sfx, false);
        writeln();
        entries.push_back(ShardedTestEntry{i, std::move(sfx)});
    }

    if ((test_mode_ || !has_user_main) && (!entries.empty() || !auto_json_structs.empty())) {
        emit_auto_json_and_main_harness(*this, prog, entries, auto_json_structs);
    }
}

CFIRE_CG_INLINE void Emitter::emit_sharded_test_main(
    const cfire::ir::IrProgram& prog,
    bool has_user_main,
    const std::vector<ShardedTestEntry>& entries
) {
    auto auto_json_structs = collect_auto_json_structs(prog);
    if (!((test_mode_ || !has_user_main) && (!entries.empty() || !auto_json_structs.empty()))) {
        return;
    }

    for (const auto& entry : entries) {
        const auto& td = prog.tests[entry.ast_test_idx].ast;
        const std::string& sfx = entry.sym_suffix;
        if (td.is_bench) {
            writeln(std::format("void __cfire_bench_runner_{}(bool smoke_only, double budget_ms, bool json_mode, std::string_view filter, std::vector<cfire::testing_detail::BenchStats>& out_stats, int& passed_count, int& failed_count, std::vector<cfire::testing_detail::TestResultRecord>& records, const cfire::testing_detail::TestCliState& cli);", sfx));
        } else if (td.is_fuzz) {
            writeln(std::format("void __cfire_fuzz_runner_{}(std::size_t runs, std::uint64_t seed, std::string_view filter, bool json_mode, int& passed_count, int& failed_count, std::vector<cfire::testing_detail::TestResultRecord>& records, const cfire::testing_detail::TestCliState& cli);", sfx));
        } else if (!td.bench_variations.empty() || !td.params.empty()) {
            writeln(std::format("void __cfire_test_runner_{}(std::string_view filter, bool json_mode, int& passed_count, int& failed_count, std::vector<cfire::testing_detail::TestResultRecord>& records, const cfire::testing_detail::TestCliState& cli);", sfx));
        } else {
            writeln(std::format("void __cfire_test_{}();", sfx));
        }
    }
    if (!entries.empty()) writeln();

    emit_auto_json_and_main_harness(*this, prog, entries, auto_json_structs);
}

CFIRE_CG_INLINE void Emitter::emit_test_decl(const cfire::ir::IrTestDecl& ir_td, std::size_t idx) {
    emit_test_decl(ir_td, std::to_string(idx), false);
}

CFIRE_CG_INLINE void Emitter::emit_test_decl(const cfire::ir::IrTestDecl& ir_td, const std::string& sym_suffix, bool non_inline) {
    const TestDecl& td = ir_td.ast;
    struct PkgGuard {
        std::string& slot;
        std::string prev;
        explicit PkgGuard(std::string& s, const std::string& next) : slot(s), prev(s) { slot = next; }
        ~PkgGuard() { slot = prev; }
    } pkg_guard(cur_pkg_, td.package_name);
    set_source_path(td.source_path);
    if (td.line > 0) emit_line_directive(td.line);
    cur_fn_ = std::format("__cfire_test_{}", sym_suffix);
    cur_fn_display_name_ = std::format("{} \"{}\"", td.is_bench ? "bench" : (td.is_fuzz ? "fuzz" : "test"), td.name);
    defer_count_ = 0;
    in_test_ = true;
    in_fallible_void_ = false;
    cur_fn_is_fallible_ = false;

    std::string param_sig;
    for (std::size_t i = 0; i < td.params.size(); ++i) {
        if (!param_sig.empty()) param_sig += ", ";
        std::string pt = lower_param_type("in", td.params[i].type);
        param_sig += std::format("{} {}", pt, td.params[i].name);
    }
    for (std::size_t i = 0; i < td.bench_variations.size(); ++i) {
        if (!param_sig.empty()) param_sig += ", ";
        const auto& bv = td.bench_variations[i];
        std::string pt = (bv.resolved_elem_type_id != 0)
            ? lower_type_id(TypeId{bv.resolved_elem_type_id}, LowerContext::ParamIn).value_or("")
            : "";
        if (pt.empty()) pt = lower_param_type("in", bv.inferred_type);
        if (pt.empty()) pt = "std::int64_t";
        param_sig += std::format("{} {}", pt, bv.name);
    }

    const bool is_parameterized_test = !td.is_bench && !td.is_fuzz && (!td.bench_variations.empty() || !td.params.empty());
    const bool has_external_runner = td.is_bench || td.is_fuzz || is_parameterized_test;
    const std::string body_fn_qual = non_inline ? (has_external_runner ? "static " : "") : "inline ";
    const std::string runner_qual = non_inline ? "" : "inline ";

    writeln(std::format("{}void {}({}) {{", body_fn_qual, cur_fn_, param_sig));
    ++indent_;
    for (const auto& st : ir_td.body) emit_stmt(st, false);
    --indent_;
    writeln("}");
    cur_fn_display_name_.clear();

    if (!has_external_runner) {
        in_test_ = false;
        return;
    }

    const std::string base_name = escape_line_path(td.name);
    const std::string td_file = escape_line_path(display_source_path(td.source_path));
    const bool check_fd_leak = should_check_test_fd_leak(cf_.ast, prog_, &ir_td);

    if (td.is_bench) {
        writeln(std::format("{}void __cfire_bench_runner_{}(bool smoke_only, double budget_ms, bool json_mode, std::string_view filter, std::vector<cfire::testing_detail::BenchStats>& out_stats, int& passed_count, int& failed_count, std::vector<cfire::testing_detail::TestResultRecord>& records, const cfire::testing_detail::TestCliState& cli) {{", runner_qual, sym_suffix));
    } else if (td.is_fuzz) {
        writeln(std::format("{}void __cfire_fuzz_runner_{}(std::size_t runs, std::uint64_t seed, std::string_view filter, bool json_mode, int& passed_count, int& failed_count, std::vector<cfire::testing_detail::TestResultRecord>& records, const cfire::testing_detail::TestCliState& cli) {{", runner_qual, sym_suffix));
    } else {
        writeln(std::format("{}void __cfire_test_runner_{}(std::string_view filter, bool json_mode, int& passed_count, int& failed_count, std::vector<cfire::testing_detail::TestResultRecord>& records, const cfire::testing_detail::TestCliState& cli) {{", runner_qual, sym_suffix));
    }
    ++indent_;
    writeln("(void)cli; (void)filter; (void)json_mode;");

    if (td.is_bench) {
        if (td.bench_variations.empty() && td.params.empty()) {
            writeln(std::format("if (!filter.empty() && std::string_view(\"{}\").find(filter) == std::string_view::npos) return;", base_name));
        } else {
            writeln("bool _bench_header_printed = false;");
            writeln("bool _bench_any_matched = false;");
            writeln(std::format("if (filter.empty() || std::string_view(\"{}\").find(filter) != std::string_view::npos) {{", base_name));
            writeln(std::format("    if (!json_mode) cfire::rt_fmt::println_lit(\"=== BENCH {}\");", base_name));
            writeln("    _bench_header_printed = true;");
            writeln("}");
        }
        if (td.bench_variations.empty() && td.params.empty()) {
            writeln(std::format("if (!json_mode) cfire::rt_fmt::println_lit(\"=== BENCH {}\");", base_name));
        }
        writeln(std::format("cfire::testing_detail::begin_test(\"{}\", \"{}\", {});", base_name, td_file, td.line));
        writeln("cfire::testing_detail::current_test_failed = false;");
        writeln("cfire::testing_detail::failure_file.clear();");
        writeln("cfire::testing_detail::failure_line = 0;");
        writeln("cfire::testing_detail::failure_expr.clear();");
        writeln("cfire::testing_detail::failure_msg.clear();");
        writeln("cfire::testing_detail::failure_trace.clear();");
        writeln("auto bench_start_t = std::chrono::steady_clock::now();");
        writeln("(void)cfire::testing_detail::run_test_guarded([&]() {");
        ++indent_;
    }

    // Prepare variation lists (`|x in expr|`) and typed parameter lists (`|y: T [= default]|`)
    for (std::size_t v = 0; v < td.bench_variations.size(); ++v) {
        emit_variation_setup(*this, ir_td, v, base_name, td_file);
    }
    for (std::size_t p = 0; p < td.params.size(); ++p) {
        emit_typed_param_setup(*this, ir_td, p, base_name, td_file);
    }

    // Open outer Cartesian product loops (variations first, then typed/sweep/default params)
    for (std::size_t v = 0; v < td.bench_variations.size(); ++v) {
        writeln(std::format("for (const auto& _bv_val_{} : _bv_{}) {{", v, v));
        ++indent_;
    }
    for (std::size_t p = 0; p < td.params.size(); ++p) {
        writeln(std::format("for (const auto& _bp_val_{} : _bp_{}) {{", p, p));
        ++indent_;
    }

    const bool has_loop_dims = !td.bench_variations.empty() || !td.params.empty();
    // Build sub-case label (`base_name` or `base_name/p=v...`)
    if (td.is_fuzz && !td.params.empty()) {
        // For fuzz blocks, omit unbound Arbitrary<T> params from the outer sub-case label so plain `fuzz "name" |x: i64|` keeps label `"name"`.
        writeln(std::format("std::string _label = \"{}\";", base_name));
        for (std::size_t v = 0; v < td.bench_variations.size(); ++v) {
            writeln(std::format("_label += cfire::rt_fmt::Buf{{}}.lit(\"/{}=\").val(cfire::testing_detail::format_fuzz_arg(_bv_val_{})).str();",
                td.bench_variations[v].name, v));
        }
        for (std::size_t p = 0; p < td.params.size(); ++p) {
            writeln(std::format("if (!_bp_fuzz_{}) _label += cfire::rt_fmt::Buf{{}}.lit(\"/{}=\").val(cfire::testing_detail::format_fuzz_arg(_bp_val_{})).str();",
                p, td.params[p].name, p));
        }
    } else if (has_loop_dims) {
        writeln(std::format("std::string _label = cfire::rt_fmt::Buf{{}}.lit(\"{}\")", base_name));
        for (std::size_t v = 0; v < td.bench_variations.size(); ++v) {
            writeln(std::format("    .lit(\"/{}=\").val(cfire::testing_detail::format_fuzz_arg(_bv_val_{}))", td.bench_variations[v].name, v));
        }
        for (std::size_t p = 0; p < td.params.size(); ++p) {
            writeln(std::format("    .lit(\"/{}=\").val(cfire::testing_detail::format_fuzz_arg(_bp_val_{}))", td.params[p].name, p));
        }
        writeln("    .str();");
    } else {
        writeln(std::format("std::string _label = \"{}\";", base_name));
    }

    if (td.is_bench) {
        std::string call_args;
        for (std::size_t p = 0; p < td.params.size(); ++p) {
            if (!call_args.empty()) call_args += ", ";
            call_args += std::format("_bp_val_{}", p);
        }
        for (std::size_t v = 0; v < td.bench_variations.size(); ++v) {
            if (!call_args.empty()) call_args += ", ";
            call_args += std::format("_bv_val_{}", v);
        }
        if (has_loop_dims) {
            writeln(std::format("if (!filter.empty() && std::string_view(\"{}\").find(filter) == std::string_view::npos && _label.find(filter) == std::string_view::npos) continue;", base_name));
            writeln("_bench_any_matched = true;");
            writeln("if (!_bench_header_printed) {");
            writeln(std::format("    if (!json_mode) cfire::rt_fmt::println_lit(\"=== BENCH {}\");", base_name));
            writeln("    _bench_header_printed = true;");
            writeln("}");
        }
        writeln(std::format("auto _st = cfire::testing_detail::run_benchmark(_label, [&]() {{ {}({}); }}, budget_ms, smoke_only);",
            cur_fn_, call_args));
        writeln("out_stats.push_back(_st);");
        writeln("if (!smoke_only && !json_mode) cfire::testing_detail::print_bench_row(_st);");
    } else if (td.is_fuzz) {
        writeln(std::format("if (filter.empty() || std::string_view(\"{}\").find(filter) != std::string_view::npos || _label.find(filter) != std::string_view::npos) {{", base_name));
        ++indent_;
        writeln("if (!json_mode) cfire::rt_fmt::Buf{}.lit(\"=== RUN   \").lit(_label).println();");
        writeln(std::format("cfire::testing_detail::begin_test(_label, \"{}\", {});", td_file, td.line));
        writeln("cfire::testing_detail::current_test_failed = false;");
        writeln("cfire::testing_detail::failure_file.clear();");
        writeln("cfire::testing_detail::failure_line = 0;");
        writeln("cfire::testing_detail::failure_expr.clear();");
        writeln("cfire::testing_detail::failure_msg.clear();");
        writeln("cfire::testing_detail::failure_trace.clear();");
        if (check_fd_leak) {
            writeln("const std::size_t fds_before = cfire::testing_detail::count_open_fds();");
        }
        writeln("auto start_t = std::chrono::steady_clock::now();");
        writeln("cfire::testing_detail::FuzzRng rng(seed);");
        writeln("for (std::size_t iter = 0; iter < runs; ++iter) {");
        ++indent_;
        std::string call_args;
        for (std::size_t p = 0; p < td.params.size(); ++p) {
            std::string p_cpp = lower_owning_type(td.params[p].type);
            if (p_cpp.empty()) p_cpp = "std::int64_t";
            writeln(std::format("{} arg_{} = _bp_fuzz_{} ? cfire::testing_detail::Arbitrary<{}>::generate(rng, iter) : _bp_val_{};",
                p_cpp, p, p, p_cpp, p));
            if (!call_args.empty()) call_args += ", ";
            call_args += std::format("arg_{}", p);
        }
        for (std::size_t v = 0; v < td.bench_variations.size(); ++v) {
            if (!call_args.empty()) call_args += ", ";
            call_args += std::format("_bv_val_{}", v);
        }
        writeln(std::format("if (cfire::testing_detail::run_test_guarded([&] {{ {}({}); }})) {{", cur_fn_, call_args));
        writeln("} else {");
        ++indent_;
        writeln("std::string orig_file = cfire::testing_detail::failure_file;");
        writeln("int orig_line = cfire::testing_detail::failure_line;");
        writeln("std::string orig_expr = cfire::testing_detail::failure_expr;");
        writeln("std::string orig_msg = cfire::testing_detail::failure_msg;");
        if (!td.params.empty()) {
            writeln("bool any_fuzz_p = false;");
            for (std::size_t p = 0; p < td.params.size(); ++p) {
                writeln(std::format("if (_bp_fuzz_{}) any_fuzz_p = true;", p));
            }
            writeln("if (any_fuzz_p) {");
            ++indent_;
            writeln("for (int shrink_round = 0; shrink_round < 128; ++shrink_round) {");
            ++indent_;
            writeln("bool shrunk_any = false;");
            for (std::size_t p = 0; p < td.params.size(); ++p) {
                writeln(std::format("if (_bp_fuzz_{}) {{", p));
                ++indent_;
                writeln(std::format("auto cands_{} = cfire::testing_detail::shrink_candidates(arg_{});", p, p));
                writeln(std::format("auto saved_{} = arg_{};", p, p));
                writeln(std::format("for (const auto& cand : cands_{}) {{", p));
                ++indent_;
                writeln(std::format("arg_{} = cand;", p));
                writeln("cfire::testing_detail::current_test_failed = false;");
                writeln(std::format("if (cfire::testing_detail::run_test_guarded([&] {{ {}({}); }})) {{", cur_fn_, call_args));
                writeln(std::format("    arg_{} = saved_{};", p, p));
                writeln("} else {");
                writeln("    orig_file = cfire::testing_detail::failure_file;");
                writeln("    orig_line = cfire::testing_detail::failure_line;");
                writeln("    orig_expr = cfire::testing_detail::failure_expr;");
                writeln("    orig_msg = cfire::testing_detail::failure_msg;");
                writeln("    shrunk_any = true;");
                writeln("    break;");
                writeln("}");
                --indent_;
                writeln("}");
                --indent_;
                writeln("}");
            }
            writeln("if (!shrunk_any) break;");
            --indent_;
            writeln("}");
            --indent_;
            writeln("}");
        }
        writeln("cfire::testing_detail::current_test_failed = true;");
        writeln("cfire::testing_detail::failure_file = orig_file;");
        writeln("cfire::testing_detail::failure_line = orig_line;");
        writeln("cfire::testing_detail::failure_expr = orig_expr;");
        if (!td.params.empty()) {
            writeln("cfire::rt_fmt::Buf _ce_buf;");
            for (std::size_t p = 0; p < td.params.size(); ++p) {
                writeln(std::format("_ce_buf.lit(\"{}{}=\").val(cfire::testing_detail::format_fuzz_arg(arg_{}));",
                    p > 0 ? ", " : "", td.params[p].name, p));
            }
            writeln("cfire::testing_detail::failure_msg = cfire::rt_fmt::Buf{}.lit(orig_msg).lit(\" [shrunk counterexample after \").val(iter + 1).lit(\" run(s): (\").lit(_ce_buf.view()).lit(\") | reproduce: --seed \").val(seed).push(']').str();");
        } else {
            writeln("cfire::testing_detail::failure_msg = cfire::rt_fmt::Buf{}.lit(orig_msg).lit(\" [failed at run \").val(iter + 1).lit(\" | reproduce: --seed \").val(seed).push(']').str();");
        }
        writeln("break;");
        --indent_;
        writeln("}");
        --indent_;
        writeln("}");
        writeln("auto end_t = std::chrono::steady_clock::now();");
        writeln("cfire::testing_detail::end_test();");
        if (check_fd_leak) {
            emit_fd_canary_check(*this, td_file, td.line);
        }
        emit_test_record_outcome(*this, "_label");
        --indent_;
        writeln("}");
    } else {
        // Parameterized `test` sub-case
        std::string call_args;
        for (std::size_t p = 0; p < td.params.size(); ++p) {
            if (!call_args.empty()) call_args += ", ";
            call_args += std::format("_bp_val_{}", p);
        }
        for (std::size_t v = 0; v < td.bench_variations.size(); ++v) {
            if (!call_args.empty()) call_args += ", ";
            call_args += std::format("_bv_val_{}", v);
        }
        writeln(std::format("if (filter.empty() || std::string_view(\"{}\").find(filter) != std::string_view::npos || _label.find(filter) != std::string_view::npos) {{", base_name));
        ++indent_;
        writeln("if (!json_mode) cfire::rt_fmt::Buf{}.lit(\"=== RUN   \").lit(_label).println();");
        writeln(std::format("cfire::testing_detail::begin_test(_label, \"{}\", {});", td_file, td.line));
        writeln("cfire::testing_detail::current_test_failed = false;");
        writeln("cfire::testing_detail::failure_file.clear();");
        writeln("cfire::testing_detail::failure_line = 0;");
        writeln("cfire::testing_detail::failure_expr.clear();");
        writeln("cfire::testing_detail::failure_msg.clear();");
        writeln("cfire::testing_detail::failure_trace.clear();");
        if (check_fd_leak) {
            writeln("const std::size_t fds_before = cfire::testing_detail::count_open_fds();");
        }
        writeln("auto start_t = std::chrono::steady_clock::now();");
        writeln(std::format("(void)cfire::testing_detail::run_test_guarded([&] {{ {}({}); }});", cur_fn_, call_args));
        writeln("auto end_t = std::chrono::steady_clock::now();");
        writeln("cfire::testing_detail::end_test();");
        if (check_fd_leak) {
            emit_fd_canary_check(*this, td_file, td.line);
        }
        emit_test_record_outcome(*this, "_label");
        --indent_;
        writeln("}");
    }

    // Close outer loops
    for (std::size_t p = 0; p < td.params.size(); ++p) {
        --indent_;
        writeln("}");
    }
    for (std::size_t v = 0; v < td.bench_variations.size(); ++v) {
        --indent_;
        writeln("}");
    }

    if (td.is_bench) {
        --indent_;
        writeln("});");
        writeln("auto bench_end_t = std::chrono::steady_clock::now();");
        writeln("cfire::testing_detail::end_test();");
        writeln("double dur_ms = std::chrono::duration<double, std::milli>(bench_end_t - bench_start_t).count();");
        if (td.bench_variations.empty() && td.params.empty()) {
            writeln("bool _should_record = true;");
        } else {
            writeln(std::format("bool _should_record = _bench_any_matched || filter.empty() || std::string_view(\"{}\").find(filter) != std::string_view::npos || cfire::testing_detail::current_test_failed;", base_name));
            writeln("if (cfire::testing_detail::current_test_failed && !_bench_header_printed && !json_mode) {");
            writeln(std::format("    cfire::rt_fmt::println_lit(\"=== BENCH {}\");", base_name));
            writeln("}");
        }
        writeln("if (_should_record) {");
        ++indent_;
        writeln("if (!cfire::testing_detail::current_test_failed) {");
        writeln("    passed_count++;");
        writeln(std::format("    if (!json_mode && smoke_only) cfire::rt_fmt::println_lit(\"--- PASS: {}\");", base_name));
        writeln(std::format("    records.push_back({{\"{}\", true, dur_ms, \"\", 0, \"\"}});", base_name));
        writeln("} else {");
        writeln("    failed_count++;");
        writeln("    std::string fail_detail = cfire::testing_detail::failure_msg.empty() ? cfire::testing_detail::failure_expr : cfire::testing_detail::failure_msg;");
        writeln(std::format("    if (!json_mode) {{ cfire::rt_fmt::Buf{{}}.lit(\"--- FAIL: {} (\").lit(cfire::testing_detail::failure_file).push(':').val(cfire::testing_detail::failure_line).lit(\": \").lit(fail_detail).push(')').println(); if (!cfire::testing_detail::failure_trace.empty()) {{ std::string_view _tr = cfire::testing_detail::failure_trace; if (_tr.starts_with('\\n')) _tr.remove_prefix(1); cfire::rt_fmt::println_lit(_tr); }} }}", base_name));
        writeln(std::format("    records.push_back({{\"{}\", false, dur_ms, cfire::testing_detail::failure_file, cfire::testing_detail::failure_line, fail_detail + cfire::testing_detail::failure_trace}});", base_name));
        writeln("}");
        --indent_;
        writeln("}");
    }

    --indent_;
    writeln("}");
    in_test_ = false;
}

} // namespace cfire::frontend
