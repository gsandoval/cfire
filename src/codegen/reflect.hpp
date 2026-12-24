#pragma once
// src/codegen/reflect.hpp — Struct Reflection, Arbitrary Fuzzing, CLI, JSON & SQLite Code Generation

namespace cfire::frontend {

CFIRE_CG_INLINE void Emitter::emit_struct_reflection(const cfire::ir::IrStructDecl& ir_st) {
    const StructDecl& st = ir_st.ast;
    struct PkgGuard {
        std::string& slot;
        std::string prev;
        PkgGuard(std::string& s, std::string_view next) : slot(s), prev(s) {
            if (!next.empty()) slot = std::string(next);
        }
        ~PkgGuard() { slot = prev; }
    } pkg_guard(cur_pkg_, st.package_name);

    const bool emit_meta = (reflect_emit_mode_ == ReflectEmitMode::InlineAll ||
                            reflect_emit_mode_ == ReflectEmitMode::MetaOnly);
    const bool emit_decls_only = (reflect_emit_mode_ == ReflectEmitMode::HeaderDeclsOnly);
    const std::string opt_inline = (reflect_emit_mode_ == ReflectEmitMode::InlineAll) ? "inline " : "";

    if (emit_meta) {
        writeln();
        if (!st.type_params.empty()) {
            std::string tparams, targs;
            for (std::size_t i = 0; i < st.type_params.size(); ++i) {
                if (i > 0) {
                    tparams += ", ";
                    targs += ", ";
                }
                tparams += "typename " + st.type_params[i].name;
                targs += st.type_params[i].name;
            }
            writeln(std::format("template <{}>", tparams));
            writeln(std::format("struct cfire::reflect_struct<{}<{}> > {{", st.name, targs));
        } else {
            writeln("template <>");
            writeln(std::format("struct cfire::reflect_struct<{}> {{", st.name));
        }
        ++indent_;
        writeln(std::format("static constexpr std::string_view name = \"{}\";", st.name));
        writeln(std::format("static constexpr std::size_t field_count = {};", st.fields.size()));
        writeln("static constexpr std::array<std::string_view, " + std::to_string(st.fields.size()) + "> field_names = {");
        ++indent_;
        for (const auto& fld : st.fields) {
            writeln(std::format("\"{}\",", fld.name));
        }
        --indent_;
        writeln("};");
        writeln("static constexpr std::array<std::string_view, " + std::to_string(st.fields.size()) + "> field_tags = {");
        ++indent_;
        for (const auto& fld : st.fields) {
            writeln(std::format("R\"tag({})tag\",", fld.raw_tag));
        }
        --indent_;
        writeln("};");
        --indent_;
        writeln("};");
    }
    if (reflect_emit_mode_ == ReflectEmitMode::MetaOnly) {
        return;
    }

    auto tags_it = cf_.struct_tags.find(st.name);

    bool can_emit_arbitrary = emit_arbitrary_reflection_ && st.type_params.empty();
    if (can_emit_arbitrary && prog_ && prog_->mir) {
        for (const auto& sm : prog_->mir->structs) {
            if (sm.name == st.name && sm.package_name == st.package_name) {
                can_emit_arbitrary = sm.caps.emit_arbitrary;
                break;
            }
        }
    }
    if (can_emit_arbitrary) {
        for (const auto& fld : st.fields) {
            if (is_non_value_field_type(fld.type, 0)) {
                can_emit_arbitrary = false;
                break;
            }
        }
    }
    if (can_emit_arbitrary) {
        if (emit_decls_only) {
            writeln();
            writeln("template <>");
            writeln(std::format("struct cfire::testing_detail::Arbitrary<{}> {{", st.name));
            ++indent_;
            writeln(std::format("static auto generate(cfire::testing_detail::FuzzRng& rng, std::size_t iter) -> {};", st.name));
            --indent_;
            writeln("};");
        } else {
            writeln();
            if (reflect_emit_mode_ == ReflectEmitMode::InlineAll) {
                writeln("template <>");
                writeln(std::format("struct cfire::testing_detail::Arbitrary<{}> {{", st.name));
                ++indent_;
                writeln(std::format("static auto generate(cfire::testing_detail::FuzzRng& rng, std::size_t iter) -> {} {{", st.name));
            } else {
                writeln(std::format("auto cfire::testing_detail::Arbitrary<{}>::generate(cfire::testing_detail::FuzzRng& rng, std::size_t iter) -> {} {{", st.name, st.name));
            }
            ++indent_;
            writeln(std::format("{} out{{}};", st.name));
            for (std::size_t fi = 0; fi < st.fields.size(); ++fi) {
                std::string fname = sanitize_cpp_ident(st.fields[fi].name);
                writeln(std::format("out.{} = cfire::testing_detail::Arbitrary<std::decay_t<decltype(out.{})>>::generate(rng, iter + {});",
                    fname, fname, fi));
                if (tags_it != cf_.struct_tags.end() && fi < tags_it->second.size() && tags_it->second[fi].validation.has_rules) {
                    const auto& v = tags_it->second[fi].validation;
                    const auto& ftype = tags_it->second[fi].field_type;
                    std::string val_expr = ftype.is_optional ? ("(*out." + fname + ")") : ("out." + fname);
                    if (ftype.is_optional) {
                        writeln(std::format("if (out.{}.has_value()) {{", fname));
                        ++indent_;
                    }
                    if (v.has_min) {
                        writeln(std::format("if ({0} < static_cast<std::decay_t<decltype({0})>>({1})) {0} = static_cast<std::decay_t<decltype({0})>>({1});", val_expr, v.min_raw));
                    }
                    if (v.has_max) {
                        writeln(std::format("if ({0} > static_cast<std::decay_t<decltype({0})>>({1})) {0} = static_cast<std::decay_t<decltype({0})>>({1});", val_expr, v.max_raw));
                    }
                    if (!v.oneof.empty()) {
                        writeln(std::format("{0} = \"{1}\";", val_expr, escape_unescaped_quotes(v.oneof.front())));
                    } else {
                        std::size_t req_min_len = v.has_min_len ? v.min_len : (v.non_empty ? 1u : 0u);
                        if (req_min_len > 0 && ftype.name == "str") {
                            writeln(std::format("while ({0}.size() < {1}u) {0} += 'a';", val_expr, req_min_len));
                        } else if (req_min_len > 0 && ftype.is_slice) {
                            writeln(std::format("while ({0}.size() < {1}u) {0}.emplace_back();", val_expr, req_min_len));
                        }
                        if (v.has_max_len && (ftype.name == "str" || ftype.is_slice)) {
                            writeln(std::format("if ({0}.size() > {1}u) {0}.resize({1}u);", val_expr, v.max_len));
                        }
                    }
                    if (ftype.is_optional) {
                        --indent_;
                        writeln("}");
                    }
                }
            }
            writeln("return out;");
            --indent_;
            writeln("}");
            if (reflect_emit_mode_ == ReflectEmitMode::InlineAll) {
                --indent_;
                writeln("};");
            }
        }
    }

    if (tags_it == cf_.struct_tags.end()) return;
    const auto& tags = tags_it->second;

    bool has_cli = false, has_json = false, has_desc = false, has_db = false;
    for (const auto& t : tags) {
        if (!t.cli_long.empty()) has_cli = true;
        if (!t.json_key.empty()) has_json = true;
        if (t.custom_tags.contains("desc")) has_desc = true;
        if (!t.db_column.empty()) has_db = true;
    }
    (void)has_json; (void)has_desc;

    if (has_cli && used_core_.contains("cli")) {
        writeln();
        if (emit_decls_only) {
            writeln("template <>");
            writeln(std::format("auto cfire::cli::parse<{}>(int argc, char** argv) -> std::expected<{}, cfire::Error>;", st.name, st.name));
        } else {
            auto emit_cli_defaults = [&]() {
                for (const auto& t : tags) {
                    if (auto dit = t.custom_tags.find("default"); dit != t.custom_tags.end()) {
                        std::string fname = sanitize_cpp_ident(t.field_name);
                        const std::string& dval = dit->second;
                        if (t.field_type.name == "str") {
                            writeln(std::format("out.{} = \"{}\";", fname, escape_unescaped_quotes(dval)));
                        } else if (t.field_type.name == "bool") {
                            writeln(std::format("out.{} = {};", fname, (dval == "true" || dval == "1") ? "true" : "false"));
                        } else if (!dval.empty()) {
                            writeln(std::format("out.{} = static_cast<{}>({});", fname, lower_raw_owning_type(t.field_type), dval));
                        }
                    }
                }
            };

            writeln("template <>");
            writeln(std::format("{}auto cfire::cli::parse<{}>(int argc, char** argv) -> std::expected<{}, cfire::Error> {{", opt_inline, st.name, st.name));
            ++indent_;
            writeln(std::format("{} out{{}};", st.name));
            emit_cli_defaults();
            writeln("cfire::cli::FlagReader reader(argc, argv);");
            for (const auto& t : tags) {
                if (!t.cli_long.empty()) {
                    writeln(std::format("reader.bind(\"{}\", \"{}\", out.{});", t.cli_long, t.cli_short, sanitize_cpp_ident(t.field_name)));
                }
            }
            writeln("if (reader.has_errors()) return std::unexpected(cfire::make_error(cfire::cli::join_errors(reader.errors())));");
            writeln("return out;");
            --indent_;
            writeln("}");
        }
    }

    const bool can_emit_json = json_support::can_emit_json_struct(cf_, st);
    const bool json_needed = !json_needed_types_.has_value() || json_needed_types_->contains(st.name);

    if (can_emit_json && json_needed && used_core_.contains("json")) {
        if (emit_decls_only) {
            writeln();
            writeln("template <>");
            writeln(std::format("auto cfire::json::parse_struct<{}>(simdjson::ondemand::object obj) -> std::expected<{}, cfire::Error>;", st.name, st.name));
            writeln();
            writeln("template <>");
            writeln(std::format("auto cfire::json::check_strict_struct<{}>(const cfire::json::Value& v) -> std::expected<void, cfire::Error>;", st.name));
            writeln();
            writeln("template <>");
            writeln(std::format("auto cfire::json::stringify_struct<{}>(const {}& val) -> std::string;", st.name, st.name));
            writeln();
            writeln("template <>");
            writeln(std::format("auto cfire::json::schema_struct<{}>() -> std::string;", st.name));
        } else {
            writeln();
            writeln("template <>");
            writeln(std::format("{}auto cfire::json::parse_struct<{}>(simdjson::ondemand::object obj) -> std::expected<{}, cfire::Error> {{", opt_inline, st.name, st.name));
        ++indent_;
        writeln("(void)obj;");
        writeln(std::format("{} out{{}};", st.name));
        for (const auto& t : tags) {
            std::string jkey = (t.json_key == "-") ? "" : (!t.json_key.empty() ? t.json_key : t.field_name);
            std::string fname = sanitize_cpp_ident(t.field_name);
            if (auto dit = t.custom_tags.find("default"); dit != t.custom_tags.end()) {
                const std::string& dval = dit->second;
                if (t.field_type.name == "str") {
                    writeln(std::format("out.{} = \"{}\";", fname, escape_unescaped_quotes(dval)));
                } else if (t.field_type.name == "bool") {
                    writeln(std::format("out.{} = {};", fname, (dval == "true" || dval == "1") ? "true" : "false"));
                } else if (!dval.empty() && (
                           t.field_type.name == "i8" || t.field_type.name == "i16" ||
                           t.field_type.name == "i32" || t.field_type.name == "i64" || t.field_type.name == "isize" ||
                           t.field_type.name == "u8" || t.field_type.name == "byte" ||
                           t.field_type.name == "u16" || t.field_type.name == "u32" ||
                           t.field_type.name == "u64" || t.field_type.name == "usize" ||
                           t.field_type.name == "f64" || t.field_type.name == "f32")) {
                    writeln(std::format("out.{} = static_cast<{}>({});", fname, lower_raw_owning_type(t.field_type), dval));
                }
            }
            if (!jkey.empty()) {
                if (t.field_type.is_optional) {
                    std::string inner_cpp = lower_raw_owning_type(t.field_type);
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_opt<{}>(obj, \"{}\"));", fname, inner_cpp, jkey));
                } else if (t.field_type.is_slice && t.field_type.elem_type) {
                    std::string elem_cpp = lower_owning_type(*t.field_type.elem_type);
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_vec<{}>(obj, \"{}\"));", fname, elem_cpp, jkey));
                } else if (t.field_type.name == "str") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_str(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "u8" || t.field_type.name == "byte") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_u8(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "u16") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_u16(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "u32") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_u32(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "u64") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_u64(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "usize") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_usize(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "i8") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_i8(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "i16") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_i16(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "i32") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_i32(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "i64") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_i64(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "isize") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_isize(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "f64") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_f64(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "f32") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_f32(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (t.field_type.name == "bool") {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_bool(obj, \"{}\", out.{}));", fname, jkey, fname));
                } else if (is_local_type(t.field_type.name)) {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_obj<{}>(obj, \"{}\"));", fname, lower_raw_owning_type(t.field_type), jkey));
                } else if (json_support::is_json_dynamic_value_name(t.field_type.name, &cf_)) {
                    writeln(std::format("CFIRE_TRY_ASSIGN(out.{}, cfire::json::get_value(obj, \"{}\"));", fname, jkey));
                }
                if (t.validation.has_rules) {
                    const auto& v = t.validation;
                    std::string val_expr = t.field_type.is_optional ? ("(*out." + fname + ")") : ("out." + fname);
                    if (t.field_type.is_optional) {
                        writeln(std::format("if (out.{}.has_value()) {{", fname));
                        ++indent_;
                    }
                    if (v.has_min) {
                        writeln(std::format(
                            "if ({0} < static_cast<std::decay_t<decltype({0})>>({1})) return cfire::make_error(cfire::rt_fmt::Buf{{}}.lit(\"validation failed for field '{2}': value \").val({0}).lit(\" is less than min {1}\").str());",
                            val_expr, v.min_raw, jkey));
                    }
                    if (v.has_max) {
                        writeln(std::format(
                            "if ({0} > static_cast<std::decay_t<decltype({0})>>({1})) return cfire::make_error(cfire::rt_fmt::Buf{{}}.lit(\"validation failed for field '{2}': value \").val({0}).lit(\" exceeds max {1}\").str());",
                            val_expr, v.max_raw, jkey));
                    }
                    if (v.non_empty) {
                        writeln(std::format(
                            "if ({0}.empty()) return cfire::make_error(\"validation failed for field '{1}': must not be empty\");",
                            val_expr, jkey));
                    }
                    if (v.has_min_len) {
                        writeln(std::format(
                            "if ({0}.size() < {1}u) return cfire::make_error(cfire::rt_fmt::Buf{{}}.lit(\"validation failed for field '{2}': length \").val({0}.size()).lit(\" is less than min_len {1}\").str());",
                            val_expr, v.min_len, jkey));
                    }
                    if (v.has_max_len) {
                        writeln(std::format(
                            "if ({0}.size() > {1}u) return cfire::make_error(cfire::rt_fmt::Buf{{}}.lit(\"validation failed for field '{2}': length \").val({0}.size()).lit(\" exceeds max_len {1}\").str());",
                            val_expr, v.max_len, jkey));
                    }
                    if (!v.oneof.empty()) {
                        std::string cond;
                        std::string allowed_list;
                        for (std::size_t oi = 0; oi < v.oneof.size(); ++oi) {
                            if (oi > 0) {
                                cond += " && ";
                                allowed_list += "|";
                            }
                            cond += std::format("({} != \"{}\")", val_expr, escape_unescaped_quotes(v.oneof[oi]));
                            allowed_list += escape_unescaped_quotes(v.oneof[oi]);
                        }
                        writeln(std::format(
                            "if ({0}) return cfire::make_error(cfire::rt_fmt::Buf{{}}.lit(\"validation failed for field '{1}': '\").val({3}).lit(\"' is not one of [{2}]\").str());",
                            cond, jkey, allowed_list, val_expr));
                    }
                    if (t.field_type.is_optional) {
                        --indent_;
                        writeln("}");
                    }
                }
            }
        }
        writeln("return out;");
        --indent_;
        writeln("}");

        writeln();
        writeln("template <>");
        writeln(std::format("{}auto cfire::json::check_strict_struct<{}>(const cfire::json::Value& v) -> std::expected<void, cfire::Error> {{", opt_inline, st.name));
        ++indent_;
        writeln("if (!v.is_object()) return {};");
        writeln("for (const auto& _kv : v.as_object()) {");
        ++indent_;
        writeln("const auto& _k = _kv.first;");
        writeln("const auto& _fv = _kv.second;");
        for (const auto& t : tags) {
            std::string jkey = (t.json_key == "-") ? "" : (!t.json_key.empty() ? t.json_key : t.field_name);
            if (jkey.empty()) continue;
            std::string fcpp = (t.field_type.is_slice && t.field_type.elem_type)
                ? std::format("std::vector<{}>", lower_owning_type(*t.field_type.elem_type))
                : lower_raw_owning_type(t.field_type);
            if (t.field_type.is_optional) fcpp = std::format("std::optional<{}>", fcpp);
            writeln(std::format("if (_k == \"{}\") {{ if (auto _r = cfire::json::check_strict_value<{}>(_fv); !_r) return _r; continue; }}", jkey, fcpp));
        }
        std::string short_st = st.name;
        if (auto p = short_st.rfind("__"); p != std::string::npos) short_st = short_st.substr(p + 2);
        writeln(std::format("return cfire::make_error(std::format(\"unknown JSON field '{{}}' for type '{}'\", _k));", short_st));
        --indent_;
        writeln("}");
        writeln("return {};");
        --indent_;
        writeln("}");

            writeln();
            writeln("template <>");
            writeln(std::format("{}auto cfire::json::stringify_struct<{}>(const {}& val) -> std::string {{", opt_inline, st.name, st.name));
        ++indent_;
        writeln("(void)val;");
        writeln("cfire::rt_fmt::Buf _jbuf;");
        writeln("_jbuf.push('{');");
        bool first_j = true;
        for (const auto& t : tags) {
            std::string jkey = (t.json_key == "-") ? "" : (!t.json_key.empty() ? t.json_key : t.field_name);
            std::string fname = sanitize_cpp_ident(t.field_name);
            if (!jkey.empty()) {
                std::string prefix = first_j ? "" : ",";
                first_j = false;
                if (t.field_type.is_optional || t.field_type.is_slice || is_local_type(t.field_type.name) ||
                    json_support::is_json_dynamic_value_name(t.field_type.name, &cf_)) {
                    writeln(std::format("_jbuf.lit(\"{}\\\"{}\\\":\").lit(cfire::json::stringify(val.{}));", prefix, jkey, fname));
                } else if (t.field_type.name == "str") {
                    writeln(std::format("_jbuf.lit(\"{}\\\"{}\\\":\\\"\").lit(cfire::json::escape_string(val.{})).push('\"');", prefix, jkey, fname));
                } else if (t.field_type.name == "bool") {
                    writeln(std::format("_jbuf.lit(\"{}\\\"{}\\\":\").lit(val.{} ? \"true\" : \"false\");", prefix, jkey, fname));
                } else {
                    writeln(std::format("_jbuf.lit(\"{}\\\"{}\\\":\").val(val.{});", prefix, jkey, fname));
                }
            }
        }
        writeln("_jbuf.push('}');");
        writeln("return _jbuf.str();");
        --indent_;
        writeln("}");

            writeln();
            writeln("template <>");
            writeln(std::format("{}auto cfire::json::schema_struct<{}>() -> std::string {{", opt_inline, st.name));
            ++indent_;
            writeln("std::string props = \"{\";");
            writeln("std::string req = \"[\";");
            bool first_p = true;
            bool first_r = true;
            for (const auto& t : tags) {
                std::string jkey = (t.json_key == "-") ? "" : (!t.json_key.empty() ? t.json_key : t.field_name);
                if (jkey.empty()) continue;
                std::string p_prefix = first_p ? "" : ",";
                first_p = false;
                std::string f_cpp = lower_raw_owning_type(t.field_type);
                std::string desc_str;
                if (auto dit = t.custom_tags.find("desc"); dit != t.custom_tags.end()) {
                    desc_str = dit->second;
                }
                std::string extra_schema;
                if (t.validation.has_rules) {
                    const auto& v = t.validation;
                    auto append_kv = [&](std::string_view kv) {
                        if (!extra_schema.empty()) extra_schema += ",";
                        extra_schema += kv;
                    };
                    if (v.has_min) append_kv(std::format("\"minimum\":{}", v.min_raw));
                    if (v.has_max) append_kv(std::format("\"maximum\":{}", v.max_raw));
                    std::size_t eff_min_len = v.has_min_len ? v.min_len : (v.non_empty ? 1u : 0u);
                    if (eff_min_len > 0) {
                        append_kv(std::format("\"{}\":{}", t.field_type.is_slice ? "minItems" : "minLength", eff_min_len));
                    }
                    if (v.has_max_len) {
                        append_kv(std::format("\"{}\":{}", t.field_type.is_slice ? "maxItems" : "maxLength", v.max_len));
                    }
                    if (!v.oneof.empty()) {
                        std::string enum_arr = "\"enum\":[";
                        for (std::size_t oi = 0; oi < v.oneof.size(); ++oi) {
                            if (oi > 0) enum_arr += ",";
                            enum_arr += std::format("\"{}\"", escape_unescaped_quotes(v.oneof[oi]));
                        }
                        enum_arr += "]";
                        append_kv(enum_arr);
                    }
                }
                if (!desc_str.empty() || !extra_schema.empty()) {
                    writeln(std::format("props += cfire::rt_fmt::Buf{{}}.lit(\"{}\\\"{}\\\":\").lit(cfire::json::with_schema_meta(cfire::json::schema<{}>(), R\"desc({})desc\", R\"meta({})meta\")).str();",
                        p_prefix, jkey, f_cpp, desc_str, extra_schema));
                } else {
                    writeln(std::format("props += cfire::rt_fmt::Buf{{}}.lit(\"{}\\\"{}\\\":\").lit(cfire::json::schema<{}>()).str();",
                        p_prefix, jkey, f_cpp));
                }
                if (!t.field_type.is_optional) {
                    std::string r_prefix = first_r ? "" : ",";
                    first_r = false;
                    writeln(std::format("req += \"{}\\\"{}\\\"\";", r_prefix, jkey));
                }
            }
            writeln("props += \"}\";");
            writeln("req += \"]\";");
            writeln("return cfire::rt_fmt::Buf{}.lit(\"{\\\"type\\\":\\\"object\\\",\\\"properties\\\":\").lit(props).lit(\",\\\"required\\\":\").lit(req).lit(\",\\\"additionalProperties\\\":false}\").str();");
            --indent_;
            writeln("}");
        }
    }

    if (has_db && used_core_.contains("sqlite")) {
        writeln();
        if (emit_decls_only) {
            writeln("template <>");
            writeln(std::format("auto cfire::sqlite::map_row<{}>(sqlite3_stmt* stmt) -> {};", st.name, st.name));
        } else {
            writeln("template <>");
            writeln(std::format("{}auto cfire::sqlite::map_row<{}>(sqlite3_stmt* stmt) -> {} {{", opt_inline, st.name, st.name));
            ++indent_;
            writeln(std::format("return {}{{", st.name));
            ++indent_;
            int col_idx = 0;
            for (const auto& t : tags) {
                if (!t.db_column.empty()) {
                    std::string col_fn = "col_str";
                    if (t.field_type.is_slice && t.field_type.elem_type) {
                        if (t.field_type.elem_type->name == "f32") col_fn = "col_f32_vec";
                        else if (t.field_type.elem_type->name == "byte") col_fn = "col_bytes";
                        else if (t.field_type.elem_type->name == "u8") col_fn = "col_u8_vec";
                    } else if (t.field_type.name == "u64" || t.field_type.name == "usize") col_fn = "col_u64";
                    else if (t.field_type.name == "i64" || t.field_type.name == "isize") col_fn = "col_i64";
                    else if (t.field_type.name == "i32") col_fn = "col_i32";
                    else if (t.field_type.name == "f64") col_fn = "col_f64";
                    else if (t.field_type.name == "f32") col_fn = "col_f32";
                    else if (t.field_type.name == "bool") col_fn = "col_bool";
                    writeln(std::format(".{} = cfire::sqlite::{}(stmt, {}),", sanitize_cpp_ident(t.field_name), col_fn, col_idx++));
                }
            }
            --indent_;
            writeln("};");
            --indent_;
            writeln("}");
        }
    }
}

CFIRE_CG_INLINE void Emitter::emit_enum_reflection(const cfire::ir::IrEnumDecl& ir_en) {
    const EnumDecl& en = ir_en.ast;
    const bool emit_meta = (reflect_emit_mode_ == ReflectEmitMode::InlineAll ||
                            reflect_emit_mode_ == ReflectEmitMode::MetaOnly);
    const bool emit_decls_only = (reflect_emit_mode_ == ReflectEmitMode::HeaderDeclsOnly);
    const std::string opt_inline = (reflect_emit_mode_ == ReflectEmitMode::InlineAll) ? "inline " : "";

    if (emit_meta) {
        writeln();
        if (!en.type_params.empty()) {
            std::string tparams, targs;
            for (std::size_t i = 0; i < en.type_params.size(); ++i) {
                if (i > 0) {
                    tparams += ", ";
                    targs += ", ";
                }
                tparams += "typename " + en.type_params[i].name;
                targs += en.type_params[i].name;
            }
            writeln(std::format("template <{}>", tparams));
            writeln(std::format("struct cfire::reflect_enum<{}<{}> > {{", en.name, targs));
        } else {
            writeln("template <>");
            writeln(std::format("struct cfire::reflect_enum<{}> {{", en.name));
        }
        ++indent_;
        writeln("static constexpr bool is_enum = true;");
        writeln(std::format("static constexpr std::string_view name = \"{}\";", en.name));
        writeln(std::format("static constexpr std::size_t variant_count = {};", en.variants.size()));
        writeln(std::format("static constexpr std::array<std::string_view, {}> variant_names = {{", en.variants.size()));
        ++indent_;
        for (const auto& v : en.variants) {
            writeln(std::format("\"{}\",", v.name));
        }
        --indent_;
        writeln("};");
        writeln(std::format("static auto from_string(std::string_view s) -> std::optional<{}> {{", en.name));
        writeln(std::format("    return {}::from_string(s);", en.name));
        writeln("}");
        --indent_;
        writeln("};");
    }
    if (reflect_emit_mode_ == ReflectEmitMode::MetaOnly) {
        return;
    }

    bool is_plain = emit_arbitrary_reflection_ && en.type_params.empty() &&
        std::all_of(en.variants.begin(), en.variants.end(), [](const auto& v) { return v.payload_types.empty(); });
    if (is_plain && !en.variants.empty()) {
        if (emit_decls_only) {
            writeln();
            writeln("template <>");
            writeln(std::format("struct cfire::testing_detail::Arbitrary<{}> {{", en.name));
            ++indent_;
            writeln(std::format("static auto generate(cfire::testing_detail::FuzzRng& rng, std::size_t iter) -> {};", en.name));
            --indent_;
            writeln("};");
        } else {
            writeln();
            if (reflect_emit_mode_ == ReflectEmitMode::InlineAll) {
                writeln("template <>");
                writeln(std::format("struct cfire::testing_detail::Arbitrary<{}> {{", en.name));
                ++indent_;
                writeln(std::format("static auto generate(cfire::testing_detail::FuzzRng&, std::size_t iter) -> {} {{", en.name));
            } else {
                writeln(std::format("auto cfire::testing_detail::Arbitrary<{}>::generate(cfire::testing_detail::FuzzRng&, std::size_t iter) -> {} {{", en.name, en.name));
            }
            writeln(std::format("    auto opt = {}::from_i32(static_cast<std::int32_t>(iter % {}));", en.name, en.variants.size()));
            writeln(std::format("    return opt ? *opt : {}::{}();", en.name, en.variants[0].name));
            writeln("}");
            if (reflect_emit_mode_ == ReflectEmitMode::InlineAll) {
                --indent_;
                writeln("};");
            }
        }
    }

    const bool json_needed = !json_needed_types_.has_value() || json_needed_types_->contains(en.name);
    if (en.type_params.empty() && json_needed && used_core_.contains("json")) {
        if (emit_decls_only) {
            writeln();
            writeln("template <>");
            writeln(std::format("auto cfire::json::stringify_struct<{}>(const {}& val) -> std::string;", en.name, en.name));
            writeln();
            writeln("template <>");
            writeln(std::format("auto cfire::json::schema_struct<{}>() -> std::string;", en.name));
        } else {
            writeln();
            writeln("template <>");
            writeln(std::format("{}auto cfire::json::stringify_struct<{}>(const {}& val) -> std::string {{", opt_inline, en.name, en.name));
            writeln("    return std::format(\"\\\"{}\\\"\", val.to_string());");
            writeln("}");

            writeln();
            writeln("template <>");
            writeln(std::format("{}auto cfire::json::schema_struct<{}>() -> std::string {{", opt_inline, en.name));
            std::string enum_list;
            for (std::size_t i = 0; i < en.variants.size(); ++i) {
                if (i > 0) enum_list += ",";
                enum_list += std::format("\"{}\"", en.variants[i].name);
            }
            writeln(std::format("    return R\"({{\"type\":\"string\",\"enum\":[{}]}})\";", enum_list));
            writeln("}");
        }
    }
}

} // namespace cfire::frontend
