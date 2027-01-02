#pragma once
// src/codegen/expr.hpp — Typed HIR Expression, Call, Closure & String Interpolation Emitter

namespace cfire::frontend {

namespace detail {

[[nodiscard]] inline auto emit_cpp_char_lit(char ch) -> std::string {
    switch (ch) {
        case '\'': return "'\\''";
        case '\\': return "'\\\\'";
        case '\0': return "'\\0'";
        case '\n': return "'\\n'";
        case '\r': return "'\\r'";
        case '\t': return "'\\t'";
        default:
            if (static_cast<unsigned char>(ch) >= 0x20 && static_cast<unsigned char>(ch) <= 0x7E) {
                return std::string(1, '\'') + ch + '\'';
            }
            return std::format("static_cast<char>(0x{:02x})", static_cast<unsigned int>(static_cast<unsigned char>(ch)));
    }
}

[[nodiscard]] inline auto emit_spec_cpp(std::string_view spec) -> std::string {
    char fill = ' ';
    char align = '\0';
    char sign = '\0';
    char type = '\0';
    bool alt = false;
    bool zero = false;
    int width = -1;
    int prec = -1;
    std::size_t pos = 0;
    if (spec.size() >= 2 && (spec[1] == '<' || spec[1] == '>' || spec[1] == '^') &&
        spec[0] != '{' && spec[0] != '}') {
        fill = spec[0];
        align = spec[1];
        pos += 2;
    } else if (!spec.empty() && (spec[0] == '<' || spec[0] == '>' || spec[0] == '^')) {
        align = spec[0];
        pos += 1;
    }
    if (pos < spec.size() && (spec[pos] == '+' || spec[pos] == '-' || spec[pos] == ' ')) {
        sign = spec[pos];
        ++pos;
    }
    if (pos < spec.size() && spec[pos] == '#') {
        alt = true;
        ++pos;
    }
    if (pos < spec.size() && spec[pos] == '0') {
        zero = true;
        ++pos;
    }
    if (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
        width = 0;
        while (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
            if (width < 1000000) width = width * 10 + (spec[pos] - '0');
            ++pos;
        }
    }
    if (pos < spec.size() && spec[pos] == '.') {
        ++pos;
        prec = 0;
        while (pos < spec.size() && spec[pos] >= '0' && spec[pos] <= '9') {
            if (prec < 1000000) prec = prec * 10 + (spec[pos] - '0');
            ++pos;
        }
    }
    if (pos < spec.size()) {
        type = spec[pos];
    }
    return std::format("cfire::rt_fmt::Spec{{{}, {}, {}, {}, {}, {}, {}, {}}}",
        emit_cpp_char_lit(fill), emit_cpp_char_lit(align), emit_cpp_char_lit(sign),
        emit_cpp_char_lit(type), alt ? "true" : "false", zero ? "true" : "false",
        width, prec);
}

struct FmtChunk {
    bool is_lit = false;
    std::string raw_text{};
    bool is_raw_str = false;
    bool already_decoded = false;
    std::size_t arg_idx = 0;
    std::string spec_str{};
    bool from_snippet = false;
};

inline void parse_fmt_pattern_chunks(
    std::string_view raw,
    bool is_raw_str,
    std::size_t& next_auto_idx,
    std::vector<FmtChunk>& out
) {
    std::string cur;
    auto flush_lit = [&]() {
        if (!cur.empty()) {
            out.push_back(FmtChunk{true, std::move(cur), is_raw_str, is_raw_str, 0, {}, false});
            cur.clear();
        }
    };
    for (std::size_t i = 0; i < raw.size();) {
        if (!is_raw_str && raw[i] == '\\' && i + 1 < raw.size()) {
            cur.push_back(raw[i]);
            cur.push_back(raw[i + 1]);
            if (raw[i + 1] == 'u' && i + 2 < raw.size() && raw[i + 2] == '{') {
                std::size_t k = i + 2;
                while (k < raw.size() && raw[k] != '}') cur.push_back(raw[k++]);
                if (k < raw.size()) cur.push_back(raw[k++]);
                i = k;
            } else {
                i += 2;
            }
            continue;
        }
        if (raw[i] == '{') {
            if (i + 1 < raw.size() && raw[i + 1] == '{') {
                if (is_raw_str) cur.push_back('{');
                else cur += "\\{";
                i += 2;
                continue;
            }
            const std::size_t close = raw.find('}', i + 1);
            if (close == std::string_view::npos) {
                cur.append(raw.substr(i));
                break;
            }
            flush_lit();
            const std::string_view inside = raw.substr(i + 1, close - (i + 1));
            const std::size_t colon = inside.find(':');
            const std::string_view idx_part = (colon == std::string_view::npos) ? inside : inside.substr(0, colon);
            const std::string_view spec_part = (colon == std::string_view::npos) ? std::string_view{} : inside.substr(colon + 1);
            std::size_t arg_idx = 0;
            if (idx_part.empty()) {
                arg_idx = next_auto_idx++;
            } else {
                std::size_t parsed = 0;
                bool ok = true;
                for (char ch : idx_part) {
                    if (ch < '0' || ch > '9') { ok = false; break; }
                    parsed = parsed * 10 + static_cast<std::size_t>(ch - '0');
                }
                arg_idx = ok ? parsed : next_auto_idx++;
            }
            out.push_back(FmtChunk{false, {}, false, false, arg_idx, std::string(spec_part), false});
            i = close + 1;
            continue;
        }
        if (raw[i] == '}' && i + 1 < raw.size() && raw[i + 1] == '}') {
            if (is_raw_str) cur.push_back('}');
            else cur += "\\}";
            i += 2;
            continue;
        }
        cur.push_back(raw[i++]);
    }
    flush_lit();
}

} // namespace detail

[[nodiscard]] CFIRE_CG_INLINE auto Emitter::emit_format_string_ir(
    const cfire::ir::IrFormatString& fs,
    int line
) -> std::pair<std::string, std::vector<std::string>> {
    (void)line;
    auto placeholders = scan_interpolation_placeholders(fs.raw_pattern);
    if (placeholders.empty() || placeholders.size() != fs.snippets.size()) {
        std::vector<std::string> args;
        for (const auto& sn : fs.snippets) args.push_back(emit_expr(sn.expr));
        return {escape_format_literal_segment(fs.raw_pattern), std::move(args)};
    }
    std::string fmt_str;
    std::vector<std::string> args;
    std::size_t cursor = 0;
    for (std::size_t i = 0; i < placeholders.size(); ++i) {
        fmt_str.append(escape_format_literal_segment(fs.raw_pattern.substr(cursor, placeholders[i].start_pos - cursor)));
        if (!placeholders[i].fmt_spec.empty()) {
            fmt_str += "{:" + placeholders[i].fmt_spec + "}";
        } else {
            fmt_str += "{}";
        }
        cursor = placeholders[i].end_pos + 1;
        args.push_back(emit_expr(fs.snippets[i].expr));
    }
    fmt_str.append(escape_format_literal_segment(fs.raw_pattern.substr(cursor)));
    return {std::move(fmt_str), std::move(args)};
}

[[nodiscard]] CFIRE_CG_INLINE auto Emitter::emit_typed_tuple(
    const cfire::ir::IrTupleLit& tup,
    const TypeRef& tr
) -> std::string {
    std::string elems;
    for (std::size_t i = 0; i < tup.elements.size(); ++i) {
        if (i > 0) elems += ", ";
        const auto& el = tup.elements[i];
        if (el && i < tr.tuple_types.size()) {
            const TypeRef& et = tr.tuple_types[i];
            if (const auto* nested_tup = std::get_if<cfire::ir::IrTupleLit>(&el->node); nested_tup && et.is_tuple) {
                elems += emit_typed_tuple(*nested_tup, et);
                continue;
            }
            if (std::holds_alternative<cfire::ir::IrArrayLit>(el->node)) {
                elems += std::format("{}{}", lower_owning_type(et), emit_expr(el));
                continue;
            }
        }
        elems += emit_expr(el);
    }
    return std::format("{}{{{}}}", lower_raw_owning_type(tr), elems);
}

[[nodiscard]] CFIRE_CG_INLINE auto Emitter::emit_expr(const cfire::ir::IrExprPtr& e) -> std::string {
    if (!e) return "";
    if (auto it = hoisted_tries_.find(e.get()); it != hoisted_tries_.end()) {
        return it->second;
    }

    auto strip_borrow_type = [&](TypeId t) -> TypeId {
        for (int g = 0; g < 4 && t.is_valid() && !t.is_unknown(); ++g) {
            const auto& td = cf_.type_table.get(t);
            if (td.kind == TypeKind::Borrow || td.kind == TypeKind::MutBorrow) {
                t = td.elem_type;
                continue;
            }
            return t;
        }
        return t;
    };

    auto needs_wrapper_deref = [&](TypeId recv_tid, std::string_view member_name) -> bool {
        if (!recv_tid.is_valid() || recv_tid.is_unknown()) return false;
        TypeId un = strip_borrow_type(recv_tid);
        const auto& td = cf_.type_table.get(un);
        if (td.kind == TypeKind::Optional || td.kind == TypeKind::Own || td.kind == TypeKind::Shared ||
            td.kind == TypeKind::RawPtr || td.kind == TypeKind::MutPtr) {
            return member_name != "has_value" && member_name != "value" && member_name != "value_or" &&
                   member_name != "reset" && member_name != "get" && member_name != "use_count" &&
                   member_name != "release";
        }
        return false;
    };

    auto emit_enum_variant_ref = [&](const cfire::ir::IrEnumVariantRef& ev, bool as_call) -> std::string {
        std::string resolved = resolve_enum_cpp_name(ev.enum_name);
        if (!cf_.enums.contains(resolved)) {
            std::string en = ev.enum_name;
            if (auto dot = en.find('.'); dot != std::string::npos) {
                std::string ns = en.substr(0, dot);
                if (auto it = core_aliases_.find(ns); it != core_aliases_.end()) ns = it->second;
                else if (auto it2 = cf_.core_aliases.find(ns); it2 != cf_.core_aliases.end()) ns = it2->second;
                std::string rest = en.substr(dot + 1);
                if (is_core_ns_ident(ns)) {
                    return std::format("cfire::{}::{}::{}", ns, rest, ev.variant_name);
                }
            }
        }
        if (as_call || !ev.has_payload) {
            return std::format("{}::{}()", resolved, ev.variant_name);
        }
        return std::format("{}::{}", resolved, ev.variant_name);
    };

    auto materialize_array_lit = [&](const cfire::ir::IrExprPtr& arg, std::string v) -> std::string {
        if (arg) {
            if (const auto* arr_lit = std::get_if<cfire::ir::IrArrayLit>(&arg->node)) {
                if (arg->type.is_valid() && !arg->type.is_unknown() &&
                    cf_.type_table.get(arg->type).kind == TypeKind::Slice) {
                    if (auto lt = lower_type_id(arg->type, LowerContext::Value)) {
                        return std::format("{}{}", *lt, v);
                    }
                }
                if (!arr_lit->elements.empty()) {
                    if (std::string vt = infer_array_lit_cpp_type(*arr_lit); !vt.empty()) {
                        return std::format("{}{}", vt, v);
                    }
                }
                if (arg->type.is_valid() && !arg->type.is_unknown()) {
                    if (auto lt = lower_type_id(arg->type, LowerContext::Value)) {
                        return std::format("{}{}", *lt, v);
                    }
                }
            }
        }
        return v;
    };

    auto emit_fmt_arg = [&](std::string_view intent, const cfire::ir::IrExprPtr& arg) -> std::string {
        return materialize_array_lit(arg, emit_ir_arg(intent, arg));
    };

    auto emit_str_lit_view = [&](const cfire::ir::IrExprPtr& obj) -> std::string {
        std::string expr_cpp = emit_expr(obj);
        if (obj) {
            if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&obj->node)) {
                if (lit->kind == TokenKind::RawString || lit->kind == TokenKind::String) {
                    return std::format("std::string_view({})", expr_cpp);
                }
            }
        }
        return expr_cpp;
    };

    const int expr_line = e->span.line;

    return std::visit([&](const auto& ex) -> std::string {
        using T = std::decay_t<decltype(ex)>;
        if constexpr (std::is_same_v<T, cfire::ir::IrLiteral>) {
            if (ex.kind == TokenKind::KwNone) return "cfire::none";
            if (ex.kind == TokenKind::String) return lower_string_literal_cpp(ex.value);
            if (ex.kind == TokenKind::RawString) return std::format("R\"({})\"", ex.value);
            if (ex.kind == TokenKind::Char) {
                const auto cp = decode_char_literal(ex.value).value_or(0xFFFDu);
                return std::format("cfire::Char{{0x{:X}u}}", cp);
            }
            if (ex.kind == TokenKind::Byte) {
                const auto b = decode_byte_literal(ex.value).value_or(0u);
                return std::format("std::uint8_t{{0x{:02X}u}}", b);
            }
            if (ex.kind == TokenKind::Int) return lower_cpp_int_literal(ex.value);
            return ex.value;
        } else if constexpr (std::is_same_v<T, cfire::ir::IrFormatString>) {
            auto emit_lit_arg = [&](std::string_view raw) -> std::string {
                auto [decoded, has_nul, needs_reencode] = decode_cfire_string_escapes(raw, false);
                if (decoded.empty()) return {};
                if (has_nul) return std::format("std::string_view(\"{}\", {})", encode_cpp_octal_bytes(decoded), decoded.size());
                if (needs_reencode) return std::format("\"{}\"", encode_cpp_octal_bytes(decoded));
                return std::format("\"{}\"", escape_unescaped_quotes(rewrite_brace_escapes_preserving_escapes(raw, false)));
            };
            if (ex.snippets.empty() && ex.parts.size() <= 1) {
                return lower_string_literal_cpp(ex.parts.empty() ? ex.raw_pattern : ex.parts[0].lit_raw);
            }
            std::string chain = "cfire::rt_fmt::Buf{}";
            bool has_call = false;
            if (!ex.parts.empty()) {
                for (const auto& pt : ex.parts) {
                    if (pt.is_lit) {
                        std::string la = emit_lit_arg(pt.lit_raw);
                        if (!la.empty()) { chain += std::format(".lit({})", la); has_call = true; }
                    } else if (pt.snippet_idx < ex.snippets.size()) {
                        std::string a = emit_expr(ex.snippets[pt.snippet_idx].expr);
                        if (pt.fmt_spec.empty()) chain += std::format(".val({})", a);
                        else chain += std::format(".fmt({}, {})", a, detail::emit_spec_cpp(pt.fmt_spec));
                        has_call = true;
                    }
                }
            } else {
                auto [fmt_str, fargs] = emit_format_string_ir(ex, expr_line);
                if (fargs.empty()) return std::format("\"{}\"", fmt_str);
                for (const auto& a : fargs) {
                    chain += std::format(".val({})", a);
                    has_call = true;
                }
            }
            return has_call ? (chain + ".str()") : std::string("\"\"");
        } else if constexpr (std::is_same_v<T, cfire::ir::IrLocalRef>) {
            if (ex.is_move) return std::format("std::move({})", ex.cpp_name);
            return ex.cpp_name;
        } else if constexpr (std::is_same_v<T, cfire::ir::IrGlobalRef>) {
            return ex.cpp_symbol;
        } else if constexpr (std::is_same_v<T, cfire::ir::IrFnRef>) {
            return ex.cpp_symbol;
        } else if constexpr (std::is_same_v<T, cfire::ir::IrDiscardRef>) {
            return "_";
        } else if constexpr (std::is_same_v<T, cfire::ir::IrEnumVariantRef>) {
            return emit_enum_variant_ref(ex, false);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrStructLit>) {
            std::string tname = ex.type_name;
            if (tname.starts_with("cpp.")) tname.erase(0, 4);
            else if (tname.starts_with("cpp::")) tname.erase(0, 5);
            else if (tname.starts_with("c.")) tname.erase(0, 2);
            else if (tname.starts_with("c::")) tname.erase(0, 3);
            for (const auto& q : cf_.cpp_qualifiers) {
                if (tname.starts_with(q + ".")) { tname.erase(0, q.size() + 1); break; }
                if (tname.starts_with(q + "::")) { tname.erase(0, q.size() + 2); break; }
            }
            for (const auto& q : cf_.c_qualifiers) {
                if (tname.starts_with(q + ".")) { tname.erase(0, q.size() + 1); break; }
                if (tname.starts_with(q + "::")) { tname.erase(0, q.size() + 2); break; }
            }
            std::string pre_mapped = lower_named_cpp_type(tname, !ex.type_args.empty());
            if (pre_mapped.starts_with("cfire_std_") || pre_mapped.starts_with("cfire_pkg_") || is_local_type(pre_mapped)) {
                tname = std::move(pre_mapped);
            } else {
                if (tname == "http.Request" || tname == "http::Request") tname = "cfire::http::Request";
                if (tname == "http.Response" || tname == "http::Response") tname = "cfire::http::Response";
                if (tname == "http.Router" || tname == "http::Router") tname = "cfire::http::Router";
                if (tname == "http.HttpServer" || tname == "http::HttpServer") tname = "cfire::http::HttpServer";
                if (tname == "url.Url" || tname == "url::Url") tname = "cfire::url::Url";
            }
            auto sep_pos = tname.find_first_of(".:");
            if (sep_pos != std::string::npos) {
                bool is_dcolon = (tname[sep_pos] == ':' && sep_pos + 1 < tname.size() && tname[sep_pos + 1] == ':');
                std::string mod = tname.substr(0, sep_pos);
                std::string orig_mod = mod;
                std::string rest = tname.substr(sep_pos + (is_dcolon ? 2 : 1));
                if (!cf_.local_package_names.contains(orig_mod) || core_aliases_.contains(orig_mod)) {
                    if (auto it = core_aliases_.find(mod); it != core_aliases_.end()) mod = it->second;
                    else if (auto it2 = cf_.core_aliases.find(mod); it2 != cf_.core_aliases.end()) mod = it2->second;
                }
                std::string mangled = std::format("cfire_pkg_{}__{}", mod, rest);
                if (mod == orig_mod && is_local_type(mangled)) {
                    tname = std::move(mangled);
                } else if (mod == orig_mod && cf_.local_package_names.contains(orig_mod) && is_local_type(rest)) {
                    tname = rest;
                } else if (used_core_.contains(mod)) {
                    tname = std::format("cfire::{}::{}", mod, rest);
                } else if (is_local_type(mangled)) {
                    tname = std::move(mangled);
                } else if (is_local_type(rest) || is_vendor_alias(mod) || is_cpp_qualifier(mod)) {
                    tname = rest;
                } else if (cfire::frontend::StdlibCatalogIndex::instance().has_namespace(mod)) {
                    tname = std::format("cfire::{}::{}", mod, rest);
                } else {
                    tname = std::format("{}::{}", mod, rest);
                }
            } else {
                if (tname == "Channel" && used_core_.contains("sync")) {
                    tname = "cfire::sync::Channel";
                } else if ((tname == "Set" || tname == "PriorityQueue" || tname == "MinQueue" || tname == "Deque") && used_core_.contains("collections")) {
                    tname = std::format("cfire::collections::{}", tname);
                }
            }
            if (!ex.type_args.empty()) {
                std::string targs;
                for (std::size_t i = 0; i < ex.type_args.size(); ++i) {
                    if (i > 0) targs += ", ";
                    targs += lower_owning_type(ex.type_args[i]);
                }
                tname = std::format("{}<{}>", tname, targs);
            }
            std::vector<std::string> decl_order;
            if (auto sit = cf_.struct_tags.find(ex.type_name); sit != cf_.struct_tags.end()) {
                for (const auto& t : sit->second) decl_order.push_back(t.field_name);
            } else if (auto sep = ex.type_name.find_first_of(".:"); sep != std::string::npos) {
                std::string mod = ex.type_name.substr(0, sep);
                std::string rest = ex.type_name.substr(ex.type_name.find_first_not_of(".:", sep));
                if (auto it = core_aliases_.find(mod); it != core_aliases_.end()) mod = it->second;
                if (const auto* sst = find_stdlib_struct(mod, rest)) {
                    tname = std::string(sst->cpp);
                    if (!ex.type_args.empty()) {
                        std::string targs;
                        for (std::size_t i = 0; i < ex.type_args.size(); ++i) {
                            if (i > 0) targs += ", ";
                            targs += lower_owning_type(ex.type_args[i]);
                        }
                        tname = std::format("{}<{}>", tname, targs);
                    }
                    for (const auto& f : stdlib_struct_fields(*sst)) decl_order.emplace_back(f.name);
                }
            }
            bool is_non_aggr = false;
            {
                std::string base_cpp = tname;
                if (auto ab = base_cpp.find('<'); ab != std::string::npos) base_cpp.resize(ab);
                if (auto sdit = cf_.struct_defs.find(base_cpp); sdit != cf_.struct_defs.end()) {
                    is_non_aggr = (sdit->second.has_drop || sdit->second.is_move_only);
                } else if (const StructDecl* sdef = json_support::find_struct_decl(cf_, ex.type_name, cur_pkg_)) {
                    is_non_aggr = (sdef->has_drop || sdef->is_move_only);
                }
            }
            if (ex.fields.empty()) return tname + "{}";
            std::vector<std::size_t> order(ex.fields.size());
            for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
            if (!decl_order.empty()) {
                auto rank = [&](std::size_t i) {
                    auto it = std::find(decl_order.begin(), decl_order.end(), ex.fields[i].name);
                    return static_cast<std::size_t>(it - decl_order.begin());
                };
                std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return rank(a) < rank(b); });
            }
            std::string inits;
            std::string iife_assigns;
            for (std::size_t k = 0; k < order.size(); ++k) {
                const auto& fld = ex.fields[order[k]];
                std::string fval = emit_expr(fld.value);
                if (fld.unwrap_seq_to_slice || is_seq_view_expr(fld.value)) {
                    if (fld.unwrap_seq_to_slice && !fval.starts_with("cfire::bm::collect(")) {
                        fval = std::format("cfire::bm::collect({})", fval);
                    }
                }
                if ((fval == "std::nullopt" || fval == "cfire::none") && fld.is_ptr_field) {
                    fval = "nullptr";
                }
                const std::string cname = sanitize_cpp_ident(fld.name);
                if (is_non_aggr) {
                    iife_assigns += std::format(" _cf_s.{} = {};", cname, fval);
                } else {
                    if (k > 0) inits += ", ";
                    inits += std::format(".{} = {}", cname, fval);
                }
            }
            if (is_non_aggr) {
                return std::format("([&]() -> {} {{ {} _cf_s{{}};{} return _cf_s; }}())", tname, tname, iife_assigns);
            }
            return std::format("{}{{{}}}", tname, inits);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrTupleLit>) {
            std::string elems;
            for (std::size_t i = 0; i < ex.elements.size(); ++i) {
                if (i > 0) elems += ", ";
                const auto& el = ex.elements[i];
                if (const auto* arr_lit = el ? std::get_if<cfire::ir::IrArrayLit>(&el->node) : nullptr;
                    arr_lit && !arr_lit->elements.empty()) {
                    if (std::string vec_t = infer_array_lit_cpp_type(*arr_lit); !vec_t.empty()) {
                        elems += std::format("{}{}", vec_t, emit_expr(el));
                        continue;
                    }
                }
                elems += emit_expr(el);
            }
            return std::format("std::make_tuple({})", elems);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrArrayLit>) {
            std::string elems;
            for (std::size_t i = 0; i < ex.elements.size(); ++i) {
                if (i > 0) elems += ", ";
                elems += emit_expr(ex.elements[i]);
            }
            return std::format("{{{}}}", elems);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrFieldAccess>) {
            if (ex.is_assoc_const) {
                static const std::unordered_map<std::string_view, std::string_view> kPrims = {
                    {"i8", "std::int8_t"}, {"i16", "std::int16_t"}, {"i32", "std::int32_t"}, {"i64", "std::int64_t"},
                    {"u8", "std::uint8_t"}, {"u16", "std::uint16_t"}, {"u32", "std::uint32_t"}, {"u64", "std::uint64_t"},
                    {"isize", "std::ptrdiff_t"}, {"usize", "std::size_t"}, {"f32", "float"}, {"f64", "double"}, {"bool", "bool"}};
                auto dot = ex.assoc_cpp_expr.find('.');
                std::string_view pname = std::string_view(ex.assoc_cpp_expr).substr(0, dot);
                if (auto it = kPrims.find(pname); it != kPrims.end()) {
                    std::string prim(it->second);
                    const bool is_float = (prim == "float" || prim == "double");
                    if (const auto* c = find_builtin_assoc_const(is_float ? BmFloat : BmInt, ex.field)) {
                        return std::vformat(c->cpp, std::make_format_args(prim));
                    }
                }
                return ex.assoc_cpp_expr;
            }
            std::string obj = emit_expr(ex.object);
            if (ex.is_guard_value) return std::format("(*{})", obj);
            if (ex.deref_depth > 0) {
                for (std::uint8_t d = 0; d < ex.deref_depth; ++d) {
                    obj = std::format("(*{})", obj);
                }
                return std::format("{}.{}", obj, ex.cpp_field);
            }
            if (!ex.is_namespace && ex.object && needs_wrapper_deref(ex.object->type, ex.field)) {
                obj = std::format("(*{})", obj);
            }
            if (ex.is_namespace) return obj + "::" + ex.field;
            if (obj.ends_with("::Response") || obj.ends_with("::Request") || obj.ends_with("::Router") || obj.ends_with("::HttpServer") ||
                obj.ends_with("::ServerContext") || obj.ends_with("::Waveform") || obj.ends_with("::SfxPreset") || obj.ends_with("::SessionMode") || obj.ends_with("::Align") || obj.ends_with("::Icon") || obj.ends_with("::FontRole") || obj.ends_with("::FrameMode") || obj.ends_with("::TouchKind") || obj.ends_with("::Provider") ||
                obj == "Response" || obj == "Request" || obj == "Router" || obj == "HttpServer" || obj == "ServerContext" ||
                obj == "Waveform" || obj == "SfxPreset" || obj == "SessionMode" || obj == "Align" || obj == "Icon" || obj == "FontRole" || obj == "FrameMode" || obj == "TouchKind" || obj == "Provider") {
                return obj + "::" + ex.field;
            }
            if (!ex.is_user_field && ex.field == "length") {
                if (!ex.object || !ex.object->type.is_valid() || ex.object->type.is_unknown() || ex.is_str_len) {
                    return std::format("cfire::bm::length({})", obj);
                }
                return std::format("static_cast<std::int64_t>({}.size())", obj);
            }
            if (!ex.is_user_field && ex.field == "empty") return obj + ".empty";
            return obj + "." + ex.cpp_field;
        } else if constexpr (std::is_same_v<T, cfire::ir::IrIndex>) {
            const bool was_mut_place = in_mut_place_;
            std::string idx_cpp = emit_in_mut_place(ex.index, false);
            if (ex.kind == cfire::ir::IrIndex::TargetKind::Map || ex.kind == cfire::ir::IrIndex::TargetKind::SortedMap) {
                if (ex.index && std::holds_alternative<cfire::ir::IrArrayLit>(ex.index->node) &&
                    ex.map_key_type.is_valid() && !ex.map_key_type.is_unknown()) {
                    if (auto kcpp = lower_type_id(ex.map_key_type, LowerContext::Value)) {
                        idx_cpp = std::format("{}{}", *kcpp, idx_cpp);
                    }
                }
                std::string obj_cpp = emit_expr(ex.object);
                if (was_mut_place) return std::format("{}[{}]", obj_cpp, idx_cpp);
                return std::format("cfire::map_at({}, {}, \"{}\", {})",
                    obj_cpp, idx_cpp, escape_line_path(display_source_path()), expr_line);
            }
            bool use_raw_index = false;
            if (ex.kind != cfire::ir::IrIndex::TargetKind::Str) {
                if (ex.kind == cfire::ir::IrIndex::TargetKind::Array && ex.index) {
                    if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&ex.index->node); lit && lit->kind == TokenKind::Int) {
                        use_raw_index = true;
                    }
                }
                if (!use_raw_index && ex.trusted_loop_index) {
                    use_raw_index = true;
                }
            }
            std::string obj_cpp = emit_in_mut_place(ex.object, was_mut_place);
            if (use_raw_index) {
                return std::format("cfire::detail::as_byte_elem({}[{}])", obj_cpp, idx_cpp);
            }
            return std::format("cfire::index_at({}, {}, \"{}\", {})",
                obj_cpp, idx_cpp, escape_line_path(display_source_path()), expr_line);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrSliceRange>) {
            std::string obj = emit_expr(ex.object);
            std::string start_s = ex.start ? emit_expr(ex.start) : "0";
            if (!ex.end) return std::format("cfire::slice_from({}, {})", obj, start_s);
            return std::format("cfire::slice({}, {}, {})", obj, start_s, emit_expr(ex.end));
        } else if constexpr (std::is_same_v<T, cfire::ir::IrBuiltinCall>) {
            using Op = cfire::ir::IrBuiltinOp;
            auto get_intent = [&](std::size_t i) -> std::string_view {
                return i < ex.arg_intents.size() ? std::string_view(ex.arg_intents[i]) : std::string_view("in");
            };
            auto append_chunks_to_chain = [&](std::string& chain, const std::vector<detail::FmtChunk>& chunks,
                                             const std::vector<std::string>& snippet_args,
                                             const std::vector<std::string>& trailing_args) -> bool {
                bool wrote = false;
                for (const auto& ch : chunks) {
                    if (ch.is_lit) {
                        if (ch.is_raw_str) {
                            if (!ch.raw_text.empty()) {
                                chain += std::format(".lit(R\"({})\")", ch.raw_text);
                                wrote = true;
                            }
                        } else {
                            auto [decoded, has_nul, needs_reencode] = decode_cfire_string_escapes(ch.raw_text, false);
                            if (!decoded.empty()) {
                                if (has_nul) {
                                    chain += std::format(".lit(std::string_view(\"{}\", {}))",
                                        encode_cpp_octal_bytes(decoded), decoded.size());
                                } else if (needs_reencode) {
                                    chain += std::format(".lit(\"{}\")", encode_cpp_octal_bytes(decoded));
                                } else {
                                    chain += std::format(".lit(\"{}\")",
                                        escape_unescaped_quotes(rewrite_brace_escapes_preserving_escapes(ch.raw_text, false)));
                                }
                                wrote = true;
                            }
                        }
                    } else {
                        const std::vector<std::string>& src = ch.from_snippet ? snippet_args : trailing_args;
                        if (ch.arg_idx < src.size()) {
                            if (ch.spec_str.empty()) chain += std::format(".val({})", src[ch.arg_idx]);
                            else chain += std::format(".fmt({}, {})", src[ch.arg_idx], detail::emit_spec_cpp(ch.spec_str));
                            wrote = true;
                        }
                    }
                }
                return wrote;
            };
            auto collect_fs_chunks = [&](const cfire::ir::IrFormatString& fs, bool parse_trailing,
                                         std::vector<detail::FmtChunk>& chunks,
                                         std::vector<std::string>& snippet_args) {
                for (const auto& sn : fs.snippets) snippet_args.push_back(emit_expr(sn.expr));
                std::size_t next_trailing = 0;
                if (!fs.parts.empty()) {
                    for (const auto& pt : fs.parts) {
                        if (pt.is_lit) {
                            if (parse_trailing) detail::parse_fmt_pattern_chunks(pt.lit_raw, false, next_trailing, chunks);
                            else chunks.push_back(detail::FmtChunk{true, pt.lit_raw, false, false, 0, {}, false});
                        } else {
                            chunks.push_back(detail::FmtChunk{false, {}, false, false, pt.snippet_idx, pt.fmt_spec, true});
                        }
                    }
                } else {
                    detail::parse_fmt_pattern_chunks(fs.raw_pattern, false, next_trailing, chunks);
                }
            };

            if (ex.op == Op::Println || ex.op == Op::Print || ex.op == Op::Eprintln || ex.op == Op::Eprint) {
                const bool is_err = (ex.op == Op::Eprintln || ex.op == Op::Eprint);
                const bool is_ln = (ex.op == Op::Println || ex.op == Op::Eprintln);
                std::string stream_arg = is_err ? "stderr" : "";
                std::string stream_pfx = is_err ? "stderr, " : "";
                if (ex.args.empty()) {
                    if (is_ln) return is_err ? "cfire::rt_fmt::println_empty(stderr)" : "cfire::rt_fmt::println_empty()";
                    return "(void)0";
                }
                if (const auto* fs = ex.args[0] ? std::get_if<cfire::ir::IrFormatString>(&ex.args[0]->node) : nullptr) {
                    std::vector<detail::FmtChunk> chunks;
                    std::vector<std::string> snippet_args;
                    std::vector<std::string> trailing_args;
                    for (std::size_t i = 1; i < ex.args.size(); ++i) trailing_args.push_back(emit_fmt_arg(get_intent(i), ex.args[i]));
                    collect_fs_chunks(*fs, ex.args.size() > 1, chunks, snippet_args);
                    std::string chain = "cfire::rt_fmt::Buf{}";
                    (void)append_chunks_to_chain(chain, chunks, snippet_args, trailing_args);
                    return std::format("{}.{}({})", chain, is_ln ? "println" : "print", stream_arg);
                }
                if (const auto* lit = ex.args[0] ? std::get_if<cfire::ir::IrLiteral>(&ex.args[0]->node) : nullptr;
                    lit && (lit->kind == TokenKind::String || lit->kind == TokenKind::RawString)) {
                    const bool is_raw = (lit->kind == TokenKind::RawString);
                    if (ex.args.size() == 1) {
                        std::string lit_fn = is_ln ? "cfire::rt_fmt::println_lit" : "cfire::rt_fmt::print_lit";
                        if (is_raw) {
                            return std::format("{}(R\"({})\"{}{})", lit_fn, lit->value, is_err ? ", " : "", stream_arg);
                        }
                        auto [decoded, has_nul, needs_reencode] = decode_cfire_string_escapes(lit->value, false);
                        if (decoded.empty()) {
                            if (is_ln) return is_err ? "cfire::rt_fmt::println_empty(stderr)" : "cfire::rt_fmt::println_empty()";
                            return "(void)0";
                        }
                        if (has_nul) {
                            return std::format("{}(std::string_view(\"{}\", {}){}{})",
                                lit_fn, encode_cpp_octal_bytes(decoded), decoded.size(), is_err ? ", " : "", stream_arg);
                        }
                        if (needs_reencode) {
                            return std::format("{}(\"{}\"{}{})", lit_fn, encode_cpp_octal_bytes(decoded), is_err ? ", " : "", stream_arg);
                        }
                        std::string lit_cpp = escape_unescaped_quotes(rewrite_brace_escapes_preserving_escapes(lit->value, false));
                        return std::format("{}(\"{}\"{}{})", lit_fn, lit_cpp, is_err ? ", " : "", stream_arg);
                    }
                    std::vector<detail::FmtChunk> chunks;
                    std::vector<std::string> trailing_args;
                    for (std::size_t i = 1; i < ex.args.size(); ++i) trailing_args.push_back(emit_fmt_arg(get_intent(i), ex.args[i]));
                    std::size_t next_auto = 0;
                    detail::parse_fmt_pattern_chunks(lit->value, is_raw, next_auto, chunks);
                    std::string chain = "cfire::rt_fmt::Buf{}";
                    (void)append_chunks_to_chain(chain, chunks, {}, trailing_args);
                    return std::format("{}.{}({})", chain, is_ln ? "println" : "print", stream_arg);
                }
                if (ex.args.size() == 1) {
                    return std::format("cfire::rt_fmt::Buf{{}}.val({}).{}({})",
                        emit_fmt_arg(get_intent(0), ex.args[0]), is_ln ? "println" : "print", stream_arg);
                }
                std::string runtime_fn = is_ln ? "cfire::runtime_println" : "cfire::runtime_print";
                std::string trailing;
                for (std::size_t i = 1; i < ex.args.size(); ++i) {
                    trailing += ", " + emit_fmt_arg(get_intent(i), ex.args[i]);
                }
                return std::format("{}({}{}{})", runtime_fn, stream_pfx, emit_fmt_arg(get_intent(0), ex.args[0]), trailing);
            }
            if (ex.op == Op::Format) {
                if (ex.args.empty()) return "std::string{}";
                if (const auto* fs = ex.args[0] ? std::get_if<cfire::ir::IrFormatString>(&ex.args[0]->node) : nullptr) {
                    std::vector<detail::FmtChunk> chunks;
                    std::vector<std::string> snippet_args;
                    std::vector<std::string> trailing_args;
                    for (std::size_t i = 1; i < ex.args.size(); ++i) trailing_args.push_back(emit_fmt_arg(get_intent(i), ex.args[i]));
                    collect_fs_chunks(*fs, ex.args.size() > 1, chunks, snippet_args);
                    std::string chain = "cfire::rt_fmt::Buf{}";
                    if (!append_chunks_to_chain(chain, chunks, snippet_args, trailing_args)) return "std::string{}";
                    return chain + ".str()";
                }
                if (const auto* lit = ex.args[0] ? std::get_if<cfire::ir::IrLiteral>(&ex.args[0]->node) : nullptr;
                    lit && (lit->kind == TokenKind::String || lit->kind == TokenKind::RawString)) {
                    const bool is_raw = (lit->kind == TokenKind::RawString);
                    if (ex.args.size() == 1) {
                        if (is_raw) return std::format("std::string(R\"({})\")", lit->value);
                        auto [decoded, has_nul, needs_reencode] = decode_cfire_string_escapes(lit->value, false);
                        if (has_nul) {
                            return std::format("std::string(\"{}\", {})", encode_cpp_octal_bytes(decoded), decoded.size());
                        }
                        if (needs_reencode) {
                            return std::format("std::string(\"{}\")", encode_cpp_octal_bytes(decoded));
                        }
                        return std::format("std::string(\"{}\")",
                            escape_unescaped_quotes(rewrite_brace_escapes_preserving_escapes(lit->value, false)));
                    }
                    std::vector<detail::FmtChunk> chunks;
                    std::vector<std::string> trailing_args;
                    for (std::size_t i = 1; i < ex.args.size(); ++i) trailing_args.push_back(emit_fmt_arg(get_intent(i), ex.args[i]));
                    std::size_t next_auto = 0;
                    detail::parse_fmt_pattern_chunks(lit->value, is_raw, next_auto, chunks);
                    std::string chain = "cfire::rt_fmt::Buf{}";
                    if (!append_chunks_to_chain(chain, chunks, {}, trailing_args)) return "std::string{}";
                    return chain + ".str()";
                }
                if (ex.args.size() == 1) {
                    return std::format("cfire::rt_fmt::to_str({})", emit_fmt_arg(get_intent(0), ex.args[0]));
                }
                std::string trailing;
                for (std::size_t i = 1; i < ex.args.size(); ++i) trailing += ", " + emit_fmt_arg(get_intent(i), ex.args[i]);
                return std::format("cfire::runtime_format({}{})", emit_fmt_arg(get_intent(0), ex.args[0]), trailing);
            }
            if (ex.op == Op::Panic) {
                std::string escaped_file = escape_line_path(display_source_path());
                if (ex.args.empty()) {
                    return std::format("cfire::panic(\"explicit panic\", \"{}\", {})", escaped_file, expr_line);
                }
                return std::format("cfire::panic({}, \"{}\", {})", emit_ir_arg(get_intent(0), ex.args[0]), escaped_file, expr_line);
            }
            if ((ex.op == Op::AssertEq || ex.op == Op::AssertNe) && ex.args.size() >= 2) {
                std::string op_str = (ex.op == Op::AssertNe) ? "!=" : "==";
                std::string default_msg = (ex.op == Op::AssertNe) ? "\"assert_ne failed\"" : "\"assert_eq failed\"";
                std::string lhs = emit_ir_arg(get_intent(0), ex.args[0]);
                std::string rhs = emit_ir_arg(get_intent(1), ex.args[1]);
                std::string cond = std::format("(({}) {} ({}))", lhs, op_str, rhs);
                std::string msg = (ex.args.size() >= 3) ? emit_ir_arg(get_intent(2), ex.args[2]) : default_msg;
                int line = ex.args[0] ? ex.args[0]->span.line : expr_line;
                return std::format(
                    "cfire::assert_binop_at({}, {}, [](const auto& _l, const auto& _r) {{ return _l {} _r; }}, \"{}\", {}, \"{}\", {}, \"{}\")",
                    lhs, rhs, op_str, op_str, msg, escape_line_path(display_source_path()), line, escape_line_path(cond));
            }
            if (ex.op == Op::Assert && !ex.args.empty()) {
                std::string msg = (ex.args.size() >= 2) ? emit_ir_arg(get_intent(1), ex.args[1]) : "\"assertion failed\"";
                int line = ex.args[0] ? ex.args[0]->span.line : expr_line;
                std::string esc_file = escape_line_path(display_source_path());
                if (ex.args[0]) {
                    if (const auto* bin = std::get_if<cfire::ir::IrBinary>(&ex.args[0]->node)) {
                        if (bin->op == "==" || bin->op == "!=" ||
                            bin->op == "<"  || bin->op == "<=" ||
                            bin->op == ">"  || bin->op == ">=") {
                            const auto* l_lit = bin->left ? std::get_if<cfire::ir::IrLiteral>(&bin->left->node) : nullptr;
                            const auto* r_lit = bin->right ? std::get_if<cfire::ir::IrLiteral>(&bin->right->node) : nullptr;
                            bool has_none = (l_lit && l_lit->kind == TokenKind::KwNone) ||
                                            (r_lit && r_lit->kind == TokenKind::KwNone);
                            if (!has_none) {
                                std::string lhs = emit_expr(bin->left);
                                std::string rhs = emit_expr(bin->right);
                                std::string expr_str = std::format("({} {} {})", lhs, bin->op, rhs);
                                return std::format(
                                    "cfire::assert_binop_at({}, {}, [](const auto& _l, const auto& _r) {{ return _l {} _r; }}, \"{}\", {}, \"{}\", {}, \"{}\")",
                                    lhs, rhs, bin->op, bin->op, msg, esc_file, line, escape_line_path(expr_str));
                            }
                        }
                    }
                }
                std::string cond = emit_ir_arg(get_intent(0), ex.args[0]);
                return std::format("cfire::assert_true_at({}, {}, \"{}\", {}, \"{}\")",
                    cond, msg, esc_file, line, escape_line_path(cond));
            }
            if (ex.op == Op::BoolCast) return std::format("cfire::bool_({})", emit_ir_arg(get_intent(0), ex.args[0]));
            if (ex.op == Op::ByteCast) return std::format("cfire::byte({})", emit_ir_arg(get_intent(0), ex.args[0]));
            if (ex.op == Op::CharCast) return std::format("cfire::char_ctor({})", emit_ir_arg(get_intent(0), ex.args[0]));
            if (ex.op == Op::StrCast) return std::format("cfire::str_ctor({})", emit_ir_arg(get_intent(0), ex.args[0]));
            if (ex.op == Op::ByteSliceCast) return std::format("cfire::to_byte_vec({})", emit_ir_arg(get_intent(0), ex.args[0]));
            if (ex.op == Op::U8SliceCast) return std::format("cfire::to_u8_vec({})", emit_ir_arg(get_intent(0), ex.args[0]));
            if (ex.op == Op::MakeError) {
                int line = !ex.args.empty() && ex.args[0] ? ex.args[0]->span.line : expr_line;
                const std::string esc_file = escape_line_path(display_source_path());
                const std::string esc_fn = escape_line_path(cur_fn_display_name_);
                if (ex.args.size() == 1) {
                    return std::format("cfire::detail::make_error_at({}, \"{}\", {}, \"{}\")",
                        emit_ir_arg(get_intent(0), ex.args[0]), esc_file, line, esc_fn);
                }
                return std::format("cfire::detail::make_error_at({}, {}, \"{}\", {}, \"{}\")",
                    emit_ir_arg(get_intent(0), ex.args[0]), emit_ir_arg(get_intent(1), ex.args[1]), esc_file, line, esc_fn);
            }
            if (ex.op == Op::BlackBox && !ex.args.empty()) return std::format("cfire::black_box({})", emit_ir_arg(get_intent(0), ex.args[0]));
            if (ex.op == Op::OwnFromRaw) {
                std::string elem_cpp = ex.extra_cpp;
                if (e->type.is_valid()) {
                    const auto& d = cf_.type_table.get(e->type);
                    if (d.kind == TypeKind::Own) {
                        if (auto ec = lower_type_id(d.elem_type, LowerContext::Value)) elem_cpp = *ec;
                    }
                }
                if (elem_cpp.empty() && !ex.extra_cpp.empty()) {
                    TypeRef tr;
                    tr.name = ex.extra_cpp;
                    elem_cpp = lower_owning_type(tr);
                }
                return std::format("std::unique_ptr<{}>({})", elem_cpp, emit_ir_arg(get_intent(0), ex.args[0]));
            }
            if (ex.op == Op::PrimitiveParse) {
                static const std::unordered_map<std::string_view, std::string_view> kPrims = {
                    {"i8", "std::int8_t"}, {"i16", "std::int16_t"}, {"i32", "std::int32_t"}, {"i64", "std::int64_t"},
                    {"u8", "std::uint8_t"}, {"u16", "std::uint16_t"}, {"u32", "std::uint32_t"}, {"u64", "std::uint64_t"},
                    {"isize", "std::ptrdiff_t"}, {"usize", "std::size_t"}, {"f32", "float"}, {"f64", "double"}, {"bool", "bool"}};
                auto it = kPrims.find(ex.op_name);
                std::string_view cpp_t = (it != kPrims.end()) ? it->second : std::string_view(ex.op_name);
                return std::format("cfire::bm::parse<{}>({}, \"{}\")", cpp_t, emit_ir_arg(get_intent(0), ex.args[0]), ex.op_name);
            }
            if (ex.op == Op::OrError) {
                int line = !ex.args.empty() && ex.args[0] ? ex.args[0]->span.line : (ex.receiver ? ex.receiver->span.line : expr_line);
                const std::string esc_file = escape_line_path(display_source_path());
                const std::string esc_fn = escape_line_path(cur_fn_display_name_);
                std::string err_expr = ex.args.size() == 1
                    ? std::format("cfire::detail::make_error_at({}, \"{}\", {}, \"{}\")", emit_ir_arg(get_intent(0), ex.args[0]), esc_file, line, esc_fn)
                    : std::format("cfire::detail::make_error_at({}, {}, \"{}\", {}, \"{}\")",
                        emit_ir_arg(get_intent(0), ex.args[0]), emit_ir_arg(get_intent(1), ex.args[1]), esc_file, line, esc_fn);
                return std::format("cfire::bm::or_error({}, [&]() {{ return {}; }})", emit_expr(ex.receiver), err_expr);
            }
            if (ex.op == Op::IgnoreError) {
                return std::format("cfire::bm::ignore_error({})", emit_expr(ex.receiver));
            }
            if (ex.op == Op::WrappingShl || ex.op == Op::WrappingShr || ex.op == Op::CheckedShl || ex.op == Op::CheckedShr) {
                return std::format("cfire::{}({}, {})", ex.op_name, emit_expr(ex.receiver), emit_ir_arg(get_intent(0), ex.args[0]));
            }
            if (ex.op == Op::WrappingAs || ex.op == Op::SaturatingAs || ex.op == Op::TryAs) {
                return std::format("cfire::{}<{}>({})", ex.op_name, lower_owning_type(ex.type_args[0]), emit_expr(ex.receiver));
            }
            if (ex.op == Op::CliParse || ex.op == Op::CliTryParse) {
                used_core_.insert("cli");
                std::string tn = !ex.type_args.empty() ? ex.type_args[0].name : std::string{};
                if (ex.args.empty()) return std::format("cfire::cli::{}<{}>(argc, argv)", ex.op_name, tn);
                return std::format("cfire::cli::{}<{}>({})", ex.op_name, tn, emit_expr(ex.args[0]));
            }
            if (ex.op == Op::SqliteTx && ex.block_arg) {
                std::string obj = emit_in_mut_place(ex.receiver, true);
                std::string tx_param = ex.block_arg->cpp_params.empty() ? std::string("tx") : ex.block_arg->cpp_params[0];
                std::ostringstream sb;
                sb << std::format("{}.tx([&](cfire::sqlite::Conn& {}) -> std::expected<void, cfire::Error> {{\n", obj, tx_param);
                ++indent_;
                Emitter sub = make_sub_emitter(false);
                sub.cur_fn_is_fallible_ = true;
                sub.in_fallible_void_ = true;
                for (const auto& st : ex.block_arg->body) sub.emit_stmt(st, false);
                sb << sub.buf_.str();
                for (int i = 0; i < indent_; ++i) sb << "    ";
                sb << "return {};\n";
                --indent_;
                for (int i = 0; i < indent_; ++i) sb << "    ";
                sb << "})";
                return sb.str();
            }
            if (ex.op == Op::ScopeSpawn) {
                const cfire::ir::IrClosureExpr* spawn_cl = nullptr;
                if (ex.block_arg) spawn_cl = &(*ex.block_arg);
                else if (ex.args.size() == 1 && ex.args[0]) {
                    spawn_cl = std::get_if<cfire::ir::IrClosureExpr>(&ex.args[0]->node);
                }
                std::string obj = sanitize_cpp_ident(ex.extra_cpp);
                if (spawn_cl) {
                    std::ostringstream sb;
                    std::string caps = view_param_captures(spawn_cl->body);
                    for (const auto& sc : spawn_cl->slot_captures) caps += ", &" + sanitize_cpp_ident(sc.first);
                    const auto vsr = value_scope_results_.find(ex.extra_cpp);
                    if (vsr != value_scope_results_.end()) {
                        sb << std::format("{}.add({}.spawn([={}]() mutable -> {} {{\n", vsr->second.first, obj, caps, vsr->second.second);
                    } else {
                        sb << std::format("{}.spawn([={}]() mutable {{\n", obj, caps);
                    }
                    ++indent_;
                    Emitter sub = make_sub_emitter(false);
                    for (const auto& st : spawn_cl->body) sub.emit_stmt(st, false);
                    sb << sub.buf_.str();
                    --indent_;
                    for (int i = 0; i < indent_; ++i) sb << "    ";
                    sb << (vsr != value_scope_results_.end() ? "}))" : "})");
                    last_source_line_ = -1;
                    return sb.str();
                }
            }
            if (ex.op == Op::StrBytePtr) {
                return std::format("cfire::bm::byte_ptr({})", emit_expr(ex.receiver));
            }
            if (ex.op == Op::StrBytePtrAt) {
                return std::format("cfire::bm::byte_ptr_at({}, {})", emit_expr(ex.receiver), emit_ir_arg(get_intent(0), ex.args[0]));
            }
            if (ex.op == Op::DataPtr) {
                return std::format("({}).data()", emit_str_lit_view(ex.receiver));
            }
            // BuiltinMethod fallback (`cfire::bm::*`)
            std::string args = materialize_array_lit(ex.receiver, emit_in_mut_place(ex.receiver, false));
            if (ex.receiver && needs_wrapper_deref(ex.receiver->type, ex.op_name)) {
                args = std::format("(*{})", args);
            }
            for (std::size_t i = 0; i < ex.args.size(); ++i) {
                args += ", " + materialize_array_lit(ex.args[i], emit_ir_arg(get_intent(i), ex.args[i]));
            }
            if (ex.block_arg) args += ", " + emit_closure(*ex.block_arg, expr_line);
            return std::format("cfire::bm::{}({})", ex.op_name, args);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrMake>) {
            return emit_make(ex, e->type);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrFnCall>) {
            std::string callee = ex.cpp_symbol;
            if (!ex.type_args.empty()) {
                std::string targs;
                for (std::size_t i = 0; i < ex.type_args.size(); ++i) {
                    if (i > 0) targs += ", ";
                    targs += lower_owning_type(ex.type_args[i]);
                }
                if (callee == "cfire::sync::Mutex" || callee == "sync.Mutex") callee = "cfire::sync::MutexT";
                callee = std::format("{}<{}>", callee, targs);
            }
            if (ex.is_stdlib_fn && !ex.stdlib_ns.empty()) {
                used_core_.insert(ex.stdlib_ns);
            }
            if (ex.is_stdlib_fn && std::any_of(ex.args.begin(), ex.args.end(), [](const auto& a) { return !a.label.empty(); })) {
                if (const auto* sig = StdlibCatalogIndex::instance().find_ns_fn(ex.stdlib_ns, ex.callee_name)) {
                    std::vector<std::string> vals(sig->params.size());
                    std::size_t next_pos = 0;
                    std::size_t last = 0;
                    for (const auto& a : ex.args) {
                        std::size_t slot = vals.size();
                        if (!a.label.empty()) {
                            for (std::size_t k = 0; k < sig->params.size(); ++k) {
                                if (sig->params[k].name == a.label) { slot = k; break; }
                            }
                        } else {
                            while (next_pos < vals.size() && !vals[next_pos].empty()) ++next_pos;
                            if (a.value && std::holds_alternative<cfire::ir::IrClosureExpr>(a.value->node) &&
                                next_pos < sig->params.size() && !sig->params[next_pos].type_str.starts_with("fn(")) {
                                for (std::size_t k = next_pos; k < sig->params.size(); ++k) {
                                    if (vals[k].empty() && sig->params[k].type_str.starts_with("fn(")) {
                                        slot = k;
                                        break;
                                    }
                                }
                            }
                            if (slot >= vals.size()) slot = next_pos++;
                            else if (slot == next_pos) ++next_pos;
                        }
                        if (slot < vals.size()) {
                            vals[slot] = emit_ir_arg(a.intent, a.value);
                            last = std::max(last, slot + 1);
                        }
                    }
                    if (ex.block_arg) {
                        std::size_t blk_slot = vals.size();
                        for (std::size_t k = 0; k < sig->params.size(); ++k) {
                            if (vals[k].empty() && sig->params[k].type_str.starts_with("fn(")) {
                                blk_slot = k;
                                break;
                            }
                        }
                        if (blk_slot < vals.size()) {
                            vals[blk_slot] = emit_closure(*ex.block_arg, expr_line);
                            last = std::max(last, blk_slot + 1);
                        }
                    }
                    std::string out;
                    for (std::size_t k = 0; k < last; ++k) {
                        std::string v = vals[k];
                        if (v.empty()) v = lower_default_expr_text(sig->params[k].default_text);
                        out += (k > 0 ? ", " : "") + v;
                    }
                    if (ex.block_arg && last >= vals.size() &&
                        std::none_of(sig->params.begin(), sig->params.end(), [](const auto& p) { return p.type_str.starts_with("fn("); })) {
                        out += (out.empty() ? "" : ", ") + emit_closure(*ex.block_arg, expr_line);
                    }
                    return std::format("{}({})", callee, out);
                }
            }
            if (ex.callee_name == "str.join" && (ex.args.size() == 1 || ex.args.size() == 2)) {
                std::string items = materialize_array_lit(ex.args[0].value, emit_ir_arg(ex.args[0].intent, ex.args[0].value));
                if (items == "{}") items = "std::vector<std::string_view>{}";
                if (ex.args.size() == 1) {
                    return std::format("cfire::bm::join({})", items);
                }
                return std::format("cfire::bm::join({}, {})", items, emit_ir_arg(ex.args[1].intent, ex.args[1].value));
            }
            if (ex.callee_name == "char.from_u32" && ex.args.size() == 1) {
                return std::format("cfire::char_from_u32(static_cast<std::uint32_t>({}))",
                    emit_ir_arg(ex.args[0].intent, ex.args[0].value));
            }
            std::string args;
            for (std::size_t i = 0; i < ex.args.size(); ++i) {
                if (i > 0) args += ", ";
                std::string aval = materialize_array_lit(ex.args[i].value, emit_ir_arg(ex.args[i].intent, ex.args[i].value));
                if (ex.args[i].collect_seq_view) aval = std::format("cfire::bm::collect({})", aval);
                if (ex.args[i].wrap_to_bytes) aval = std::format("cfire::to_bytes({})", aval);
                args += aval;
            }
            if (ex.block_arg) {
                if (!args.empty()) args += ", ";
                args += emit_closure(*ex.block_arg, expr_line);
            }
            if (!ex.is_stdlib_fn && !callee.empty() &&
                callee.find("::") == std::string::npos &&
                callee.find('.') == std::string::npos &&
                callee.find("->") == std::string::npos &&
                callee.find('(') == std::string::npos &&
                !std::isdigit(static_cast<unsigned char>(callee[0])) &&
                (callee.starts_with("cfire_pkg_") || (!cur_init_var_name_.empty() && callee == cur_init_var_name_)) &&
                callee != "error" && callee != "make" && callee != "move" &&
                callee != "sizeof" && callee != "alignof") {
                callee = "::" + callee;
            }
            return std::format("{}({})", callee, args);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrMethodCall>) {
            std::string recv_cpp = emit_in_mut_place(ex.receiver, ex.mut_receiver);
            if (!ex.mut_receiver) {
                recv_cpp = materialize_array_lit(ex.receiver, std::move(recv_cpp));
            }
            auto emit_trailing_args = [&](std::string& out_args) {
                for (std::size_t i = 0; i < ex.args.size(); ++i) {
                    std::string aval = materialize_array_lit(ex.args[i].value, emit_ir_arg(ex.args[i].intent, ex.args[i].value));
                    if (ex.args[i].collect_seq_view) aval = std::format("cfire::bm::collect({})", aval);
                    if (ex.args[i].wrap_to_bytes) aval = std::format("cfire::to_bytes({})", aval);
                    out_args += ", " + aval;
                }
                if (ex.block_arg) out_args += ", " + emit_closure(*ex.block_arg, expr_line);
            };
            if (!ex.owner_type.empty() || ex.cpp_symbol.starts_with("cfire_method_") || ex.cpp_symbol.starts_with("cfire::")) {
                std::string recv_adj = recv_cpp;
                if (ex.receiver && needs_wrapper_deref(ex.receiver->type, ex.method_name)) {
                    recv_adj = std::format("(*{})", recv_adj);
                }
                std::string args = recv_adj;
                emit_trailing_args(args);
                return std::format("{}({})", ex.cpp_symbol, args);
            }
            if (ex.is_user_method) {
                std::string recv_adj = recv_cpp;
                if (ex.receiver && needs_wrapper_deref(ex.receiver->type, ex.method_name)) {
                    recv_adj = std::format("(*{})", recv_adj);
                }
                std::string args = recv_adj;
                emit_trailing_args(args);
                return std::format("cfire_method_{}({})", ex.method_name, args);
            }
            // Builtin scalar / sequence / container fallbacks when receiver type was foreign/generic/untyped
            if (!ex.is_user_method) {
                if (ex.method_name == "length" && ex.args.empty()) {
                    bool is_str_recv = false;
                    bool unknown_recv = true;
                    if (ex.receiver) {
                        if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&ex.receiver->node);
                            lit && (lit->kind == TokenKind::String || lit->kind == TokenKind::RawString)) {
                            is_str_recv = true;
                        } else if (ex.receiver->type.is_valid() && !ex.receiver->type.is_unknown()) {
                            unknown_recv = false;
                            TypeId un = strip_borrow_type(ex.receiver->type);
                            is_str_recv = (un == TypeId::Str());
                        }
                    }
                    if (is_str_recv || unknown_recv) return std::format("cfire::bm::length({})", materialize_array_lit(ex.receiver, emit_str_lit_view(ex.receiver)));
                    return std::format("static_cast<std::int64_t>({}.size())", materialize_array_lit(ex.receiver, emit_str_lit_view(ex.receiver)));
                }
                if (ex.method_name == "is_empty" && ex.args.empty()) {
                    return std::format("{}.empty()", materialize_array_lit(ex.receiver, emit_str_lit_view(ex.receiver)));
                }
                if (ex.method_name == "index_of" || ex.method_name == "last_index_of") {
                    std::string args = recv_cpp;
                    for (const auto& a : ex.args) args += ", " + emit_ir_arg(a.intent, a.value);
                    return std::format("cfire::bm::{}({})", ex.method_name, args);
                }
                if (ex.method_name == "parse_i64" || ex.method_name == "parse_i32" ||
                    ex.method_name == "parse_u64" || ex.method_name == "parse_f64" ||
                    ex.method_name == "parse_bool") {
                    std::string args = recv_cpp;
                    for (const auto& a : ex.args) args += ", " + emit_ir_arg(a.intent, a.value);
                    return std::format("cfire::bm::{}({})", ex.method_name, args);
                }
                if (ex.method_name == "push" && ex.args.size() == 1) {
                    return std::format("cfire::vec_push({}, {})", recv_cpp, emit_ir_arg(ex.args[0].intent, ex.args[0].value));
                }
                if (ex.method_name == "pop" && ex.args.empty()) {
                    return std::format("cfire::bm::pop({})", recv_cpp);
                }
                if (ex.method_name == "bytes" && ex.args.empty()) {
                    return std::format("cfire::to_bytes({})", recv_cpp);
                }
                bool scalar_only = false;
                for (const auto& bm : kBuiltinMethods) {
                    if (bm.name != ex.method_name) continue;
                    if ((bm.recv & (BmSlice | BmArray | BmMap | BmSeqView)) != 0 || !bm.lowered) { scalar_only = false; break; }
                    scalar_only = true;
                }
                if (scalar_only && !StdlibCatalogIndex::instance().unambiguous_methods.contains(ex.method_name)) {
                    std::string args = recv_cpp;
                    emit_trailing_args(args);
                    return std::format("cfire::bm::{}({})", ex.method_name, args);
                }
            }
            // C++ / stdlib container member method (`obj.method(args)`)
            std::string mname = sanitize_cpp_ident(ex.method_name);
            if (!ex.type_args.empty()) {
                std::string targs;
                for (std::size_t i = 0; i < ex.type_args.size(); ++i) {
                    if (i > 0) targs += ", ";
                    targs += lower_owning_type(ex.type_args[i]);
                }
                mname = std::format("{}<{}>", mname, targs);
            }
            std::string args;
            for (std::size_t i = 0; i < ex.args.size(); ++i) {
                if (i > 0) args += ", ";
                std::string aval = materialize_array_lit(ex.args[i].value, emit_ir_arg(ex.args[i].intent, ex.args[i].value));
                if (ex.args[i].collect_seq_view) aval = std::format("cfire::bm::collect({})", aval);
                if (ex.args[i].wrap_to_bytes) aval = std::format("cfire::to_bytes({})", aval);
                args += aval;
            }
            if (ex.block_arg) {
                if (!args.empty()) args += ", ";
                args += emit_closure(*ex.block_arg, expr_line);
            }
            return std::format("{}.{}({})", recv_cpp, mname, args);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrEnumVariantCtor>) {
            std::string resolved = resolve_enum_cpp_name(ex.enum_name);
            std::string args;
            for (std::size_t i = 0; i < ex.args.size(); ++i) {
                if (i > 0) args += ", ";
                args += emit_in_mut_place(ex.args[i], false);
            }
            return std::format("{}::{}({})", resolved, ex.variant_name, args);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrClosureCall>) {
            std::string callee = emit_expr(ex.callee);
            std::string args;
            for (std::size_t i = 0; i < ex.args.size(); ++i) {
                if (i > 0) args += ", ";
                args += emit_ir_arg(ex.args[i].intent, ex.args[i].value);
            }
            if (ex.block_arg) {
                if (!args.empty()) args += ", ";
                args += emit_closure(*ex.block_arg, expr_line);
            }
            return std::format("{}({})", callee, args);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignCall>) {
            std::string callee = emit_expr(ex.raw_callee);
            if (callee.empty()) callee = ex.raw_callee_cpp;
            if (callee.starts_with("cpp.")) callee = callee.substr(4);
            else if (callee.starts_with("cpp::")) callee = callee.substr(5);
            else if (callee.starts_with("c.")) callee = callee.substr(2);
            else if (callee.starts_with("c::")) callee = callee.substr(3);
            for (const auto& q : cf_.cpp_qualifiers) {
                if (callee.starts_with(q + ".")) { callee = callee.substr(q.size() + 1); break; }
            }
            for (const auto& q : cf_.c_qualifiers) {
                if (callee.starts_with(q + ".")) { callee = callee.substr(q.size() + 1); break; }
            }
            const std::vector<std::string>* cpp_params = nullptr;
            if (auto it = cf_.cpp_fn_params.find(callee); it != cf_.cpp_fn_params.end()) {
                cpp_params = &it->second;
            } else if (ex.is_vendor && callee.find("::") == std::string::npos) {
                if (auto dot_pos = callee.rfind('.'); dot_pos != std::string::npos) {
                    if (auto sit = cf_.cpp_fn_params.find(callee.substr(dot_pos + 1)); sit != cf_.cpp_fn_params.end()) {
                        cpp_params = &sit->second;
                    }
                }
            }
            if (!ex.type_args.empty()) {
                std::string targs;
                for (std::size_t i = 0; i < ex.type_args.size(); ++i) {
                    if (i > 0) targs += ", ";
                    targs += lower_owning_type(ex.type_args[i]);
                }
                callee = std::format("{}<{}>", callee, targs);
            }
            std::string args;
            for (std::size_t i = 0; i < ex.args.size(); ++i) {
                if (i > 0) args += ", ";
                std::string arg_val = emit_ir_arg(ex.args[i].intent, ex.args[i].value);
                if (cpp_params && i < cpp_params->size()) {
                    const std::string& ptype = (*cpp_params)[i];
                    if ((ptype == "const char *" || ptype == "const char*") &&
                        !arg_val.starts_with("\"") && !arg_val.ends_with(".c_str()") && !arg_val.ends_with(".data()")) {
                        arg_val = std::format("cfire::c_str({})", arg_val);
                    } else if ((ptype.contains("basic_string<char>") || ptype.contains("std::string")) &&
                               !ptype.contains("string_view") && !arg_val.starts_with("std::string(")) {
                        arg_val = std::format("std::string({})", arg_val);
                    } else if (ptype.ends_with('*') && !ptype.contains("(*") && ptype != "const char *" && ptype != "const char*") {
                        bool is_mut_scalar = false;
                        if ((ex.args[i].intent == "mut" || ex.args[i].intent == "out") && ex.args[i].value &&
                            ex.args[i].value->type.is_valid() && !ex.args[i].value->type.is_unknown()) {
                            const auto ek = cf_.type_table.get(ex.args[i].value->type).kind;
                            is_mut_scalar = (ek == TypeKind::Int8 || ek == TypeKind::Int16 || ek == TypeKind::Int32 ||
                                             ek == TypeKind::Int64 || ek == TypeKind::Isize || ek == TypeKind::Uint8 ||
                                             ek == TypeKind::Uint16 || ek == TypeKind::Uint32 || ek == TypeKind::Uint64 ||
                                             ek == TypeKind::Usize || ek == TypeKind::Byte || ek == TypeKind::Char ||
                                             ek == TypeKind::Bool || ek == TypeKind::Float32 || ek == TypeKind::Float64 ||
                                             ek == TypeKind::NominalStruct || ek == TypeKind::NominalEnum);
                        }
                        if (is_mut_scalar && !arg_val.starts_with("&")) {
                            arg_val = std::format("cfire::c_ptr<{}>(&({}))", ptype, arg_val);
                        } else {
                            arg_val = std::format("cfire::c_ptr<{}>({})", ptype, arg_val);
                        }
                    }
                } else {
                    bool is_plain = false;
                    if (ex.args[i].value) {
                        if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&ex.args[i].value->node)) {
                            if (lit->kind != TokenKind::String && lit->kind != TokenKind::RawString) is_plain = true;
                        } else if (std::holds_alternative<cfire::ir::IrForeignExpr>(ex.args[i].value->node) ||
                                   std::holds_alternative<cfire::ir::IrEnumVariantRef>(ex.args[i].value->node) ||
                                   std::holds_alternative<cfire::ir::IrArrayLit>(ex.args[i].value->node) ||
                                   std::holds_alternative<cfire::ir::IrClosureExpr>(ex.args[i].value->node)) {
                            is_plain = true;
                        }
                    }
                    if (!is_plain && !arg_val.starts_with("&") &&
                        ex.args[i].intent != "mut" && ex.args[i].intent != "out") {
                        arg_val = std::format("cfire::c_arg({})", arg_val);
                    }
                }
                args += arg_val;
            }
            if (ex.block_arg) {
                if (!args.empty()) args += ", ";
                args += emit_closure(*ex.block_arg, expr_line);
            }
            return std::format("{}({})", callee, args);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrOwnCopy>) {
            std::string inner = emit_expr(ex.inner);
            if (is_seq_view_expr(ex.inner)) return std::format("cfire::bm::collect({})", inner);
            if (ex.is_text) return inner;
            return std::format("cfire::own_copy({})", inner);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrDeref>) {
            return std::format("(*{})", emit_expr(ex.inner));
        } else if constexpr (std::is_same_v<T, cfire::ir::IrSeqCollect>) {
            return std::format("cfire::bm::collect({})", emit_expr(ex.inner));
        } else if constexpr (std::is_same_v<T, cfire::ir::IrMove>) {
            return std::format("std::move({})", emit_expr(ex.inner));
        } else if constexpr (std::is_same_v<T, cfire::ir::IrUnary>) {
            if (ex.op == "&mut") return "&" + emit_in_mut_place(ex.operand, true);
            return ex.op + emit_expr(ex.operand);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrBinary>) {
            if (ex.op == "/") return std::format("cfire::div({}, {})", emit_expr(ex.left), emit_expr(ex.right));
            if (ex.op == "%") return std::format("cfire::mod({}, {})", emit_expr(ex.left), emit_expr(ex.right));
            if (ex.op == "+") {
                const auto* llit = ex.left ? std::get_if<cfire::ir::IrLiteral>(&ex.left->node) : nullptr;
                const auto* rlit = ex.right ? std::get_if<cfire::ir::IrLiteral>(&ex.right->node) : nullptr;
                if (llit && rlit && llit->kind == TokenKind::String && rlit->kind == TokenKind::String) {
                    return std::format("(std::string({}) + {})", emit_expr(ex.left), emit_expr(ex.right));
                }
            }
            if (ex.op == "<<" || ex.op == ">>") {
                const auto* llit = ex.left ? std::get_if<cfire::ir::IrLiteral>(&ex.left->node) : nullptr;
                std::string lhs = emit_expr(ex.left);
                if (llit && llit->kind == TokenKind::Int) lhs = std::format("static_cast<std::int64_t>({})", lhs);
                return std::format("cfire::{}({}, {})", ex.op == "<<" ? "shl" : "shr", lhs, emit_expr(ex.right));
            }
            if (ex.uses_checked_cmp) {
                const char* fn = ex.op == "<" ? "lt" : ex.op == "<=" ? "le" : ex.op == ">" ? "gt" : ex.op == ">=" ? "ge" : ex.op == "==" ? "eq" : "ne";
                std::string lhs = emit_expr(ex.left);
                std::string rhs = emit_expr(ex.right);
                auto materialize_braced = [&](std::string& s, const cfire::ir::IrExprPtr& other) {
                    if (!s.starts_with("{") || !other || !other->type.is_valid()) return;
                    TypeId ot = other->type;
                    const auto& otd = cf_.type_table.get(ot);
                    if (otd.kind == TypeKind::Borrow) ot = otd.elem_type;
                    if (cf_.type_table.get(ot).kind == TypeKind::SeqView) {
                        ot = cf_.type_table.make_slice(cf_.type_table.get(ot).elem_type);
                    }
                    if (auto ty_cpp = lower_type_id(ot, LowerContext::Value)) {
                        s = std::format("{}{}", *ty_cpp, s);
                    }
                };
                materialize_braced(lhs, ex.right);
                materialize_braced(rhs, ex.left);
                return std::format("cfire::cmp_{}({}, {})", fn, lhs, rhs);
            }
            if (is_int_const_ir_expr(ex.left) && is_int_const_ir_expr(ex.right) &&
                std::holds_alternative<cfire::ir::IrLiteral>(ex.left->node)) {
                return std::format("(static_cast<std::int64_t>({}) {} {})", emit_expr(ex.left), ex.op, emit_expr(ex.right));
            }
            return std::format("({} {} {})", emit_expr(ex.left), ex.op, emit_expr(ex.right));
        } else if constexpr (std::is_same_v<T, cfire::ir::IrTry>) {
            std::string inner = emit_expr(ex.inner);
            const std::string esc_file = escape_line_path(display_source_path());
            const std::string esc_fn = escape_line_path(cur_fn_display_name_);
            auto ret_opt = lower_type_id(ex.unwrapped_type.is_valid() && !ex.unwrapped_type.is_unknown() ? ex.unwrapped_type : e->type, LowerContext::Return);
            auto inner_opt = lower_type_id(ex.inner ? ex.inner->type : TypeId::Unknown(), LowerContext::Value);
            if (ret_opt && inner_opt) {
                if (*ret_opt == "void") {
                    return std::format("([&]() -> void {{\n"
                                       "    {1} _res = ({0});\n"
                                       "    if (!_res.has_value()) {{\n"
                                       "        cfire::detail::push_error_frame(_res.error(), \"{2}\", {3}, \"{4}\");\n"
                                       "        cfire::detail::report_error(_res.error());\n"
                                       "        std::abort();\n"
                                       "    }}\n"
                                       "}})()", inner, *inner_opt, esc_file, expr_line, esc_fn);
                }
                return std::format("([&]() -> {2} {{\n"
                                   "    {1} _res = ({0});\n"
                                   "    if (!_res.has_value()) {{\n"
                                   "        cfire::detail::push_error_frame(_res.error(), \"{3}\", {4}, \"{5}\");\n"
                                   "        cfire::detail::report_error(_res.error());\n"
                                   "        std::abort();\n"
                                   "    }}\n"
                                   "    return cfire::unwrap_val(std::move(_res));\n"
                                   "}})()", inner, *inner_opt, *ret_opt, esc_file, expr_line, esc_fn);
            }
            return std::format("([&]() -> decltype(auto) {{\n"
                               "    auto&& _res = ({0});\n"
                               "    if (!_res.has_value()) {{\n"
                               "        cfire::detail::push_error_frame(_res.error(), \"{1}\", {2}, \"{3}\");\n"
                               "        cfire::detail::report_error(_res.error());\n"
                               "        std::abort();\n"
                               "    }}\n"
                               "    return cfire::unwrap_val(std::forward<decltype(_res)>(_res));\n"
                               "}})()", inner, esc_file, expr_line, esc_fn);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrOr>) {
            if (ex.fallback_val) {
                if (const auto* arr_lit = std::get_if<cfire::ir::IrArrayLit>(&ex.fallback_val->node);
                    arr_lit && arr_lit->elements.empty()) {
                    return std::format("cfire::unwrap_or_default({})", emit_expr(ex.inner));
                }
                if (ex.fallback_val->type.is_void() || ex.fallback_val->type.is_never()) {
                    std::string inner_s = emit_expr(ex.inner);
                    std::string fb_s = emit_expr(ex.fallback_val);
                    return std::format(
                        "([&]() {{\n"
                        "    auto&& _or_v = ({0});\n"
                        "    if (_or_v.has_value()) return cfire::unwrap_val(std::forward<decltype(_or_v)>(_or_v));\n"
                        "    ({1});\n"
                        "    std::abort();\n"
                        "}})()", inner_s, fb_s);
                }
                return std::format("cfire::unwrap_or({}, {})", emit_expr(ex.inner), emit_expr(ex.fallback_val));
            }
            return emit_expr(ex.inner);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrMatchExpr>) {
            return emit_match_expr(ex);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrClosureExpr>) {
            return emit_closure(ex, expr_line);
        } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignExpr>) {
            if (ex.is_member) {
                std::string obj = ex.object ? emit_expr(ex.object) : std::string{};
                if (obj.empty() || obj == "cpp" || is_cpp_qualifier(obj) || is_vendor_alias(obj)) return ex.field;
                if (ex.is_namespace) return obj + "::" + ex.field;
                if (obj.ends_with("::Waveform") || obj.ends_with("::SfxPreset") || obj.ends_with("::SessionMode") ||
                    obj.ends_with("::Align") || obj.ends_with("::Icon") || obj.ends_with("::FontRole") ||
                    obj.ends_with("::FrameMode") || obj.ends_with("::TouchKind") ||
                    obj == "Waveform" || obj == "SfxPreset" || obj == "SessionMode" || obj == "Align" || obj == "Icon" || obj == "FontRole" || obj == "FrameMode" || obj == "TouchKind") {
                    return obj + "::" + ex.field;
                }
                return obj + "." + sanitize_cpp_ident(ex.field);
            }
            std::string name = ex.raw_cpp;
            if (name.starts_with("cpp.")) name.erase(0, 4);
            else if (name.starts_with("cpp::")) name.erase(0, 5);
            else if (name.starts_with("c.")) name.erase(0, 2);
            else if (name.starts_with("c::")) name.erase(0, 3);
            for (const auto& q : cf_.cpp_qualifiers) {
                if (name.starts_with(q + ".")) { name.erase(0, q.size() + 1); break; }
                if (name.starts_with(q + "::")) { name.erase(0, q.size() + 2); break; }
            }
            for (const auto& q : cf_.c_qualifiers) {
                if (name.starts_with(q + ".")) { name.erase(0, q.size() + 1); break; }
                if (name.starts_with(q + "::")) { name.erase(0, q.size() + 2); break; }
            }
            if (auto col_pos = name.find("::"); col_pos != std::string::npos) {
                if (is_vendor_alias(name.substr(0, col_pos))) name.erase(0, col_pos + 2);
            }
            if (ex.is_namespace && is_vendor_alias(name)) return "";
            if (name == "cpp" || is_cpp_qualifier(name)) return "";
            return name;
        }
        return "";
    }, e->node);
}

[[nodiscard]] CFIRE_CG_INLINE auto Emitter::infer_closure_expr_cpp_type(
    const cfire::ir::IrExprPtr& e,
    const std::unordered_map<std::string, std::string>& local_types
) const -> std::string {
    if (!e) return "";
    if (e->type.is_valid() && !e->type.is_unknown() &&
        !std::holds_alternative<cfire::ir::IrLiteral>(e->node) &&
        !std::holds_alternative<cfire::ir::IrTry>(e->node) &&
        !std::holds_alternative<cfire::ir::IrOr>(e->node)) {
        if (auto lt = lower_type_id(e->type, LowerContext::Return); lt && !lt->empty()) {
            return *lt;
        }
    }
    if (const auto* sl = std::get_if<cfire::ir::IrStructLit>(&e->node)) return sl->type_name;
    if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&e->node)) {
        if (lit->kind == TokenKind::String || lit->kind == TokenKind::RawString) return "std::string";
        if (lit->kind == TokenKind::Float) return "double";
        if (lit->kind == TokenKind::KwTrue || lit->kind == TokenKind::KwFalse) return "bool";
        if (lit->kind == TokenKind::Char) return "cfire::Char";
        if (lit->kind == TokenKind::Byte) return "std::uint8_t";
        return "std::int64_t";
    }
    if (const auto* id = std::get_if<cfire::ir::IrLocalRef>(&e->node)) {
        if (auto it = local_types.find(id->name); it != local_types.end()) return it->second;
    }
    if (const auto* tr = std::get_if<cfire::ir::IrTry>(&e->node)) {
        return infer_closure_expr_cpp_type(tr->inner, local_types);
    }
    if (const auto* or_ex = std::get_if<cfire::ir::IrOr>(&e->node)) {
        std::string t = infer_closure_expr_cpp_type(or_ex->inner, local_types);
        return !t.empty() ? t : infer_closure_expr_cpp_type(or_ex->fallback_val, local_types);
    }
    if (const auto* bin = std::get_if<cfire::ir::IrBinary>(&e->node)) {
        if (bin->op == "==" || bin->op == "!=" || bin->op == "<" || bin->op == "<=" ||
            bin->op == ">" || bin->op == ">=" || bin->op == "&&" || bin->op == "||") {
            return "bool";
        }
        return infer_closure_expr_cpp_type(bin->left, local_types);
    }
    if (const auto* un = std::get_if<cfire::ir::IrUnary>(&e->node)) {
        if (un->op == "!") return "bool";
        return infer_closure_expr_cpp_type(un->operand, local_types);
    }
    return "";
}

CFIRE_CG_INLINE auto Emitter::analyze_closure_returns(
    const std::vector<cfire::ir::IrStmtPtr>& stmts,
    std::unordered_map<std::string, std::string>& local_types,
    bool& has_fallible,
    bool& has_val_ret,
    std::string& val_ret_cpp
) const -> void {
    auto scan_expr = [&](auto& self, const cfire::ir::IrExprPtr& e) -> void {
        if (!e) return;
        std::visit([&](const auto& ex) {
            using T = std::decay_t<decltype(ex)>;
            if constexpr (std::is_same_v<T, cfire::ir::IrTry>) {
                has_fallible = true;
                self(self, ex.inner);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrOr>) {
                self(self, ex.inner);
                self(self, ex.fallback_val);
                if (!ex.handler_body.empty()) {
                    analyze_closure_returns(ex.handler_body, local_types, has_fallible, has_val_ret, val_ret_cpp);
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrOwnCopy> || std::is_same_v<T, cfire::ir::IrDeref> ||
                                 std::is_same_v<T, cfire::ir::IrSeqCollect> || std::is_same_v<T, cfire::ir::IrMove>) {
                self(self, ex.inner);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrUnary>) {
                self(self, ex.operand);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrBinary>) {
                self(self, ex.left);
                self(self, ex.right);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrFieldAccess>) {
                self(self, ex.object);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrIndex>) {
                self(self, ex.object);
                self(self, ex.index);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrSliceRange>) {
                self(self, ex.object);
                self(self, ex.start);
                self(self, ex.end);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrStructLit>) {
                for (const auto& f : ex.fields) self(self, f.value);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrArrayLit> || std::is_same_v<T, cfire::ir::IrTupleLit>) {
                for (const auto& el : ex.elements) self(self, el);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrBuiltinCall>) {
                self(self, ex.receiver);
                for (const auto& a : ex.args) self(self, a);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMake>) {
                for (const auto& a : ex.args) self(self, a.value);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrFnCall>) {
                for (const auto& a : ex.args) self(self, a.value);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMethodCall>) {
                self(self, ex.receiver);
                for (const auto& a : ex.args) self(self, a.value);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrEnumVariantCtor>) {
                for (const auto& a : ex.args) self(self, a);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrClosureCall>) {
                self(self, ex.callee);
                for (const auto& a : ex.args) self(self, a.value);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignCall>) {
                for (const auto& a : ex.args) self(self, a.value);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMatchExpr>) {
                self(self, ex.target);
            }
        }, e->node);
    };

    for (const auto& s : stmts) {
        if (!s) continue;
        std::visit([&](const auto& st) {
            using T = std::decay_t<decltype(st)>;
            if constexpr (std::is_same_v<T, cfire::ir::IrVarDecl>) {
                scan_expr(scan_expr, st.init);
                std::string t = lower_ir_var_decl_cpp_type(st);
                if (!t.empty() && t != "auto") local_types[st.name] = t;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrDestructureDecl>) {
                scan_expr(scan_expr, st.init);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrAssign>) {
                scan_expr(scan_expr, st.target);
                scan_expr(scan_expr, st.value);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrDestructureAssign>) {
                for (const auto& t : st.targets) scan_expr(scan_expr, t.expr);
                scan_expr(scan_expr, st.value);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrExprStmt>) {
                scan_expr(scan_expr, st.expr);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrReturn>) {
                scan_expr(scan_expr, st.value);
                if (st.value) {
                    bool is_err = false;
                    if (const auto* bc = std::get_if<cfire::ir::IrBuiltinCall>(&st.value->node);
                        bc && bc->op == cfire::ir::IrBuiltinOp::MakeError) {
                        is_err = true;
                        has_fallible = true;
                    } else if (st.value->type == TypeId::Error()) {
                        is_err = true;
                        has_fallible = true;
                    }
                    if (!is_err) {
                        has_val_ret = true;
                        if (val_ret_cpp.empty()) val_ret_cpp = infer_closure_expr_cpp_type(st.value, local_types);
                    }
                }
            } else if constexpr (std::is_same_v<T, cfire::ir::IrIf>) {
                scan_expr(scan_expr, st.unwrap_init);
                scan_expr(scan_expr, st.cond);
                analyze_closure_returns(st.then_body, local_types, has_fallible, has_val_ret, val_ret_cpp);
                analyze_closure_returns(st.else_body, local_types, has_fallible, has_val_ret, val_ret_cpp);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrFor>) {
                scan_expr(scan_expr, st.iter_expr);
                scan_expr(scan_expr, st.range_end);
                analyze_closure_returns(st.body, local_types, has_fallible, has_val_ret, val_ret_cpp);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMatch>) {
                scan_expr(scan_expr, st.target);
                for (const auto& arm : st.arms) {
                    analyze_closure_returns(arm.body, local_types, has_fallible, has_val_ret, val_ret_cpp);
                }
            }
        }, s->node);
    }
}

[[nodiscard]] CFIRE_CG_INLINE auto Emitter::emit_closure(const cfire::ir::IrClosureExpr& cl, int expr_line) -> std::string {
    (void)expr_line;
    std::ostringstream sb;
    sb << (cl.is_escaping ? "[=" + view_param_captures(cl.body) + "](" : std::string("[&]("));
    for (std::size_t i = 0; i < cl.params.size(); ++i) {
        if (i > 0) sb << ", ";
        std::string pname = (i < cl.cpp_params.size() && !cl.cpp_params[i].empty())
            ? cl.cpp_params[i]
            : sanitize_cpp_ident(cl.params[i]);
        std::string p_intent = (i < cl.param_intents.size()) ? cl.param_intents[i] : "in";
        LowerContext p_ctx = (p_intent == "mut" || p_intent == "out") ? LowerContext::ParamMut
                           : (p_intent == "move" ? LowerContext::ParamMove : LowerContext::ParamIn);
        if (i < cl.ast_param_types.size() && cl.ast_param_types[i].has_value()) {
            sb << lower_param_type(p_intent, *cl.ast_param_types[i]) << " " << pname;
        } else if (i < cl.param_types.size() && cl.param_types[i].is_valid() && !cl.param_types[i].is_unknown()) {
            if (auto pt = lower_type_id(cl.param_types[i], p_ctx)) sb << *pt << " " << pname;
            else sb << "auto&& " << pname;
        } else {
            sb << "auto&& " << pname;
        }
    }
    std::string mut_spec = cl.is_escaping ? " mutable" : "";
    bool is_fallible_void = false;
    bool is_fallible_cl = false;
    const bool void_expr_body = cl.is_expr_body && !cl.ast_return_type && cl.body.size() == 1 && cl.return_type.is_void();
    if (cl.ast_return_type) {
        sb << ")" << mut_spec << " -> " << lower_return_type(*cl.ast_return_type) << " {\n";
        is_fallible_cl = cl.ast_return_type->is_fallible;
        if (cl.ast_return_type->name == "void" && cl.ast_return_type->is_fallible) {
            is_fallible_void = true;
        }
    } else {
        std::unordered_map<std::string, std::string> cl_local_types;
        bool has_fallible = false;
        bool has_val_ret = false;
        std::string val_ret_cpp;
        analyze_closure_returns(cl.body, cl_local_types, has_fallible, has_val_ret, val_ret_cpp);
        if (void_expr_body) has_val_ret = false;
        is_fallible_cl = has_fallible;
        if (has_fallible && !has_val_ret) {
            sb << ")" << mut_spec << " -> std::expected<void, cfire::Error> {\n";
            is_fallible_void = true;
        } else if (has_fallible) {
            TypeId unwrapped = cf_.type_table.unwrap_fallible(cl.return_type);
            std::string ok_cpp = lower_type_id(unwrapped, LowerContext::Return).value_or(val_ret_cpp);
            if (!ok_cpp.empty() && ok_cpp != "void") {
                sb << ")" << mut_spec << " -> std::expected<" << ok_cpp << ", cfire::Error> {\n";
            } else {
                sb << ")" << mut_spec << " {\n";
            }
        } else if (has_val_ret) {
            if (auto ret_cpp = lower_type_id(cl.return_type, LowerContext::Return);
                ret_cpp && *ret_cpp != "void") {
                sb << ")" << mut_spec << " -> " << *ret_cpp << " {\n";
            } else {
                sb << ")" << mut_spec << " {\n";
            }
        } else {
            sb << ")" << mut_spec << " -> void {\n";
        }
    }
    ++indent_;
    Emitter sub = make_sub_emitter(false);
    sub.cur_fn_is_fallible_ = is_fallible_cl;
    sub.in_fallible_void_ = is_fallible_void;
    if (void_expr_body) {
        if (const auto* rs = std::get_if<cfire::ir::IrReturn>(&cl.body[0]->node); rs && rs->value) {
            cfire::ir::IrStmt tmp{cfire::ir::IrExprStmt{nullptr}, cl.body[0]->span, cl.body[0]->ast_stmt};
            cfire::ir::IrStmtPtr tmp_ptr = std::make_unique<cfire::ir::IrStmt>();
            tmp_ptr->span = cl.body[0]->span;
            // Re-borrow rs->value via reference wrapper: emit directly as expr statement using IrReturn's value
            if (sub.last_source_line_ != tmp_ptr->span.line && tmp_ptr->span.line > 0) sub.emit_line_directive(tmp_ptr->span.line);
            sub.hoist_subexpr_tries(rs->value, false, tmp_ptr->span.line, false);
            sub.writeln(std::format("(void)({});", sub.emit_expr(rs->value)));
        }
    } else {
        for (const auto& st : cl.body) sub.emit_stmt(st, false);
    }
    sb << sub.buf_.str();
    if (is_fallible_void) {
        bool has_ret = !void_expr_body && !cl.body.empty() && std::holds_alternative<cfire::ir::IrReturn>(cl.body.back()->node);
        if (!has_ret) {
            for (int i = 0; i < indent_; ++i) sb << "    ";
            sb << "return {};\n";
        }
    }
    --indent_;
    for (int i = 0; i < indent_; ++i) sb << "    ";
    sb << "}";
    last_source_line_ = -1;
    return sb.str();
}

} // namespace cfire::frontend
