// src/ir/lower_impl.hpp — Implementation of AST + CheckedFile -> Structured Typed HIR Lowerer

#include "../module_registry.hpp"
#include "../parser.hpp"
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
    HirLowerer(const frontend::CheckedFile& cf, bool test_mode, std::string_view contracts_mode = "", bool auto_contract_fuzz = false)
        : cf_(cf),
          test_mode_(test_mode),
          contracts_mode_(contracts_mode.empty() ? std::string(test_mode ? "enforce" : "off") : std::string(contracts_mode)),
          auto_contract_fuzz_(auto_contract_fuzz),
          cur_source_(cf.ast.path) {
        default_pkg_ = cf_.ast.package_name.empty() ? std::string("main") : cf_.ast.package_name;
        for (const auto& imp : cf_.ast.imports) {
            if (!imp.is_foreign() && (imp.path.starts_with("core:") || imp.path.starts_with("ext:"))) {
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

        for (const auto& ta : ast.type_aliases) {
            prog.type_aliases.push_back(IrTypeAliasDecl{ta});
        }

        for (const auto& gv : ast.global_vars) {
            cur_pkg_ = gv.package_name;
            cur_source_ = gv.source_path.empty() ? ast.path : gv.source_path;
            IrGlobalVarDecl d;
            d.ast = gv;
            if (gv.is_stdlib && !gv.package_name.empty()) {
                d.cpp_symbol = std::format("cfire_std_{}__{}", gv.package_name, frontend::sanitize_cpp_ident(gv.name));
            } else if (!gv.package_name.empty() && cf_.colliding_gv_names.contains(gv.name)) {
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

        for (const auto& st : ast.structs) {
            if (!st.type_params.empty() || !has_active_invariants(st)) continue;
            prog.functions.push_back(build_struct_invariant_checker(st));
        }

        for (const auto& fn : ast.functions) {
            prog.functions.push_back(lower_fn(fn));
        }

        for (const auto& td : ast.tests) {
            prog.tests.push_back(lower_test(td));
        }

        if (auto_contract_fuzz_ && contracts_mode_ != "off") {
            synthesize_contract_fuzz_tests(prog);
        }

        return prog;
    }

private:
    const frontend::CheckedFile& cf_;
    bool test_mode_ = false;
    std::string contracts_mode_{"off"};
    bool auto_contract_fuzz_ = false;
    int contract_tmp_count_ = 0;
    bool in_inv_checker_ = false;
    std::unordered_map<std::string, std::string> ident_alias_{};
    std::unordered_map<std::string, frontend::TypeId> ident_alias_type_{};
    std::unordered_map<const frontend::OldExpr*, std::string> old_expr_map_{};
    std::unordered_map<std::string, std::string> inv_checker_syms_{};
    std::unordered_map<std::string, frontend::TypeId> inv_checker_types_{};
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

    [[nodiscard]] auto is_c_qual(std::string_view q) const -> bool {
        return cf_.c_qualifiers.contains(std::string(q));
    }
    [[nodiscard]] auto is_cpp_qual(std::string_view q) const -> bool {
        return q == "cpp" || cf_.cpp_qualifiers.contains(std::string(q));
    }
    [[nodiscard]] auto is_foreign_qual(std::string_view q) const -> bool {
        return is_cpp_qual(q) || is_c_qual(q);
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
            if (const auto* msig = find_method_sig(*mem)) {
                return check_params(msig->params);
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
        if (const auto* sig = find_method_sig(mem)) {
            return sig->receiver && sig->receiver->intent == "mut";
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
    [[nodiscard]] static auto effective_param_typeref(const frontend::ParamDecl& p) -> frontend::TypeRef {
        if (!p.is_variadic) return p.type;
        frontend::TypeRef elem = p.type;
        if (elem.name == "Formattable" || elem.name == "any") {
            elem = frontend::TypeRef{};
            elem.name = "str";
            elem.raw_name = "str";
        }
        frontend::TypeRef slice_tr;
        slice_tr.is_slice = true;
        slice_tr.elem_type = std::make_shared<frontend::TypeRef>(std::move(elem));
        return slice_tr;
    }

    [[nodiscard]] auto resolve_local_pkg_alias(std::string_view alias) const -> std::string {
        auto check_pkg = [&](const std::string& p) -> std::string {
            if (auto it = cf_.ast.pkg_import_aliases.find(p); it != cf_.ast.pkg_import_aliases.end()) {
                if (auto ait = it->second.find(std::string(alias)); ait != it->second.end()) {
                    return ait->second;
                }
            }
            return {};
        };
        if (!cur_pkg_.empty()) {
            if (auto found = check_pkg(cur_pkg_); !found.empty()) return found;
        }
        if (auto found = check_pkg(default_pkg_); !found.empty()) return found;
        if (auto found = check_pkg(""); !found.empty()) return found;
        return {};
    }

    [[nodiscard]] auto find_fn_sig(std::string_view pkg, std::string_view name) const -> const frontend::FnDecl* {
        if (!pkg.empty()) {
            if (auto it = cf_.fn_sigs.find(std::string(pkg) + "." + std::string(name)); it != cf_.fn_sigs.end()) {
                return &it->second;
            }
        }
        if (auto it = cf_.fn_sigs.find(std::string(name)); it != cf_.fn_sigs.end()) {
            return &it->second;
        }
        return nullptr;
    }

    [[nodiscard]] auto lookup_method_for_owner(std::string_view owner_in, std::string_view field) const -> const frontend::FnDecl* {
        std::string owner(owner_in);
        if (auto lb = owner.find('['); lb != std::string::npos) owner.erase(lb);
        if (owner.empty()) return nullptr;
        auto try_key = [&](const std::string& k) -> const frontend::FnDecl* {
            if (auto mit = cf_.methods.find(k + "::" + std::string(field)); mit != cf_.methods.end()) return &mit->second;
            if (auto mit = cf_.methods.find(k + "." + std::string(field)); mit != cf_.methods.end()) return &mit->second;
            return nullptr;
        };
        if (const auto* hit = try_key(owner)) return hit;
        if (auto dot = owner.find('.'); dot != std::string::npos) {
            std::string pkg = owner.substr(0, dot);
            std::string leaf = owner.substr(dot + 1);
            std::string npkg = cf_.normalize_pkg(pkg);
            if (const auto* hit = try_key(std::format("cfire_pkg_{}__{}", pkg, leaf))) return hit;
            if (const auto* hit = try_key(std::format("cfire_pkg_{}__{}", npkg, leaf))) return hit;
            if (const auto* hit = try_key(std::format("cfire_std_{}__{}", pkg, leaf))) return hit;
            if (const auto* hit = try_key(std::format("cfire_std_{}__{}", npkg, leaf))) return hit;
            if (const auto* hit = try_key(leaf)) {
                if (hit->package_name.empty() || cf_.normalize_pkg(hit->package_name) == npkg) return hit;
            }
        }
        if (owner.starts_with("cfire_pkg_") || owner.starts_with("cfire_std_")) {
            std::string npkg = cf_.normalize_pkg(frontend::CheckedFile::extract_mangled_pkg(owner));
            std::string leaf = frontend::CheckedFile::strip_pkg_mangle(owner);
            if (const auto* hit = try_key(leaf)) {
                if (hit->package_name.empty() || cf_.normalize_pkg(hit->package_name) == npkg) return hit;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto find_method_sig(const frontend::MemberExpr& mem) const -> const frontend::FnDecl* {
        if (mem.resolution && mem.resolution->kind == frontend::SymbolKind::Method &&
            !mem.resolution->owner_type.empty()) {
            if (const auto* sig = lookup_method_for_owner(mem.resolution->owner_type, mem.field)) {
                return sig;
            }
        }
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
                if (const auto* sig = lookup_method_for_owner(owner, mem.field)) return sig;
                break;
            }
        }
        auto mowners = cf_.method_owners.find(mem.field);
        if (mowners == cf_.method_owners.end() || mowners->second.size() <= 1) {
            if (auto oit = cf_.method_owner.find(mem.field); oit != cf_.method_owner.end()) {
                if (const auto* sig = lookup_method_for_owner(oit->second, mem.field)) return sig;
            }
            if (auto mit = cf_.methods.find(mem.field); mit != cf_.methods.end()) {
                return &mit->second;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto emitted_fn_symbol(const frontend::FnDecl& fn) const -> std::string {
        if (fn.is_extern_c) {
            return fn.extern_link_name.empty() ? frontend::sanitize_cpp_ident(fn.name) : fn.extern_link_name;
        }
        if (fn.receiver) return fn.receiver->type.name + "__" + fn.name;
        if (fn.is_static_method && !fn.ctor_type.empty()) {
            return std::format("cfire_static_{}__{}",
                frontend::sanitize_cpp_ident(fn.ctor_type), frontend::sanitize_cpp_ident(fn.name));
        }
        if (fn.is_stdlib && !fn.package_name.empty()) {
            return std::format("cfire_std_{}__{}", fn.package_name, frontend::sanitize_cpp_ident(fn.name));
        }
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
            const frontend::TypeRef eff_tr = effective_param_typeref(p);
            d.param_types.push_back(resolve_typeref_in_pkg(eff_tr, fn.package_name, tp_env.empty() ? nullptr : &tp_env));
            std::string cname = (p.name == "_")
                ? std::format("_cf_discard_p{}", i)
                : frontend::sanitize_cpp_ident(p.name);
            d.cpp_param_names.push_back(cname);
            if (p.name != "_") {
                scope_stack_.back().insert(p.name);
                if (p.intent != "mut" && p.intent != "move" &&
                    eff_tr.is_slice && eff_tr.elem_type && !eff_tr.is_optional && !eff_tr.is_fallible &&
                    eff_tr.smart_wrap.empty() && eff_tr.elem_type->name != "bool") {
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

        old_expr_map_.clear();
        ident_alias_.clear();
        ident_alias_type_.clear();

        const bool want_req = check_requires_enabled();
        const bool want_inv = check_invariants_enabled();
        const bool want_ens = check_ensures_enabled();
        const bool is_contract_fn = !fn.is_extern_c && !fn.body_stripped && !fn.is_stdlib &&
                                    !fn.name.starts_with("__cfire_inv_check_");

        std::vector<const frontend::ContractClause*> active_reqs;
        std::vector<const frontend::ContractClause*> active_ens;
        std::vector<const frontend::ContractClause*> active_decs;
        std::vector<const frontend::ContractClause*> active_recv_invs;
        const frontend::StructDecl* recv_st = nullptr;

        if (is_contract_fn) {
            if (want_req) {
                for (const auto& c : fn.requires_clauses) {
                    if (allow_quantifiers() || !expr_has_quantifier(c.cond)) active_reqs.push_back(&c);
                }
            }
            if (want_ens) {
                for (const auto& c : fn.ensures_clauses) active_ens.push_back(&c);
                for (const auto& c : fn.decreases_clauses) active_decs.push_back(&c);
            }
            if (want_inv && fn.receiver) {
                recv_st = frontend::json_support::find_struct_decl(cf_, fn.receiver->type.name, fn.package_name);
                if (recv_st) {
                    for (const auto& c : recv_st->invariant_clauses) {
                        if (allow_quantifiers() || !expr_has_quantifier(c.cond)) active_recv_invs.push_back(&c);
                    }
                }
            }
        }

        // 1. Entry checks: requires -> receiver invariants -> old(...) snapshots -> decreases >= 0
        for (const auto* c : active_reqs) {
            d.body.push_back(make_contract_check_stmt(*c, "requires", fn.name));
        }
        if (recv_st && !active_recv_invs.empty()) {
            for (const auto* c : active_recv_invs) {
                std::string b = c->binder.empty() ? "self" : c->binder;
                auto prev_a = ident_alias_;
                auto prev_t = ident_alias_type_;
                ident_alias_[b] = fn.receiver->name;
                ident_alias_type_[b] = d.receiver_type;
                d.body.push_back(make_contract_check_stmt(*c, "invariant", recv_st->name));
                ident_alias_ = std::move(prev_a);
                ident_alias_type_ = std::move(prev_t);
            }
        }
        for (const auto* c : active_ens) {
            collect_old_exprs(c->cond, d.body);
        }
        for (const auto* c : active_decs) {
            if (!c->cond) continue;
            auto val = lower_expr(c->cond);
            auto zero = make_int_lit_ir(0, val ? val->type : frontend::TypeId::Int64(), c->line, c->col);
            auto cond_ir = make_binary_ir(">=", std::move(val), std::move(zero), frontend::TypeId::Bool(), c->line, c->col);
            d.body.push_back(make_contract_panic_if_false(std::move(cond_ir), "decreases", fn.name, c->source_text + " >= 0", c->line, c->col));
        }

        std::vector<IrStmtPtr> body_stmts = lower_stmt_list(fn.body);

        const bool need_exit_checks = !active_ens.empty() ||
            (fn.receiver && fn.receiver->intent == "mut" && recv_st && !active_recv_invs.empty());
        if (need_exit_checks) {
            auto emit_exit_checks = [&](std::vector<IrStmtPtr>& out_stmts, const std::string& ret_tmp, frontend::TypeId ret_tid) {
                for (const auto* c : active_ens) {
                    auto prev_a = ident_alias_;
                    auto prev_t = ident_alias_type_;
                    if (!c->binder.empty() && !ret_tmp.empty()) {
                        ident_alias_[c->binder] = ret_tmp;
                        ident_alias_type_[c->binder] = ret_tid;
                    }
                    out_stmts.push_back(make_contract_check_stmt(*c, "ensures", fn.name));
                    ident_alias_ = std::move(prev_a);
                    ident_alias_type_ = std::move(prev_t);
                }
                if (fn.receiver && fn.receiver->intent == "mut" && recv_st) {
                    for (const auto* c : active_recv_invs) {
                        std::string b = c->binder.empty() ? "self" : c->binder;
                        auto prev_a = ident_alias_;
                        auto prev_t = ident_alias_type_;
                        ident_alias_[b] = fn.receiver->name;
                        ident_alias_type_[b] = d.receiver_type;
                        out_stmts.push_back(make_contract_check_stmt(*c, "invariant", recv_st->name));
                        ident_alias_ = std::move(prev_a);
                        ident_alias_type_ = std::move(prev_t);
                    }
                }
            };
            const bool is_void_ret = d.return_type.is_void();
            rewrite_returns_with_checks(body_stmts, is_void_ret, d.return_type, emit_exit_checks);
            if (is_void_ret && (body_stmts.empty() || !std::holds_alternative<IrReturn>(body_stmts.back()->node))) {
                emit_exit_checks(body_stmts, "", d.return_type);
            }
        }
        for (auto& bs : body_stmts) d.body.push_back(std::move(bs));
        old_expr_map_.clear();
        ident_alias_.clear();
        ident_alias_type_.clear();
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
                if (p.intent != "mut" && p.intent != "move" &&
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
            if (s && check_ensures_enabled()) {
                if (const auto* fs = std::get_if<frontend::ForStmt>(&s->node); fs && !fs->decreases_clauses.empty()) {
                    std::vector<std::tuple<std::string, std::string, const frontend::ContractClause*>> dec_vars;
                    for (const auto& dc : fs->decreases_clauses) {
                        if (!dc.cond) continue;
                        int id = ++contract_tmp_count_;
                        std::string has_name = std::format("__cfire_dh_{}", id);
                        std::string prev_name = std::format("__cfire_dp_{}", id);
                        auto has_vd = std::make_unique<IrStmt>();
                        has_vd->span = detail::make_span(cur_source_, dc.line, dc.col);
                        has_vd->node = IrVarDecl{has_name, has_name, true, frontend::TypeId::Bool(), std::nullopt, make_bool_lit_ir(false, dc.line, dc.col)};
                        out.push_back(std::move(has_vd));
                        auto prev_vd = std::make_unique<IrStmt>();
                        prev_vd->span = detail::make_span(cur_source_, dc.line, dc.col);
                        prev_vd->node = IrVarDecl{prev_name, prev_name, true, frontend::TypeId::Int64(), std::nullopt, make_int_lit_ir(0, frontend::TypeId::Int64(), dc.line, dc.col)};
                        out.push_back(std::move(prev_vd));
                        dec_vars.emplace_back(std::move(has_name), std::move(prev_name), &dc);
                    }
                    auto ls = lower_stmt(s);
                    if (ls) {
                        if (auto* lf = std::get_if<IrFor>(&ls->node)) {
                            std::vector<IrStmtPtr> top_body_decs;
                            for (const auto& [has_name, prev_name, dc] : dec_vars) {
                                int id = ++contract_tmp_count_;
                                std::string cur_name = std::format("__cfire_dc_{}", id);
                                auto dv_expr = lower_expr(dc->cond);
                                auto dt = (dv_expr && dv_expr->type.is_valid()) ? dv_expr->type : frontend::TypeId::Int64();
                                auto cur_vd = std::make_unique<IrStmt>();
                                cur_vd->span = detail::make_span(cur_source_, dc->line, dc->col);
                                cur_vd->node = IrVarDecl{cur_name, cur_name, false, dt, std::nullopt, std::move(dv_expr)};
                                top_body_decs.push_back(std::move(cur_vd));
                                auto ge0 = make_binary_ir(">=", make_local_ref_ir(cur_name, dt, dc->line, dc->col),
                                    make_int_lit_ir(0, dt, dc->line, dc->col), frontend::TypeId::Bool(), dc->line, dc->col);
                                top_body_decs.push_back(make_contract_panic_if_false(std::move(ge0), "decreases", cur_fn_, dc->source_text + " >= 0", dc->line, dc->col));
                                IrIf strict_if;
                                strict_if.cond = make_local_ref_ir(has_name, frontend::TypeId::Bool(), dc->line, dc->col);
                                auto lt_prev = make_binary_ir("<", make_local_ref_ir(cur_name, dt, dc->line, dc->col),
                                    make_local_ref_ir(prev_name, frontend::TypeId::Int64(), dc->line, dc->col), frontend::TypeId::Bool(), dc->line, dc->col);
                                strict_if.then_body.push_back(make_contract_panic_if_false(std::move(lt_prev), "decreases", cur_fn_, dc->source_text + " (strict decrease)", dc->line, dc->col));
                                auto sif_st = std::make_unique<IrStmt>();
                                sif_st->span = detail::make_span(cur_source_, dc->line, dc->col);
                                sif_st->node = std::move(strict_if);
                                top_body_decs.push_back(std::move(sif_st));
                                auto upd_prev = std::make_unique<IrStmt>();
                                upd_prev->span = detail::make_span(cur_source_, dc->line, dc->col);
                                upd_prev->node = IrAssign{make_local_ref_ir(prev_name, frontend::TypeId::Int64(), dc->line, dc->col), "=",
                                    make_local_ref_ir(cur_name, dt, dc->line, dc->col)};
                                top_body_decs.push_back(std::move(upd_prev));
                                auto upd_has = std::make_unique<IrStmt>();
                                upd_has->span = detail::make_span(cur_source_, dc->line, dc->col);
                                upd_has->node = IrAssign{make_local_ref_ir(has_name, frontend::TypeId::Bool(), dc->line, dc->col), "=",
                                    make_bool_lit_ir(true, dc->line, dc->col)};
                                top_body_decs.push_back(std::move(upd_has));
                            }
                            top_body_decs.insert(top_body_decs.end(), std::make_move_iterator(lf->body.begin()), std::make_move_iterator(lf->body.end()));
                            lf->body = std::move(top_body_decs);
                        }
                        out.push_back(std::move(ls));
                    }
                    continue;
                }
            }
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
                if (auto ait = ident_alias_.find(ex.name); ait != ident_alias_.end()) {
                    if (auto tit = ident_alias_type_.find(ex.name); tit != ident_alias_type_.end() && tit->second.is_valid()) {
                        out->type = tit->second;
                    }
                    out->value_kind = IrValueKind::LValue;
                    return IrLocalRef{ait->second, ait->second, false};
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
                        if (res.canonical_name == "cpp" || is_foreign_qual(res.canonical_name)) {
                            const bool is_c_ns = is_c_qual(res.canonical_name) && !cf_.cpp_qualifiers.contains(res.canonical_name);
                            out->type = frontend::TypeId::Foreign();
                            return IrForeignExpr{ex.name, true, false, nullptr, "", true, is_c_ns};
                        }
                        return IrGlobalRef{ex.name, res.canonical_name, res.package_name};
                    }
                }
                if (ex.name.starts_with("cpp.") || ex.name.starts_with("cpp::")) {
                    out->type = frontend::TypeId::Foreign();
                    return IrForeignExpr{ex.name, true, false, nullptr, "", false, false};
                }
                std::string head = ex.name.substr(0, std::min(ex.name.find('.'), ex.name.find("::")));
                if (is_foreign_qual(head) || is_vendor_alias(head)) {
                    const bool is_c_ns = is_c_qual(head) && !cf_.cpp_qualifiers.contains(head) && head != "cpp";
                    out->type = frontend::TypeId::Foreign();
                    return IrForeignExpr{ex.name, true, false, nullptr, "", false, is_c_ns};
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
                    const frontend::GlobalVarDecl* matched_gv = nullptr;
                    for (const auto& gv : cf_.ast.global_vars) {
                        if (gv.name == ex.name) {
                            if (!matched_gv || cf_.normalize_pkg(gv.package_name) == cf_.normalize_pkg(cur_pkg_)) {
                                matched_gv = &gv;
                                if (cf_.normalize_pkg(gv.package_name) == cf_.normalize_pkg(cur_pkg_)) break;
                            }
                        }
                    }
                    if (matched_gv) {
                        std::string cpp_sym;
                        if (matched_gv->is_stdlib && !matched_gv->package_name.empty()) {
                            cpp_sym = std::format("cfire_std_{}__{}", matched_gv->package_name, frontend::sanitize_cpp_ident(matched_gv->name));
                        } else if (!matched_gv->package_name.empty() && cf_.colliding_gv_names.contains(matched_gv->name)) {
                            cpp_sym = std::format("cfire_pkg_{}__{}", matched_gv->package_name, frontend::sanitize_cpp_ident(matched_gv->name));
                        } else {
                            cpp_sym = frontend::sanitize_cpp_ident(matched_gv->name);
                        }
                        out->value_kind = mut_place ? IrValueKind::MutPlace : IrValueKind::LValue;
                        return IrGlobalRef{ex.name, cpp_sym, matched_gv->package_name};
                    }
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
                    const auto placeholders = frontend::scan_interpolation_placeholders(fs.raw_pattern);
                    if (placeholders.empty() || placeholders.size() != fs.snippets.size()) {
                        fs.parts.push_back(IrFormatString::Part{true, fs.raw_pattern, 0, {}});
                    } else {
                        std::size_t cursor = 0;
                        for (std::size_t i = 0; i < placeholders.size(); ++i) {
                            if (placeholders[i].start_pos > cursor) {
                                fs.parts.push_back(IrFormatString::Part{
                                    true, fs.raw_pattern.substr(cursor, placeholders[i].start_pos - cursor), 0, {}});
                            }
                            fs.parts.push_back(IrFormatString::Part{
                                false, {}, i, placeholders[i].fmt_spec});
                            cursor = placeholders[i].end_pos + 1;
                        }
                        if (cursor < fs.raw_pattern.size()) {
                            fs.parts.push_back(IrFormatString::Part{true, fs.raw_pattern.substr(cursor), 0, {}});
                        }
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
                        std::string rpkg = resolve_local_pkg_alias(oid->name);
                        if (rpkg.empty() && cf_.local_package_names.contains(oid->name)) rpkg = oid->name;
                        if (!rpkg.empty()) {
                            std::string std_en = std::format("cfire_std_{}__{}", rpkg, en);
                            std::string pkg_en = std::format("cfire_pkg_{}__{}", rpkg, en);
                            if (cf_.enums.contains(std_en)) qname = std_en;
                            else if (cf_.enums.contains(pkg_en)) qname = pkg_en;
                        }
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
                        std::string rpkg = resolve_local_pkg_alias(pid->name);
                        if (rpkg.empty() && cf_.local_package_names.contains(pid->name)) rpkg = pid->name;
                        if (!rpkg.empty()) {
                            std::string std_en = std::format("cfire_std_{}__{}", rpkg, inner_mem->field);
                            std::string pkg_en = std::format("cfire_pkg_{}__{}", rpkg, inner_mem->field);
                            if (cf_.enums.contains(std_en)) {
                                ensure_enum_variant_type(out->type, std_en);
                                return IrEnumVariantRef{std_en, ex.field, false};
                            }
                            if (cf_.enums.contains(pkg_en)) {
                                ensure_enum_variant_type(out->type, pkg_en);
                                return IrEnumVariantRef{pkg_en, ex.field, false};
                            }
                        }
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
                    bool is_c_obj = false;
                    if (const auto* fe = std::get_if<IrForeignExpr>(&fa.object->node)) {
                        is_c_obj = fe->is_c_import;
                    }
                    out->type = frontend::TypeId::Foreign();
                    return IrForeignExpr{ex.field, false, true, std::move(fa.object), ex.field, ex.is_namespace, is_c_obj};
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
                if (!in_inv_checker_ && sdef && sdef->type_params.empty() && check_invariants_enabled()) {
                    auto cit = inv_checker_syms_.find(sdef->name);
                    if (cit != inv_checker_syms_.end()) {
                        auto inner_expr = std::make_unique<IrExpr>();
                        inner_expr->span = out->span;
                        inner_expr->type = out->type;
                        inner_expr->value_kind = IrValueKind::RValue;
                        inner_expr->ast_expr = e;
                        inner_expr->node = std::move(sl);
                        IrFnCall fc;
                        fc.callee_name = cit->second;
                        fc.cpp_symbol = cit->second;
                        fc.args.push_back(IrFnCall::Arg{"", "move", std::move(inner_expr), false, false});
                        return fc;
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
            } else if constexpr (std::is_same_v<T, frontend::OldExpr>) {
                if (auto it = old_expr_map_.find(&ex); it != old_expr_map_.end()) {
                    if (ex.resolved_type_id != 0) out->type = frontend::TypeId{ex.resolved_type_id};
                    out->value_kind = IrValueKind::LValue;
                    return IrLocalRef{it->second, it->second, false};
                }
                return lower_expr(ex.inner) ? std::move(lower_expr(ex.inner)->node) : IrExprVariant{IrDiscardRef{}};
            } else if constexpr (std::is_same_v<T, frontend::QuantifierExpr>) {
                out->type = frontend::TypeId::Bool();
                int qid = ++contract_tmp_count_;
                std::string ok_var = std::format("__cfire_q_ok_{}", qid);
                std::string idx_var = frontend::sanitize_cpp_ident(ex.var_name);
                frontend::TypeId idx_tid = ex.resolved_var_type_id != 0 ? frontend::TypeId{ex.resolved_var_type_id} : frontend::TypeId::Int64();

                IrMatchExpr me;
                me.kind = IrMatchKind::Bool;
                me.target = make_bool_lit_ir(true, ex.line, ex.col);
                me.target_type = frontend::TypeId::Bool();
                me.result_type = frontend::TypeId::Bool();

                IrMatchArm true_arm;
                true_arm.line = ex.line;
                IrMatchPattern true_pat;
                true_pat.literal_val = "true";
                true_pat.line = ex.line;
                true_arm.patterns.push_back(std::move(true_pat));
                const auto qspan = detail::make_span(cur_source_, ex.line, ex.col);

                auto init_ok = std::make_unique<IrStmt>();
                init_ok->span = qspan;
                init_ok->node = IrVarDecl{ok_var, ok_var, true, frontend::TypeId::Bool(), std::nullopt, make_bool_lit_ir(ex.is_forall, ex.line, ex.col)};
                true_arm.body.push_back(std::move(init_ok));

                IrFor qfor;
                qfor.kind = IrForKind::Range;
                qfor.item_var = ex.var_name;
                qfor.item_cpp_var = idx_var;
                qfor.index_type = idx_tid;
                qfor.item_type = idx_tid;
                qfor.range_inclusive = ex.inclusive;
                qfor.iter_expr = lower_expr(ex.start);
                qfor.range_end = lower_expr(ex.end);

                push_scope();
                scope_stack_.back().insert(ex.var_name);
                auto qcond = lower_expr(ex.body);
                pop_scope();
                if (ex.is_forall) {
                    auto neg = std::make_unique<IrExpr>();
                    neg->span = qspan;
                    neg->type = frontend::TypeId::Bool();
                    neg->node = IrUnary{"!", std::move(qcond)};
                    qcond = std::move(neg);
                }
                IrIf qif;
                qif.cond = std::move(qcond);
                auto set_ok = std::make_unique<IrStmt>();
                set_ok->span = qspan;
                set_ok->node = IrAssign{make_local_ref_ir(ok_var, frontend::TypeId::Bool(), ex.line, ex.col), "=", make_bool_lit_ir(!ex.is_forall, ex.line, ex.col)};
                qif.then_body.push_back(std::move(set_ok));
                auto brk = std::make_unique<IrStmt>();
                brk->span = qspan;
                brk->node = IrBreak{};
                qif.then_body.push_back(std::move(brk));
                auto qif_st = std::make_unique<IrStmt>();
                qif_st->span = qspan;
                qif_st->node = std::move(qif);
                qfor.body.push_back(std::move(qif_st));

                auto qfor_st = std::make_unique<IrStmt>();
                qfor_st->span = qspan;
                qfor_st->node = std::move(qfor);
                true_arm.body.push_back(std::move(qfor_st));

                auto ret_ok = std::make_unique<IrStmt>();
                ret_ok->span = qspan;
                ret_ok->node = IrExprStmt{make_local_ref_ir(ok_var, frontend::TypeId::Bool(), ex.line, ex.col)};
                true_arm.body.push_back(std::move(ret_ok));
                me.arms.push_back(std::move(true_arm));

                IrMatchArm false_arm;
                false_arm.line = ex.line;
                IrMatchPattern false_pat;
                false_pat.variant_name = "_";
                false_pat.line = ex.line;
                false_arm.patterns.push_back(std::move(false_pat));
                auto ret_f = std::make_unique<IrStmt>();
                ret_f->span = qspan;
                ret_f->node = IrExprStmt{make_bool_lit_ir(true, ex.line, ex.col)};
                false_arm.body.push_back(std::move(ret_f));
                me.arms.push_back(std::move(false_arm));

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
            args.push_back(lower_expr(a.value, a.intent == "mut"));
        }
        return args;
    }

    template <typename ArgT>
    [[nodiscard]] auto build_normalized_call_args(
        const frontend::FnDecl* sig,
        const frontend::CallExpr& call,
        std::optional<IrClosureExpr>& out_block_arg
    ) -> std::vector<ArgT> {
        std::vector<ArgT> out;
        if (!sig) {
            for (std::size_t i = 0; i < call.args.size(); ++i) {
                const auto& a = call.args[i];
                auto val = lower_expr(a.value, a.intent == "mut");
                const bool coll = val && val->type.is_valid() &&
                    cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                    call_param_expects_slice(call, i, a.label);
                out.push_back({a.label, a.intent, std::move(val), coll, false});
            }
            if (call.block_arg) out_block_arg = lower_closure_expr(*call.block_arg);
            return out;
        }

        const bool has_variadic = !sig->params.empty() && sig->params.back().is_variadic;
        const std::size_t fixed_count = has_variadic ? (sig->params.size() - 1) : sig->params.size();
        std::vector<std::optional<ArgT>> slots(fixed_count);
        std::vector<IrExprPtr> var_elems;

        auto param_expects_slice = [](const frontend::ParamDecl& p) -> bool {
            return p.type.is_slice || (p.type.is_optional && p.type.elem_type && p.type.elem_type->is_slice);
        };
        auto param_expects_bytes = [](const frontend::ParamDecl& p) -> bool {
            return p.intent != "mut" && p.intent != "move" &&
                   p.type.is_slice && p.type.elem_type &&
                   (p.type.elem_type->name == "byte" || p.type.elem_type->name == "u8");
        };
        auto expr_is_str_like = [&](const IrExprPtr& val) -> bool {
            if (!val || !val->type.is_valid()) return false;
            const auto& td = cf_.type_table.get(val->type);
            if (td.kind == frontend::TypeKind::Str) return true;
            if (td.kind == frontend::TypeKind::Borrow && td.elem_type.is_valid()) {
                return cf_.type_table.get(td.elem_type).kind == frontend::TypeKind::Str;
            }
            return false;
        };
        auto make_arg_entry = [&](const frontend::ParamDecl& p, const std::string& label, const std::string& intent, IrExprPtr val) -> ArgT {
            if (sig->is_stdlib && p.intent != "mut" &&
                !p.type.is_slice && !p.type.is_optional && p.type.name == "str" &&
                val && val->type.is_valid() && cf_.type_table.to_string(val->type) == "path" &&
                (sig->package_name == "core:fs" || sig->package_name == "fs" ||
                 p.name == "path" || p.name.ends_with("path") ||
                 p.name == "file" || p.name == "dir")) {
                auto str_node = std::make_unique<IrExpr>();
                str_node->span = val->span;
                str_node->type = frontend::TypeId::Str();
                IrMethodCall mc;
                mc.method_name = "string";
                mc.cpp_symbol = "string";
                mc.receiver = std::move(val);
                mc.is_user_method = false;
                str_node->node = std::move(mc);
                val = std::move(str_node);
            }
            const bool coll = val && val->type.is_valid() &&
                cf_.type_table.get(val->type).kind == frontend::TypeKind::SeqView &&
                param_expects_slice(p);
            const bool wbytes = sig->is_stdlib && param_expects_bytes(p) && expr_is_str_like(val);
            return ArgT{label, intent, std::move(val), coll, wbytes};
        };

        std::size_t next_pos = 0;
        for (const auto& a : call.args) {
            const bool is_mut = (a.intent == "mut");
            auto val = lower_expr(a.value, is_mut);
            if (!a.label.empty()) {
                for (std::size_t k = 0; k < fixed_count; ++k) {
                    if (sig->params[k].name == a.label) {
                        slots[k] = make_arg_entry(sig->params[k], a.label, a.intent, std::move(val));
                        break;
                    }
                }
                continue;
            }
            while (next_pos < fixed_count && slots[next_pos].has_value()) ++next_pos;
            if (next_pos < fixed_count) {
                std::size_t k = next_pos++;
                slots[k] = make_arg_entry(sig->params[k], a.label, a.intent, std::move(val));
            } else if (has_variadic) {
                var_elems.push_back(std::move(val));
            }
        }

        bool consumed_block_into_slot = false;
        if (call.block_arg) {
            for (std::size_t k = 0; k < fixed_count; ++k) {
                if (!slots[k].has_value() && sig->params[k].type.is_fn) {
                    bool has_default_after = false;
                    for (std::size_t j = k + 1; j < fixed_count; ++j) {
                        if (!slots[j].has_value() && sig->params[j].default_val) {
                            has_default_after = true;
                            break;
                        }
                    }
                    if (has_default_after) {
                        auto cl = lower_closure_expr(*call.block_arg);
                        frontend::TypeId ftid = resolve_typeref_in_pkg(sig->params[k].type, sig->package_name);
                        auto cl_expr = std::make_unique<IrExpr>();
                        cl_expr->node = std::move(cl);
                        cl_expr->type = ftid;
                        cl_expr->span = make_span(cur_source_, call.callee ? call.callee->line : 1, 1);
                        slots[k] = ArgT{sig->params[k].name, sig->params[k].intent, std::move(cl_expr), false, false};
                        consumed_block_into_slot = true;
                    }
                    break;
                }
            }
        }

        for (std::size_t k = 0; k < fixed_count; ++k) {
            if (!slots[k].has_value() && sig->params[k].default_val) {
                std::string saved_pkg = cur_pkg_;
                cur_pkg_ = sig->package_name;
                auto dval = lower_expr(sig->params[k].default_val, false);
                cur_pkg_ = std::move(saved_pkg);
                slots[k] = make_arg_entry(sig->params[k], sig->params[k].name, sig->params[k].intent, std::move(dval));
            }
        }

        for (std::size_t k = 0; k < fixed_count; ++k) {
            if (slots[k].has_value()) {
                out.push_back(std::move(*slots[k]));
            }
        }

        if (has_variadic) {
            const auto& vp = sig->params.back();
            const bool str_fmt = (vp.type.name == "Formattable" || vp.type.name == "any");
            frontend::TypeRef elem_tr = vp.type;
            if (str_fmt) {
                elem_tr = frontend::TypeRef{};
                elem_tr.name = "str";
                elem_tr.raw_name = "str";
            }
            frontend::TypeId elem_tid = resolve_typeref_in_pkg(elem_tr, sig->package_name);
            if (!elem_tid.is_valid() || elem_tid.is_unknown()) elem_tid = frontend::TypeId::Str();
            frontend::TypeId slice_tid = cf_.type_table.make_slice(elem_tid);
            if (str_fmt) {
                for (auto& ve : var_elems) {
                    IrSpan vspan = ve ? ve->span : make_span(cur_source_, call.callee ? call.callee->line : 1, 1);
                    IrBuiltinCall sc;
                    sc.op = IrBuiltinOp::StrCast;
                    sc.op_name = "str";
                    sc.args.push_back(std::move(ve));
                    sc.arg_intents.push_back("in");
                    auto ve_new = std::make_unique<IrExpr>();
                    ve_new->node = std::move(sc);
                    ve_new->type = frontend::TypeId::Str();
                    ve_new->span = vspan;
                    ve = std::move(ve_new);
                }
            }
            IrArrayLit arr;
            arr.elements = std::move(var_elems);
            arr.elem_type = elem_tid;
            IrSpan arr_span = make_span(cur_source_, call.callee ? call.callee->line : 1, 1);
            auto arr_expr = std::make_unique<IrExpr>();
            arr_expr->node = std::move(arr);
            arr_expr->type = slice_tid;
            arr_expr->span = arr_span;
            out.push_back(ArgT{vp.name, vp.intent, std::move(arr_expr), false, false});
        }

        if (call.block_arg && !consumed_block_into_slot) {
            out_block_arg = lower_closure_expr(*call.block_arg);
        }
        return out;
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
                if ((id->name == "embed_str" || id->name == "embed_bytes") && call.args.size() == 1 && call.args[0].value) {
                    if (const auto* lit = std::get_if<frontend::LiteralExpr>(&call.args[0].value->node);
                        lit && (lit->kind == frontend::TokenKind::String || lit->kind == frontend::TokenKind::RawString)) {
                        std::string decoded;
                        if (lit->kind == frontend::TokenKind::RawString) {
                            decoded = lit->value;
                        } else {
                            for (std::size_t pi = 0; pi < lit->value.size(); ++pi) {
                                if (lit->value[pi] == '\\' && pi + 1 < lit->value.size()) {
                                    char nc = lit->value[++pi];
                                    if (nc == '\\') decoded.push_back('\\');
                                    else if (nc == '"') decoded.push_back('"');
                                    else if (nc == '/') decoded.push_back('/');
                                    else { decoded.push_back('\\'); decoded.push_back(nc); }
                                } else {
                                    decoded.push_back(lit->value[pi]);
                                }
                            }
                        }
                        std::filesystem::path ep(decoded);
                        if (ep.is_relative() && !cur_source_.empty()) {
                            ep = std::filesystem::path(cur_source_).parent_path() / ep;
                        }
                        std::string raw_bytes;
                        if (std::ifstream ifs(ep, std::ios::binary | std::ios::ate); ifs) {
                            const auto sz = ifs.tellg();
                            if (sz > 0) {
                                raw_bytes.resize(static_cast<std::size_t>(sz));
                                ifs.seekg(0, std::ios::beg);
                                ifs.read(raw_bytes.data(), sz);
                            }
                        }
                        static constexpr char kHex[] = "0123456789abcdef";
                        std::string esc;
                        esc.reserve(raw_bytes.size() * 2 + 8);
                        for (unsigned char uc : raw_bytes) {
                            if (uc == '\\') esc += "\\\\";
                            else if (uc == '"') esc += "\\\"";
                            else if (uc >= 0x20u && uc <= 0x7Eu) esc.push_back(static_cast<char>(uc));
                            else {
                                esc += "\\x";
                                esc.push_back(kHex[(uc >> 4) & 0xFu]);
                                esc.push_back(kHex[uc & 0xFu]);
                            }
                        }
                        IrLiteral str_lit;
                        str_lit.kind = frontend::TokenKind::String;
                        str_lit.value = std::move(esc);
                        if (id->name == "embed_str") {
                            ensure_type(frontend::TypeId::Str());
                            return str_lit;
                        }
                        const frontend::TypeId byte_slice_t = cf_.type_table.make_slice(frontend::TypeId::Byte());
                        ensure_type(byte_slice_t);
                        auto lit_expr = std::make_unique<IrExpr>();
                        lit_expr->node = std::move(str_lit);
                        lit_expr->type = frontend::TypeId::Str();
                        lit_expr->span = make_span(cur_source_, call.callee ? call.callee->line : 1, 1);
                        IrBuiltinCall bc;
                        bc.op = IrBuiltinOp::ByteSliceCast;
                        bc.op_name = "[]byte";
                        bc.args.push_back(std::move(lit_expr));
                        bc.arg_intents.push_back("");
                        return bc;
                    }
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
            {
                std::string head = id->name.substr(0, std::min(id->name.find('.'), id->name.find("::")));
                if (id->name.starts_with("cpp.") || id->name.starts_with("cpp::") ||
                    is_foreign_qual(head) || is_vendor_alias(head)) {
                    ensure_type(frontend::TypeId::Foreign());
                    const bool is_c_imp = !id->name.starts_with("cpp.") && !id->name.starts_with("cpp::") &&
                        is_c_qual(head) && !cf_.cpp_qualifiers.contains(head);
                    const bool is_v = !id->name.starts_with("cpp.") && !id->name.starts_with("cpp::") &&
                        !is_foreign_qual(head);
                    return lower_foreign_call(id->name, call, is_v, is_c_imp);
                }
            }
            if (call.callee) {
                if (auto lowered_callee = lower_expr(call.callee)) {
                    if (std::holds_alternative<IrLocalRef>(lowered_callee->node) &&
                        lowered_callee->type.is_valid() &&
                        cf_.type_table.get(lowered_callee->type).kind == frontend::TypeKind::Function) {
                        IrClosureCall cc;
                        cc.callee = std::move(lowered_callee);
                        for (const auto& a : call.args) {
                            cc.args.push_back({a.intent, lower_expr(a.value, a.intent == "mut")});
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
            const frontend::FnDecl* target_sig = nullptr;
            if (id->resolution && !id->resolution->package_name.empty()) {
                target_sig = find_fn_sig(id->resolution->package_name, id->name);
            }
            if (!target_sig) {
                target_sig = find_fn_sig(cur_pkg_, id->name);
            }
            if (target_sig && (target_sig->is_extern_c || target_sig->is_stdlib)) {
                fc.cpp_symbol = emitted_fn_symbol(*target_sig);
                fc.package_name = target_sig->package_name;
            } else if (id->resolution && id->resolution->kind == frontend::SymbolKind::Function &&
                       !id->resolution->canonical_name.empty()) {
                fc.cpp_symbol = id->resolution->canonical_name;
            } else if (!cur_pkg_.empty() && cf_.colliding_fn_names.contains(id->name) &&
                       cf_.fn_sigs.contains(cur_pkg_ + "." + id->name)) {
                fc.cpp_symbol = std::format("cfire_pkg_{}__{}", cur_pkg_, frontend::sanitize_cpp_ident(id->name));
            } else {
                fc.cpp_symbol = frontend::sanitize_cpp_ident(id->name);
            }
            fc.args = build_normalized_call_args<IrFnCall::Arg>(target_sig, call, fc.block_arg);
            return fc;
        }

        if (const auto* mem = call.callee ? std::get_if<frontend::MemberExpr>(&call.callee->node) : nullptr) {
            const auto* oid = mem->object ? std::get_if<frontend::IdentExpr>(&mem->object->node) : nullptr;
            if (oid) {
                if (!is_local(oid->name) && oid->name == "abi") {
                    IrFnCall fc;
                    fc.callee_name = "abi." + mem->field;
                    fc.package_name = "abi";
                    if (mem->field == "error" && call.args.empty()) {
                        fc.cpp_symbol = "cfire::abi::empty_error";
                        return fc;
                    }
                    fc.cpp_symbol = std::format("cfire::abi::{}",
                        (mem->field == "str_view") ? std::string_view("view") : std::string_view(mem->field));
                    fc.type_args = call.type_args;
                    fc.args = build_normalized_call_args<IrFnCall::Arg>(nullptr, call, fc.block_arg);
                    return fc;
                }
                if (!is_local(oid->name) && (is_foreign_qual(oid->name) || is_vendor_alias(oid->name))) {
                    ensure_type(frontend::TypeId::Foreign());
                    const bool is_c_imp = is_c_qual(oid->name) && !cf_.cpp_qualifiers.contains(oid->name) && oid->name != "cpp";
                    const bool is_v = !is_foreign_qual(oid->name) && oid->name != "cpp";
                    return lower_foreign_call(oid->name + "." + mem->field, call, is_v, is_c_imp);
                }
            }
            {
                auto lookup_static_ir = [&](const std::string& owner_in, const std::string& pkg_hint) -> const frontend::FnDecl* {
                    if (owner_in.empty()) return nullptr;
                    auto try_k = [&](const std::string& base) -> const frontend::FnDecl* {
                        if (auto it = cf_.static_methods.find(base + "::" + mem->field); it != cf_.static_methods.end()) {
                            return &it->second;
                        }
                        return nullptr;
                    };
                    if (!pkg_hint.empty()) {
                        for (const std::string& c : {
                                 pkg_hint + "." + owner_in,
                                 std::format("cfire_std_{}__{}", pkg_hint, owner_in),
                                 std::format("cfire_pkg_{}__{}", pkg_hint, owner_in)}) {
                            if (const auto* r = try_k(c)) return r;
                        }
                    }
                    if (const auto* r = try_k(owner_in)) return r;
                    if (!cur_pkg_.empty()) {
                        for (const std::string& c : {
                                 cur_pkg_ + "." + owner_in,
                                 std::format("cfire_std_{}__{}", cur_pkg_, owner_in),
                                 std::format("cfire_pkg_{}__{}", cur_pkg_, owner_in)}) {
                            if (const auto* r = try_k(c)) return r;
                        }
                    }
                    return nullptr;
                };
                const frontend::FnDecl* static_sig = nullptr;
                std::vector<frontend::TypeRef> extra_targs;
                if (oid && !is_local(oid->name)) {
                    static_sig = lookup_static_ir(oid->name, "");
                } else if (const auto* sm = mem->object ? std::get_if<frontend::MemberExpr>(&mem->object->node) : nullptr) {
                    if (const auto* pid = sm->object ? std::get_if<frontend::IdentExpr>(&sm->object->node) : nullptr;
                        pid && !is_local(pid->name)) {
                        std::string rpkg = resolve_local_pkg_alias(pid->name);
                        if (rpkg.empty()) rpkg = resolve_core_ns(pid->name);
                        static_sig = lookup_static_ir(sm->field, rpkg.empty() ? pid->name : rpkg);
                    }
                } else if (const auto* ix = mem->object ? std::get_if<frontend::IndexExpr>(&mem->object->node) : nullptr) {
                    if (const auto* tid = ix->object ? std::get_if<frontend::IdentExpr>(&ix->object->node) : nullptr;
                        tid && !is_local(tid->name)) {
                        static_sig = lookup_static_ir(tid->name, "");
                    } else if (const auto* tmem = ix->object ? std::get_if<frontend::MemberExpr>(&ix->object->node) : nullptr) {
                        if (const auto* pid = tmem->object ? std::get_if<frontend::IdentExpr>(&tmem->object->node) : nullptr;
                            pid && !is_local(pid->name)) {
                            std::string rpkg = resolve_local_pkg_alias(pid->name);
                            if (rpkg.empty()) rpkg = resolve_core_ns(pid->name);
                            static_sig = lookup_static_ir(tmem->field, rpkg.empty() ? pid->name : rpkg);
                        }
                    }
                    if (static_sig && ix->index) {
                        if (const auto* iid = std::get_if<frontend::IdentExpr>(&ix->index->node)) {
                            extra_targs.push_back(frontend::TypeRef{iid->name, iid->name});
                        }
                    }
                }
                if (static_sig) {
                    IrFnCall fc;
                    fc.callee_name = static_sig->ctor_type + "." + static_sig->name;
                    fc.package_name = static_sig->package_name;
                    fc.cpp_symbol = emitted_fn_symbol(*static_sig);
                    fc.type_args = std::move(extra_targs);
                    for (const auto& ta : call.type_args) fc.type_args.push_back(ta);
                    fc.args = build_normalized_call_args<IrFnCall::Arg>(static_sig, call, fc.block_arg);
                    return fc;
                }
            }
            if (oid) {
                if (cf_.enums.contains(oid->name)) {
                    IrEnumVariantCtor ev;
                    ev.enum_name = oid->name;
                    ev.variant_name = mem->field;
                    ev.is_static_factory = (mem->field == "from_i32" || mem->field == "from_i64" || mem->field == "from_string");
                    ev.args = lower_call_args_generic(call);
                    return ev;
                }
                std::string resolved_local_pkg;
                if (mem->resolution && mem->resolution->kind == frontend::SymbolKind::Function &&
                    !mem->resolution->package_name.empty() &&
                    cf_.local_package_names.contains(mem->resolution->package_name)) {
                    resolved_local_pkg = mem->resolution->package_name;
                } else if (!is_local(oid->name)) {
                    if (auto aliased = resolve_local_pkg_alias(oid->name);
                        !aliased.empty() && cf_.local_package_names.contains(aliased)) {
                        resolved_local_pkg = std::move(aliased);
                    } else if (cf_.local_package_names.contains(oid->name)) {
                        resolved_local_pkg = oid->name;
                    }
                }
                if (!resolved_local_pkg.empty()) {
                    if (resolved_local_pkg == "core_cli" && (mem->field == "parse" || mem->field == "try_parse") && call.type_args.size() == 1) {
                        IrBuiltinCall bc;
                        bc.op = (mem->field == "parse") ? IrBuiltinOp::CliParse : IrBuiltinOp::CliTryParse;
                        bc.op_name = mem->field;
                        bc.type_args = call.type_args;
                        bc.args = lower_call_args_generic(call);
                        for (const auto& a : call.args) bc.arg_intents.push_back(a.intent);
                        return bc;
                    }
                    const frontend::FnDecl* target_sig = find_fn_sig(resolved_local_pkg, mem->field);
                    IrFnCall fc;
                    fc.callee_name = mem->field;
                    fc.package_name = resolved_local_pkg;
                    if (target_sig && (target_sig->is_extern_c || target_sig->is_stdlib)) {
                        fc.cpp_symbol = emitted_fn_symbol(*target_sig);
                    } else if (mem->resolution && !mem->resolution->canonical_name.empty()) {
                        fc.cpp_symbol = mem->resolution->canonical_name;
                    } else if (target_sig) {
                        fc.cpp_symbol = emitted_fn_symbol(*target_sig);
                    } else {
                        fc.cpp_symbol = std::format("cfire_pkg_{}__{}", resolved_local_pkg, frontend::sanitize_cpp_ident(mem->field));
                    }
                    fc.type_args = call.type_args;
                    fc.args = build_normalized_call_args<IrFnCall::Arg>(target_sig, call, fc.block_arg);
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
                    fc.args = build_normalized_call_args<IrFnCall::Arg>(nullptr, call, fc.block_arg);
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
                    fc.args = build_normalized_call_args<IrFnCall::Arg>(nullptr, call, fc.block_arg);
                    return fc;
                }
            }
            if (mem->resolution && mem->resolution->kind == frontend::SymbolKind::Function) {
                const frontend::FnDecl* target_sig = find_fn_sig(mem->resolution->package_name, mem->field);
                IrFnCall fc;
                fc.callee_name = mem->field;
                fc.package_name = mem->resolution->package_name;
                fc.cpp_symbol = (target_sig && (target_sig->is_extern_c || target_sig->is_stdlib))
                    ? emitted_fn_symbol(*target_sig)
                    : mem->resolution->canonical_name;
                fc.type_args = call.type_args;
                fc.args = build_normalized_call_args<IrFnCall::Arg>(target_sig, call, fc.block_arg);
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
                if ((oid->name == "str" && (mem->field == "join" || mem->field == "from_utf8" || mem->field == "from_utf8_lossy" || mem->field == "from_bytes_unchecked")) ||
                    (oid->name == "char" && mem->field == "from_u32")) {
                    if (oid->name == "str" && mem->field == "from_utf8") ensure_type(cf_.type_table.make_fallible(frontend::TypeId::Str()));
                    else if (oid->name == "str" && (mem->field == "from_utf8_lossy" || mem->field == "from_bytes_unchecked" || mem->field == "join")) ensure_type(frontend::TypeId::Str());
                    else ensure_type(cf_.type_table.make_optional(frontend::TypeId::Char()));
                    IrFnCall fc;
                    fc.callee_name = oid->name + "." + mem->field;
                    fc.is_stdlib_fn = true;
                    fc.stdlib_ns = oid->name;
                    fc.cpp_symbol = (oid->name == "str" && mem->field == "join")
                        ? std::string("cfire::bm::join")
                        : std::format("cfire::{}_{}", oid->name, mem->field);
                    for (const auto& a : call.args) {
                        fc.args.push_back({a.label, a.intent, lower_expr(a.value, a.intent == "mut"), false});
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
                const frontend::FnDecl* msig = find_method_sig(*mem);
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
                mc.args = build_normalized_call_args<IrMethodCall::Arg>(msig, call, mc.block_arg);
                return mc;
            }
            // Fallback method call (stdlib container/handle methods, etc.)
            const frontend::FnDecl* msig = is_usr_m ? find_method_sig(*mem) : nullptr;
            IrMethodCall mc;
            mc.method_name = mem->field;
            mc.cpp_symbol = mem->field;
            mc.receiver = std::move(recv);
            mc.mut_receiver = mut_recv;
            mc.is_user_method = is_usr_m;
            mc.type_args = call.type_args;
            mc.args = build_normalized_call_args<IrMethodCall::Arg>(msig, call, mc.block_arg);
            return mc;
        }

        IrClosureCall cc;
        cc.callee = lower_expr(call.callee);
        for (const auto& a : call.args) {
            cc.args.push_back({a.intent, lower_expr(a.value, a.intent == "mut")});
        }
        if (call.block_arg) cc.block_arg = lower_closure_expr(*call.block_arg);
        return cc;
    }

    [[nodiscard]] auto lower_foreign_call(std::string raw_callee, const frontend::CallExpr& call, bool is_vendor, bool is_c_import = false) -> IrForeignCall {
        IrForeignCall fc;
        fc.raw_callee_cpp = std::move(raw_callee);
        fc.raw_callee = lower_expr(call.callee);
        fc.type_args = call.type_args;
        fc.is_vendor = is_vendor;
        fc.is_c_import = is_c_import;
        if (is_c_import) {
            std::string fn_name = fc.raw_callee_cpp;
            if (auto p = fn_name.rfind("::"); p != std::string::npos) fn_name = fn_name.substr(p + 2);
            else if (auto d = fn_name.rfind('.'); d != std::string::npos) fn_name = fn_name.substr(d + 1);
            if (auto it = cf_.cpp_fn_params.find(fc.raw_callee_cpp); it != cf_.cpp_fn_params.end()) {
                fc.cpp_param_types = it->second;
            } else if (auto it2 = cf_.cpp_fn_params.find(fn_name); it2 != cf_.cpp_fn_params.end()) {
                fc.cpp_param_types = it2->second;
            }
            if (auto rit = cf_.cpp_fn_returns.find(fc.raw_callee_cpp); rit != cf_.cpp_fn_returns.end()) {
                fc.c_return_type = rit->second;
            } else if (auto rit2 = cf_.cpp_fn_returns.find(fn_name); rit2 != cf_.cpp_fn_returns.end()) {
                fc.c_return_type = rit2->second;
            }
        }
        for (const auto& a : call.args) {
            fc.args.push_back({a.intent, a.label, lower_expr(a.value, a.intent == "mut")});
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
            if (!call.make_from_value) {
                const frontend::TypeRef& inner_tr = ta.elem_type ? *ta.elem_type : (!ta.type_args.empty() ? ta.type_args[0] : ta);
                std::string leaf = inner_tr.name;
                if (auto d = leaf.rfind('.'); d != std::string::npos) leaf = leaf.substr(d + 1);
                if (auto c = leaf.rfind("::"); c != std::string::npos) leaf = leaf.substr(c + 2);
                const frontend::FnDecl* ctor_sig = nullptr;
                for (const auto& k : {
                         !cur_pkg_.empty() ? cur_pkg_ + ".cfire_ctor_" + leaf : std::string(),
                         std::string("cfire_ctor_") + leaf}) {
                    if (k.empty()) continue;
                    if (auto it = cf_.fn_sigs.find(k); it != cf_.fn_sigs.end()) {
                        ctor_sig = &it->second;
                        break;
                    }
                }
                if (ctor_sig) {
                    mk.cpp_ctor_symbol = emitted_fn_symbol(*ctor_sig);
                }
            }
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
            else {
                std::string full = ta.name;
                for (auto p = full.find("::"); p != std::string::npos; p = full.find("::")) full.replace(p, 2, ".");
                std::string pkg;
                if (auto d = full.rfind('.'); d != std::string::npos) {
                    std::string q = full.substr(0, d);
                    pkg = resolve_local_pkg_alias(q);
                    if (pkg.empty()) pkg = resolve_core_ns(q);
                }
                const frontend::FnDecl* ctor_sig = nullptr;
                for (const auto& k : {
                         !pkg.empty() ? pkg + ".cfire_ctor_" + leaf : std::string(),
                         !pkg.empty() ? pkg + ".cfire_ctor_" + std::format("cfire_std_{}__{}", pkg, leaf) : std::string(),
                         !pkg.empty() ? pkg + ".cfire_ctor_" + std::format("cfire_pkg_{}__{}", pkg, leaf) : std::string(),
                         !cur_pkg_.empty() ? cur_pkg_ + ".cfire_ctor_" + leaf : std::string(),
                         std::string("cfire_ctor_") + leaf,
                         std::string("cfire_ctor_") + full}) {
                    if (k.empty()) continue;
                    if (auto it = cf_.fn_sigs.find(k); it != cf_.fn_sigs.end()) {
                        ctor_sig = &it->second;
                        break;
                    }
                }
                if (ctor_sig) {
                    mk.kind = IrMakeKind::UserCtor;
                    mk.cpp_ctor_symbol = emitted_fn_symbol(*ctor_sig);
                } else {
                    mk.kind = IrMakeKind::StdlibCtor;
                }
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
            mk.args.push_back({a.label, a.intent, lower_expr(a.value, a.intent == "mut")});
        }
        return mk;
    }

    // --- Tier 1 Contracts & Auto-Fuzz Helpers ---
    [[nodiscard]] auto check_requires_enabled() const noexcept -> bool {
        return contracts_mode_ != "off";
    }
    [[nodiscard]] auto check_invariants_enabled() const noexcept -> bool {
        return contracts_mode_ == "requires-invariant" || contracts_mode_ == "observe" || contracts_mode_ == "enforce";
    }
    [[nodiscard]] auto check_ensures_enabled() const noexcept -> bool {
        return contracts_mode_ == "observe" || contracts_mode_ == "enforce";
    }
    [[nodiscard]] auto allow_quantifiers() const noexcept -> bool {
        return contracts_mode_ == "observe" || contracts_mode_ == "enforce";
    }
    [[nodiscard]] auto is_observe_mode() const noexcept -> bool {
        return contracts_mode_ == "observe";
    }

    [[nodiscard]] static auto expr_has_quantifier(const frontend::ExprPtr& e) -> bool {
        bool found = false;
        frontend::visit_expr_tree(e, [&](const frontend::ExprPtr& node) -> bool {
            if (node && std::holds_alternative<frontend::QuantifierExpr>(node->node)) {
                found = true;
                return false;
            }
            return !found;
        });
        return found;
    }

    [[nodiscard]] auto make_bool_lit_ir(bool v, int line, int col) const -> IrExprPtr {
        auto ex = std::make_unique<IrExpr>();
        ex->span = detail::make_span(cur_source_, line, col);
        ex->type = frontend::TypeId::Bool();
        ex->node = IrLiteral{v ? frontend::TokenKind::KwTrue : frontend::TokenKind::KwFalse, v ? "true" : "false"};
        return ex;
    }

    [[nodiscard]] auto make_int_lit_ir(std::int64_t v, frontend::TypeId tid, int line, int col) const -> IrExprPtr {
        auto ex = std::make_unique<IrExpr>();
        ex->span = detail::make_span(cur_source_, line, col);
        ex->type = (tid.is_valid() && !tid.is_unknown()) ? tid : frontend::TypeId::Int64();
        ex->node = IrLiteral{frontend::TokenKind::Int, std::to_string(v)};
        return ex;
    }

    [[nodiscard]] auto make_str_lit_ir(std::string s, int line, int col) const -> IrExprPtr {
        auto ex = std::make_unique<IrExpr>();
        ex->span = detail::make_span(cur_source_, line, col);
        ex->type = frontend::TypeId::Str();
        ex->node = IrLiteral{frontend::TokenKind::String, std::move(s)};
        return ex;
    }

    [[nodiscard]] auto make_local_ref_ir(std::string name, frontend::TypeId tid, int line, int col) const -> IrExprPtr {
        auto ex = std::make_unique<IrExpr>();
        ex->span = detail::make_span(cur_source_, line, col);
        ex->type = tid;
        ex->value_kind = IrValueKind::LValue;
        ex->node = IrLocalRef{name, name, false};
        return ex;
    }

    [[nodiscard]] auto make_binary_ir(std::string op, IrExprPtr lhs, IrExprPtr rhs, frontend::TypeId res_tid, int line, int col) const -> IrExprPtr {
        auto ex = std::make_unique<IrExpr>();
        ex->span = detail::make_span(cur_source_, line, col);
        ex->type = res_tid;
        ex->node = IrBinary{std::move(op), std::move(lhs), std::move(rhs), false, false};
        return ex;
    }

    [[nodiscard]] static auto escape_contract_msg(std::string_view s) -> std::string {
        std::string out;
        out.reserve(s.size());
        for (char c : s) {
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else out.push_back(c);
        }
        return out;
    }

    [[nodiscard]] auto make_contract_panic_if_false(
        IrExprPtr cond_ir,
        std::string_view kind,
        std::string_view owner_name,
        std::string_view expr_text,
        int line,
        int col
    ) const -> IrStmtPtr {
        auto span = detail::make_span(cur_source_, line, col);
        auto neg = std::make_unique<IrExpr>();
        neg->span = span;
        neg->type = frontend::TypeId::Bool();
        neg->node = IrUnary{"!", std::move(cond_ir)};

        std::string prefix = is_observe_mode() ? "contract violation (observe)" : "contract violation";
        std::string msg = std::format("{}: {}:{}: {} in {} failed: {}",
            prefix, std::filesystem::path(cur_source_).filename().string(), line, kind, owner_name, expr_text);
        IrBuiltinCall bc;
        bc.op = is_observe_mode() ? IrBuiltinOp::Eprintln : IrBuiltinOp::Panic;
        bc.op_name = is_observe_mode() ? "eprintln" : "panic";
        bc.args.push_back(make_str_lit_ir(escape_contract_msg(msg), line, col));
        auto call_ex = std::make_unique<IrExpr>();
        call_ex->span = span;
        call_ex->type = frontend::TypeId::Void();
        call_ex->node = std::move(bc);
        auto call_st = std::make_unique<IrStmt>();
        call_st->span = span;
        call_st->node = IrExprStmt{std::move(call_ex)};

        IrIf ifs;
        ifs.cond = std::move(neg);
        ifs.then_body.push_back(std::move(call_st));
        auto out = std::make_unique<IrStmt>();
        out->span = span;
        out->node = std::move(ifs);
        return out;
    }

    [[nodiscard]] auto make_contract_check_stmt(
        const frontend::ContractClause& clause,
        std::string_view kind,
        std::string_view owner_name
    ) -> IrStmtPtr {
        auto cond_ir = lower_expr(clause.cond);
        return make_contract_panic_if_false(std::move(cond_ir), kind, owner_name, clause.source_text, clause.line, clause.col);
    }

    void collect_old_exprs(const frontend::ExprPtr& expr, std::vector<IrStmtPtr>& out_stmts) {
        if (!expr) return;
        frontend::visit_expr_tree(expr, [&](const frontend::ExprPtr& node) -> bool {
            if (!node) return false;
            if (const auto* olde = std::get_if<frontend::OldExpr>(&node->node)) {
                if (old_expr_map_.contains(olde)) return false;
                std::string name = std::format("__cfire_old_{}", ++contract_tmp_count_);
                auto inner_ir = lower_expr(olde->inner);
                frontend::TypeId tid = olde->resolved_type_id != 0
                    ? frontend::TypeId{olde->resolved_type_id}
                    : (inner_ir ? inner_ir->type : frontend::TypeId::Int64());
                auto vd = std::make_unique<IrStmt>();
                vd->span = detail::make_span(cur_source_, node->line, node->col);
                vd->node = IrVarDecl{name, name, false, tid, std::nullopt, std::move(inner_ir)};
                out_stmts.push_back(std::move(vd));
                old_expr_map_[olde] = std::move(name);
                return false;
            }
            return true;
        });
    }

    template <typename EmitFn>
    void rewrite_returns_with_checks(
        std::vector<IrStmtPtr>& stmts,
        bool is_void,
        frontend::TypeId ret_tid,
        EmitFn&& emit_checks
    ) {
        std::vector<IrStmtPtr> out;
        out.reserve(stmts.size());
        for (auto& st : stmts) {
            if (!st) continue;
            if (auto* ret = std::get_if<IrReturn>(&st->node)) {
                if (!is_void && ret->value) {
                    std::string tmp = std::format("__cfire_ret_{}", ++contract_tmp_count_);
                    frontend::TypeId rtid = (ret_tid.is_valid() && !ret_tid.is_unknown())
                        ? ret_tid
                        : ret->value->type;
                    auto vd = std::make_unique<IrStmt>();
                    vd->span = st->span;
                    vd->node = IrVarDecl{tmp, tmp, false, rtid, std::nullopt, std::move(ret->value)};
                    out.push_back(std::move(vd));
                    emit_checks(out, tmp, rtid);
                    auto new_ret = std::make_unique<IrStmt>();
                    new_ret->span = st->span;
                    new_ret->node = IrReturn{make_local_ref_ir(tmp, rtid, st->span.line, st->span.col)};
                    out.push_back(std::move(new_ret));
                } else {
                    emit_checks(out, "", ret_tid);
                    out.push_back(std::move(st));
                }
                continue;
            }
            if (auto* ifs = std::get_if<IrIf>(&st->node)) {
                rewrite_returns_with_checks(ifs->then_body, is_void, ret_tid, emit_checks);
                rewrite_returns_with_checks(ifs->else_body, is_void, ret_tid, emit_checks);
            } else if (auto* lf = std::get_if<IrFor>(&st->node)) {
                rewrite_returns_with_checks(lf->body, is_void, ret_tid, emit_checks);
            } else if (auto* ms = std::get_if<IrMatch>(&st->node)) {
                for (auto& arm : ms->arms) rewrite_returns_with_checks(arm.body, is_void, ret_tid, emit_checks);
            } else if (auto* sc = std::get_if<IrAsyncScope>(&st->node)) {
                rewrite_returns_with_checks(sc->body, is_void, ret_tid, emit_checks);
            }
            out.push_back(std::move(st));
        }
        stmts = std::move(out);
    }

    [[nodiscard]] auto has_active_invariants(const frontend::StructDecl& st) const -> bool {
        if (!check_invariants_enabled() || st.invariant_clauses.empty()) return false;
        for (const auto& c : st.invariant_clauses) {
            if (allow_quantifiers() || !expr_has_quantifier(c.cond)) return true;
        }
        return false;
    }

    [[nodiscard]] auto build_struct_invariant_checker(const frontend::StructDecl& st) -> IrFnDecl {
        std::string sym = "__cfire_inv_check_" + frontend::sanitize_cpp_ident(st.name);
        if (!st.package_name.empty() && st.package_name != "main") {
            sym = std::format("__cfire_inv_check_{}__{}", frontend::sanitize_cpp_ident(st.package_name), frontend::sanitize_cpp_ident(st.name));
        }
        frontend::TypeRef s_tr;
        s_tr.name = st.name;
        frontend::TypeId s_tid = resolve_typeref_in_pkg(s_tr, st.package_name);
        inv_checker_syms_[st.name] = sym;
        inv_checker_types_[st.name] = s_tid;

        IrFnDecl d;
        d.ast.name = sym;
        d.ast.is_pub = true;
        d.ast.package_name = st.package_name;
        d.ast.source_path = st.source_path;
        d.ast.line = st.line;
        d.ast.return_type = s_tr;
        d.ast.params.push_back(frontend::ParamDecl{.intent = "move", .name = "__self", .type = s_tr, .line = st.line, .col = 1});
        d.cpp_symbol = sym;
        d.param_types.push_back(s_tid);
        d.cpp_param_names.push_back("__self");
        d.return_type = s_tid;

        const bool prev_in = in_inv_checker_;
        in_inv_checker_ = true;
        cur_pkg_ = st.package_name;
        cur_fn_ = sym;
        cur_source_ = st.source_path.empty() ? cf_.ast.path : st.source_path;
        auto prev_a = ident_alias_;
        auto prev_t = ident_alias_type_;
        for (const auto& c : st.invariant_clauses) {
            if (!allow_quantifiers() && expr_has_quantifier(c.cond)) continue;
            std::string b = c.binder.empty() ? "self" : c.binder;
            ident_alias_.clear();
            ident_alias_type_.clear();
            ident_alias_[b] = "__self";
            ident_alias_type_[b] = s_tid;
            d.body.push_back(make_contract_check_stmt(c, "invariant", st.name));
        }
        ident_alias_ = std::move(prev_a);
        ident_alias_type_ = std::move(prev_t);
        auto ret_st = std::make_unique<IrStmt>();
        ret_st->span = detail::make_span(cur_source_, st.line, 1);
        ret_st->node = IrReturn{make_local_ref_ir("__self", s_tid, st.line, 1)};
        d.body.push_back(std::move(ret_st));
        in_inv_checker_ = prev_in;
        return d;
    }

    [[nodiscard]] static auto is_contract_fuzz_generatable(const frontend::TypeRef& tr) -> bool {
        if (tr.is_optional || tr.is_fallible || tr.is_ptr || tr.is_mut_ptr ||
            tr.is_array || tr.is_map || tr.is_tuple || tr.is_fn || !tr.smart_wrap.empty()) {
            return false;
        }
        if (tr.is_slice) {
            return tr.elem_type && !tr.elem_type->is_slice && !tr.elem_type->is_optional &&
                   (tr.elem_type->name == "i64" || tr.elem_type->name == "str");
        }
        const auto& n = tr.name;
        return n == "i64" || n == "i32" || n == "i16" || n == "i8" ||
               n == "u64" || n == "u32" || n == "u16" || n == "u8" ||
               n == "byte" || n == "bool" || n == "f64" || n == "f32" || n == "str";
    }

    [[nodiscard]] auto make_fuzz_gen_expr(
        const frontend::TypeRef& tr,
        std::string_view iter_var,
        std::size_t param_idx,
        std::uint64_t fn_seed,
        int line
    ) const -> IrExprPtr {
        auto span = detail::make_span(cur_source_, line, 1);
        // Deterministic ascending-magnitude integer sequence: 0, 1, -1, 2, -2, 3, -3, ..., mixed with param_idx + fn_seed
        auto make_raw_i64 = [&]() -> IrExprPtr {
            std::int64_t mix = static_cast<std::int64_t>((fn_seed ^ (param_idx * 0x9e3779b97f4a7c15ULL)) & 0x7fffULL);
            auto iter_ref = make_local_ref_ir(std::string(iter_var), frontend::TypeId::Int64(), line, 1);
            // Alternate sign and grow slowly across 0..64 so small counterexamples hit first
            auto plus_p = make_binary_ir("+", std::move(iter_ref), make_int_lit_ir(static_cast<std::int64_t>(param_idx * 3), frontend::TypeId::Int64(), line, 1), frontend::TypeId::Int64(), line, 1);
            auto rem = make_binary_ir("%", std::move(plus_p), make_int_lit_ir(37, frontend::TypeId::Int64(), line, 1), frontend::TypeId::Int64(), line, 1);
            auto shifted = make_binary_ir("-", std::move(rem), make_int_lit_ir(18, frontend::TypeId::Int64(), line, 1), frontend::TypeId::Int64(), line, 1);
            (void)mix;
            return shifted;
        };
        if (tr.is_slice) {
            IrArrayLit al;
            al.elem_type = (tr.elem_type->name == "str") ? frontend::TypeId::Str() : frontend::TypeId::Int64();
            if (tr.elem_type->name == "str") {
                al.elements.push_back(make_str_lit_ir("a", line, 1));
            } else {
                al.elements.push_back(make_raw_i64());
                al.elements.push_back(make_int_lit_ir(static_cast<std::int64_t>(param_idx) - 1, frontend::TypeId::Int64(), line, 1));
            }
            auto ex = std::make_unique<IrExpr>();
            ex->span = span;
            ex->type = resolve_typeref_in_pkg(tr, cur_pkg_);
            ex->node = std::move(al);
            return ex;
        }
        if (tr.name == "bool") {
            auto rem = make_binary_ir("%",
                make_binary_ir("+", make_local_ref_ir(std::string(iter_var), frontend::TypeId::Int64(), line, 1),
                    make_int_lit_ir(static_cast<std::int64_t>(param_idx), frontend::TypeId::Int64(), line, 1),
                    frontend::TypeId::Int64(), line, 1),
                make_int_lit_ir(2, frontend::TypeId::Int64(), line, 1), frontend::TypeId::Int64(), line, 1);
            return make_binary_ir("==", std::move(rem), make_int_lit_ir(0, frontend::TypeId::Int64(), line, 1), frontend::TypeId::Bool(), line, 1);
        }
        if (tr.name == "str") {
            return make_str_lit_ir("cfire", line, 1);
        }
        if (tr.name == "f64" || tr.name == "f32") {
            auto ex = std::make_unique<IrExpr>();
            ex->span = span;
            ex->type = resolve_typeref_in_pkg(tr, cur_pkg_);
            ex->node = IrLiteral{frontend::TokenKind::Float, "1.5"};
            return ex;
        }
        if (tr.name == "u64" || tr.name == "u32" || tr.name == "u16" || tr.name == "u8" || tr.name == "byte") {
            auto iter_ref = make_local_ref_ir(std::string(iter_var), frontend::TypeId::Int64(), line, 1);
            auto rem = make_binary_ir("%",
                make_binary_ir("+", std::move(iter_ref), make_int_lit_ir(static_cast<std::int64_t>(param_idx), frontend::TypeId::Int64(), line, 1), frontend::TypeId::Int64(), line, 1),
                make_int_lit_ir(16, frontend::TypeId::Int64(), line, 1), frontend::TypeId::Int64(), line, 1);
            return rem;
        }
        return make_raw_i64();
    }

    [[nodiscard]] static auto stmt_list_has_loop(const std::vector<frontend::StmtPtr>& stmts) -> bool {
        for (const auto& s : stmts) {
            if (!s) continue;
            if (std::holds_alternative<frontend::ForStmt>(s->node)) return true;
            if (const auto* ifs = std::get_if<frontend::IfStmt>(&s->node)) {
                if (stmt_list_has_loop(ifs->then_body) || stmt_list_has_loop(ifs->else_body)) return true;
            } else if (const auto* ms = std::get_if<frontend::MatchStmt>(&s->node)) {
                for (const auto& arm : ms->arms) {
                    if (stmt_list_has_loop(arm.body)) return true;
                }
            }
        }
        return false;
    }

    [[nodiscard]] static auto is_fuzz_int_type(const frontend::TypeRef& tr) -> bool {
        if (tr.is_slice) return false;
        const auto& n = tr.name;
        return n == "i64" || n == "i32" || n == "i16" || n == "i8" ||
               n == "isize" || n == "usize" ||
               n == "u64" || n == "u32" || n == "u16" || n == "u8" || n == "byte";
    }

    [[nodiscard]] static auto boundary_seeds_for_int(std::string_view tname) -> std::array<std::int64_t, 16> {
        if (tname == "i8") {
            return {0, 1, -1, 2, -2, 7, -8, 15, -16, 31, -32, 63, -64, 64, 127, -128};
        }
        if (tname == "u8" || tname == "byte") {
            return {0, 1, 2, 3, 7, 15, 16, 31, 63, 64, 127, 128, 192, 200, 254, 255};
        }
        if (tname == "i16") {
            return {0, 1, -1, 2, -2, 127, -128, 255, -256, 1024, -1024, 16383, -16384, 16384, 32767, -32768};
        }
        if (tname == "u16") {
            return {0, 1, 2, 7, 15, 16, 127, 128, 255, 256, 1024, 16384, 32767, 32768, 65534, 65535};
        }
        if (tname == "i32") {
            return {0, 1, -1, 2, -2, 127, -128, 32767, -32768,
                    547327647, -212712110, 69273667, 1073741824, -1073741824, 2147483647, -2147483648LL};
        }
        if (tname == "u32") {
            return {0, 1, 2, 7, 15, 16, 127, 128, 255, 65535,
                    547327647, 1073741824, 2147483647, 2147483648LL, 4294967294LL, 4294967295LL};
        }
        if (tname == "u64" || tname == "usize") {
            return {0, 1, 2, 7, 15, 16, 127, 128, 255, 65535,
                    547327647, 2147483647, 4294967295LL, 1000000000000LL, 4611686018427387903LL, 9223372036854775807LL};
        }
        return {0, 1, -1, 2, -2, 127, -128, 32767, -32768,
                547327647, -212712110, 2147483647, -2147483648LL, 1000000000000LL, 9223372036854775807LL, -9223372036854775807LL};
    }

    void synthesize_contract_fuzz_tests(IrProgram& prog) {
        for (const auto& fn : cf_.ast.functions) {
            if (fn.is_stdlib || fn.is_extern_c || fn.body_stripped || fn.receiver || !fn.type_params.empty()) continue;
            if (!fn.package_name.empty() && fn.package_name != default_pkg_ && !fn.is_pub) continue;
            if (fn.name == "main" || fn.name.starts_with("__cfire_")) continue;
            if (fn.requires_clauses.empty() && fn.ensures_clauses.empty()) continue;
            bool all_gen = true;
            for (const auto& p : fn.params) {
                if (!is_contract_fuzz_generatable(p.type)) { all_gen = false; break; }
            }
            if (!all_gen) continue;

            const bool has_loop = stmt_list_has_loop(fn.body);

            IrTestDecl td;
            td.ast.name = std::format("[auto] contract: {}", fn.name);
            td.ast.line = fn.line;
            td.ast.is_fuzz = false;
            td.ast.source_path = fn.source_path.empty() ? cf_.ast.path : fn.source_path;
            td.ast.package_name = fn.package_name;

            cur_pkg_ = fn.package_name;
            cur_source_ = td.ast.source_path;
            std::uint64_t fn_seed = 1469598103934665603ULL;
            for (unsigned char ch : fn.name) {
                fn_seed ^= ch;
                fn_seed *= 1099511628211ULL;
            }
            const auto span = detail::make_span(cur_source_, fn.line, 1);
            std::string iter_var = "__cfire_fuzz_i";
            IrFor loop;
            loop.kind = IrForKind::Range;
            loop.item_var = iter_var;
            loop.item_cpp_var = iter_var;
            loop.index_type = frontend::TypeId::Int64();
            loop.item_type = frontend::TypeId::Int64();
            loop.iter_expr = make_int_lit_ir(0, frontend::TypeId::Int64(), fn.line, 1);
            loop.range_end = make_int_lit_ir(64, frontend::TypeId::Int64(), fn.line, 1);

            auto prev_a = ident_alias_;
            auto prev_t = ident_alias_type_;
            ident_alias_.clear();
            ident_alias_type_.clear();

            auto maybe_wrap_int_cast = [&](IrExprPtr expr, const frontend::TypeRef& tr, frontend::TypeId ptid) -> IrExprPtr {
                if (expr && expr->type != ptid && !tr.is_slice &&
                    (tr.name == "i32" || tr.name == "i16" || tr.name == "i8" ||
                     tr.name == "u64" || tr.name == "u32" || tr.name == "u16" ||
                     tr.name == "u8" || tr.name == "byte" ||
                     tr.name == "isize" || tr.name == "usize")) {
                    IrBuiltinCall cast_bc;
                    cast_bc.op = IrBuiltinOp::WrappingAs;
                    cast_bc.op_name = "wrapping_as";
                    cast_bc.receiver = std::move(expr);
                    cast_bc.type_args.push_back(tr);
                    auto cast_ex = std::make_unique<IrExpr>();
                    cast_ex->span = span;
                    cast_ex->type = ptid;
                    cast_ex->node = std::move(cast_bc);
                    return cast_ex;
                }
                return expr;
            };

            std::vector<IrFnCall::Arg> call_args;
            for (std::size_t pi = 0; pi < fn.params.size(); ++pi) {
                const auto& p = fn.params[pi];
                std::string pname = std::format("__cfire_fp_{}", pi);
                frontend::TypeId ptid = resolve_typeref_in_pkg(p.type, fn.package_name);
                const bool use_bounds = !has_loop && is_fuzz_int_type(p.type);
                auto gen_expr = maybe_wrap_int_cast(
                    make_fuzz_gen_expr(p.type, iter_var, pi, fn_seed, fn.line), p.type, ptid);
                auto vd = std::make_unique<IrStmt>();
                vd->span = span;
                vd->node = IrVarDecl{pname, pname, use_bounds, ptid, std::nullopt, std::move(gen_expr)};
                loop.body.push_back(std::move(vd));

                if (use_bounds) {
                    std::string bname = std::format("__cfire_fb_{}", pi);
                    auto seeds = boundary_seeds_for_int(p.type.name);
                    IrArrayLit bal;
                    bal.elem_type = frontend::TypeId::Int64();
                    for (std::int64_t sv : seeds) {
                        bal.elements.push_back(make_int_lit_ir(sv, frontend::TypeId::Int64(), fn.line, 1));
                    }
                    auto bex = std::make_unique<IrExpr>();
                    bex->span = span;
                    bex->type = cf_.type_table.make_slice(frontend::TypeId::Int64());
                    bex->node = std::move(bal);
                    auto bvd = std::make_unique<IrStmt>();
                    bvd->span = span;
                    bvd->node = IrVarDecl{bname, bname, false, bex->type, std::nullopt, std::move(bex)};
                    td.body.push_back(std::move(bvd));

                    auto idx_off = make_binary_ir("-",
                        make_local_ref_ir(iter_var, frontend::TypeId::Int64(), fn.line, 1),
                        make_int_lit_ir(48, frontend::TypeId::Int64(), fn.line, 1),
                        frontend::TypeId::Int64(), fn.line, 1);
                    auto idx_mix = make_binary_ir("+", std::move(idx_off),
                        make_int_lit_ir(static_cast<std::int64_t>(pi * 3), frontend::TypeId::Int64(), fn.line, 1),
                        frontend::TypeId::Int64(), fn.line, 1);
                    auto idx_mod = make_binary_ir("%", std::move(idx_mix),
                        make_int_lit_ir(16, frontend::TypeId::Int64(), fn.line, 1),
                        frontend::TypeId::Int64(), fn.line, 1);
                    IrIndex bix;
                    bix.kind = IrIndex::TargetKind::Slice;
                    bix.object = make_local_ref_ir(bname, cf_.type_table.make_slice(frontend::TypeId::Int64()), fn.line, 1);
                    bix.index = std::move(idx_mod);
                    auto bix_ex = std::make_unique<IrExpr>();
                    bix_ex->span = span;
                    bix_ex->type = frontend::TypeId::Int64();
                    bix_ex->node = std::move(bix);

                    auto asg = std::make_unique<IrStmt>();
                    asg->span = span;
                    asg->node = IrAssign{
                        make_local_ref_ir(pname, ptid, fn.line, 1),
                        "=",
                        maybe_wrap_int_cast(std::move(bix_ex), p.type, ptid),
                    };
                    IrIf bif;
                    bif.cond = make_binary_ir(">=",
                        make_local_ref_ir(iter_var, frontend::TypeId::Int64(), fn.line, 1),
                        make_int_lit_ir(48, frontend::TypeId::Int64(), fn.line, 1),
                        frontend::TypeId::Bool(), fn.line, 1);
                    bif.then_body.push_back(std::move(asg));
                    auto bifs = std::make_unique<IrStmt>();
                    bifs->span = span;
                    bifs->node = std::move(bif);
                    loop.body.push_back(std::move(bifs));
                }

                ident_alias_[p.name] = pname;
                ident_alias_type_[p.name] = ptid;
                call_args.push_back(IrFnCall::Arg{"", "", make_local_ref_ir(pname, ptid, fn.line, 1), false, false});
            }
            for (const auto& rc : fn.requires_clauses) {
                if (!allow_quantifiers() && expr_has_quantifier(rc.cond)) continue;
                auto rcond = lower_expr(rc.cond);
                auto neg = std::make_unique<IrExpr>();
                neg->span = span;
                neg->type = frontend::TypeId::Bool();
                neg->node = IrUnary{"!", std::move(rcond)};
                IrIf skip_if;
                skip_if.cond = std::move(neg);
                auto cont = std::make_unique<IrStmt>();
                cont->span = span;
                cont->node = IrContinue{};
                skip_if.then_body.push_back(std::move(cont));
                auto sif = std::make_unique<IrStmt>();
                sif->span = span;
                sif->node = std::move(skip_if);
                loop.body.push_back(std::move(sif));
            }
            ident_alias_ = std::move(prev_a);
            ident_alias_type_ = std::move(prev_t);

            IrFnCall fc;
            fc.callee_name = fn.name;
            fc.cpp_symbol = emitted_fn_symbol(fn);
            fc.package_name = fn.package_name;
            fc.args = std::move(call_args);
            auto call_ex = std::make_unique<IrExpr>();
            call_ex->span = span;
            call_ex->type = resolve_typeref_in_pkg(fn.return_type, fn.package_name);
            call_ex->node = std::move(fc);
            if (fn.return_type.is_fallible) {
                IrBuiltinCall ign;
                ign.op = IrBuiltinOp::IgnoreError;
                ign.op_name = "ignore_error";
                ign.args.push_back(std::move(call_ex));
                auto iex = std::make_unique<IrExpr>();
                iex->span = span;
                iex->type = frontend::TypeId::Void();
                iex->node = std::move(ign);
                call_ex = std::move(iex);
            }
            auto cst = std::make_unique<IrStmt>();
            cst->span = span;
            cst->node = IrExprStmt{std::move(call_ex)};
            loop.body.push_back(std::move(cst));

            auto lst = std::make_unique<IrStmt>();
            lst->span = span;
            lst->node = std::move(loop);
            td.body.push_back(std::move(lst));
            prog.tests.push_back(std::move(td));
        }
    }
};

} // namespace detail

[[nodiscard]] CFIRE_IR_INLINE auto lower_to_ir(
    const frontend::CheckedFile& cf,
    bool test_mode,
    std::string_view contracts_mode,
    bool auto_contract_fuzz
) -> IrProgram {
    detail::HirLowerer lowerer(cf, test_mode, contracts_mode, auto_contract_fuzz);
    return lowerer.lower_program();
}

} // namespace cfire::ir
