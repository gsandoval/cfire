// src/ir/lower_impl.hpp — Implementation of AST + CheckedFile -> Structured Typed HIR Lowerer

#include "../module_registry.hpp"
#include "../sema/builtin_methods.hpp"
#include "../sema/stdlib_index.hpp"
#include <algorithm>
#include <format>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace cfire::ir {

namespace detail {

[[nodiscard]] inline auto make_span(std::string_view src, int line, int col = 1) -> IrSpan {
    return IrSpan{std::string(src), line > 0 ? line : 1, col > 0 ? col : 1};
}

class HirLowerer {
public:
    HirLowerer(const frontend::CheckedFile& cf, bool test_mode)
        : cf_(cf), test_mode_(test_mode), cur_source_(cf.ast.path) {
        default_pkg_ = cf_.ast.package_name.empty() ? std::string("main") : cf_.ast.package_name;
        for (const auto& imp : cf_.ast.imports) {
            if (!imp.is_cpp && (imp.path.starts_with("core:") || imp.path.starts_with("ext:"))) {
                auto [ns_alias, is_vendor] = cfire::modules::canonical_ns_for_import(imp.path);
                if (is_vendor) {
                    if (!imp.alias.empty()) ext_ns_in_scope_.insert(imp.alias);
                    if (!ns_alias.empty()) ext_ns_in_scope_.insert(ns_alias);
                } else {
                    std::string canon_ns = ns_alias;
                    if (canon_ns.empty()) {
                        auto colon = imp.path.rfind(':');
                        auto slash = imp.path.rfind('/');
                        std::size_t sep = (colon != std::string::npos && slash != std::string::npos)
                            ? std::max(colon, slash)
                            : (colon != std::string::npos ? colon : slash);
                        canon_ns = (sep == std::string::npos) ? imp.path : imp.path.substr(sep + 1);
                    }
                    if (!imp.alias.empty() && imp.alias != canon_ns) {
                        core_aliases_[imp.alias] = canon_ns;
                    } else {
                        std::string active = imp.alias.empty() ? canon_ns : imp.alias;
                        core_aliases_[active] = canon_ns;
                        core_ns_in_scope_.insert(canon_ns);
                    }
                }
            }
        }
        for (const auto& st : cf_.ast.structs) {
            for (const auto& f : st.fields) user_struct_field_names_.insert(f.name);
        }
    }

    [[nodiscard]] auto lower_program() -> IrProgram {
        IrProgram prog;
        prog.cf = &cf_;
        prog.test_mode = test_mode_;
        prog.has_cpp_interop = cf_.has_cpp_interop;

        const auto& ast = cf_.ast;
        for (const auto& st : ast.structs) {
            IrStructDecl d;
            d.ast = st;
            std::vector<frontend::TypeId> dummy_targs(st.type_params.size(), frontend::TypeId::Int64());
            std::unordered_set<uint32_t> vis;
            d.caps = frontend::compute_struct_capabilities(
                cf_, st, st.type_params.empty() ? nullptr : &dummy_targs, vis);
            std::unordered_map<std::string, frontend::TypeId> env;
            for (const auto& tp : st.type_params) {
                env[tp.name] = cf_.type_table.make_type_param(tp.name, tp.constraints);
            }
            cur_pkg_ = st.package_name;
            cur_source_ = st.source_path.empty() ? ast.path : st.source_path;
            for (const auto& fld : st.fields) {
                auto ftype = frontend::detail::resolve_decl_typeref_for_caps(
                    cf_, fld.type, st.package_name, env.empty() ? nullptr : &env);
                auto def_ir = fld.default_val ? lower_expr(fld.default_val) : nullptr;
                if (def_ir && def_ir->type.is_unknown() && ftype.is_valid()) {
                    def_ir->type = ftype;
                }
                d.field_types.push_back(ftype);
                d.field_defaults.push_back(std::move(def_ir));
            }
            prog.structs.push_back(std::move(d));
        }

        for (const auto& en : ast.enums) {
            IrEnumDecl d;
            d.ast = en;
            std::vector<frontend::TypeId> dummy_targs(en.type_params.size(), frontend::TypeId::Int64());
            std::unordered_set<uint32_t> vis;
            d.caps = frontend::compute_enum_capabilities(
                cf_, en, en.type_params.empty() ? nullptr : &dummy_targs, vis);
            prog.enums.push_back(std::move(d));
        }

        for (const auto& ifc : ast.interfaces) {
            prog.interfaces.push_back(IrInterfaceDecl{ifc});
        }

        for (const auto& gv : ast.global_vars) {
            cur_pkg_ = gv.package_name;
            cur_source_ = gv.source_path.empty() ? ast.path : gv.source_path;
            IrGlobalVarDecl d;
            d.ast = gv;
            if (!gv.package_name.empty() && cf_.colliding_gv_names.contains(gv.name)) {
                d.cpp_symbol = std::format("cfire_pkg_{}__{}", gv.package_name, frontend::sanitize_cpp_ident(gv.name));
            } else {
                d.cpp_symbol = frontend::sanitize_cpp_ident(gv.name);
            }
            d.type = frontend::TypeId{gv.resolved_type_id};
            if (d.type.is_unknown() && gv.type) {
                d.type = resolve_typeref_in_pkg(*gv.type, gv.package_name);
            }
            d.value = gv.value ? lower_expr(gv.value) : nullptr;
            if (d.type.is_unknown() && d.value) d.type = d.value->type;
            prog.globals.push_back(std::move(d));
        }

        for (const auto& fn : ast.functions) {
            prog.functions.push_back(lower_fn(fn));
        }

        for (const auto& td : ast.tests) {
            prog.tests.push_back(lower_test(td));
        }

        return prog;
    }

private:
    const frontend::CheckedFile& cf_;
    bool test_mode_ = false;
    std::string default_pkg_{"main"};
    std::string cur_pkg_{};
    std::string cur_fn_{};
    std::string cur_source_{};
    int discard_count_ = 0;
    std::unordered_set<std::string> core_ns_in_scope_{};
    std::unordered_map<std::string, std::string> core_aliases_{};
    std::unordered_set<std::string> ext_ns_in_scope_{};
    std::vector<std::unordered_set<std::string>> scope_stack_{};
    std::unordered_set<std::string> active_scopes_{};
    std::unordered_set<std::string> view_slice_params_{};
    std::unordered_map<std::string, std::string> active_loop_idx_to_col_{};
    std::unordered_set<std::string> user_struct_field_names_{};
    std::unordered_set<std::string> err_vars_{};

    void push_scope() { scope_stack_.emplace_back(); }
    void pop_scope() {
        if (!scope_stack_.empty()) scope_stack_.pop_back();
    }
    [[nodiscard]] auto bind_name(const std::string& raw) -> std::string {
        if (raw == "_") {
            return std::format("_cf_discard_{}", ++discard_count_);
        }
        if (!scope_stack_.empty()) scope_stack_.back().insert(raw);
        return frontend::sanitize_cpp_ident(raw);
    }
    [[nodiscard]] auto is_local(std::string_view name) const -> bool {
        for (auto it = scope_stack_.rbegin(); it != scope_stack_.rend(); ++it) {
            if (it->contains(std::string(name))) return true;
        }
        return false;
    }

    [[nodiscard]] auto is_cpp_qual(std::string_view q) const -> bool {
        return q == "cpp" || cf_.cpp_qualifiers.contains(std::string(q));
    }
    [[nodiscard]] auto is_vendor_alias(std::string_view q) const -> bool {
        return cf_.vendor_aliases.contains(std::string(q)) || ext_ns_in_scope_.contains(std::string(q));
    }
    void ensure_enum_variant_type(frontend::TypeId& out_t, const std::string& enum_name) const {
        if (!out_t.is_unknown() && out_t.is_valid()) return;
        std::string head = enum_name;
        if (auto dot = head.find('.'); dot != std::string::npos) head = head.substr(0, dot);
        if (is_vendor_alias(head)) {
            out_t = frontend::TypeId::Foreign();
            return;
        }
        frontend::TypeRef tr;
        tr.name = enum_name;
        frontend::TypeId tid = resolve_typeref_in_pkg(tr, cur_pkg_);
        if (tid.is_valid() && !tid.is_unknown()) {
            out_t = tid;
        } else if (const auto* ed = frontend::json_support::find_enum_decl(cf_, enum_name, cur_pkg_)) {
            frontend::TypeRef etr;
            etr.name = ed->name;
            out_t = resolve_typeref_in_pkg(etr, ed->package_name);
        }
    }
    [[nodiscard]] auto resolve_core_ns(std::string_view q) const -> std::string {
        if (auto it = core_aliases_.find(std::string(q)); it != core_aliases_.end()) return it->second;
        if (auto it = cf_.core_aliases.find(std::string(q)); it != cf_.core_aliases.end()) return it->second;
        return std::string(q);
    }
    [[nodiscard]] auto is_core_ns_ident(std::string_view q) const -> bool {
        if (core_aliases_.contains(std::string(q)) || cf_.core_aliases.contains(std::string(q)) ||
            core_ns_in_scope_.contains(std::string(q))) {
            return true;
        }
        if (cf_.local_package_names.contains(std::string(q))) return false;
        return frontend::StdlibCatalogIndex::instance().has_namespace(q);
    }
    [[nodiscard]] auto is_user_field_name(std::string_view name) const -> bool {
        if (!user_struct_field_names_.empty()) return user_struct_field_names_.contains(std::string(name));
        for (const auto& st : cf_.ast.structs) {
            for (const auto& f : st.fields) {
                if (f.name == name) return true;
            }
        }
        return false;
    }
    [[nodiscard]] auto call_param_expects_slice(const frontend::CallExpr& call, std::size_t arg_idx, std::string_view label) const -> bool {
        auto type_ref_is_slice = [](const frontend::TypeRef& tr) -> bool {
            return tr.is_slice || (tr.is_optional && tr.elem_type && tr.elem_type->is_slice);
        };
        auto check_params = [&](const std::vector<frontend::ParamDecl>& params) -> bool {
            const frontend::ParamDecl* p = nullptr;
            if (!label.empty()) {
                for (const auto& pd : params) {
                    if (pd.name == label) { p = &pd; break; }
                }
            } else if (arg_idx < params.size()) {
                p = &params[arg_idx];
            }
            return p && type_ref_is_slice(p->type);
        };
        if (const auto* id = call.callee ? std::get_if<frontend::IdentExpr>(&call.callee->node) : nullptr) {
            if (!cur_pkg_.empty()) {
                if (auto it = cf_.fn_sigs.find(cur_pkg_ + "." + id->name); it != cf_.fn_sigs.end()) {
                    return check_params(it->second.params);
                }
            }
            if (auto it = cf_.fn_sigs.find(id->name); it != cf_.fn_sigs.end()) {
                return check_params(it->second.params);
            }
        } else if (const auto* mem = call.callee ? std::get_if<frontend::MemberExpr>(&call.callee->node) : nullptr) {
            if (const auto* oid = mem->object ? std::get_if<frontend::IdentExpr>(&mem->object->node) : nullptr;
                oid && !is_local(oid->name)) {
                if (auto it = cf_.fn_sigs.find(oid->name + "." + mem->field); it != cf_.fn_sigs.end()) {
                    return check_params(it->second.params);
                }
            }
            if (mem->object && mem->object->resolved_type_id != 0) {
                frontend::TypeId tid{mem->object->resolved_type_id};
                for (int g = 0; g < 4 && tid.is_valid(); ++g) {
                    const auto& d = cf_.type_table.get(tid);
                    if (d.kind == frontend::TypeKind::Borrow || d.kind == frontend::TypeKind::MutBorrow ||
                        d.kind == frontend::TypeKind::Own || d.kind == frontend::TypeKind::Shared ||
                        d.kind == frontend::TypeKind::Optional) {
                        tid = d.elem_type;
                        continue;
                    }
                    std::string owner = (d.kind == frontend::TypeKind::GenericInst) ? d.base_name : d.name;
                    if (auto lb = owner.find('['); lb != std::string::npos) owner.erase(lb);
                    if (!owner.empty()) {
                        if (auto mit = cf_.methods.find(owner + "::" + mem->field); mit != cf_.methods.end()) {
                            return check_params(mit->second.params);
                        }
                    }
                    break;
                }
            }
            if (auto oit = cf_.method_owner.find(mem->field); oit != cf_.method_owner.end()) {
                if (auto mit = cf_.methods.find(oit->second + "::" + mem->field); mit != cf_.methods.end()) {
                    return check_params(mit->second.params);
                }
            }
        }
        return false;
    }
    [[nodiscard]] auto is_mutating_member_call(const frontend::MemberExpr& mem) const -> bool {
        static const std::unordered_set<std::string_view> kMutBuiltinMethods = {
            "push", "pop", "insert", "remove", "swap_remove", "clear", "reverse",
            "sort", "sort_by", "sort_by_key", "extend", "truncate", "replace_range",
            "push_back", "push_front", "pop_back", "pop_front", "enqueue", "dequeue",
            "add", "set", "write", "write_bytes", "write_text", "flush", "close",
        };
        if (kMutBuiltinMethods.contains(mem.field)) return true;
        if (mem.object && mem.object->resolved_type_id != 0) {
            frontend::TypeId tid{mem.object->resolved_type_id};
            for (int g = 0; g < 4 && tid.is_valid(); ++g) {
                const auto& d = cf_.type_table.get(tid);
                if (d.kind == frontend::TypeKind::Borrow || d.kind == frontend::TypeKind::MutBorrow ||
                    d.kind == frontend::TypeKind::Own || d.kind == frontend::TypeKind::Shared ||
                    d.kind == frontend::TypeKind::RawPtr || d.kind == frontend::TypeKind::MutPtr ||
                    d.kind == frontend::TypeKind::Optional) {
                    tid = d.elem_type;
                    continue;
                }
                std::string owner = (d.kind == frontend::TypeKind::GenericInst) ? d.base_name : d.name;
                if (auto lb = owner.find('['); lb != std::string::npos) owner.erase(lb);
                if (!owner.empty()) {
                    if (auto mit = cf_.methods.find(owner + "::" + mem.field); mit != cf_.methods.end()) {
                        return mit->second.receiver && mit->second.receiver->intent == "mut";
                    }
                    if (auto mit = cf_.methods.find(owner + "." + mem.field); mit != cf_.methods.end()) {
                        return mit->second.receiver && mit->second.receiver->intent == "mut";
                    }
                }
                break;
            }
        }
        if (auto mit = cf_.methods.find(mem.field); mit != cf_.methods.end()) {
            return mit->second.receiver && mit->second.receiver->intent == "mut";
        }
        return false;
    }
    [[nodiscard]] static auto infer_match_enum_name(
        const frontend::CheckedFile& cf,
        const frontend::ExprPtr& target,
        const std::vector<frontend::MatchArm>& arms
    ) -> std::string {
        if (target && target->resolved_type_id != 0) {
            frontend::TypeId tid{target->resolved_type_id};
            for (int g = 0; g < 4 && tid.is_valid(); ++g) {
                const auto& td = cf.type_table.get(tid);
                if (td.kind == frontend::TypeKind::Borrow || td.kind == frontend::TypeKind::MutBorrow) {
                    tid = td.elem_type;
                    continue;
                }
                if (td.kind == frontend::TypeKind::NominalEnum) return td.name;
                if (td.kind == frontend::TypeKind::NominalStruct &&
                    frontend::json_support::find_enum_decl(cf, td.name, td.package_name) != nullptr) {
                    return td.name;
                }
                if (td.kind == frontend::TypeKind::GenericInst &&
                    frontend::json_support::find_enum_decl(cf, td.base_name, td.package_name) != nullptr) {
                    return td.base_name;
                }
                break;
            }
        }
        for (const auto& arm : arms) {
            if (!arm.enum_prefix.empty()) return arm.enum_prefix;
            if (auto it = cf.variant_to_enum.find(arm.variant_name); it != cf.variant_to_enum.end()) {
                if (!cf.ambiguous_variants.contains(arm.variant_name)) return it->second;
            }
        }
        return "";
    }
    [[nodiscard]] auto emitted_fn_symbol(const frontend::FnDecl& fn) const -> std::string {
        if (fn.receiver) return fn.receiver->type.name + "__" + fn.name;
        if (!fn.package_name.empty() && cf_.colliding_fn_names.contains(fn.name)) {
            return std::format("cfire_pkg_{}__{}", fn.package_name, frontend::sanitize_cpp_ident(fn.name));
        }
        return frontend::sanitize_cpp_ident(fn.name);
    }
    [[nodiscard]] auto resolve_typeref_in_pkg(
        const frontend::TypeRef& tr,
        std::string_view owner_pkg,
        const std::unordered_map<std::string, frontend::TypeId>* env = nullptr
    ) const -> frontend::TypeId {
        return frontend::detail::resolve_decl_typeref_for_caps(cf_, tr, owner_pkg, env);
    }

    [[nodiscard]] static auto infer_match_kind(
        const frontend::CheckedFile& cf,
        const frontend::ExprPtr& target,
        const std::vector<frontend::MatchArm>& arms,
        bool is_if
    ) -> IrMatchKind {
        if (is_if) return IrMatchKind::Bool;
        if (target && target->resolved_type_id != 0) {
            const auto& td = cf.type_table.get(frontend::TypeId{target->resolved_type_id});
            if (td.kind == frontend::TypeKind::Optional) return IrMatchKind::Optional;
            if (td.kind == frontend::TypeKind::Fallible) return IrMatchKind::Fallible;
            if (td.kind == frontend::TypeKind::Slice || td.kind == frontend::TypeKind::Array) return IrMatchKind::Slice;
            if (td.kind == frontend::TypeKind::NominalEnum) return IrMatchKind::Enum;
            if (td.kind == frontend::TypeKind::NominalStruct &&
                frontend::json_support::find_enum_decl(cf, td.name, td.package_name) != nullptr) {
                return IrMatchKind::Enum;
            }
            if (td.kind == frontend::TypeKind::GenericInst &&
                frontend::json_support::find_enum_decl(cf, td.base_name, td.package_name) != nullptr) {
                return IrMatchKind::Enum;
            }
            if (frontend::TypeId{target->resolved_type_id} == frontend::TypeId::Bool()) return IrMatchKind::Bool;
        }
        for (const auto& arm : arms) {
            if (arm.is_some || arm.is_none) return IrMatchKind::Optional;
            if (arm.is_ok || arm.is_err) return IrMatchKind::Fallible;
            if (arm.is_slice_pattern) return IrMatchKind::Slice;
            if (arm.is_range) return IrMatchKind::Range;
            if (!arm.literal_val.empty()) return IrMatchKind::Literal;
            if (!arm.variant_name.empty() && arm.variant_name != "_") {
                if (arm.variant_name == "true" || arm.variant_name == "false") return IrMatchKind::Bool;
                if (cf.variant_to_enum.contains(arm.variant_name) || !arm.enum_prefix.empty()) {
                    return IrMatchKind::Enum;
                }
            }
        }
        return IrMatchKind::CatchAll;
    }

    [[nodiscard]] auto lower_fn(const frontend::FnDecl& fn) -> IrFnDecl {
        IrFnDecl d;
        d.ast = fn;
        d.cpp_symbol = emitted_fn_symbol(fn);
        d.is_main = (fn.name == "main" && !fn.receiver);
        d.is_fallible = fn.return_type.is_fallible;
        d.is_fallible_void = (fn.return_type.name == "void" && fn.return_type.is_fallible);
        d.is_ptr_return = (fn.return_type.is_ptr || fn.return_type.is_mut_ptr);

        cur_pkg_ = fn.package_name;
        cur_fn_ = d.cpp_symbol;
        cur_source_ = fn.source_path.empty() ? cf_.ast.path : fn.source_path;
        discard_count_ = 0;
        scope_stack_.clear();
        active_scopes_.clear();
        view_slice_params_.clear();
        active_loop_idx_to_col_.clear();
        push_scope();

        std::unordered_map<std::string, frontend::TypeId> tp_env;
        for (const auto& tp : fn.type_params) {
            tp_env[tp.name] = cf_.type_table.make_type_param(tp.name, tp.constraints);
        }

        if (fn.receiver) {
            if (!fn.receiver->type.type_args.empty()) {
                for (const auto& ta : fn.receiver->type.type_args) {
                    if (!ta.name.empty() && !tp_env.contains(ta.name) &&
                        !cf_.declared_type_names.contains(ta.name)) {
                        tp_env[ta.name] = cf_.type_table.make_type_param(ta.name);
                    }
                }
            }
            d.receiver_type = resolve_typeref_in_pkg(fn.receiver->type, fn.package_name, tp_env.empty() ? nullptr : &tp_env);
            d.cpp_receiver_name = (fn.receiver->name == "_")
                ? std::string("_cf_discard_recv")
                : frontend::sanitize_cpp_ident(fn.receiver->name);
            if (fn.receiver->name != "_") scope_stack_.back().insert(fn.receiver->name);
        }
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            const auto& p = fn.params[i];
            d.param_types.push_back(resolve_typeref_in_pkg(p.type, fn.package_name, tp_env.empty() ? nullptr : &tp_env));
            std::string cname = (p.name == "_")
                ? std::format("_cf_discard_p{}", i)
                : frontend::sanitize_cpp_ident(p.name);
            d.cpp_param_names.push_back(cname);
            if (p.name != "_") {
                scope_stack_.back().insert(p.name);
                if (p.intent != "mut" && p.intent != "out" && p.intent != "move" &&
                    p.type.is_slice && p.type.elem_type && !p.type.is_optional && !p.type.is_fallible &&
                    p.type.smart_wrap.empty() && p.type.elem_type->name != "bool") {
                    view_slice_params_.insert(p.name);
                }
            }
        }
        if (fn.return_type.name.empty() && !fn.return_type.is_slice && !fn.return_type.is_array &&
            !fn.return_type.is_map && !fn.return_type.is_tuple && !fn.return_type.is_fn &&
            fn.return_type.smart_wrap.empty()) {
            d.return_type = frontend::TypeId::Void();
        } else {
            d.return_type = resolve_typeref_in_pkg(fn.return_type, fn.package_name, tp_env.empty() ? nullptr : &tp_env);
        }

        for (const auto& st : fn.body) {
            if (auto ls = lower_stmt(st)) d.body.push_back(std::move(ls));
        }
        pop_scope();
        return d;
    }

    [[nodiscard]] auto lower_test(const frontend::TestDecl& td) -> IrTestDecl {
        IrTestDecl d;
        d.ast = td;
        cur_pkg_ = td.package_name;
        cur_fn_ = "test:" + td.name;
        cur_source_ = td.source_path.empty() ? cf_.ast.path : td.source_path;
        discard_count_ = 0;
        scope_stack_.clear();
        active_scopes_.clear();
        view_slice_params_.clear();
        active_loop_idx_to_col_.clear();
        push_scope();
        for (std::size_t i = 0; i < td.params.size(); ++i) {
            const auto& p = td.params[i];
            d.param_types.push_back(resolve_typeref_in_pkg(p.type, td.package_name));
            std::string cname = (p.name == "_") ? std::format("_cf_discard_p{}", i) : frontend::sanitize_cpp_ident(p.name);
            d.cpp_param_names.push_back(cname);
            d.param_defaults.push_back(p.default_val ? lower_expr(p.default_val) : nullptr);
            if (p.name != "_") {
                scope_stack_.back().insert(p.name);
                if (p.intent != "mut" && p.intent != "out" && p.intent != "move" &&
                    p.type.is_slice && p.type.elem_type && !p.type.is_optional && !p.type.is_fallible &&
                    p.type.smart_wrap.empty() && p.type.elem_type->name != "bool") {
                    view_slice_params_.insert(p.name);
                }
            }
        }
        for (const auto& bv : td.bench_variations) {
            IrTestDecl::BenchVariation iv;
            iv.ast = bv;
            iv.elem_type = frontend::TypeId{bv.resolved_elem_type_id};
            if (iv.elem_type.is_unknown()) iv.elem_type = resolve_typeref_in_pkg(bv.inferred_type, td.package_name);
            for (const auto& ve : bv.values) iv.values.push_back(lower_expr(ve));
            if (bv.source_expr) iv.source_expr = lower_expr(bv.source_expr);
            if (bv.range_start) iv.range_start = lower_expr(bv.range_start);
            if (bv.range_end) iv.range_end = lower_expr(bv.range_end);
            if (!bv.name.empty() && bv.name != "_") scope_stack_.back().insert(bv.name);
            d.bench_variations.push_back(std::move(iv));
        }
        for (const auto& st : td.body) {
            if (auto ls = lower_stmt(st)) d.body.push_back(std::move(ls));
        }
        pop_scope();
        return d;
    }

    [[nodiscard]] auto lower_stmt_list(const std::vector<frontend::StmtPtr>& stmts) -> std::vector<IrStmtPtr> {
        std::vector<IrStmtPtr> out;
        out.reserve(stmts.size());
        for (const auto& s : stmts) {
            if (auto ls = lower_stmt(s)) out.push_back(std::move(ls));
        }
        return out;
    }

    [[nodiscard]] auto lower_stmt(const frontend::StmtPtr& s) -> IrStmtPtr {
        if (!s) return nullptr;
        auto out = std::make_unique<IrStmt>();
        out->span = detail::make_span(cur_source_, s->line, 1);
        out->ast_stmt = s;

        out->node = std::visit([&](const auto& st) -> IrStmtVariant {
            using T = std::decay_t<decltype(st)>;
            if constexpr (std::is_same_v<T, frontend::VarDeclStmt>) {
                IrVarDecl vd;
                vd.name = st.name;
                vd.cpp_name = bind_name(st.name);
                vd.is_mut = st.is_mut;
                vd.type = frontend::TypeId{st.resolved_type_id};
                vd.ast_type = st.type;
                vd.force_owned_text = cf_.owned_text_decls.contains(&st);
                vd.force_owned_slice = cf_.owned_slice_decls.contains(&st);
                vd.force_int64 = cf_.int64_decls.contains(&st);
                if (st.init) {
                    vd.init = lower_expr(st.init);
                    if ((vd.force_owned_text || vd.force_owned_slice) && vd.init &&
                        !std::holds_alternative<IrArrayLit>(vd.init->node)) {
                        auto copy_node = std::make_unique<IrExpr>();
                        copy_node->span = vd.init->span;
                        copy_node->type = vd.init->type;
                        copy_node->ast_expr = vd.init->ast_expr;
                        copy_node->node = IrOwnCopy{std::move(vd.init), vd.force_owned_text};
                        vd.init = std::move(copy_node);
                    }
                    if (vd.type.is_unknown() && vd.init) vd.type = vd.init->type;
                    if (!st.is_mut && !vd.force_owned_text && !st.type && vd.type.is_valid()) {
                        const auto& td = cf_.type_table.get(vd.type);
                        if (td.kind == frontend::TypeKind::Borrow && td.elem_type == frontend::TypeId::Str() &&
                            is_provably_persistent_view_init(vd.init, /*is_str_view=*/true)) {
                            vd.force_str_view = true;
                        }
                    }
                    if (!st.is_mut && !vd.force_owned_slice && !st.type && vd.type.is_valid() &&
                        cf_.type_table.get(vd.type).kind == frontend::TypeKind::Slice) {
                        bool is_sv = false;
                        if (const auto* id = std::get_if<frontend::IdentExpr>(&st.init->node)) {
                            if (view_slice_params_.contains(id->name) &&
                                is_provably_persistent_view_init(vd.init, /*is_str_view=*/false)) {
                                is_sv = true;
                            }
                        } else if (vd.init &&
                                   (std::holds_alternative<IrSliceRange>(vd.init->node) ||
                                    std::holds_alternative<IrMethodCall>(vd.init->node)) &&
                                   is_provably_persistent_view_init(vd.init, /*is_str_view=*/false)) {
                            is_sv = true;
                        }
                        vd.force_slice_view = is_sv;
                    }
                }
                if (vd.type.is_unknown() && st.type) {
                    vd.type = resolve_typeref_in_pkg(*st.type, cur_pkg_);
                }
                out->span.col = st.col;
                return vd;
            } else if constexpr (std::is_same_v<T, frontend::DestructureVarDeclStmt>) {
                IrDestructureDecl dd;
                dd.init = lower_expr(st.init);
                for (std::size_t i = 0; i < st.bindings.size(); ++i) {
                    IrDestructureDecl::Binding b;
                    b.name = st.bindings[i].first;
                    b.is_mut = st.bindings[i].second;
                    b.cpp_name = bind_name(b.name);
                    if (i < st.resolved_binding_types.size()) {
                        b.type = frontend::TypeId{st.resolved_binding_types[i]};
                    } else if (dd.init && dd.init->type.is_valid()) {
                        const auto& td = cf_.type_table.get(dd.init->type);
                        if (td.kind == frontend::TypeKind::Tuple && i < td.param_types.size()) {
                            b.type = td.param_types[i];
                        }
                    }
                    dd.bindings.push_back(std::move(b));
                }
                out->span.col = st.col;
                return dd;
            } else if constexpr (std::is_same_v<T, frontend::DestructureAssignStmt>) {
                IrDestructureAssign da;
                da.op = st.op;
                da.value = lower_expr(st.value);
                for (const auto& t : st.targets) {
                    IrDestructureAssign::Target dt;
                    if (const auto* id = t ? std::get_if<frontend::IdentExpr>(&t->node) : nullptr; id && id->name == "_") {
                        dt.is_discard = true;
                        auto d_e = std::make_unique<IrExpr>();
                        d_e->span = detail::make_span(cur_source_, t->line, t->col);
                        d_e->type = frontend::TypeId{t->resolved_type_id};
                        d_e->ast_expr = t;
                        d_e->node = IrDiscardRef{};
                        dt.expr = std::move(d_e);
                    } else {
                        dt.expr = lower_expr(t);
                    }
                    da.targets.push_back(std::move(dt));
                }
                return da;
            } else if constexpr (std::is_same_v<T, frontend::AssignStmt>) {
                return IrAssign{lower_expr(st.target, /*mut_place=*/true), st.op, lower_expr(st.value)};
            } else if constexpr (std::is_same_v<T, frontend::DeferStmt>) {
                push_scope();
                IrDefer df;
                df.call = st.call ? lower_expr(st.call) : nullptr;
                df.body = lower_stmt_list(st.body);
                pop_scope();
                return df;
            } else if constexpr (std::is_same_v<T, frontend::ReturnStmt>) {
                return IrReturn{st.value ? lower_expr(st.value) : nullptr};
            } else if constexpr (std::is_same_v<T, frontend::BreakStmt>) {
                return IrBreak{};
            } else if constexpr (std::is_same_v<T, frontend::ContinueStmt>) {
                return IrContinue{};
            } else if constexpr (std::is_same_v<T, frontend::IfStmt>) {
                IrIf ifs;
                if (!st.unwrap_var.empty()) {
                    ifs.unwrap_var = st.unwrap_var;
                    ifs.unwrap_mut = st.unwrap_mut;
                    ifs.unwrap_type = frontend::TypeId{st.resolved_unwrap_type_id};
                    ifs.unwrap_init = lower_expr(st.unwrap_init);
                    if (ifs.unwrap_type.is_unknown() && ifs.unwrap_init && ifs.unwrap_init->type.is_valid()) {
                        const auto& utd = cf_.type_table.get(ifs.unwrap_init->type);
                        if (utd.kind == frontend::TypeKind::Optional || utd.kind == frontend::TypeKind::Fallible) {
                            ifs.unwrap_type = utd.elem_type;
                        }
                    }
                    push_scope();
                    ifs.unwrap_cpp_var = bind_name(st.unwrap_var);
                    ifs.cond = st.cond ? lower_expr(st.cond) : nullptr;
                    ifs.then_body = lower_stmt_list(st.then_body);
                    pop_scope();
                } else {
                    ifs.cond = lower_expr(st.cond);
                    push_scope();
                    ifs.then_body = lower_stmt_list(st.then_body);
                    pop_scope();
                }
                if (!st.else_body.empty()) {
                    push_scope();
                    ifs.else_body = lower_stmt_list(st.else_body);
                    pop_scope();
                }
                return ifs;
            } else if constexpr (std::is_same_v<T, frontend::ForStmt>) {
                IrFor lf;
                lf.index_var = st.index_var;
                lf.item_var = st.item_var;
                lf.range_inclusive = st.range_inclusive;
                lf.unwrap_mut = st.unwrap_mut;
                lf.index_type = frontend::TypeId{st.resolved_index_type_id};
                lf.item_type = frontend::TypeId{st.resolved_item_type_id};
                lf.unwrap_type = frontend::TypeId{st.resolved_unwrap_type_id};
                lf.iter_expr = lower_expr(st.iter_expr);
                lf.range_end = st.range_end ? lower_expr(st.range_end) : nullptr;

                push_scope();
                if (st.is_unwrap) {
                    lf.kind = IrForKind::UnwrapOptOrChan;
                    lf.item_cpp_var = bind_name(st.item_var);
                } else if (st.item_var.empty()) {
                    lf.kind = IrForKind::WhileCond;
                } else if (st.range_end) {
                    lf.kind = IrForKind::Range;
                    lf.item_cpp_var = bind_name(st.item_var);
                    if (lf.index_type.is_unknown()) lf.index_type = frontend::TypeId::Int64();
                    lf.item_type = lf.index_type;
                } else {
                    lf.kind = classify_for_kind(lf.iter_expr ? lf.iter_expr->type : frontend::TypeId::Unknown());
                    if (!st.index_var.empty()) lf.index_cpp_var = bind_name(st.index_var);
                    lf.item_cpp_var = bind_name(st.item_var);
                }
                bool saved_loop_idx = false;
                if (!st.index_var.empty() && st.index_var != "_" && st.iter_expr) {
                    if (const auto* col_id = std::get_if<frontend::IdentExpr>(&st.iter_expr->node)) {
                        active_loop_idx_to_col_[st.index_var] = col_id->name;
                        saved_loop_idx = true;
                    }
                }
                lf.body = lower_stmt_list(st.body);
                if (saved_loop_idx) active_loop_idx_to_col_.erase(st.index_var);
                pop_scope();
                return lf;
            } else if constexpr (std::is_same_v<T, frontend::MatchStmt>) {
                IrMatch ms;
                ms.target = lower_expr(st.target);
                ms.target_type = ms.target ? ms.target->type : frontend::TypeId::Unknown();
                ms.is_move = st.is_move;
                ms.kind = infer_match_kind(cf_, st.target, st.arms, false);
                if (ms.kind == IrMatchKind::Enum) ms.enum_name = infer_match_enum_name(cf_, st.target, st.arms);
                for (const auto& arm : st.arms) {
                    ms.arms.push_back(lower_match_arm(arm));
                }
                out->span.col = st.col;
                return ms;
            } else if constexpr (std::is_same_v<T, frontend::CppBlockStmt>) {
                return IrForeignBlock{st.raw_code};
            } else if constexpr (std::is_same_v<T, frontend::AsyncScopeStmt>) {
                IrAsyncScope sc;
                sc.workers = lower_expr(st.workers);
                sc.scope_var = st.scope_var;
                sc.result_var = st.result_var;
                sc.result_mut = st.result_mut;
                sc.result_return = st.result_return;
                sc.result_elem_type = frontend::TypeId{st.resolved_result_elem_type_id};
                if (!st.result_var.empty()) sc.result_cpp_var = bind_name(st.result_var);
                push_scope();
                if (!st.scope_var.empty()) (void)bind_name(st.scope_var);
                active_scopes_.insert(st.scope_var);
                sc.body = lower_stmt_list(st.body);
                active_scopes_.erase(st.scope_var);
                pop_scope();
                return sc;
            } else if constexpr (std::is_same_v<T, frontend::ExprStmt>) {
                return IrExprStmt{lower_expr(st.expr)};
            }
            return IrBreak{};
        }, s->node);
        return out;
    }

    [[nodiscard]] auto classify_for_kind(frontend::TypeId iter_tid) const -> IrForKind {
        if (iter_tid.is_foreign()) return IrForKind::Foreign;
        if (!iter_tid.is_valid() || iter_tid.is_unknown()) return IrForKind::Slice;
        frontend::TypeId tid = iter_tid;
        for (int g = 0; g < 4 && tid.is_valid(); ++g) {
            const auto& d = cf_.type_table.get(tid);
            if (d.kind == frontend::TypeKind::Borrow || d.kind == frontend::TypeKind::MutBorrow) {
                tid = d.elem_type;
                continue;
            }
            if (tid == frontend::TypeId::Str()) return IrForKind::StrRunes;
            if (d.kind == frontend::TypeKind::Slice || d.kind == frontend::TypeKind::SeqView) return IrForKind::Slice;
            if (d.kind == frontend::TypeKind::Array) return IrForKind::Array;
            if (d.kind == frontend::TypeKind::Map) return IrForKind::MapKV;
            if (d.kind == frontend::TypeKind::GenericInst) {
                std::string leaf = d.base_name;
                if (auto dot = leaf.rfind('.'); dot != std::string::npos) leaf = leaf.substr(dot + 1);
                if (auto col = leaf.rfind("::"); col != std::string::npos) leaf = leaf.substr(col + 2);
                if (leaf == "Map" || leaf == "SortedMap") return IrForKind::MapKV;
                if (leaf == "Set" || leaf == "SortedSet") return IrForKind::Set;
                if (leaf == "Deque") return IrForKind::Deque;
                if (leaf == "Channel") return IrForKind::Channel;
            }
            break;
        }
        return IrForKind::Slice;
    }

    [[nodiscard]] auto lower_match_arm(const frontend::MatchArm& arm) -> IrMatchArm {
        IrMatchArm out;
        out.line = arm.line;
        out.is_catchall_binding = cf_.match_catchall_bindings.contains(&arm);
        push_scope();
        auto lower_pat = [&](const frontend::MatchPattern& p) -> IrMatchPattern {
            IrMatchPattern ip;
            ip.enum_prefix = p.enum_prefix;
            ip.variant_name = p.variant_name;
            ip.bindings = p.bindings;
            for (const auto& b : p.bindings) ip.cpp_bindings.push_back(bind_name(b));
            ip.literal_val = p.literal_val;
            ip.is_slice_pattern = p.is_slice_pattern;
            ip.slice_head = p.slice_head;
            for (const auto& b : p.slice_head) ip.cpp_slice_head.push_back(bind_name(b));
            ip.slice_rest = p.slice_rest;
            if (!p.slice_rest.empty()) ip.cpp_slice_rest = bind_name(p.slice_rest);
            ip.slice_has_rest = p.slice_has_rest;
            ip.slice_tail = p.slice_tail;
            for (const auto& b : p.slice_tail) ip.cpp_slice_tail.push_back(bind_name(b));
            ip.is_range = p.is_range;
            ip.range_inclusive = p.range_inclusive;
            ip.range_start = p.range_start;
            ip.range_end = p.range_end;
            ip.is_some = p.is_some;
            ip.is_none = p.is_none;
            ip.is_ok = p.is_ok;
            ip.is_err = p.is_err;
            ip.line = p.line;
            return ip;
        };
        if (!arm.patterns.empty()) {
            for (const auto& p : arm.patterns) out.patterns.push_back(lower_pat(p));
        } else {
            out.patterns.push_back(lower_pat(arm.to_pattern()));
        }
        if (arm.is_err && arm.bindings.empty() && !arm.variant_name.empty()) {
            (void)bind_name(arm.variant_name);
        }
        if (out.is_catchall_binding && !arm.variant_name.empty() && arm.variant_name != "_") {
            (void)bind_name(arm.variant_name);
        }
        out.guard = arm.guard ? lower_expr(arm.guard) : nullptr;
        out.body = lower_stmt_list(arm.body);
        pop_scope();
        return out;
    }

    [[nodiscard]] auto lower_closure_expr(const frontend::ClosureExpr& cl) -> IrClosureExpr {
        IrClosureExpr ic;
        ic.params = cl.params;
        ic.param_intents = cl.param_intents;
        ic.ast_param_types = cl.param_types;
        ic.ast_return_type = cl.return_type;
        ic.return_type = frontend::TypeId{cl.resolved_return_type_id};
        if (ic.return_type.is_unknown() && cl.return_type) {
            ic.return_type = resolve_typeref_in_pkg(*cl.return_type, cur_pkg_);
        }
        ic.is_async = cl.is_async;
        ic.is_escaping = cl.is_escaping;
        ic.is_expr_body = cl.is_expr_body;

        push_scope();
        for (std::size_t i = 0; i < cl.params.size(); ++i) {
            ic.cpp_params.push_back(bind_name(cl.params[i]));
            frontend::TypeId pt;
            if (i < cl.resolved_param_types.size() && cl.resolved_param_types[i] != 0) {
                pt = frontend::TypeId{cl.resolved_param_types[i]};
            } else if (i < cl.param_types.size() && cl.param_types[i].has_value()) {
                pt = resolve_typeref_in_pkg(*cl.param_types[i], cur_pkg_);
            }
            ic.param_types.push_back(pt);
        }
        for (const auto& sc : cl.slot_captures) {
            ic.slot_captures.emplace_back(sc.first, lower_expr(sc.second));
        }
        ic.body = lower_stmt_list(cl.body);
        pop_scope();
        return ic;
    }

    [[nodiscard]] auto lower_expr(const frontend::ExprPtr& e, bool mut_place = false) -> IrExprPtr {
        if (!e) return nullptr;
        auto out = std::make_unique<IrExpr>();
        out->span = detail::make_span(cur_source_, e->line, e->col);
        out->type = frontend::TypeId{e->resolved_type_id};
        out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::RValue;
        out->ast_expr = e;

        out->node = std::visit([&](const auto& ex) -> IrExprVariant {
            using T = std::decay_t<decltype(ex)>;
            if constexpr (std::is_same_v<T, frontend::IdentExpr>) {
                if (ex.name == "_") {
                    return IrDiscardRef{};
                }
                if (ex.resolution) {
                    const auto& res = *ex.resolution;
                    if (res.kind == frontend::SymbolKind::Local || res.kind == frontend::SymbolKind::Param) {
                        out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                        const bool mv = cf_.last_use_move.contains(cur_fn_ + ":" + ex.name) &&
                                        cf_.last_use_move.at(cur_fn_ + ":" + ex.name) == e->id;
                        if (mv) out->value_kind = IrValueKind::MoveValue;
                        return IrLocalRef{ex.name, res.canonical_name.empty() ? frontend::sanitize_cpp_ident(ex.name) : res.canonical_name, mv};
                    }
                    if (res.kind == frontend::SymbolKind::Global) {
                        out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                        return IrGlobalRef{ex.name, res.canonical_name.empty() ? frontend::sanitize_cpp_ident(ex.name) : res.canonical_name, res.package_name};
                    }
                    if (res.kind == frontend::SymbolKind::Function) {
                        return IrFnRef{ex.name, res.canonical_name.empty() ? frontend::sanitize_cpp_ident(ex.name) : res.canonical_name, res.package_name};
                    }
                    if (res.kind == frontend::SymbolKind::EnumVariant) {
                        bool has_p = false;
                        if (auto it = cf_.enums.find(res.owner_type); it != cf_.enums.end()) {
                            for (const auto& v : it->second.variants) {
                                if (v.name == ex.name) { has_p = !v.payload_types.empty(); break; }
                            }
                        }
                        return IrEnumVariantRef{res.owner_type, ex.name, has_p};
                    }
                    if (res.kind == frontend::SymbolKind::CoreNamespace) {
                        if (res.canonical_name == "cpp" || is_cpp_qual(res.canonical_name)) {
                            out->type = frontend::TypeId::Foreign();
                            return IrForeignExpr{ex.name, true, false, nullptr, "", true};
                        }
                        return IrGlobalRef{ex.name, res.canonical_name, res.package_name};
                    }
                }
                if (ex.name.starts_with("cpp.") || ex.name.starts_with("cpp::")) {
                    out->type = frontend::TypeId::Foreign();
                    return IrForeignExpr{ex.name, true, false, nullptr, "", false};
                }
                std::string head = ex.name.substr(0, std::min(ex.name.find('.'), ex.name.find("::")));
                if (is_cpp_qual(head) || is_vendor_alias(head)) {
                    out->type = frontend::TypeId::Foreign();
                    return IrForeignExpr{ex.name, true, false, nullptr, "", false};
                }
                if (auto pos = ex.name.find("::"); pos != std::string::npos) {
                    std::string en = ex.name.substr(0, pos);
                    std::string vn = ex.name.substr(pos + 2);
                    if (auto it = cf_.enums.find(en); it != cf_.enums.end()) {
                        for (const auto& v : it->second.variants) {
                            if (v.name == vn) return IrEnumVariantRef{en, vn, !v.payload_types.empty()};
                        }
                    }
                }
                if (!is_local(ex.name)) {
                    if (cf_.fn_sigs.contains(ex.name) || (!cur_pkg_.empty() && cf_.fn_sigs.contains(cur_pkg_ + "." + ex.name))) {
                        return IrFnRef{ex.name, frontend::sanitize_cpp_ident(ex.name), cur_pkg_};
                    }
                }
                out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                if (out->type.is_unknown() && err_vars_.contains(ex.name)) {
                    out->type = frontend::TypeId::Error();
                }
                const bool mv = cf_.last_use_move.contains(cur_fn_ + ":" + ex.name) &&
                                cf_.last_use_move.at(cur_fn_ + ":" + ex.name) == e->id;
                if (mv) out->value_kind = IrValueKind::MoveValue;
                return IrLocalRef{ex.name, frontend::sanitize_cpp_ident(ex.name), mv};
            } else if constexpr (std::is_same_v<T, frontend::LiteralExpr>) {
                if (ex.kind == frontend::TokenKind::String && !ex.interp_snippets.empty()) {
                    IrFormatString fs;
                    fs.raw_pattern = ex.value;
                    for (const auto& sn : ex.interp_snippets) {
                        auto sub = lower_expr(sn.expr);
                        frontend::TypeId st = sub ? sub->type : frontend::TypeId::Unknown();
                        fs.snippets.push_back(IrFormatString::Snippet{st, std::move(sub)});
                    }
                    if (out->type.is_unknown()) out->type = frontend::TypeId::Str();
                    return fs;
                }
                return IrLiteral{ex.kind, ex.value};
            } else if constexpr (std::is_same_v<T, frontend::UnaryExpr>) {
                if (ex.op == "move") {
                    auto inner = lower_expr(ex.operand);
                    if (out->type.is_unknown() && inner) out->type = inner->type;
                    out->value_kind = IrValueKind::MoveValue;
                    return IrMove{std::move(inner)};
                }
                auto opnd = lower_expr(ex.operand, ex.op == "&mut");
                if (ex.op == "*") {
                    out->value_kind = IrValueKind::LValue;
                    return IrDeref{std::move(opnd), 1};
                }
                return IrUnary{ex.op, std::move(opnd)};
            } else if constexpr (std::is_same_v<T, frontend::BinaryExpr>) {
                const bool cmp_op = (ex.op == "<" || ex.op == "<=" || ex.op == ">" || ex.op == ">=" || ex.op == "==" || ex.op == "!=");
                auto lhs = lower_expr(ex.left);
                auto rhs = lower_expr(ex.right);
                bool checked_cmp = cmp_op &&
                    (!ex.left || !std::holds_alternative<frontend::LiteralExpr>(ex.left->node)) &&
                    (!ex.right || !std::holds_alternative<frontend::LiteralExpr>(ex.right->node));
                bool str_cat = (ex.op == "+") && lhs && rhs &&
                    lhs->type == frontend::TypeId::Str() && rhs->type == frontend::TypeId::Str();
                if (out->type.is_unknown() && (cmp_op || ex.op == "&&" || ex.op == "||")) {
                    out->type = frontend::TypeId::Bool();
                }
                return IrBinary{ex.op, std::move(lhs), std::move(rhs), checked_cmp, str_cat};
            } else if constexpr (std::is_same_v<T, frontend::MemberExpr>) {
                if (cf_.guard_value_members.contains(&ex)) {
                    out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                    IrFieldAccess fa;
                    fa.object = lower_expr(ex.object, mut_place);
                    fa.field = ex.field;
                    fa.cpp_field = ex.field;
                    fa.is_guard_value = true;
                    return fa;
                }
                if (const auto* oid = ex.object ? std::get_if<frontend::IdentExpr>(&ex.object->node) : nullptr) {
                    if (!is_local(oid->name) && (is_cpp_qual(oid->name) || is_vendor_alias(oid->name))) {
                        out->type = frontend::TypeId::Foreign();
                        return IrForeignExpr{ex.field, false, true, lower_expr(ex.object), ex.field, ex.is_namespace};
                    }
                    if (cf_.enums.contains(oid->name)) {
                        ensure_enum_variant_type(out->type, oid->name);
                        return IrEnumVariantRef{oid->name, ex.field, false};
                    }
                    std::string ns_prefix = resolve_core_ns(oid->name);
                    if (auto dcol = ex.field.find("::"); !is_local(oid->name) && dcol != std::string::npos) {
                        std::string en = ex.field.substr(0, dcol);
                        std::string vn = ex.field.substr(dcol + 2);
                        std::string qname = ns_prefix + "." + en;
                        ensure_enum_variant_type(out->type, qname);
                        return IrEnumVariantRef{qname, vn, false};
                    }
                }
                if (const auto* inner_mem = ex.object ? std::get_if<frontend::MemberExpr>(&ex.object->node) : nullptr) {
                    if (const auto* pid = inner_mem->object ? std::get_if<frontend::IdentExpr>(&inner_mem->object->node) : nullptr;
                        pid && !is_local(pid->name)) {
                        if (is_cpp_qual(pid->name) || is_vendor_alias(pid->name)) {
                            out->type = frontend::TypeId::Foreign();
                            return IrForeignExpr{ex.field, false, true, lower_expr(ex.object), ex.field, ex.is_namespace};
                        }
                        std::string qenum = resolve_core_ns(pid->name) + "." + inner_mem->field;
                        if (is_core_ns_ident(pid->name) || cf_.enums.contains(inner_mem->field) || cf_.enums.contains(qenum)) {
                            ensure_enum_variant_type(out->type, qenum);
                            return IrEnumVariantRef{qenum, ex.field, false};
                        }
                    }
                }
                if (ex.resolution) {
                    const auto& res = *ex.resolution;
                    if (res.kind == frontend::SymbolKind::EnumVariant) {
                        bool has_p = false;
                        if (auto it = cf_.enums.find(res.owner_type); it != cf_.enums.end()) {
                            for (const auto& v : it->second.variants) {
                                if (v.name == ex.field) { has_p = !v.payload_types.empty(); break; }
                            }
                        }
                        ensure_enum_variant_type(out->type, res.owner_type);
                        return IrEnumVariantRef{res.owner_type, ex.field, has_p};
                    }
                    if (res.kind == frontend::SymbolKind::Global) {
                        out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                        return IrGlobalRef{ex.field, res.canonical_name, res.package_name};
                    }
                    if (res.kind == frontend::SymbolKind::Function) {
                        return IrFnRef{ex.field, res.canonical_name, res.package_name};
                    }
                    if (res.kind == frontend::SymbolKind::Field) {
                        out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                        IrFieldAccess fa;
                        fa.object = lower_expr(ex.object, mut_place);
                        fa.field = ex.field;
                        fa.cpp_field = res.canonical_name.empty() ? frontend::sanitize_cpp_ident(ex.field) : res.canonical_name;
                        fa.deref_depth = res.auto_deref_depth > 0 ? res.auto_deref_depth : (res.is_auto_deref ? 1 : 0);
                        fa.is_namespace = ex.is_namespace;
                        fa.is_user_field = true;
                        if (fa.object && fa.object->type == frontend::TypeId::Foreign()) {
                            out->type = frontend::TypeId::Foreign();
                            return IrForeignExpr{ex.field, false, true, std::move(fa.object), ex.field, ex.is_namespace};
                        }
                        return fa;
                    }
                }
                if (const auto* oid = ex.object ? std::get_if<frontend::IdentExpr>(&ex.object->node) : nullptr;
                    oid && !is_local(oid->name)) {
                    if (oid->name == "i8" || oid->name == "i16" || oid->name == "i32" || oid->name == "i64" ||
                        oid->name == "u8" || oid->name == "u16" || oid->name == "u32" || oid->name == "u64" ||
                        oid->name == "isize" || oid->name == "usize" || oid->name == "f32" || oid->name == "f64" ||
                        oid->name == "bool") {
                        IrFieldAccess fa;
                        fa.object = nullptr;
                        fa.field = ex.field;
                        fa.is_assoc_const = true;
                        fa.assoc_cpp_expr = oid->name + "." + ex.field;
                        return fa;
                    }
                    if (is_core_ns_ident(oid->name)) {
                        std::string ns = resolve_core_ns(oid->name);
                        std::string sym = (ns == "os" && (ex.field == "stdin" || ex.field == "stdout" || ex.field == "stderr"))
                            ? std::format("cfire::os::{}_file", ex.field)
                            : std::format("cfire::{}::{}", ns, ex.field);
                        return IrGlobalRef{ex.field, sym, ns};
                    }
                }
                out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                IrFieldAccess fa;
                fa.object = lower_expr(ex.object, mut_place);
                fa.field = ex.field;
                fa.cpp_field = frontend::sanitize_cpp_ident(ex.field);
                fa.is_namespace = ex.is_namespace;
                fa.is_user_field = is_user_field_name(ex.field);
                fa.is_str_or_slice_len = (!fa.is_user_field && ex.field == "length");
                if (fa.is_str_or_slice_len && fa.object && fa.object->type.is_valid()) {
                    const auto& otd = cf_.type_table.get(fa.object->type);
                    fa.is_str_len = (fa.object->type == frontend::TypeId::Str()) ||
                        ((otd.kind == frontend::TypeKind::Borrow || otd.kind == frontend::TypeKind::MutBorrow) && otd.elem_type == frontend::TypeId::Str());
                }
                if (fa.object && fa.object->type == frontend::TypeId::Foreign()) {
                    out->type = frontend::TypeId::Foreign();
                    return IrForeignExpr{ex.field, false, true, std::move(fa.object), ex.field, ex.is_namespace};
                }
                return fa;
            } else if constexpr (std::is_same_v<T, frontend::IndexExpr>) {
                out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                IrIndex ix;
                ix.object = lower_expr(ex.object, mut_place);
                ix.index = lower_expr(ex.index);
                if (ix.object && ix.object->type.is_valid()) {
                    frontend::TypeId tid = ix.object->type;
                    for (int g = 0; g < 4 && tid.is_valid(); ++g) {
                        const auto& td = cf_.type_table.get(tid);
                        if (td.kind == frontend::TypeKind::Borrow || td.kind == frontend::TypeKind::MutBorrow) {
                            tid = td.elem_type;
                            continue;
                        }
                        if (tid == frontend::TypeId::Str()) ix.kind = IrIndex::TargetKind::Str;
                        else if (td.kind == frontend::TypeKind::Map) {
                            ix.kind = IrIndex::TargetKind::Map;
                            ix.map_key_type = td.key_type;
                        } else if (td.kind == frontend::TypeKind::GenericInst && !td.type_args.empty()) {
                            std::string leaf = td.base_name;
                            if (auto d = leaf.rfind('.'); d != std::string::npos) leaf = leaf.substr(d + 1);
                            if (leaf == "Map" || leaf == "SortedMap") {
                                ix.kind = (leaf == "SortedMap") ? IrIndex::TargetKind::SortedMap : IrIndex::TargetKind::Map;
                                ix.map_key_type = td.type_args[0];
                            }
                        } else if (td.kind == frontend::TypeKind::Array) {
                            ix.kind = IrIndex::TargetKind::Array;
                            ix.fixed_len = td.array_len;
                        } else if (tid.is_foreign()) {
                            ix.kind = IrIndex::TargetKind::Foreign;
                            if (out->type.is_unknown()) out->type = frontend::TypeId::Foreign();
                        }
                        break;
                    }
                }
                if (ex.object && ex.index) {
                    if (const auto* oid = std::get_if<frontend::IdentExpr>(&ex.object->node)) {
                        if (const auto* iid = std::get_if<frontend::IdentExpr>(&ex.index->node)) {
                            if (auto lit = active_loop_idx_to_col_.find(iid->name);
                                lit != active_loop_idx_to_col_.end() && lit->second == oid->name) {
                                ix.trusted_loop_index = true;
                            }
                        }
                    }
                }
                return ix;
            } else if constexpr (std::is_same_v<T, frontend::SliceExpr>) {
                return IrSliceRange{
                    lower_expr(ex.object),
                    ex.start ? lower_expr(ex.start) : nullptr,
                    ex.end ? lower_expr(ex.end) : nullptr};
            } else if constexpr (std::is_same_v<T, frontend::StructLitExpr>) {
                IrStructLit sl;
                sl.type_name = ex.type_name;
                sl.cpp_type = ex.type_name;
                sl.type_args = ex.type_args;
                const frontend::StructDecl* sdef = frontend::json_support::find_struct_decl(cf_, ex.type_name, cur_pkg_);
                for (const auto& f : ex.fields) {
                    IrStructLit::Field lf;
                    lf.name = f.name;
                    lf.value = lower_expr(f.value);
                    if (sdef) {
                        for (const auto& sf : sdef->fields) {
                            if (sf.name == f.name) {
                                lf.is_ptr_field = (sf.type.is_ptr || sf.type.is_mut_ptr);
                                if (lf.value && lf.value->type.is_valid() &&
                                    cf_.type_table.get(lf.value->type).kind == frontend::TypeKind::SeqView &&
                                    (sf.type.is_slice || (sf.type.is_optional && sf.type.elem_type && sf.type.elem_type->is_slice))) {
                                    lf.unwrap_seq_to_slice = true;
                                }
                                break;
                            }
                        }
                    }
                    sl.fields.push_back(std::move(lf));
                }
                if (out->type.is_unknown() && !ex.type_name.empty()) {
                    if (const auto* st = frontend::json_support::find_struct_decl(cf_, ex.type_name, cur_pkg_)) {
                        frontend::TypeRef tr;
                        tr.name = st->name;
                        tr.type_args = ex.type_args;
                        out->type = resolve_typeref_in_pkg(tr, st->package_name);
                    }
                }
                return sl;
            } else if constexpr (std::is_same_v<T, frontend::ArrayLitExpr>) {
                IrArrayLit al;
                al.elem_type = frontend::TypeId{ex.resolved_elem_type_id};
                for (const auto& el : ex.elements) {
                    al.elements.push_back(lower_expr(el));
                }
                if (al.elem_type.is_unknown() && !al.elements.empty() && al.elements[0]) {
                    al.elem_type = al.elements[0]->type;
                }
                return al;
            } else if constexpr (std::is_same_v<T, frontend::TupleExpr>) {
                IrTupleLit tl;
                std::vector<frontend::TypeId> elem_types;
                for (const auto& el : ex.elements) {
                    auto le = lower_expr(el);
                    elem_types.push_back(le ? le->type : frontend::TypeId::Unknown());
                    tl.elements.push_back(std::move(le));
                }
                if (out->type.is_unknown() &&
                    std::all_of(elem_types.begin(), elem_types.end(), [](frontend::TypeId t) { return t.is_valid(); })) {
                    out->type = cf_.type_table.make_tuple(std::move(elem_types));
                }
                return tl;
            } else if constexpr (std::is_same_v<T, frontend::ClosureExpr>) {
                return lower_closure_expr(ex);
            } else if constexpr (std::is_same_v<T, frontend::TryExpr>) {
                auto inner = lower_expr(ex.inner);
                frontend::TypeId unwrapped = out->type;
                if (unwrapped.is_unknown() && inner && inner->type.is_valid()) {
                    if (inner->type.is_foreign()) unwrapped = frontend::TypeId::Foreign();
                    else {
                        const auto& id = cf_.type_table.get(inner->type);
                        if (id.kind == frontend::TypeKind::Fallible) unwrapped = id.elem_type;
                    }
                }
                if (out->type.is_unknown()) out->type = unwrapped;
                return IrTry{std::move(inner), unwrapped};
            } else if constexpr (std::is_same_v<T, frontend::OrExpr>) {
                IrOr o;
                o.inner = lower_expr(ex.inner);
                o.err_var = ex.err_var;
                if (ex.fallback_val) o.fallback_val = lower_expr(ex.fallback_val);
                if (!ex.handler_body.empty()) {
                    push_scope();
                    const bool prev_err = !ex.err_var.empty() && err_vars_.contains(ex.err_var);
                    if (!ex.err_var.empty()) {
                        o.err_cpp_var = bind_name(ex.err_var);
                        err_vars_.insert(ex.err_var);
                    }
                    o.handler_body = lower_stmt_list(ex.handler_body);
                    if (!ex.err_var.empty() && !prev_err) err_vars_.erase(ex.err_var);
                    pop_scope();
                }
                if (out->type.is_unknown()) {
                    if (ex.resolved_type_id != 0) out->type = frontend::TypeId{ex.resolved_type_id};
                    else if (o.inner && o.inner->type.is_valid()) {
                        if (o.inner->type.is_foreign()) {
                            out->type = frontend::TypeId::Foreign();
                        } else {
                            const auto& id = cf_.type_table.get(o.inner->type);
                            if (id.kind == frontend::TypeKind::Optional || id.kind == frontend::TypeKind::Fallible) {
                                out->type = id.elem_type;
                            }
                        }
                    }
                }
                return o;
            } else if constexpr (std::is_same_v<T, frontend::MatchExpr>) {
                IrMatchExpr me;
                me.target = lower_expr(ex.target);
                me.target_type = me.target ? me.target->type : frontend::TypeId::Unknown();
                me.is_move = ex.is_move;
                me.is_if = ex.is_if;
                me.kind = infer_match_kind(cf_, ex.target, ex.arms, ex.is_if);
                if (me.kind == IrMatchKind::Enum) me.enum_name = infer_match_enum_name(cf_, ex.target, ex.arms);
                me.result_type = frontend::TypeId{ex.resolved_type_id};
                if (me.result_type.is_unknown() && out->type.is_valid()) me.result_type = out->type;
                for (const auto& arm : ex.arms) me.arms.push_back(lower_match_arm(arm));
                if (out->type.is_unknown()) out->type = me.result_type;
                return me;
            } else if constexpr (std::is_same_v<T, frontend::CallExpr>) {
                return lower_call_expr(ex, e->resolved_type_id, out->type);
            }
            return IrDiscardRef{}; // unreachable
        }, e->node);

        return out;
    }

    [[nodiscard]] auto lower_call_args_generic(const frontend::CallExpr& call) -> std::vector<IrExprPtr> {
        std::vector<IrExprPtr> args;
        args.reserve(call.args.size());
        for (const auto& a : call.args) {
            args.push_back(lower_expr(a.value, a.intent == "mut" || a.intent == "out"));
        }
        return args;
    }

    [[nodiscard]] auto lower_call_expr(
        const frontend::CallExpr& call,
        uint32_t resolved_tid,
        frontend::TypeId& out_type
    ) -> IrExprVariant {
        auto ensure_type = [&](frontend::TypeId fallback) {
            if (out_type.is_unknown() && fallback.is_valid()) out_type = fallback;
        };
        (void)resolved_tid;

        if (const auto* id = call.callee ? std::get_if<frontend::IdentExpr>(&call.callee->node) : nullptr) {
            auto builtin_op = [&](IrBuiltinOp op, frontend::TypeId ret_t) -> IrExprVariant {
                ensure_type(ret_t);
                IrBuiltinCall bc;
                bc.op = op;
                bc.op_name = id->name;
                bc.type_args = call.type_args;
                bc.args = lower_call_args_generic(call);
                for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                if (call.block_arg) bc.block_arg = lower_closure_expr(*call.block_arg);
                return bc;
            };
            if (!is_local(id->name)) {
                if (id->name == "println") return builtin_op(IrBuiltinOp::Println, frontend::TypeId::Void());
                if (id->name == "print") return builtin_op(IrBuiltinOp::Print, frontend::TypeId::Void());
                if (id->name == "eprintln") return builtin_op(IrBuiltinOp::Eprintln, frontend::TypeId::Void());
                if (id->name == "eprint") return builtin_op(IrBuiltinOp::Eprint, frontend::TypeId::Void());
                if (id->name == "format") return builtin_op(IrBuiltinOp::Format, frontend::TypeId::Str());
                if (id->name == "panic") return builtin_op(IrBuiltinOp::Panic, frontend::TypeId::Never());
                if (id->name == "assert") return builtin_op(IrBuiltinOp::Assert, frontend::TypeId::Void());
                if (id->name == "assert_eq") return builtin_op(IrBuiltinOp::AssertEq, frontend::TypeId::Void());
                if (id->name == "assert_ne") return builtin_op(IrBuiltinOp::AssertNe, frontend::TypeId::Void());
                if (id->name == "bool" && call.args.size() == 1) return builtin_op(IrBuiltinOp::BoolCast, frontend::TypeId::Bool());
                if (id->name == "byte" && call.args.size() == 1) return builtin_op(IrBuiltinOp::ByteCast, frontend::TypeId::Byte());
                if (id->name == "char" && call.args.size() == 1) return builtin_op(IrBuiltinOp::CharCast, frontend::TypeId::Char());
                if (id->name == "str" && call.args.size() == 1) return builtin_op(IrBuiltinOp::StrCast, frontend::TypeId::Str());
                if (id->name == "[]byte" && call.args.size() == 1) return builtin_op(IrBuiltinOp::ByteSliceCast, cf_.type_table.make_slice(frontend::TypeId::Byte()));
                if (id->name == "[]u8" && call.args.size() == 1) return builtin_op(IrBuiltinOp::U8SliceCast, cf_.type_table.make_slice(frontend::TypeId::Uint8()));
                if ((id->name == "error" || id->name == "Err") && (call.args.size() == 1 || call.args.size() == 2)) {
                    return builtin_op(IrBuiltinOp::MakeError, frontend::TypeId::Error());
                }
                if (id->name == "black_box" && call.args.size() == 1) {
                    auto bc = builtin_op(IrBuiltinOp::BlackBox, frontend::TypeId::Unknown());
                    if (auto* b = std::get_if<IrBuiltinCall>(&bc); b && !b->args.empty() && b->args[0]) {
                        ensure_type(b->args[0]->type);
                    }
                    return bc;
                }
                if (id->name == "make" && call.type_args.size() == 1) {
                    return lower_make(call, out_type);
                }
            }
            // Enum variant constructor `Enum::Var(args)`
            if (auto pos = id->name.find("::"); pos != std::string::npos) {
                std::string en = id->name.substr(0, pos);
                std::string vn = id->name.substr(pos + 2);
                if (cf_.enums.contains(en)) {
                    IrEnumVariantCtor ev;
                    ev.enum_name = en;
                    ev.variant_name = vn;
                    ev.args = lower_call_args_generic(call);
                    return ev;
                }
            }
            if (id->name.starts_with("cpp.") || id->name.starts_with("cpp::") ||
                is_cpp_qual(id->name.substr(0, std::min(id->name.find('.'), id->name.find("::")))) ||
                is_vendor_alias(id->name.substr(0, std::min(id->name.find('.'), id->name.find("::"))))) {
                ensure_type(frontend::TypeId::Foreign());
                const bool is_v = !id->name.starts_with("cpp.") && !id->name.starts_with("cpp::") &&
                    !is_cpp_qual(id->name.substr(0, std::min(id->name.find('.'), id->name.find("::"))));
                return lower_foreign_call(id->name, call, is_v);
            }
            if (call.callee) {
                if (auto lowered_callee = lower_expr(call.callee)) {
                    if (std::holds_alternative<IrLocalRef>(lowered_callee->node) &&
                        lowered_callee->type.is_valid() &&
                        cf_.type_table.get(lowered_callee->type).kind == frontend::TypeKind::Function) {
                        IrClosureCall cc;
                        cc.callee = std::move(lowered_callee);
                        for (const auto& a : call.args) {
                            cc.args.push_back({a.intent, lower_expr(a.value, a.intent == "mut" || a.intent == "out")});
                        }
                        if (call.block_arg) cc.block_arg = lower_closure_expr(*call.block_arg);
                        return cc;
                    }
                }
            }
            IrFnCall fc;
            fc.callee_name = id->name;
            fc.package_name = cur_pkg_;
            fc.type_args = call.type_args;
            if (id->resolution && id->resolution->kind == frontend::SymbolKind::Function &&
                !id->resolution->canonical_name.empty()) {
                fc.cpp_symbol = id->resolution->canonical_name;
            } else if (!cur_pkg_.empty() && cf_.colliding_fn_names.contains(id->name) &&
                       cf_.fn_sigs.contains(cur_pkg_ + "." + id->name)) {
                fc.cpp_symbol = std::format("cfire_pkg_{}__{}", cur_pkg_, frontend::sanitize_cpp_ident(id->name));
            } else {
                fc.cpp_symbol = frontend::sanitize_cpp_ident(id->name);
            }
            for (std::size_t i = 0; i < call.args.size(); ++i) {
                const auto& a = call.args[i];
                auto val = lower_expr(a.value, a.intent == "mut" || a.intent == "out");
                const bool coll = val && val->type.is_valid() &&
                    cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                    call_param_expects_slice(call, i, a.label);
                fc.args.push_back({a.label, a.intent, std::move(val), coll});
            }
            if (call.block_arg) fc.block_arg = lower_closure_expr(*call.block_arg);
            return fc;
        }

        if (const auto* mem = call.callee ? std::get_if<frontend::MemberExpr>(&call.callee->node) : nullptr) {
            if (const auto* oid = mem->object ? std::get_if<frontend::IdentExpr>(&mem->object->node) : nullptr) {
                if (!is_local(oid->name) && (is_cpp_qual(oid->name) || is_vendor_alias(oid->name))) {
                    ensure_type(frontend::TypeId::Foreign());
                    const bool is_v = !is_cpp_qual(oid->name) && oid->name != "cpp";
                    return lower_foreign_call(oid->name + "." + mem->field, call, is_v);
                }
                if (cf_.enums.contains(oid->name)) {
                    IrEnumVariantCtor ev;
                    ev.enum_name = oid->name;
                    ev.variant_name = mem->field;
                    ev.is_static_factory = (mem->field == "from_i32" || mem->field == "from_i64" || mem->field == "from_string");
                    ev.args = lower_call_args_generic(call);
                    return ev;
                }
                if (mem->resolution && mem->resolution->kind == frontend::SymbolKind::Function &&
                    !mem->resolution->package_name.empty() &&
                    cf_.local_package_names.contains(mem->resolution->package_name)) {
                    IrFnCall fc;
                    fc.callee_name = mem->field;
                    fc.package_name = mem->resolution->package_name;
                    fc.cpp_symbol = mem->resolution->canonical_name;
                    fc.type_args = call.type_args;
                    for (std::size_t i = 0; i < call.args.size(); ++i) {
                        const auto& a = call.args[i];
                        auto val = lower_expr(a.value, a.intent == "mut" || a.intent == "out");
                        const bool coll = val && val->type.is_valid() &&
                            cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                            call_param_expects_slice(call, i, a.label);
                        fc.args.push_back({a.label, a.intent, std::move(val), coll});
                    }
                    if (call.block_arg) fc.block_arg = lower_closure_expr(*call.block_arg);
                    return fc;
                }
                if (!is_local(oid->name) && is_core_ns_ident(oid->name)) {
                    std::string ns = resolve_core_ns(oid->name);
                    if (ns == "cli" && (mem->field == "parse" || mem->field == "try_parse") && call.type_args.size() == 1) {
                        IrBuiltinCall bc;
                        bc.op = (mem->field == "parse") ? IrBuiltinOp::CliParse : IrBuiltinOp::CliTryParse;
                        bc.op_name = mem->field;
                        bc.type_args = call.type_args;
                        bc.args = lower_call_args_generic(call);
                        for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                        return bc;
                    }
                    IrFnCall fc;
                    fc.callee_name = mem->field;
                    fc.package_name = ns;
                    fc.is_stdlib_fn = true;
                    fc.stdlib_ns = ns;
                    fc.cpp_symbol = (ns == "os" && (mem->field == "stdin" || mem->field == "stdout" || mem->field == "stderr"))
                        ? std::format("cfire::os::{}_file", mem->field)
                        : std::format("cfire::{}::{}", ns, mem->field);
                    fc.type_args = call.type_args;
                    for (std::size_t i = 0; i < call.args.size(); ++i) {
                        const auto& a = call.args[i];
                        auto val = lower_expr(a.value, a.intent == "mut" || a.intent == "out");
                        const bool coll = val && val->type.is_valid() &&
                            cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                            call_param_expects_slice(call, i, a.label);
                        fc.args.push_back({a.label, a.intent, std::move(val), coll});
                    }
                    if (call.block_arg) fc.block_arg = lower_closure_expr(*call.block_arg);
                    return fc;
                }
            }
            if (const auto* sub_mem = mem->object ? std::get_if<frontend::MemberExpr>(&mem->object->node) : nullptr) {
                if (const auto* pid = sub_mem->object ? std::get_if<frontend::IdentExpr>(&sub_mem->object->node) : nullptr;
                    pid && !is_local(pid->name) && cf_.enums.contains(sub_mem->field)) {
                    IrEnumVariantCtor ev;
                    ev.enum_name = sub_mem->field;
                    ev.variant_name = mem->field;
                    ev.is_static_factory = (mem->field == "from_i32" || mem->field == "from_i64" || mem->field == "from_string");
                    ev.args = lower_call_args_generic(call);
                    return ev;
                }
                if (const auto* pid = sub_mem->object ? std::get_if<frontend::IdentExpr>(&sub_mem->object->node) : nullptr;
                    pid && !is_local(pid->name) && is_core_ns_ident(pid->name) &&
                    !sub_mem->field.empty() &&
                    std::isupper(static_cast<unsigned char>(sub_mem->field[0]))) {
                    std::string ns = resolve_core_ns(pid->name);
                    IrFnCall fc;
                    fc.callee_name = sub_mem->field + "." + mem->field;
                    fc.package_name = ns;
                    fc.is_stdlib_fn = true;
                    fc.stdlib_ns = ns;
                    fc.cpp_symbol = std::format("cfire::{}::{}::{}", ns, sub_mem->field,
                        frontend::sanitize_cpp_ident(mem->field));
                    fc.type_args = call.type_args;
                    for (std::size_t i = 0; i < call.args.size(); ++i) {
                        const auto& a = call.args[i];
                        auto val = lower_expr(a.value, a.intent == "mut" || a.intent == "out");
                        const bool coll = val && val->type.is_valid() &&
                            cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                            call_param_expects_slice(call, i, a.label);
                        fc.args.push_back({a.label, a.intent, std::move(val), coll});
                    }
                    if (call.block_arg) fc.block_arg = lower_closure_expr(*call.block_arg);
                    return fc;
                }
            }
            if (mem->resolution && mem->resolution->kind == frontend::SymbolKind::Function) {
                IrFnCall fc;
                fc.callee_name = mem->field;
                fc.package_name = mem->resolution->package_name;
                fc.cpp_symbol = mem->resolution->canonical_name;
                fc.type_args = call.type_args;
                for (std::size_t i = 0; i < call.args.size(); ++i) {
                    const auto& a = call.args[i];
                    auto val = lower_expr(a.value, a.intent == "mut" || a.intent == "out");
                    const bool coll = val && val->type.is_valid() &&
                        cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                        call_param_expects_slice(call, i, a.label);
                    fc.args.push_back({a.label, a.intent, std::move(val), coll});
                }
                if (call.block_arg) fc.block_arg = lower_closure_expr(*call.block_arg);
                return fc;
            }
            if (mem->field == "or_error" && (call.args.size() == 1 || call.args.size() == 2)) {
                IrBuiltinCall bc;
                bc.op = IrBuiltinOp::OrError;
                bc.op_name = "or_error";
                bc.receiver = lower_expr(mem->object);
                bc.args = lower_call_args_generic(call);
                for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                return bc;
            }
            if (mem->field == "ignore_error" && call.args.empty()) {
                IrBuiltinCall bc;
                bc.op = IrBuiltinOp::IgnoreError;
                bc.op_name = "ignore_error";
                bc.receiver = lower_expr(mem->object);
                return bc;
            }
            if (mem->field == "parse" && call.args.size() == 1) {
                if (const auto* pid = mem->object ? std::get_if<frontend::IdentExpr>(&mem->object->node) : nullptr;
                    pid && !is_local(pid->name) &&
                    (pid->name == "i8" || pid->name == "i16" || pid->name == "i32" || pid->name == "i64" ||
                     pid->name == "u8" || pid->name == "u16" || pid->name == "u32" || pid->name == "u64" ||
                     pid->name == "isize" || pid->name == "usize" || pid->name == "f32" || pid->name == "f64" ||
                     pid->name == "bool")) {
                    IrBuiltinCall bc;
                    bc.op = IrBuiltinOp::PrimitiveParse;
                    bc.op_name = pid->name;
                    bc.args = lower_call_args_generic(call);
                    for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                    return bc;
                }
            }
            if (mem->field == "spawn") {
                if (const auto* sid = mem->object ? std::get_if<frontend::IdentExpr>(&mem->object->node) : nullptr;
                    sid && active_scopes_.contains(sid->name)) {
                    ensure_type(frontend::TypeId::Void());
                    IrBuiltinCall bc;
                    bc.op = IrBuiltinOp::ScopeSpawn;
                    bc.op_name = "spawn";
                    bc.extra_cpp = sid->name;
                    bc.args = lower_call_args_generic(call);
                    for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                    if (call.block_arg) bc.block_arg = lower_closure_expr(*call.block_arg);
                    return bc;
                }
            }
            if (mem->field == "from_raw") {
                if (const auto* ix = mem->object ? std::get_if<frontend::IndexExpr>(&mem->object->node) : nullptr) {
                    if (const auto* oid = ix->object ? std::get_if<frontend::IdentExpr>(&ix->object->node) : nullptr;
                        oid && oid->name == "own") {
                        IrBuiltinCall bc;
                        bc.op = IrBuiltinOp::OwnFromRaw;
                        bc.op_name = "from_raw";
                        if (ix->index) {
                            if (const auto* targ = std::get_if<frontend::IdentExpr>(&ix->index->node)) {
                                bc.extra_cpp = targ->name;
                            }
                        }
                        bc.args = lower_call_args_generic(call);
                        for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                        return bc;
                    }
                }
            }
            if (const auto* oid = mem->object ? std::get_if<frontend::IdentExpr>(&mem->object->node) : nullptr;
                oid && !is_local(oid->name)) {
                if ((oid->name == "str" && (mem->field == "join" || mem->field == "from_utf8" || mem->field == "from_utf8_lossy")) ||
                    (oid->name == "char" && mem->field == "from_u32")) {
                    if (oid->name == "str" && mem->field == "from_utf8") ensure_type(cf_.type_table.make_fallible(frontend::TypeId::Str()));
                    else if (oid->name == "str" && (mem->field == "from_utf8_lossy" || mem->field == "join")) ensure_type(frontend::TypeId::Str());
                    else ensure_type(cf_.type_table.make_optional(frontend::TypeId::Char()));
                    IrFnCall fc;
                    fc.callee_name = oid->name + "." + mem->field;
                    fc.is_stdlib_fn = true;
                    fc.stdlib_ns = oid->name;
                    fc.cpp_symbol = (oid->name == "str" && mem->field == "join")
                        ? std::string("cfire::bm::join")
                        : std::format("cfire::{}_{}", oid->name, mem->field);
                    for (const auto& a : call.args) {
                        fc.args.push_back({a.label, a.intent, lower_expr(a.value, a.intent == "mut" || a.intent == "out"), false});
                    }
                    return fc;
                }
            }

            const bool is_usr_m = cf_.method_owners.contains(mem->field) || cf_.method_owner.contains(mem->field);
            if (!is_usr_m && mem->field == "tx" && call.args.empty() && call.block_arg && call.block_arg->params.size() == 1) {
                IrBuiltinCall bc;
                bc.op = IrBuiltinOp::SqliteTx;
                bc.op_name = "tx";
                bc.receiver = lower_expr(mem->object, true);
                bc.block_arg = lower_closure_expr(*call.block_arg);
                return bc;
            }
            if (!is_usr_m && mem->field == "byte_ptr" && call.args.empty()) {
                IrBuiltinCall bc;
                bc.op = IrBuiltinOp::StrBytePtr;
                bc.op_name = "byte_ptr";
                bc.receiver = lower_expr(mem->object);
                return bc;
            }
            if (!is_usr_m && mem->field == "byte_ptr_at" && call.args.size() == 1) {
                IrBuiltinCall bc;
                bc.op = IrBuiltinOp::StrBytePtrAt;
                bc.op_name = "byte_ptr_at";
                bc.receiver = lower_expr(mem->object);
                bc.args = lower_call_args_generic(call);
                for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                return bc;
            }
            if (!is_usr_m && (mem->field == "data" || mem->field == "data_ptr") && call.args.empty()) {
                IrBuiltinCall bc;
                bc.op = IrBuiltinOp::DataPtr;
                bc.op_name = mem->field;
                bc.receiver = lower_expr(mem->object);
                return bc;
            }
            if ((mem->field == "wrapping_shl" || mem->field == "wrapping_shr" ||
                 mem->field == "checked_shl" || mem->field == "checked_shr") &&
                call.args.size() == 1 && call.type_args.empty()) {
                IrBuiltinCall bc;
                bc.op = (mem->field == "wrapping_shl") ? IrBuiltinOp::WrappingShl
                      : (mem->field == "wrapping_shr") ? IrBuiltinOp::WrappingShr
                      : (mem->field == "checked_shl") ? IrBuiltinOp::CheckedShl : IrBuiltinOp::CheckedShr;
                bc.op_name = mem->field;
                bc.receiver = lower_expr(mem->object);
                bc.args = lower_call_args_generic(call);
                for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                return bc;
            }
            if ((mem->field == "wrapping_as" || mem->field == "saturating_as" || mem->field == "try_as") &&
                call.type_args.size() == 1 && call.args.empty()) {
                IrBuiltinCall bc;
                bc.op = (mem->field == "wrapping_as") ? IrBuiltinOp::WrappingAs
                      : (mem->field == "saturating_as") ? IrBuiltinOp::SaturatingAs : IrBuiltinOp::TryAs;
                bc.op_name = mem->field;
                bc.receiver = lower_expr(mem->object);
                bc.type_args = call.type_args;
                return bc;
            }

            // General receiver method or builtin method
            const bool mut_recv = is_mutating_member_call(*mem);
            auto recv = lower_expr(mem->object, mut_recv);
            if (recv && recv->type == frontend::TypeId::Foreign()) {
                ensure_type(frontend::TypeId::Foreign());
                return lower_foreign_call(mem->field, call, true);
            }
            if (mem->resolution && mem->resolution->kind == frontend::SymbolKind::Method) {
                if (mem->resolution->owner_type == "builtin") {
                    IrBuiltinCall bc;
                    bc.op = IrBuiltinOp::BuiltinMethod;
                    bc.op_name = mem->field;
                    bc.receiver = std::move(recv);
                    bc.type_args = call.type_args;
                    bc.args = lower_call_args_generic(call);
                    for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                    if (call.block_arg) bc.block_arg = lower_closure_expr(*call.block_arg);
                    return bc;
                }
                IrMethodCall mc;
                mc.method_name = mem->field;
                mc.cpp_symbol = mem->resolution->canonical_name.empty()
                    ? std::format("cfire_method_{}", mem->field)
                    : mem->resolution->canonical_name;
                mc.owner_type = mem->resolution->owner_type;
                mc.receiver = std::move(recv);
                mc.mut_receiver = mut_recv;
                mc.is_user_method = is_usr_m;
                mc.deref_depth = mem->resolution->auto_deref_depth;
                mc.type_args = call.type_args;
                for (std::size_t i = 0; i < call.args.size(); ++i) {
                    const auto& a = call.args[i];
                    auto val = lower_expr(a.value, a.intent == "mut" || a.intent == "out");
                    const bool coll = val && val->type.is_valid() &&
                        cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                        call_param_expects_slice(call, i, a.label);
                    mc.args.push_back({a.label, a.intent, std::move(val), coll});
                }
                if (call.block_arg) mc.block_arg = lower_closure_expr(*call.block_arg);
                return mc;
            }
            // Fallback method call (stdlib container/handle methods, etc.)
            IrMethodCall mc;
            mc.method_name = mem->field;
            mc.cpp_symbol = mem->field;
            mc.receiver = std::move(recv);
            mc.mut_receiver = mut_recv;
            mc.is_user_method = is_usr_m;
            mc.type_args = call.type_args;
            for (std::size_t i = 0; i < call.args.size(); ++i) {
                const auto& a = call.args[i];
                auto val = lower_expr(a.value, a.intent == "mut" || a.intent == "out");
                const bool coll = val && val->type.is_valid() &&
                    cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                    call_param_expects_slice(call, i, a.label);
                mc.args.push_back({a.label, a.intent, std::move(val), coll});
            }
            if (call.block_arg) mc.block_arg = lower_closure_expr(*call.block_arg);
            return mc;
        }

        IrClosureCall cc;
        cc.callee = lower_expr(call.callee);
        for (const auto& a : call.args) {
            cc.args.push_back({a.intent, lower_expr(a.value, a.intent == "mut" || a.intent == "out")});
        }
        if (call.block_arg) cc.block_arg = lower_closure_expr(*call.block_arg);
        return cc;
    }

    [[nodiscard]] auto lower_foreign_call(std::string raw_callee, const frontend::CallExpr& call, bool is_vendor) -> IrForeignCall {
        IrForeignCall fc;
        fc.raw_callee_cpp = std::move(raw_callee);
        fc.raw_callee = lower_expr(call.callee);
        fc.type_args = call.type_args;
        fc.is_vendor = is_vendor;
        for (const auto& a : call.args) {
            fc.args.push_back({a.intent, a.label, lower_expr(a.value, a.intent == "mut" || a.intent == "out")});
        }
        if (call.block_arg) fc.block_arg = lower_closure_expr(*call.block_arg);
        return fc;
    }

    [[nodiscard]] auto lower_make(const frontend::CallExpr& call, frontend::TypeId& out_type) -> IrExprVariant {
        IrMake mk;
        const frontend::TypeRef& ta = call.type_args[0];
        mk.target_type = ta;
        mk.make_from_value = call.make_from_value;
        if (!ta.smart_wrap.empty()) {
            mk.kind = (ta.smart_wrap == "own") ? IrMakeKind::Own : IrMakeKind::Shared;
        } else if (ta.is_slice) {
            mk.kind = IrMakeKind::Slice;
        } else if (ta.is_array) {
            mk.kind = IrMakeKind::Array;
        } else if (ta.is_map) {
            mk.kind = IrMakeKind::Map;
            if (ta.key_type) mk.key_type = resolve_typeref_in_pkg(*ta.key_type, cur_pkg_);
        } else {
            std::string leaf = ta.name;
            if (auto d = leaf.rfind('.'); d != std::string::npos) leaf = leaf.substr(d + 1);
            if (auto c = leaf.rfind("::"); c != std::string::npos) leaf = leaf.substr(c + 2);
            if (leaf == "Set") mk.kind = IrMakeKind::Set;
            else if (leaf == "SortedSet") mk.kind = IrMakeKind::SortedSet;
            else if (leaf == "Map") mk.kind = IrMakeKind::Map;
            else if (leaf == "SortedMap") mk.kind = IrMakeKind::SortedMap;
            else if (leaf == "Deque") mk.kind = IrMakeKind::Deque;
            else if (leaf == "PriorityQueue") mk.kind = IrMakeKind::PriorityQueue;
            else if (leaf == "MinQueue") mk.kind = IrMakeKind::MinQueue;
            else if (cf_.fn_sigs.contains("cfire_ctor_" + leaf)) {
                mk.kind = IrMakeKind::UserCtor;
                mk.cpp_ctor_symbol = "cfire_ctor_" + leaf;
            } else {
                mk.kind = IrMakeKind::StdlibCtor;
            }
            if (!ta.type_args.empty()) {
                mk.key_type = resolve_typeref_in_pkg(ta.type_args[0], cur_pkg_);
            }
        }
        if (out_type.is_unknown()) {
            out_type = resolve_typeref_in_pkg(ta, cur_pkg_);
        }
        for (const auto& a : call.args) {
            if (a.label == "hash") mk.has_hash = true;
            else if (a.label == "eq") mk.has_eq = true;
            else if (a.label == "less") mk.has_less = true;
            else if (a.label == "by") mk.has_by = true;
            else if (a.label == "unique_by") mk.has_unique_by = true;
            mk.args.push_back({a.label, a.intent, lower_expr(a.value, a.intent == "mut" || a.intent == "out")});
        }
        return mk;
    }
};

} // namespace detail

[[nodiscard]] CFIRE_IR_INLINE auto lower_to_ir(const frontend::CheckedFile& cf, bool test_mode) -> IrProgram {
    detail::HirLowerer lowerer(cf, test_mode);
    return lowerer.lower_program();
}

} // namespace cfire::ir
