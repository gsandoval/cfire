#pragma once
// src/codegen.hpp — C++23 Emitter for cfire (.cf)

#include "sema/types.hpp"
#include "sema/json_support.hpp"
#include "sema/type_capabilities.hpp"
#include "ir/ir.hpp"
#include <string>
#include <vector>

namespace cfire::frontend {

struct CppHeader {
    std::string id;
    std::string pkg_name;
    std::string filename;
    std::string hpp;
};

struct CppUnit {
    std::string id;
    std::string pkg_name;
    std::string source_path;
    std::string filename;
    std::string header_file;
    std::vector<std::string> dep_headers;
    std::vector<std::string> core_modules;
    std::vector<std::string> defines;
    bool uses_cpp_headers = false;
    bool is_stdlib = false;
    std::string cpp;
};

struct ShardedEmission {
    std::string preamble_hpp;
    std::string decls_hpp;
    std::vector<CppHeader> headers;
    std::vector<CppUnit> units;
    bool has_cpp_impl_define = false;
};

} // namespace cfire::frontend

#if defined(CFIRE_SPLIT_TUS) && !defined(CFIRE_CODEGEN_DECL_IMPL) && !defined(CFIRE_CODEGEN_BODY_IMPL)

namespace cfire::frontend {

[[nodiscard]] auto emit_cpp(const cfire::ir::IrProgram& prog) -> std::string;
[[nodiscard]] auto emit_cpp(const cfire::ir::IrProgram& prog, bool test_mode) -> std::string;
[[nodiscard]] auto emit_sharded_cpp(const cfire::ir::IrProgram& prog) -> ShardedEmission;
[[nodiscard]] auto emit_sharded_cpp(const cfire::ir::IrProgram& prog, bool test_mode) -> ShardedEmission;
[[nodiscard]] auto emit_cpp(const CheckedFile& cf, bool test_mode = false) -> std::string;
[[nodiscard]] auto emit_sharded_cpp(const CheckedFile& cf, bool test_mode = false) -> ShardedEmission;

} // namespace cfire::frontend

#else

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_CG_INLINE
#else
#define CFIRE_CG_INLINE inline
#endif

#include "frontend/display_path.hpp"
#include "module_registry.hpp"
#include "sema/types.hpp"
#include "sema/json_support.hpp"
#include "sema/type_capabilities.hpp"
#include "sema/stdlib_index.hpp"
#include "sema/builtin_methods.hpp"
#include "ir/lower.hpp"
#include "ir/verify.hpp"
#include "ir/mir_lower.hpp"
#include "ir/mir_verify.hpp"
#include <algorithm>
#include <filesystem>
#include <format>
#include <optional>
#include <regex>
#include <sstream>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cfire::frontend {

class Emitter {

public:
    explicit Emitter(const cfire::ir::IrProgram& prog)
        : prog_(&prog), cf_(*prog.cf), test_mode_(prog.test_mode), source_path_(prog.cf->ast.path) {
        init_display_anchors();
        init_imports();
    }

    struct SubTag {};
    Emitter(const cfire::ir::IrProgram* prog, const CheckedFile& cf, bool test_mode, SubTag)
        : prog_(prog), cf_(cf), test_mode_(test_mode), source_path_(cf.ast.path) {}

    [[nodiscard]] auto emit_cpp() -> std::string;
    [[nodiscard]] auto emit_sharded() -> ShardedEmission;

    // the C++ for every `make(T, args...)` form. Sema has already checked arity and argument types.
    [[nodiscard]] auto user_ctor_name(const TypeRef& t) const -> std::string {
        std::string leaf = t.name;
        for (auto p = leaf.find("::"); p != std::string::npos; p = leaf.find("::")) leaf.replace(p, 2, ".");
        std::string pkg;
        if (auto dot = leaf.rfind('.'); dot != std::string::npos) {
            pkg = leaf.substr(0, dot);
            leaf = leaf.substr(dot + 1);
        }
        auto emit_sig = [&](const FnDecl& sig) -> std::string {
            return emitted_fn_symbol(sig);
        };
        const std::string fn = "cfire_ctor_" + leaf;
        if (!pkg.empty()) {
            for (const auto& k : {
                     pkg + "." + fn,
                     pkg + ".cfire_ctor_" + std::format("cfire_std_{}__{}", pkg, leaf),
                     pkg + ".cfire_ctor_" + std::format("cfire_pkg_{}__{}", pkg, leaf)}) {
                if (auto it = cf_.fn_sigs.find(k); it != cf_.fn_sigs.end()) return emit_sig(it->second);
            }
        }
        if (auto it = cf_.fn_sigs.find(fn); it != cf_.fn_sigs.end()) return emit_sig(it->second);
        for (const auto& [key, sig] : cf_.fn_sigs) {
            if (key.ends_with("." + fn) || key.ends_with("__" + leaf)) {
                if (sig.ctor_type == leaf || CheckedFile::strip_pkg_mangle(sig.ctor_type) == leaf) {
                    return emit_sig(sig);
                }
            }
        }
        return {};
    }

    [[nodiscard]] auto emit_make(const cfire::ir::IrMake& mk, TypeId result_type = TypeId::Unknown()) -> std::string;

public:
    const cfire::ir::IrProgram* prog_ = nullptr;
    const CheckedFile& cf_;
    bool test_mode_ = false;
    bool in_main_ = false;
    bool in_test_ = false;
    bool cur_fn_is_fallible_ = false;
    bool in_fallible_void_ = false;
    bool in_ptr_return_ = false;
    bool sharded_non_inline_ = false;
    bool suppress_line_directives_ = false;
    bool emit_arbitrary_reflection_ = false;
    enum class ReflectEmitMode : uint8_t {
        InlineAll,
        MetaOnly,
        HeaderDeclsOnly,
        UnitDefsOnly
    };
    ReflectEmitMode reflect_emit_mode_ = ReflectEmitMode::InlineAll;
    std::optional<std::unordered_set<std::string>> json_needed_types_{};
    std::string cur_fn_raw_return_type_{};
    TypeRef cur_fn_return_typeref_{};
    bool has_cur_fn_return_typeref_ = false;
    std::string source_path_{};
    DisplayPathAnchors display_anchors_{};
    int last_source_line_ = -1;
    std::ostringstream buf_;
    int indent_ = 0;
    std::string cur_fn_{};
    std::string cur_fn_display_name_{};
    std::string cur_pkg_{};
    std::unordered_set<std::string> colliding_fn_names_{};
    std::unordered_set<std::string> colliding_gv_names_{};
    int defer_count_ = 0;
    int try_count_ = 0;
    std::unordered_set<std::string> used_core_{};
    std::unordered_map<std::string, std::string> used_vendor_{};
    std::unordered_map<std::string, std::string> core_aliases_{};
    std::vector<std::string> active_async_scopes_{};
    // scope variable -> (its `cfire::async::Results<T>` collector, the lowered `T`), for the value-producing
    // scopes being emitted; their `scope.spawn` calls add the task to the collector.
    std::unordered_map<std::string, std::pair<std::string, std::string>> value_scope_results_{};

    enum class LowerContext : uint8_t {
        Value,
        ParamIn,
        ParamMut,
        ParamMove,
        Return,
        RangeIndex
    };
    [[nodiscard]] auto lower_named_cpp_type(std::string_view raw_name, bool has_type_args) const -> std::string;
    [[nodiscard]] auto lower_type_id(TypeId tid, LowerContext ctx = LowerContext::Value) const -> std::optional<std::string>;
    [[nodiscard]] auto lower_ir_var_decl_cpp_type(const cfire::ir::IrVarDecl& st) const -> std::string;
    bool in_mut_place_{false};
    // / read-only `str` and `[]T` params (lowered to `cfire::str_ref` / `cfire::slice_ref<T>`), with the
    // owned C++ type an escaping closure copies them into.
    std::vector<std::pair<std::string, std::string>> view_params_{};
    std::unordered_map<const cfire::ir::IrExpr*, std::string> hoisted_tries_{};
    int match_depth_{0};
    std::string hoisted_match_dest_{};

    [[nodiscard]] static auto is_int_const_ir_expr(const cfire::ir::IrExprPtr& e) -> bool {
        if (!e) return false;
        if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&e->node)) return lit->kind == TokenKind::Int;
        if (const auto* un = std::get_if<cfire::ir::IrUnary>(&e->node)) return un->op == "-" && is_int_const_ir_expr(un->operand);
        if (const auto* b = std::get_if<cfire::ir::IrBinary>(&e->node)) {
            static const std::unordered_set<std::string_view> ops = {"+", "-", "*", "/", "%", "<<", ">>", "&", "|", "^"};
            return ops.contains(b->op) && is_int_const_ir_expr(b->left) && is_int_const_ir_expr(b->right);
        }
        return false;
    }

    [[nodiscard]] static auto sanitize_cpp_ident(std::string_view id) -> std::string {
        return cfire::frontend::sanitize_cpp_ident(id);
    }

    [[nodiscard]] auto emit_in_mut_place(const cfire::ir::IrExprPtr& expr, bool mut_place) -> std::string {
        const bool prev = in_mut_place_;
        in_mut_place_ = mut_place;
        std::string out = emit_expr(expr);
        in_mut_place_ = prev;
        return out;
    }

    [[nodiscard]] auto is_seq_view_expr(const cfire::ir::IrExprPtr& e) const -> bool {
        if (!e || !e->type.is_valid() || e->type.is_unknown()) return false;
        return cf_.type_table.get(e->type).kind == TypeKind::SeqView;
    }

    [[nodiscard]] static auto type_ref_unwrapped_is_slice(const TypeRef* tr) -> bool {
        if (!tr) return false;
        if (tr->is_slice) return true;
        if ((tr->is_optional || tr->is_fallible) && tr->elem_type) {
            return type_ref_unwrapped_is_slice(tr->elem_type.get());
        }
        return false;
    }

    [[nodiscard]] auto maybe_collect_seq_view(const cfire::ir::IrExprPtr& e, TypeId target_tid, std::string cpp) const -> std::string {
        if (!is_seq_view_expr(e) || !target_tid.is_valid()) return cpp;
        TypeId inner = target_tid;
        for (int g = 0; g < 4 && inner.is_valid(); ++g) {
            const auto& d = cf_.type_table.get(inner);
            if (d.kind == TypeKind::Optional || d.kind == TypeKind::Fallible ||
                d.kind == TypeKind::Borrow || d.kind == TypeKind::MutBorrow) {
                inner = d.elem_type;
                continue;
            }
            break;
        }
        if (inner.is_valid() && cf_.type_table.get(inner).kind == TypeKind::Slice) {
            return std::format("cfire::bm::collect({})", cpp);
        }
        return cpp;
    }

    [[nodiscard]] static auto escape_line_path(std::string_view p) -> std::string {
        std::string out;
        for (char c : p) {
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else out += c;
        }
        return out;
    }

    [[nodiscard]] auto display_source_path(std::string_view p = {}) const -> std::string {
        std::string_view eff = p.empty() ? std::string_view(source_path_) : p;
        return collapse_display_path(eff, display_anchors_);
    }

    void init_display_anchors() {
        std::vector<std::string> extras;
        for (const auto& imp : cf_.ast.imports) {
            if (!imp.source_path.empty()) extras.push_back(imp.source_path);
        }
        for (const auto& imp : cf_.ast.file_imports) {
            if (!imp.source_path.empty()) extras.push_back(imp.source_path);
        }
        for (const auto& fn : cf_.ast.functions) {
            if (!fn.source_path.empty()) extras.push_back(fn.source_path);
        }
        for (const auto& td : cf_.ast.tests) {
            if (!td.source_path.empty()) extras.push_back(td.source_path);
        }
        for (const auto& st : cf_.ast.structs) {
            if (!st.source_path.empty()) extras.push_back(st.source_path);
        }
        for (const auto& en : cf_.ast.enums) {
            if (!en.source_path.empty()) extras.push_back(en.source_path);
        }
        display_anchors_ = build_display_path_anchors(cf_.ast.path, extras);
    }

    void emit_register_display_path_prefixes() {
        if (!display_anchors_.emit_runtime_prefixes) return;
        std::vector<DisplayPathPrefix> to_emit = display_anchors_.prefixes;
        // Also register non-canonical parent path of entry file (e.g. /var/... vs /private/var/... on macOS, or relative dir).
        if (!cf_.ast.path.empty()) {
            std::filesystem::path ep(cf_.ast.path);
            if (auto pd = ep.parent_path(); !pd.empty()) {
                std::string raw_dir = display_path_detail::ensure_trailing_slash(pd.lexically_normal().generic_string());
                display_path_detail::add_unique_prefix(to_emit, raw_dir, "");
            }
        }
        const std::size_t n = std::min<std::size_t>(to_emit.size(), 16);
        for (std::size_t i = 0; i < n; ++i) {
            writeln(std::format("cfire::detail::register_display_path_prefix(\"{}\", \"{}\");",
                escape_line_path(to_emit[i].normalized_prefix), escape_line_path(to_emit[i].replacement)));
        }
    }

    void set_source_path(std::string_view p) {
        if (p.empty()) return;
        std::string next;
        if (sharded_non_inline_) {
            std::error_code ec;
            auto canon = std::filesystem::weakly_canonical(std::filesystem::path(p), ec);
            next = (!ec && !canon.empty())
                ? canon.generic_string()
                : std::filesystem::path(p).lexically_normal().generic_string();
        } else {
            next = std::string(p);
        }
        if (next != source_path_) {
            source_path_ = std::move(next);
            last_source_line_ = -1;
        }
    }

    void emit_line_directive(int line) {
        if (suppress_line_directives_) return;
        if (line > 0 && line != last_source_line_ && !source_path_.empty()) {
            last_source_line_ = line;
            writeln(std::format("#line {} \"{}\"", line, escape_line_path(source_path_)));
        }
    }

    void reset_line_directive() {
        last_source_line_ = -1;
    }

    void emit_synthetic_line_directive() {
        if (suppress_line_directives_) return;
        if (!source_path_.empty()) {
            writeln("#line 1 \"<cfire-synthetic>\"");
            last_source_line_ = -1;
        }
    }

    [[nodiscard]] auto make_sub_emitter(bool inherit_return_context = true) const -> Emitter {
        Emitter sub(prog_, cf_, test_mode_, SubTag{});
        sub.indent_ = indent_;
        sub.cur_fn_ = cur_fn_;
        sub.cur_fn_display_name_ = cur_fn_display_name_;
        sub.cur_pkg_ = cur_pkg_;
        sub.source_path_ = source_path_;
        sub.display_anchors_ = display_anchors_;
        sub.last_source_line_ = last_source_line_;
        sub.colliding_fn_names_ = colliding_fn_names_;
        sub.colliding_gv_names_ = colliding_gv_names_;
        sub.used_core_ = used_core_;
        sub.used_vendor_ = used_vendor_;
        sub.core_aliases_ = core_aliases_;
        sub.view_params_ = view_params_;
        sub.generic_params_ = generic_params_;
        sub.sharded_non_inline_ = sharded_non_inline_;
        sub.suppress_line_directives_ = suppress_line_directives_;
        sub.emit_arbitrary_reflection_ = emit_arbitrary_reflection_;
        sub.reflect_emit_mode_ = reflect_emit_mode_;
        sub.json_needed_types_ = json_needed_types_;
        sub.match_depth_ = match_depth_;
        sub.try_count_ = try_count_;
        sub.defer_count_ = defer_count_;
        if (inherit_return_context) {
            sub.in_main_ = in_main_;
            sub.in_test_ = in_test_;
            sub.cur_fn_is_fallible_ = cur_fn_is_fallible_;
            sub.in_fallible_void_ = in_fallible_void_;
            sub.in_ptr_return_ = in_ptr_return_;
            sub.cur_fn_raw_return_type_ = cur_fn_raw_return_type_;
            sub.cur_fn_return_typeref_ = cur_fn_return_typeref_;
            sub.has_cur_fn_return_typeref_ = has_cur_fn_return_typeref_;
        }
        return sub;
    }

    void init_imports();

    void writeln(std::string_view line = "") {
        if (line.empty()) {
            buf_ << "\n";
            return;
        }
        for (int i = 0; i < indent_; ++i) buf_ << "    ";
        buf_ << line << "\n";
    }

    void emit_file();

    struct ShardedTestEntry {
        std::size_t ast_test_idx;
        std::string sym_suffix;
    };

    void emit_test_runner(const cfire::ir::IrProgram& prog, bool has_user_main);
    void emit_test_decl(const cfire::ir::IrTestDecl& td, std::size_t idx);
    void emit_test_decl(const cfire::ir::IrTestDecl& td, const std::string& sym_suffix, bool non_inline);
    void emit_sharded_test_main(const cfire::ir::IrProgram& prog, bool has_user_main, const std::vector<ShardedTestEntry>& entries);

    [[nodiscard]] auto collect_auto_json_structs(const cfire::ir::IrProgram& prog) const -> std::vector<std::pair<std::string, int>>;

    void emit_interface(const cfire::ir::IrInterfaceDecl& iface);

    void emit_enum(const cfire::ir::IrEnumDecl& en);

    void emit_struct(const cfire::ir::IrStructDecl& st);

    void emit_struct_reflection(const cfire::ir::IrStructDecl& st);
    void emit_enum_reflection(const cfire::ir::IrEnumDecl& en);

    [[nodiscard]] auto emitted_fn_symbol(const FnDecl& fn) const -> std::string {
        if (fn.is_extern_c) {
            return fn.extern_link_name.empty() ? sanitize_cpp_ident(fn.name) : fn.extern_link_name;
        }
        if (fn.receiver) return fn.receiver->type.name + "__" + fn.name;
        if (fn.is_static_method && !fn.ctor_type.empty()) {
            return std::format("cfire_static_{}__{}", sanitize_cpp_ident(fn.ctor_type), sanitize_cpp_ident(fn.name));
        }
        if (fn.is_stdlib && !fn.package_name.empty()) {
            return std::format("cfire_std_{}__{}", fn.package_name, sanitize_cpp_ident(fn.name));
        }
        if (!fn.package_name.empty() && colliding_fn_names_.contains(fn.name)) {
            return std::format("cfire_pkg_{}__{}", fn.package_name, sanitize_cpp_ident(fn.name));
        }
        return sanitize_cpp_ident(fn.name);
    }

    [[nodiscard]] static auto effective_param_typeref(const ParamDecl& p) -> TypeRef {
        if (!p.is_variadic) return p.type;
        TypeRef elem = p.type;
        if (elem.name == "Formattable" || elem.name == "any") {
            elem = TypeRef{};
            elem.name = "str";
            elem.raw_name = "str";
        }
        TypeRef slice_tr;
        slice_tr.is_slice = true;
        slice_tr.elem_type = std::make_shared<TypeRef>(std::move(elem));
        return slice_tr;
    }

    // Effective template parameter list for emitting a function or method. Function-level type parameters
    // come first so explicit `x.method[U](...)` binds `U` while receiver type args (`fn (b: Box[T])`) are deduced.
    [[nodiscard]] auto effective_type_params(const FnDecl& fn) const -> std::vector<TypeParam> {
        std::vector<TypeParam> out = fn.type_params;
        std::unordered_set<std::string> seen;
        for (const auto& tp : out) seen.insert(tp.name);
        if (!fn.ctor_type.empty() && !fn.receiver) {
            const StructDecl* cst = nullptr;
            for (const auto& st : cf_.ast.structs) {
                if (st.name == fn.ctor_type) { cst = &st; break; }
            }
            const EnumDecl* cen = nullptr;
            if (!cst) {
                for (const auto& en : cf_.ast.enums) {
                    if (en.name == fn.ctor_type) { cen = &en; break; }
                }
            }
            if (!fn.owner_type_params.empty()) {
                for (std::size_t idx = 0; idx < fn.owner_type_params.size(); ++idx) {
                    TypeParam tp = fn.owner_type_params[idx];
                    if (tp.constraints.empty()) {
                        if (cst && idx < cst->type_params.size()) tp.constraints = cst->type_params[idx].constraints;
                        else if (cen && idx < cen->type_params.size()) tp.constraints = cen->type_params[idx].constraints;
                    }
                    if (seen.insert(tp.name).second) out.push_back(std::move(tp));
                }
            } else if (cst) {
                for (const auto& tp : cst->type_params) {
                    if (seen.insert(tp.name).second) out.push_back(tp);
                }
            } else if (cen) {
                for (const auto& tp : cen->type_params) {
                    if (seen.insert(tp.name).second) out.push_back(tp);
                }
            }
            return out;
        }
        if (!fn.receiver || fn.receiver->type.type_args.empty()) return out;
        static const std::unordered_set<std::string_view> kBuiltinNames = {
            "i8", "i16", "i32", "i64", "isize", "u8", "u16", "u32", "u64", "usize",
            "f32", "f64", "bool", "byte", "str", "any", "void", "Error"
        };
        const StructDecl* recv_st = nullptr;
        for (const auto& st : cf_.ast.structs) {
            if (st.name == fn.receiver->type.name) { recv_st = &st; break; }
        }
        const EnumDecl* recv_en = nullptr;
        if (!recv_st) {
            for (const auto& en : cf_.ast.enums) {
                if (en.name == fn.receiver->type.name) { recv_en = &en; break; }
            }
        }
        for (std::size_t idx = 0; idx < fn.receiver->type.type_args.size(); ++idx) {
            const auto& ta = fn.receiver->type.type_args[idx];
            if (ta.name.empty() || ta.is_ptr || ta.is_mut_ptr || ta.is_slice || ta.is_array ||
                ta.is_map || ta.is_optional || ta.is_tuple || ta.is_fn || !ta.type_args.empty()) {
                continue;
            }
            if (kBuiltinNames.contains(ta.name) || cf_.declared_type_names.contains(ta.name)) continue;
            if (!seen.insert(ta.name).second) continue;
            std::vector<std::string> constraints;
            if (recv_st && idx < recv_st->type_params.size()) constraints = recv_st->type_params[idx].constraints;
            else if (recv_en && idx < recv_en->type_params.size()) constraints = recv_en->type_params[idx].constraints;
            out.push_back(TypeParam{ta.name, std::move(constraints)});
        }
        return out;
    }

    // The type parameters in scope for the function being emitted (its own and a generic receiver's), so a
    // `[]T` parameter of a type parameter keeps a deducible `const std::vector<T>&`.
    std::unordered_set<std::string> generic_params_{};
    void set_generic_params(const FnDecl& fn) {
        generic_params_.clear();
        for (const auto& tp : effective_type_params(fn)) generic_params_.insert(tp.name);
    }
    [[nodiscard]] auto mentions_generic_param(const TypeRef& tr) const -> bool {
        if (generic_params_.contains(tr.name)) return true;
        if (tr.elem_type && mentions_generic_param(*tr.elem_type)) return true;
        if (tr.key_type && mentions_generic_param(*tr.key_type)) return true;
        for (const auto& ta : tr.type_args) {
            if (mentions_generic_param(ta)) return true;
        }
        for (const auto& tt : tr.tuple_types) {
            if (mentions_generic_param(tt)) return true;
        }
        return false;
    }

    void emit_function_forward_decl(const cfire::ir::IrFnDecl& fn);

    void emit_function(const cfire::ir::IrFnDecl& fn);

    [[nodiscard]] static auto expr_references_ident(const cfire::ir::IrExprPtr& e, std::string_view ident) -> bool {
        if (!e || ident.empty()) return false;
        return std::visit([&](const auto& ex) -> bool {
            using T = std::decay_t<decltype(ex)>;
            if constexpr (std::is_same_v<T, cfire::ir::IrLocalRef>) {
                return ex.name == ident || ex.cpp_name == ident;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrGlobalRef> || std::is_same_v<T, cfire::ir::IrFnRef>) {
                return ex.name == ident || ex.cpp_symbol == ident;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrEnumVariantRef>) {
                return ex.enum_name == ident || ex.variant_name == ident;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrFormatString>) {
                for (const auto& sn : ex.snippets) {
                    if (expr_references_ident(sn.expr, ident)) return true;
                }
                return ex.raw_pattern.find(ident) != std::string::npos;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrUnary>) {
                return expr_references_ident(ex.operand, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrBinary>) {
                return expr_references_ident(ex.left, ident) || expr_references_ident(ex.right, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrFieldAccess>) {
                return ex.field == ident || expr_references_ident(ex.object, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrIndex>) {
                return expr_references_ident(ex.object, ident) || expr_references_ident(ex.index, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrSliceRange>) {
                return expr_references_ident(ex.object, ident) ||
                       expr_references_ident(ex.start, ident) ||
                       expr_references_ident(ex.end, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrStructLit>) {
                for (const auto& f : ex.fields) {
                    if (expr_references_ident(f.value, ident)) return true;
                }
                return false;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrArrayLit> || std::is_same_v<T, cfire::ir::IrTupleLit>) {
                for (const auto& el : ex.elements) {
                    if (expr_references_ident(el, ident)) return true;
                }
                return false;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrClosureExpr>) {
                return stmts_reference_ident(ex.body, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrOr>) {
                return expr_references_ident(ex.inner, ident) ||
                       expr_references_ident(ex.fallback_val, ident) ||
                       stmts_reference_ident(ex.handler_body, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrTry> || std::is_same_v<T, cfire::ir::IrOwnCopy> ||
                                 std::is_same_v<T, cfire::ir::IrDeref> || std::is_same_v<T, cfire::ir::IrSeqCollect> ||
                                 std::is_same_v<T, cfire::ir::IrMove>) {
                return expr_references_ident(ex.inner, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrBuiltinCall>) {
                if (expr_references_ident(ex.receiver, ident)) return true;
                for (const auto& a : ex.args) if (expr_references_ident(a, ident)) return true;
                if (ex.block_arg && stmts_reference_ident(ex.block_arg->body, ident)) return true;
                return ex.op_name == ident;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMake>) {
                for (const auto& a : ex.args) if (expr_references_ident(a.value, ident)) return true;
                return false;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrFnCall>) {
                if (ex.callee_name == ident || ex.cpp_symbol == ident) return true;
                for (const auto& a : ex.args) if (expr_references_ident(a.value, ident)) return true;
                if (ex.block_arg && stmts_reference_ident(ex.block_arg->body, ident)) return true;
                return false;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMethodCall>) {
                if (ex.method_name == ident || expr_references_ident(ex.receiver, ident)) return true;
                for (const auto& a : ex.args) if (expr_references_ident(a.value, ident)) return true;
                if (ex.block_arg && stmts_reference_ident(ex.block_arg->body, ident)) return true;
                return false;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrEnumVariantCtor>) {
                for (const auto& a : ex.args) if (expr_references_ident(a, ident)) return true;
                return false;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrClosureCall>) {
                if (expr_references_ident(ex.callee, ident)) return true;
                for (const auto& a : ex.args) if (expr_references_ident(a.value, ident)) return true;
                if (ex.block_arg && stmts_reference_ident(ex.block_arg->body, ident)) return true;
                return false;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignCall>) {
                if (ex.raw_callee_cpp.find(ident) != std::string::npos || expr_references_ident(ex.raw_callee, ident)) return true;
                for (const auto& a : ex.args) if (expr_references_ident(a.value, ident)) return true;
                if (ex.block_arg && stmts_reference_ident(ex.block_arg->body, ident)) return true;
                return false;
            } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignExpr>) {
                return ex.raw_cpp.find(ident) != std::string::npos || expr_references_ident(ex.object, ident);
            } else if constexpr (std::is_same_v<T, cfire::ir::IrMatchExpr>) {
                if (expr_references_ident(ex.target, ident)) return true;
                for (const auto& arm : ex.arms) {
                    if (expr_references_ident(arm.guard, ident)) return true;
                    if (stmts_reference_ident(arm.body, ident)) return true;
                }
                return false;
            }
            return false;
        }, e->node);
    }

    // an escaping closure owns copies of the view parameters it uses, so it cannot outlive their text.
    [[nodiscard]] auto view_param_captures(const std::vector<cfire::ir::IrStmtPtr>& body) const -> std::string {
        std::string caps;
        for (const auto& [name, owned] : view_params_) {
            if (stmts_reference_ident(body, name)) caps += std::format(", {0} = {1}({0})", sanitize_cpp_ident(name), owned);
        }
        return caps;
    }

    [[nodiscard]] static auto stmts_reference_ident(const std::vector<cfire::ir::IrStmtPtr>& stmts, std::string_view ident) -> bool {
        if (ident.empty()) return false;
        for (const auto& s : stmts) {
            if (!s) continue;
            bool hit = std::visit([&](const auto& st) -> bool {
                using T = std::decay_t<decltype(st)>;
                if constexpr (std::is_same_v<T, cfire::ir::IrVarDecl>) {
                    return expr_references_ident(st.init, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrDestructureDecl>) {
                    return expr_references_ident(st.init, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrAssign>) {
                    return expr_references_ident(st.target, ident) || expr_references_ident(st.value, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrDestructureAssign>) {
                    for (const auto& t : st.targets) {
                        if (expr_references_ident(t.expr, ident)) return true;
                    }
                    return expr_references_ident(st.value, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrDefer>) {
                    return expr_references_ident(st.call, ident) ||
                           stmts_reference_ident(st.body, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrReturn>) {
                    return expr_references_ident(st.value, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrIf>) {
                    return expr_references_ident(st.unwrap_init, ident) ||
                           expr_references_ident(st.cond, ident) ||
                           stmts_reference_ident(st.then_body, ident) ||
                           stmts_reference_ident(st.else_body, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrFor>) {
                    return expr_references_ident(st.iter_expr, ident) ||
                           expr_references_ident(st.range_end, ident) ||
                           stmts_reference_ident(st.body, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrMatch>) {
                    if (expr_references_ident(st.target, ident)) return true;
                    for (const auto& arm : st.arms) {
                        if (expr_references_ident(arm.guard, ident)) return true;
                        if (stmts_reference_ident(arm.body, ident)) return true;
                    }
                    return false;
                } else if constexpr (std::is_same_v<T, cfire::ir::IrAsyncScope>) {
                    return expr_references_ident(st.workers, ident) ||
                           stmts_reference_ident(st.body, ident);
                } else if constexpr (std::is_same_v<T, cfire::ir::IrForeignBlock>) {
                    return st.raw_code.find(ident) != std::string::npos;
                } else if constexpr (std::is_same_v<T, cfire::ir::IrExprStmt>) {
                    return expr_references_ident(st.expr, ident);
                }
                return false;
            }, s->node);
            if (hit) return true;
        }
        return false;
    }

    void emit_try_unwrap_check(std::string_view tmp, int stmt_line, bool in_main) {
        writeln(std::format("if (!{}.has_value()) {{", tmp));
        ++indent_;
        const std::string esc_file = escape_line_path(display_source_path());
        const std::string esc_fn = escape_line_path(cur_fn_display_name_);
        if (in_main) {
            writeln(std::format("cfire::detail::push_error_frame({}.error(), \"{}\", {}, \"{}\");",
                tmp, esc_file, stmt_line, esc_fn));
            writeln(std::format("cfire::detail::report_error({}.error());", tmp));
            writeln("return 1;");
        } else if (in_test_) {
            writeln(std::format("cfire::detail::push_error_frame({}.error(), \"{}\", {}, \"{}\");",
                tmp, esc_file, stmt_line, esc_fn));
            writeln(std::format("cfire::fail_from_error({}.error(), \"{}\", {}, \"try\");",
                tmp, esc_file, stmt_line));
            writeln("return;");
        } else {
            writeln(std::format("return cfire::detail::push_error_frame_unexp(std::unexpected(std::move({}).error()), \"{}\", {}, \"{}\");",
                tmp, esc_file, stmt_line, esc_fn));
        }
        --indent_;
        writeln("}");
        last_source_line_ = -1;
    }

    [[nodiscard]] auto is_collections_map_type_name(std::string_view n) const -> bool {
        if (n.empty()) return false;
        std::string s(n);
        if (auto p = s.find('['); p != std::string::npos) s.resize(p);
        for (auto p = s.find("::"); p != std::string::npos; p = s.find("::")) s.replace(p, 2, ".");
        if (auto dot = s.find('.'); dot != std::string::npos) {
            std::string ns = s.substr(0, dot);
            if (auto it = core_aliases_.find(ns); it != core_aliases_.end()) ns = it->second;
            else if (auto it2 = cf_.core_aliases.find(ns); it2 != cf_.core_aliases.end()) ns = it2->second;
            std::string_view leaf = std::string_view(s).substr(dot + 1);
            return ns == "collections" && (leaf == "Map" || leaf == "SortedMap");
        }
        return used_core_.contains("collections") && (s == "Map" || s == "SortedMap");
    }

    [[nodiscard]] auto is_collections_container_name(std::string_view n) const -> bool {
        if (n.empty()) return false;
        std::string s(n);
        if (auto p = s.find('['); p != std::string::npos) s.resize(p);
        for (auto p = s.find("::"); p != std::string::npos; p = s.find("::")) s.replace(p, 2, ".");
        if (auto dot = s.find('.'); dot != std::string::npos) {
            std::string ns = s.substr(0, dot);
            if (auto it = core_aliases_.find(ns); it != core_aliases_.end()) ns = it->second;
            else if (auto it2 = cf_.core_aliases.find(ns); it2 != cf_.core_aliases.end()) ns = it2->second;
            std::string_view leaf = std::string_view(s).substr(dot + 1);
            return ns == "collections" &&
                   (leaf == "Set" || leaf == "Map" || leaf == "SortedSet" || leaf == "SortedMap" ||
                    leaf == "Deque" || leaf == "PriorityQueue" || leaf == "MinQueue");
        }
        return used_core_.contains("collections") &&
               (s == "Set" || s == "Map" || s == "SortedSet" || s == "SortedMap" ||
                s == "Deque" || s == "PriorityQueue" || s == "MinQueue");
    }

    [[nodiscard]] auto is_map_like_type_id(TypeId tid) const -> bool {
        for (int g = 0; g < 4 && tid.is_valid(); ++g) {
            const auto& td = cf_.type_table.get(tid);
            if (td.kind == TypeKind::Borrow || td.kind == TypeKind::MutBorrow) {
                tid = td.elem_type;
                continue;
            }
            if (td.kind == TypeKind::Map) return true;
            if (td.kind == TypeKind::GenericInst) return is_collections_map_type_name(td.base_name);
            return false;
        }
        return false;
    }

    [[nodiscard]] auto expr_contains_try_or_block_or(const cfire::ir::IrExprPtr& e) const -> bool;
    [[nodiscard]] auto stmt_contains_try_or_block_or(const cfire::ir::IrStmtPtr& s) const -> bool;
    void hoist_subexpr_tries(const cfire::ir::IrExprPtr& e, bool in_main, int stmt_line, bool is_top_handled = false);

    [[nodiscard]] auto is_core_ns_ident(std::string_view name) const -> bool {
        return cfire::modules::is_known_core_namespace(name) ||
               used_core_.contains(std::string(name)) ||
               core_aliases_.contains(std::string(name));
    }

    void emit_stmt(const cfire::ir::IrStmtPtr& s, bool in_main);
    void emit_or_handler_body(const cfire::ir::IrOr& or_ex, std::string_view tmp, bool in_main);
    void emit_match_common(
        const cfire::ir::IrExprPtr& target,
        TypeId target_type,
        cfire::ir::IrMatchKind kind,
        const std::string& enum_hint,
        bool is_move,
        const std::vector<cfire::ir::IrMatchArm>& arms,
        bool is_expr,
        bool in_main,
        std::ostringstream& sb
    );
    void emit_match_stmt(const cfire::ir::IrMatch& ms, bool in_main);
    void emit_match_arm_body(std::ostringstream& sb, const std::vector<cfire::ir::IrStmtPtr>& body, bool is_expr, bool in_main);
    [[nodiscard]] auto emit_match_expr(const cfire::ir::IrMatchExpr& me) -> std::string;
    [[nodiscard]] auto match_lambda_header() const -> std::string;
    TypeId match_expr_result_tid_{TypeId::Unknown()};

    struct InterpolationResult {
        std::string fmt_str{};
        std::vector<std::string> args{};
    };

    [[nodiscard]] auto is_local_type(const std::string& name) const -> bool {
        if (json_support::find_struct_decl(cf_, name, cur_pkg_) != nullptr ||
            json_support::find_enum_decl(cf_, name, cur_pkg_) != nullptr) {
            return true;
        }
        if (cf_.type_aliases.contains(name)) return true;
        if (!cur_pkg_.empty() && cf_.type_aliases.contains(cur_pkg_ + "." + name)) return true;
        return false;
    }

    [[nodiscard]] auto is_package_ident(const std::string& ident) const -> bool {
        if (ident.empty()) return false;
        std::string prefix = ident + ".";
        for (const auto& [k, _] : cf_.fn_sigs) {
            if (k.starts_with(prefix)) return true;
        }
        for (const auto& gv : cf_.ast.global_vars) {
            if (gv.package_name == ident) return true;
        }
        for (const auto& st : cf_.ast.structs) {
            if (st.package_name == ident) return true;
        }
        for (const auto& en : cf_.ast.enums) {
            if (en.package_name == ident) return true;
        }
        return false;
    }

    [[nodiscard]] auto is_ident_in_scope(const std::string& ident) const -> bool {
        if (cf_.fn_sigs.contains(ident)) return true;
        if (cf_.fn_sigs.contains(ident)) return true;
        if (is_core_ns_ident(ident)) return true;
        if (is_vendor_alias(ident)) return true;
        if (is_local_type(ident)) return true;
        if (ident == "i8" || ident == "i16" || ident == "i32" || ident == "i64" ||
            ident == "u8" || ident == "u16" || ident == "u32" || ident == "u64" ||
            ident == "usize" || ident == "isize" || ident == "f32" || ident == "f64" ||
            ident == "bool" || ident == "byte" || ident == "str") {
            return true;
        }
        for (const auto& gv : cf_.ast.global_vars) {
            if (gv.name == ident) return true;
        }
        return false;
    }

    [[nodiscard]] auto resolve_concept_name(std::string_view bound) const -> std::string {
        if (auto it = cf_.interface_defs.find(std::string(bound)); it != cf_.interface_defs.end()) {
            return it->second.name;
        }
        if (bound == "Comparable" || bound == "Equatable" || bound == "Ordered" ||
            bound == "Numeric" || bound == "Integer" || bound == "Float" ||
            bound == "Hashable" || bound == "Formattable" || bound == "Default") {
            return "cfire::constraints::" + std::string(bound);
        }
        if (auto dot = bound.rfind('.'); dot != std::string_view::npos) {
            return std::string(bound.substr(dot + 1));
        }
        return std::string(bound);
    }

    [[nodiscard]] auto resolve_enum_cpp_name(std::string_view prefix) const -> std::string {
        if (prefix.empty()) return "";
        if (cf_.enums.contains(std::string(prefix))) return std::string(prefix);
        if (auto dot = prefix.find('.'); dot != std::string_view::npos) {
            std::string_view pkg = prefix.substr(0, dot);
            std::string_view ename = prefix.substr(dot + 1);
            std::string rpkg(pkg);
            for (const auto& [importer, amap] : cf_.ast.pkg_import_aliases) {
                (void)importer;
                if (auto ait = amap.find(rpkg); ait != amap.end()) {
                    rpkg = ait->second;
                    break;
                }
            }
            std::string std_mangled = std::format("cfire_std_{}__{}", rpkg, ename);
            if (cf_.enums.contains(std_mangled)) return std_mangled;
            std::string mangled = std::format("cfire_pkg_{}__{}", rpkg, ename);
            if (cf_.enums.contains(mangled)) return mangled;
            for (const auto& [k, en] : cf_.enums) {
                (void)k;
                std::string orig = en.name;
                if (orig.starts_with("cfire_std_") || orig.starts_with("cfire_pkg_")) {
                    if (auto sep = orig.find("__"); sep != std::string::npos) orig = orig.substr(sep + 2);
                }
                if ((en.package_name == rpkg || en.package_name == pkg) && orig == ename) return en.name;
            }
        }
        return std::string(prefix);
    }

    [[nodiscard]] auto format_template_clause(const std::vector<TypeParam>& tps) const -> std::string {
        if (tps.empty()) return "";
        const bool has_multi = std::any_of(tps.begin(), tps.end(), [](const TypeParam& tp) {
            return tp.constraints.size() > 1;
        });
        std::string tparams;
        std::string reqs;
        for (std::size_t i = 0; i < tps.size(); ++i) {
            if (i > 0) tparams += ", ";
            const auto& tp = tps[i];
            if (!has_multi && tp.constraints.size() == 1) {
                tparams += std::format("{} {}", resolve_concept_name(tp.constraints[0]), tp.name);
            } else {
                tparams += std::format("typename {}", tp.name);
                for (const auto& b : tp.constraints) {
                    if (!reqs.empty()) reqs += " && ";
                    reqs += std::format("{}<{}>", resolve_concept_name(b), tp.name);
                }
            }
        }
        if (!reqs.empty()) {
            return std::format("template <{}> requires ({})", tparams, reqs);
        }
        return std::format("template <{}>", tparams);
    }

    [[nodiscard]] static auto lower_cpp_int_literal(std::string_view lit) -> std::string {
        if (lit.starts_with("-0o") || lit.starts_with("-0O")) {
            std::string_view rest = lit.substr(3);
            const bool all_zero = !rest.empty() && std::all_of(rest.begin(), rest.end(), [](char c) { return c == '0'; });
            return all_zero ? "0" : ("-0" + std::string(rest));
        }
        if (lit.starts_with("0o") || lit.starts_with("0O")) {
            std::string_view rest = lit.substr(2);
            const bool all_zero = !rest.empty() && std::all_of(rest.begin(), rest.end(), [](char c) { return c == '0'; });
            return all_zero ? "0" : ("0" + std::string(rest));
        }
        return std::string(lit);
    }

    [[nodiscard]] static auto lower_default_expr_text(std::string_view d) -> std::string {
        if (d.empty() || d == "[]" || d == "...") return "{}";
        if (d.starts_with("0o") || d.starts_with("0O") || d.starts_with("-0o") || d.starts_with("-0O")) {
            return lower_cpp_int_literal(d);
        }
        return std::string(d);
    }

    static void append_utf8_codepoint(std::string& out, std::uint32_t cp) {
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    [[nodiscard]] static auto encode_cpp_octal_bytes(std::string_view bytes) -> std::string {
        std::string out;
        out.reserve(bytes.size() * 2);
        for (unsigned char uc : bytes) {
            switch (uc) {
                case '\\': out += "\\\\"; break;
                case '"': out += "\\\""; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\0': out += "\\000"; break;
                default:
                    if (uc >= 0x20 && uc <= 0x7E) {
                        out.push_back(static_cast<char>(uc));
                    } else {
                        out += std::format("\\{:03o}", static_cast<unsigned int>(uc));
                    }
                    break;
            }
        }
        return out;
    }

    // Decodes a raw cfire string literal snippet when it contains embedded NUL, `\u{...}`, or `\xHH` escapes
    // that could truncate at `\0` or greedily consume trailing hex digits in C++. Returns `{bytes, has_nul, reencode}`.
    [[nodiscard]] static auto decode_cfire_string_escapes(std::string_view raw, bool for_format = false) -> std::tuple<std::string, bool, bool> {
        std::string decoded;
        decoded.reserve(raw.size());
        bool has_nul = false;
        bool needs_reencode = false;
        for (std::size_t i = 0; i < raw.size();) {
            if (raw[i] != '\\' || i + 1 >= raw.size()) {
                decoded.push_back(raw[i]);
                ++i;
                continue;
            }
            char esc = raw[i + 1];
            if (esc == '0') {
                decoded.push_back('\0');
                has_nul = true;
                needs_reencode = true;
                i += 2;
            } else if (esc == 'n') { decoded.push_back('\n'); i += 2; }
            else if (esc == 't') { decoded.push_back('\t'); i += 2; }
            else if (esc == 'r') { decoded.push_back('\r'); i += 2; }
            else if (esc == 'b') { decoded.push_back('\b'); i += 2; }
            else if (esc == 'f') { decoded.push_back('\f'); i += 2; }
            else if (esc == 'v') { decoded.push_back('\v'); i += 2; }
            else if (esc == 'a') { decoded.push_back('\a'); i += 2; }
            else if (esc == '\\') { decoded.push_back('\\'); i += 2; }
            else if (esc == '"') { decoded.push_back('"'); i += 2; }
            else if (esc == '\'') { decoded.push_back('\''); i += 2; }
            else if (esc == '{' || esc == '}') {
                decoded.push_back(esc);
                if (for_format) decoded.push_back(esc);
                i += 2;
            }
            else if (esc == 'x' && i + 3 < raw.size() &&
                     std::isxdigit(static_cast<unsigned char>(raw[i + 2])) &&
                     std::isxdigit(static_cast<unsigned char>(raw[i + 3]))) {
                std::uint32_t b = 0;
                std::from_chars(raw.data() + i + 2, raw.data() + i + 4, b, 16);
                decoded.push_back(static_cast<char>(static_cast<unsigned char>(b)));
                if (b == 0) has_nul = true;
                needs_reencode = true;
                i += 4;
            } else if (esc == 'u' && i + 2 < raw.size() && raw[i + 2] == '{') {
                std::size_t j = i + 3;
                while (j < raw.size() && raw[j] != '}') ++j;
                if (j < raw.size() && j > i + 3) {
                    std::uint32_t cp = 0;
                    auto [ptr, ec] = std::from_chars(raw.data() + i + 3, raw.data() + j, cp, 16);
                    if (ec == std::errc{} && ptr == raw.data() + j) {
                        append_utf8_codepoint(decoded, cp);
                        if (cp == 0) has_nul = true;
                        needs_reencode = true;
                        i = j + 1;
                        continue;
                    }
                }
                decoded.push_back(raw[i]);
                decoded.push_back(esc);
                i += 2;
            } else if (esc == 'u' && i + 5 < raw.size()) {
                std::uint32_t cp = 0;
                auto [ptr, ec] = std::from_chars(raw.data() + i + 2, raw.data() + i + 6, cp, 16);
                if (ec == std::errc{} && ptr == raw.data() + i + 6) {
                    append_utf8_codepoint(decoded, cp);
                    if (cp == 0) has_nul = true;
                    needs_reencode = true;
                    i += 6;
                } else {
                    decoded.push_back(raw[i]);
                    decoded.push_back(esc);
                    i += 2;
                }
            } else {
                decoded.push_back(raw[i]);
                decoded.push_back(esc);
                i += 2;
            }
        }
        return {std::move(decoded), has_nul, needs_reencode};
    }

    [[nodiscard]] static auto rewrite_brace_escapes_preserving_escapes(std::string_view raw, bool for_format) -> std::string {
        std::string out;
        out.reserve(raw.size());
        for (std::size_t i = 0; i < raw.size();) {
            if (raw[i] == '\\' && i + 1 < raw.size()) {
                char esc = raw[i + 1];
                if (esc == '{' || esc == '}') {
                    out.push_back(esc);
                    if (for_format) out.push_back(esc);
                    i += 2;
                    continue;
                }
                out.push_back(raw[i]);
                out.push_back(esc);
                if (esc == 'u' && i + 2 < raw.size() && raw[i + 2] == '{') {
                    std::size_t k = i + 2;
                    while (k < raw.size() && raw[k] != '}') {
                        out.push_back(raw[k++]);
                    }
                    if (k < raw.size()) out.push_back(raw[k++]);
                    i = k;
                } else {
                    i += 2;
                }
                continue;
            }
            out.push_back(raw[i++]);
        }
        return out;
    }

    [[nodiscard]] static auto lower_string_literal_cpp(std::string_view raw) -> std::string {
        auto [decoded, has_nul, needs_reencode] = decode_cfire_string_escapes(raw, false);
        if (has_nul) {
            return std::format("cfire::str_ref(\"{}\", {})", encode_cpp_octal_bytes(decoded), decoded.size());
        }
        if (needs_reencode) {
            return std::format("\"{}\"", encode_cpp_octal_bytes(decoded));
        }
        return std::format("\"{}\"", escape_unescaped_quotes(rewrite_brace_escapes_preserving_escapes(raw, false)));
    }

    [[nodiscard]] static auto escape_format_literal_segment(std::string_view raw) -> std::string {
        auto [decoded, has_nul, needs_reencode] = decode_cfire_string_escapes(raw, true);
        if (needs_reencode) {
            return encode_cpp_octal_bytes(decoded);
        }
        return escape_unescaped_quotes(rewrite_brace_escapes_preserving_escapes(raw, true));
    }

    [[nodiscard]] auto infer_elem_cpp_type(const cfire::ir::IrExprPtr& e) const -> std::string {
        if (!e) return "";
        if (e->type.is_valid() && !e->type.is_unknown() &&
            !std::holds_alternative<cfire::ir::IrLiteral>(e->node) &&
            !std::holds_alternative<cfire::ir::IrArrayLit>(e->node) &&
            !std::holds_alternative<cfire::ir::IrTupleLit>(e->node) &&
            !std::holds_alternative<cfire::ir::IrUnary>(e->node)) {
            if (auto lt = lower_type_id(e->type, LowerContext::Value)) return *lt;
        }
        if (const auto* lit = std::get_if<cfire::ir::IrLiteral>(&e->node)) {
            if (lit->kind == TokenKind::String || lit->kind == TokenKind::RawString) return "std::string";
            if (lit->kind == TokenKind::Int) return "std::int64_t";
            if (lit->kind == TokenKind::Float) return "double";
            if (lit->kind == TokenKind::Char) return "cfire::Char";
            if (lit->kind == TokenKind::Byte) return "std::uint8_t";
            if (lit->kind == TokenKind::KwTrue || lit->kind == TokenKind::KwFalse) return "bool";
        }
        if (std::holds_alternative<cfire::ir::IrFormatString>(e->node)) return "std::string";
        if (const auto* un = std::get_if<cfire::ir::IrUnary>(&e->node); un && (un->op == "-" || un->op == "+") && un->operand) {
            return infer_elem_cpp_type(un->operand);
        }
        if (const auto* nested_arr = std::get_if<cfire::ir::IrArrayLit>(&e->node)) {
            return infer_array_lit_cpp_type(*nested_arr);
        }
        if (const auto* tup = std::get_if<cfire::ir::IrTupleLit>(&e->node); tup && !tup->elements.empty()) {
            std::string inner;
            for (std::size_t i = 0; i < tup->elements.size(); ++i) {
                std::string et = infer_elem_cpp_type(tup->elements[i]);
                if (et.empty()) return "";
                if (i > 0) inner += ", ";
                inner += et;
            }
            return std::format("std::tuple<{}>", inner);
        }
        if (const auto* slit = std::get_if<cfire::ir::IrStructLit>(&e->node); slit && !slit->type_name.empty()) {
            TypeRef tr;
            tr.name = slit->type_name;
            tr.type_args = slit->type_args;
            return lower_owning_type(tr);
        }
        return "";
    }

    [[nodiscard]] auto infer_array_lit_cpp_type(const cfire::ir::IrArrayLit& arr) const -> std::string {
        if (arr.elements.empty()) {
            if (arr.elem_type.is_valid() && !arr.elem_type.is_unknown()) {
                if (auto et = lower_type_id(arr.elem_type, LowerContext::Return)) {
                    return std::format("std::vector<{}>", *et);
                }
            }
            return "";
        }
        std::string et = infer_elem_cpp_type(arr.elements[0]);
        if (et.empty()) return "";
        return std::format("std::vector<{}>", et);
    }

    [[nodiscard]] static auto escape_unescaped_quotes(std::string_view sv) -> std::string {
        std::string out;
        out.reserve(sv.size());
        for (std::size_t i = 0; i < sv.size(); ++i) {
            if (sv[i] == '"' && (i == 0 || sv[i - 1] != '\\')) {
                out += "\\\"";
            } else {
                out.push_back(sv[i]);
            }
        }
        return out;
    }

    [[nodiscard]] auto emit_expr(const cfire::ir::IrExprPtr& e) -> std::string;
    [[nodiscard]] auto emit_typed_tuple(const cfire::ir::IrTupleLit& tup, const TypeRef& tr) -> std::string;
    [[nodiscard]] auto emit_format_string_ir(const cfire::ir::IrFormatString& fs, int line) -> std::pair<std::string, std::vector<std::string>>;
    [[nodiscard]] auto infer_closure_expr_cpp_type(
        const cfire::ir::IrExprPtr& e,
        const std::unordered_map<std::string, std::string>& local_types
    ) const -> std::string;
    auto analyze_closure_returns(
        const std::vector<cfire::ir::IrStmtPtr>& stmts,
        std::unordered_map<std::string, std::string>& local_types,
        bool& has_fallible,
        bool& has_val_ret,
        std::string& val_ret_cpp
    ) const -> void;
    [[nodiscard]] auto emit_closure(const cfire::ir::IrClosureExpr& cl, int expr_line = -1) -> std::string;
    [[nodiscard]] auto emit_ir_arg(std::string_view intent, const cfire::ir::IrExprPtr& val) -> std::string {
        std::string v = emit_in_mut_place(val, intent == "mut" || intent == "out");
        if (intent == "move" && !v.starts_with("std::move(")) {
            return std::format("std::move({})", v);
        }
        return v;
    }

    [[nodiscard]] auto lower_raw_owning_type(const TypeRef& tr) const -> std::string;

    [[nodiscard]] auto is_vendor_alias(std::string_view mod) const -> bool {
        if (cf_.vendor_aliases.contains(std::string(mod))) return true;
        for (const auto& [_, alias] : used_vendor_) {
            if (alias == mod) return true;
        }
        return false;
    }

    [[nodiscard]] auto is_cpp_qualifier(std::string_view mod) const -> bool {
        return mod == "cpp" || cf_.cpp_qualifiers.contains(std::string(mod));
    }

    [[nodiscard]] auto lower_owning_type(const TypeRef& tr) const -> std::string {
        std::string t = lower_raw_owning_type(tr);
        if (tr.is_optional) t = std::format("std::optional<{}>", t);
        if (tr.is_fallible) t = std::format("std::expected<{}, cfire::Error>", t);
        return t;
    }

    [[nodiscard]] auto lower_param_type(std::string_view intent, const TypeRef& tr) const -> std::string {
        if (intent == "mut" || intent == "out") return lower_owning_type(tr) + "&";
        if (intent == "move") return lower_owning_type(tr) + "&&";
        if (tr.is_ptr || tr.is_mut_ptr) return lower_owning_type(tr);
        if (tr.is_mut_borrow) {
            if (tr.is_slice && tr.elem_type) {
                return std::format("std::span<{}>", lower_owning_type(*tr.elem_type));
            }
            if (tr.name == "str") return "std::string&";
            return lower_owning_type(tr);
        }
        if (tr.is_borrow) {
            if (tr.is_slice && tr.elem_type) {
                return std::format("std::span<const {}>", lower_owning_type(*tr.elem_type));
            }
            if (tr.name == "str") return "cfire::str_ref";
            return lower_owning_type(tr);
        }
        // read-only `str` is a view, so slices and literals pass without a copy.
        if (tr.name == "str" && !tr.is_optional && !tr.is_fallible && tr.smart_wrap.empty()) return "cfire::str_ref";
        if (tr.is_slice && tr.elem_type) {
            // so is a read-only `[]T`, which takes sub-slices too (`[]bool` has no contiguous storage).
            const std::string elem = lower_owning_type(*tr.elem_type);
            if (elem != "bool" && !tr.is_optional && !tr.is_fallible && tr.smart_wrap.empty() && !mentions_generic_param(*tr.elem_type)) {
                return std::format("cfire::slice_ref<{}>", elem);
            }
            return std::format("const std::vector<{}>&", elem);
        }
        if (tr.name == "path") return "const std::filesystem::path&";
        if (tr.name == "i8" || tr.name == "i16" || tr.name == "i32" || tr.name == "i64" ||
            tr.name == "u8" || tr.name == "byte" || tr.name == "char" || tr.name == "u16" || tr.name == "u32" ||
            tr.name == "u64" || tr.name == "usize" || tr.name == "isize" ||
            tr.name == "f32" || tr.name == "f64" || tr.name == "bool" ||
            tr.name == "abi.Handle" || tr.name == "abi::Handle" ||
            tr.name == "abi.Ptr" || tr.name == "abi::Ptr" ||
            tr.name == "abi.OwnedStrPtr" || tr.name == "abi::OwnedStrPtr" ||
            tr.name == "abi.ByteMutPtr" || tr.name == "abi::ByteMutPtr" ||
            tr.name == "abi.F32Ptr" || tr.name == "abi::F32Ptr" ||
            tr.name == "abi.F32MutPtr" || tr.name == "abi::F32MutPtr" ||
            tr.name == "abi.MutPtr" || tr.name == "abi::MutPtr" ||
            tr.name == "abi.StrViewsPtr" || tr.name == "abi::StrViewsPtr" ||
            tr.name == "abi.Status" || tr.name == "abi::Status") {
            return lower_owning_type(tr);
        }
        return "const " + lower_owning_type(tr) + "&";
    }

    [[nodiscard]] auto lower_return_type(const TypeRef& tr) const -> std::string {
        return lower_owning_type(tr);
    }

    [[nodiscard]] auto is_non_value_field_type_impl(
        const TypeRef& tr,
        std::string_view owner_pkg,
        std::unordered_set<std::string>& visiting
    ) const -> bool {
        if (tr.is_ptr || tr.is_mut_ptr || tr.is_borrow ||
            tr.is_mut_borrow || tr.is_fn || !tr.smart_wrap.empty() || tr.is_map) {
            return true;
        }
        if (tr.is_optional) {
            TypeRef inner = tr;
            inner.is_optional = false;
            return is_non_value_field_type_impl(inner, owner_pkg, visiting);
        }
        if (tr.is_slice && tr.elem_type) return is_non_value_field_type_impl(*tr.elem_type, owner_pkg, visiting);
        std::string n = json_support::normalize_type_lookup_name(tr.name);
        if (json_support::is_json_primitive_name(n)) {
            return false;
        }
        if (n.starts_with("abi.") || n.starts_with("abi::")) {
            return true;
        }
        // Check user structs and enums first so user types (e.g. `File`, `App`, `Server`, `Session`,
        // `Conn`, `Listener`, `Mutex`, `Channel`) shadow stdlib handles consistently.
        if (const StructDecl* sub_st = json_support::find_struct_decl(cf_, n, owner_pkg)) {
            if (!sub_st->type_params.empty() || !tr.type_args.empty() ||
                sub_st->has_drop || sub_st->is_move_only) return true;
            if (visiting.contains(sub_st->name)) return false;
            visiting.insert(sub_st->name);
            for (const auto& sf : sub_st->fields) {
                if (is_non_value_field_type_impl(sf.type, sub_st->package_name, visiting)) {
                    visiting.erase(sub_st->name);
                    return true;
                }
            }
            visiting.erase(sub_st->name);
            return false;
        }
        if (const EnumDecl* en = json_support::find_enum_decl(cf_, n, owner_pkg)) {
            return !en->type_params.empty() || !tr.type_args.empty() || !json_support::is_unit_enum(*en);
        }
        if (n == "fs.FileInfo" || n == "FileInfo" ||
            n == "ipc.PeerCred" || n == "PeerCred") {
            return false;
        }
        if (is_collections_container_name(n) ||
            n.starts_with("cpp.") || n.starts_with("webui.") ||
            n.starts_with("sync.") || n.starts_with("sqlite.") ||
            n.starts_with("ssh.") || n.starts_with("fs.") ||
            n.starts_with("net.") || n.starts_with("http.") ||
            n.starts_with("ipc.") || n.starts_with("websocket.") ||
            n == "App" || n == "Mutex" || n == "WaitGroup" || n == "Channel" ||
            n == "Conn" || n == "Session" || n == "File" || n == "TcpConn" || n == "TcpListener" ||
            n == "Listener" || n == "HttpServer" || n == "Server" ||
            json_support::is_json_dynamic_value_name(n, &cf_)) {
            return true;
        }
        return false;
    }

    [[nodiscard]] auto is_non_value_field_type(const TypeRef& tr, int /*depth*/ = 0) const -> bool {
        std::unordered_set<std::string> visiting;
        return is_non_value_field_type_impl(tr, cur_pkg_, visiting);
    }

    [[nodiscard]] auto can_emit_json_field_type(const TypeRef& tr, int /*depth*/ = 0) const -> bool {
        std::unordered_set<std::string> visiting;
        return json_support::check_json_type_ref(cf_, tr, "", cur_pkg_, visiting, nullptr);
    }
};

[[nodiscard]] CFIRE_CG_INLINE auto emit_cpp(const cfire::ir::IrProgram& prog) -> std::string;
[[nodiscard]] CFIRE_CG_INLINE auto emit_cpp(const cfire::ir::IrProgram& prog, bool test_mode) -> std::string;
[[nodiscard]] CFIRE_CG_INLINE auto emit_sharded_cpp(const cfire::ir::IrProgram& prog) -> ShardedEmission;
[[nodiscard]] CFIRE_CG_INLINE auto emit_sharded_cpp(const cfire::ir::IrProgram& prog, bool test_mode) -> ShardedEmission;
[[nodiscard]] CFIRE_CG_INLINE auto emit_cpp(const CheckedFile& cf, bool test_mode = false) -> std::string;
[[nodiscard]] CFIRE_CG_INLINE auto emit_sharded_cpp(const CheckedFile& cf, bool test_mode = false) -> ShardedEmission;

} // namespace cfire::frontend

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_CODEGEN_DECL_IMPL)
#include "codegen/declarations.hpp"
#include "codegen/reflect.hpp"
#include "codegen/test_runner.hpp"

namespace cfire::frontend {
[[nodiscard]] CFIRE_CG_INLINE auto emit_cpp(const cfire::ir::IrProgram& prog) -> std::string {
    Emitter em(prog);
    return em.emit_cpp();
}

[[nodiscard]] CFIRE_CG_INLINE auto emit_cpp(const cfire::ir::IrProgram& prog, bool test_mode) -> std::string {
    Emitter em(prog);
    em.test_mode_ = test_mode;
    return em.emit_cpp();
}

[[nodiscard]] CFIRE_CG_INLINE auto emit_sharded_cpp(const cfire::ir::IrProgram& prog) -> ShardedEmission {
    Emitter em(prog);
    return em.emit_sharded();
}

[[nodiscard]] CFIRE_CG_INLINE auto emit_sharded_cpp(const cfire::ir::IrProgram& prog, bool test_mode) -> ShardedEmission {
    Emitter em(prog);
    em.test_mode_ = test_mode;
    return em.emit_sharded();
}

[[nodiscard]] CFIRE_CG_INLINE auto emit_cpp(const CheckedFile& cf, bool test_mode) -> std::string {
    auto prog = cfire::ir::lower_to_ir(cf, test_mode);
    if (cf.errors.empty()) {
        if (auto verrs = cfire::ir::verify_ir(prog); !verrs.empty()) {
            throw std::runtime_error(verrs[0].message);
        }
        auto mir = cfire::ir::lower_mir_3a(prog);
        if (auto m3a = cfire::ir::verify_mir_3a(mir); !m3a.empty()) {
            throw std::runtime_error(m3a[0].message);
        }
        cfire::ir::lower_mir_3b(mir, prog);
        if (auto m3b = cfire::ir::verify_mir_3b(mir); !m3b.empty()) {
            throw std::runtime_error(m3b[0].message);
        }
        prog.mir = std::make_shared<cfire::ir::MirProgram>(std::move(mir));
    }
    return emit_cpp(prog);
}

[[nodiscard]] CFIRE_CG_INLINE auto emit_sharded_cpp(const CheckedFile& cf, bool test_mode) -> ShardedEmission {
    auto prog = cfire::ir::lower_to_ir(cf, test_mode);
    if (cf.errors.empty()) {
        if (auto verrs = cfire::ir::verify_ir(prog); !verrs.empty()) {
            throw std::runtime_error(verrs[0].message);
        }
        auto mir = cfire::ir::lower_mir_3a(prog);
        if (auto m3a = cfire::ir::verify_mir_3a(mir); !m3a.empty()) {
            throw std::runtime_error(m3a[0].message);
        }
        cfire::ir::lower_mir_3b(mir, prog);
        if (auto m3b = cfire::ir::verify_mir_3b(mir); !m3b.empty()) {
            throw std::runtime_error(m3b[0].message);
        }
        prog.mir = std::make_shared<cfire::ir::MirProgram>(std::move(mir));
    }
    return emit_sharded_cpp(prog);
}
} // namespace cfire::frontend
#endif

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_CODEGEN_BODY_IMPL)
#include "codegen/stmt.hpp"
#include "codegen/expr.hpp"

namespace cfire::frontend {
CFIRE_CG_INLINE auto Emitter::emit_make(const cfire::ir::IrMake& mk, TypeId /*result_type*/) -> std::string {
    const TypeRef& ta = mk.target_type;
    std::string args;
    for (std::size_t i = 0; i < mk.args.size(); ++i) {
        if (i > 0) args += ", ";
        args += emit_ir_arg(mk.args[i].intent, mk.args[i].value);
    }
    if (!ta.smart_wrap.empty() && ta.elem_type) {
        const char* helper = ta.smart_wrap == "own" ? "cfire::make_own" : "cfire::make_shared_ptr";
        std::string inner = lower_owning_type(*ta.elem_type);
        if (std::string ctor = user_ctor_name(*ta.elem_type); !ctor.empty() && !mk.make_from_value) {
            return std::format("{}<{}>({}({}))", helper, inner, ctor, args);
        }
        return std::format("{}<{}>({})", helper, inner, args);
    }
    if (ta.is_slice && ta.elem_type) {
        if (mk.args.empty()) {
            return std::format("std::vector<{}>{{}}", lower_owning_type(*ta.elem_type));
        }
        return std::format("cfire::make_slice<{}>({})", lower_owning_type(*ta.elem_type), args);
    }
    if (ta.is_map || ta.is_array) return std::format("{}{{}}", lower_owning_type(ta));
    if (std::string ctor = user_ctor_name(ta); !ctor.empty()) {
        if (!ta.type_args.empty()) {
            std::string targs;
            for (std::size_t i = 0; i < ta.type_args.size(); ++i) {
                if (i > 0) targs += ", ";
                targs += lower_owning_type(ta.type_args[i]);
            }
            return std::format("{}<{}>({})", ctor, targs, args);
        }
        return std::format("{}({})", ctor, args);
    }
    std::string spelled = ta.name;
    for (auto p = spelled.find("::"); p != std::string::npos; p = spelled.find("::")) spelled.replace(p, 2, ".");
    if (auto dot = spelled.find('.'); dot != std::string::npos) {
        std::string ns = spelled.substr(0, dot);
        if (auto it = core_aliases_.find(ns); it != core_aliases_.end()) ns = it->second;
        if (const auto* sc = find_stdlib_ctor_for(ns, std::string_view(spelled).substr(dot + 1))) {
            used_core_.insert(std::string(sc->ns));
            if (sc->generic && !ta.type_args.empty()) {
                if (sc->type == "Mutex" && ta.type_args[0].name == "void") return "cfire::sync::MutexT<void>{}";
                std::string targs_cpp;
                for (std::size_t ti = 0; ti < ta.type_args.size(); ++ti) {
                    if (ti > 0) targs_cpp += ", ";
                    targs_cpp += lower_owning_type(ta.type_args[ti]);
                }
                std::string ctor_args = args;
                if (sc->ns == "collections" && !mk.args.empty()) {
                    std::string opt_args;
                    for (std::size_t ai = 0; ai < mk.args.size(); ++ai) {
                        if (ai > 0) opt_args += ", ";
                        std::string val_cpp = emit_ir_arg(mk.args[ai].intent, mk.args[ai].value);
                        const auto& lbl = mk.args[ai].label;
                        if (lbl == "less") opt_args += std::format("cfire::collections::opt_less({})", val_cpp);
                        else if (lbl == "by") opt_args += std::format("cfire::collections::opt_by({})", val_cpp);
                        else if (lbl == "unique_by") opt_args += std::format("cfire::collections::opt_unique_by({})", val_cpp);
                        else if (lbl == "eq") opt_args += std::format("cfire::collections::opt_eq({})", val_cpp);
                        else if (lbl == "hash") opt_args += std::format("cfire::collections::opt_hash({})", val_cpp);
                        else opt_args += val_cpp;
                    }
                    ctor_args = std::move(opt_args);
                }
                return std::format("{}<{}>({})", sc->cpp, targs_cpp, ctor_args);
            }
            // Labeled arguments (`tls: cfg`) go to their parameter; skipped ones get their declared default.
            if (const auto* sig = StdlibCatalogIndex::instance().find_ns_fn(sc->ns, std::string(sc->type) + ".make");
                sig && std::any_of(mk.args.begin(), mk.args.end(), [](const auto& a) { return !a.label.empty(); })) {
                std::vector<std::string> vals(sig->params.size());
                std::size_t next_pos = 0;
                std::size_t last = 0;
                for (const auto& a : mk.args) {
                    std::size_t slot = vals.size();
                    if (!a.label.empty()) {
                        for (std::size_t k = 0; k < sig->params.size(); ++k) {
                            if (sig->params[k].name == a.label) { slot = k; break; }
                        }
                    } else {
                        while (next_pos < vals.size() && !vals[next_pos].empty()) ++next_pos;
                        slot = next_pos++;
                    }
                    if (slot < vals.size()) {
                        vals[slot] = emit_ir_arg(a.intent, a.value);
                        last = std::max(last, slot + 1);
                    }
                }
                std::string placed;
                for (std::size_t k = 0; k < last; ++k) {
                    std::string v = vals[k];
                    if (v.empty()) v = lower_default_expr_text(sig->params[k].default_text);
                    placed += (k > 0 ? ", " : "") + v;
                }
                return std::format("{}({})", sc->cpp, placed);
            }
            return std::format("{}({})", sc->cpp, args);
        }
    }
    return std::format("{}{{{}}}", lower_owning_type(ta), args);
}

} // namespace cfire::frontend

namespace cfire::frontend {
} // namespace cfire::frontend
#endif

#undef CFIRE_CG_INLINE
#endif
