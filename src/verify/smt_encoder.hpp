#pragma once
// src/verify/smt_encoder.hpp — Pure HIR/AST -> SMT-LIB2 Verification Condition Generator (CF-294)

#include "verify_types.hpp"
#include "../ir/ir.hpp"
#include "../sema/json_support.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cfire::verify {

struct EncodedVC {
    std::string fn_name{};
    std::string file{};
    int line = 1;
    std::string kind{};      // "ensures", "invariant", "div-zero", "bounds"
    std::string expr_text{};
    IntModel model = IntModel::Algebra;
    std::string smt2_query{};
    std::string unsupported_reason{};
    std::vector<std::pair<std::string, std::string>> sym_map{}; // (smt_name, display_name)
};

namespace detail {

[[nodiscard]] inline auto sanitize_smt_sym(std::string_view raw) -> std::string {
    std::string out;
    out.reserve(raw.size() + 2);
    for (char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    if (out.empty()) out = "_v";
    return out;
}

[[nodiscard]] inline auto bv64_hex_lit(std::uint64_t v) -> std::string {
    return std::format("#x{:016x}", v);
}

[[nodiscard]] inline auto int_lit_smt(std::int64_t v, IntModel model) -> std::string {
    if (model == IntModel::BitVec64) {
        return bv64_hex_lit(static_cast<std::uint64_t>(v));
    }
    if (v < 0) {
        if (v == INT64_MIN) return "(- 9223372036854775808)";
        return std::format("(- {})", -v);
    }
    return std::to_string(v);
}

[[nodiscard]] inline auto parse_int_lexeme(std::string_view s) -> std::optional<std::int64_t> {
    std::string clean;
    clean.reserve(s.size());
    for (char c : s) {
        if (c != '_') clean.push_back(c);
    }
    if (clean.empty()) return std::nullopt;
    try {
        std::size_t pos = 0;
        int base = 10;
        if (clean.starts_with("0x") || clean.starts_with("0X")) base = 16;
        else if (clean.starts_with("0b") || clean.starts_with("0B")) {
            std::uint64_t v = 0;
            for (std::size_t i = 2; i < clean.size(); ++i) {
                if (clean[i] != '0' && clean[i] != '1') return std::nullopt;
                v = (v << 1) | static_cast<std::uint64_t>(clean[i] - '0');
            }
            return static_cast<std::int64_t>(v);
        }
        long long val = std::stoll(clean, &pos, base);
        if (pos == clean.size()) return static_cast<std::int64_t>(val);
    } catch (...) {
        // Ignore overflow/parse errors
    }
    return std::nullopt;
}

[[nodiscard]] inline auto is_bitwise_op(std::string_view op) noexcept -> bool {
    return op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>" || op == "~" ||
           op == "&=" || op == "|=" || op == "^=" || op == "<<=" || op == ">>=";
}

[[nodiscard]] inline auto ast_expr_uses_bitwise(const frontend::ExprPtr& e) -> bool {
    bool found = false;
    frontend::visit_expr_tree(e, [&](const frontend::ExprPtr& node) -> bool {
        if (!node || found) return false;
        if (const auto* b = std::get_if<frontend::BinaryExpr>(&node->node)) {
            if (is_bitwise_op(b->op)) { found = true; return false; }
        } else if (const auto* u = std::get_if<frontend::UnaryExpr>(&node->node)) {
            if (is_bitwise_op(u->op)) { found = true; return false; }
        }
        return true;
    });
    return found;
}

[[nodiscard]] inline auto ir_expr_uses_bitwise(const ir::IrExprPtr& e) -> bool;

[[nodiscard]] inline auto ir_stmt_uses_bitwise(const ir::IrStmtPtr& s) -> bool {
    if (!s) return false;
    return std::visit([&](const auto& st) -> bool {
        using T = std::decay_t<decltype(st)>;
        if constexpr (std::is_same_v<T, ir::IrVarDecl>) {
            return ir_expr_uses_bitwise(st.init);
        } else if constexpr (std::is_same_v<T, ir::IrAssign>) {
            return is_bitwise_op(st.op) || ir_expr_uses_bitwise(st.target) || ir_expr_uses_bitwise(st.value);
        } else if constexpr (std::is_same_v<T, ir::IrReturn>) {
            return ir_expr_uses_bitwise(st.value);
        } else if constexpr (std::is_same_v<T, ir::IrExprStmt>) {
            return ir_expr_uses_bitwise(st.expr);
        } else if constexpr (std::is_same_v<T, ir::IrIf>) {
            if (ir_expr_uses_bitwise(st.cond) || ir_expr_uses_bitwise(st.unwrap_init)) return true;
            for (const auto& x : st.then_body) if (ir_stmt_uses_bitwise(x)) return true;
            for (const auto& x : st.else_body) if (ir_stmt_uses_bitwise(x)) return true;
            return false;
        } else if constexpr (std::is_same_v<T, ir::IrFor>) {
            if (ir_expr_uses_bitwise(st.iter_expr) || ir_expr_uses_bitwise(st.range_end)) return true;
            for (const auto& x : st.body) if (ir_stmt_uses_bitwise(x)) return true;
            return false;
        } else if constexpr (std::is_same_v<T, ir::IrMatch>) {
            if (ir_expr_uses_bitwise(st.target)) return true;
            for (const auto& arm : st.arms) {
                if (ir_expr_uses_bitwise(arm.guard)) return true;
                for (const auto& x : arm.body) if (ir_stmt_uses_bitwise(x)) return true;
            }
            return false;
        } else {
            return false;
        }
    }, s->node);
}

[[nodiscard]] inline auto ir_expr_uses_bitwise(const ir::IrExprPtr& e) -> bool {
    if (!e) return false;
    return std::visit([&](const auto& ex) -> bool {
        using T = std::decay_t<decltype(ex)>;
        if constexpr (std::is_same_v<T, ir::IrUnary>) {
            return is_bitwise_op(ex.op) || ir_expr_uses_bitwise(ex.operand);
        } else if constexpr (std::is_same_v<T, ir::IrBinary>) {
            return is_bitwise_op(ex.op) || ir_expr_uses_bitwise(ex.left) || ir_expr_uses_bitwise(ex.right);
        } else if constexpr (std::is_same_v<T, ir::IrMatchExpr>) {
            if (ir_expr_uses_bitwise(ex.target)) return true;
            for (const auto& arm : ex.arms) {
                if (ir_expr_uses_bitwise(arm.guard)) return true;
                for (const auto& x : arm.body) if (ir_stmt_uses_bitwise(x)) return true;
            }
            return false;
        } else if constexpr (std::is_same_v<T, ir::IrFnCall>) {
            for (const auto& a : ex.args) if (ir_expr_uses_bitwise(a.value)) return true;
            return false;
        } else if constexpr (std::is_same_v<T, ir::IrMethodCall>) {
            if (ir_expr_uses_bitwise(ex.receiver)) return true;
            for (const auto& a : ex.args) if (ir_expr_uses_bitwise(a.value)) return true;
            return false;
        } else if constexpr (std::is_same_v<T, ir::IrIndex>) {
            return ir_expr_uses_bitwise(ex.object) || ir_expr_uses_bitwise(ex.index);
        } else if constexpr (std::is_same_v<T, ir::IrFieldAccess>) {
            return ir_expr_uses_bitwise(ex.object);
        } else {
            return false;
        }
    }, e->node);
}

[[nodiscard]] inline auto fn_uses_bitwise_ops(
    const ir::IrFnDecl& fn,
    const frontend::StructDecl* recv_st
) -> bool {
    for (const auto& c : fn.ast.requires_clauses) if (ast_expr_uses_bitwise(c.cond)) return true;
    for (const auto& c : fn.ast.ensures_clauses) if (ast_expr_uses_bitwise(c.cond)) return true;
    if (recv_st) {
        for (const auto& c : recv_st->invariant_clauses) if (ast_expr_uses_bitwise(c.cond)) return true;
    }
    for (const auto& s : fn.body) if (ir_stmt_uses_bitwise(s)) return true;
    return false;
}

[[nodiscard]] inline auto int_bounds_for_type(std::string_view tname) -> std::optional<std::pair<std::string, std::string>> {
    if (tname == "i64" || tname == "isize") {
        return std::pair<std::string, std::string>{"(- 9223372036854775808)", "9223372036854775807"};
    }
    if (tname == "i32") return std::pair<std::string, std::string>{"(- 2147483648)", "2147483647"};
    if (tname == "i16") return std::pair<std::string, std::string>{"(- 32768)", "32767"};
    if (tname == "i8") return std::pair<std::string, std::string>{"(- 128)", "127"};
    if (tname == "u64" || tname == "usize") return std::pair<std::string, std::string>{"0", "18446744073709551615"};
    if (tname == "u32") return std::pair<std::string, std::string>{"0", "4294967295"};
    if (tname == "u16") return std::pair<std::string, std::string>{"0", "65535"};
    if (tname == "u8" || tname == "byte") return std::pair<std::string, std::string>{"0", "255"};
    return std::nullopt;
}

[[nodiscard]] inline auto is_supported_scalar_int(std::string_view tname) -> bool {
    return int_bounds_for_type(tname).has_value();
}

struct SymVal {
    std::string term{};        // primary SMT term (or val part for Option)
    std::string opt_has{};     // non-empty if Option: bool SMT term for has_value
    std::string arr_len{};     // non-empty if Slice: length SMT term
    bool is_bool = false;
    bool is_slice = false;
    bool is_option = false;
    bool is_valid() const noexcept { return !term.empty() || is_option; }
};

struct SafetyObligation {
    std::string kind{};      // "div-zero" or "bounds"
    std::string expr_text{};
    int line = 1;
    std::string pc{};        // path condition under which obligation must hold
    std::string cond{};      // SMT formula that must hold
};

using SymEnv = std::unordered_map<std::string, SymVal>;

struct SymPath {
    std::string pc = "true";
    SymEnv env{};
    bool returned = false;
    SymVal ret_val{};
};

class SmtFnEncoder {
public:
    SmtFnEncoder(const ir::IrProgram& prog, const ir::IrFnDecl& fn, IntModel model)
        : prog_(prog), fn_(fn), model_(model) {
        if (fn_.ast.receiver && prog_.cf) {
            recv_st_ = frontend::json_support::find_struct_decl(*prog_.cf, fn_.ast.receiver->type.name, fn_.ast.package_name);
        }
        file_ = fn_.ast.source_path.empty() && prog_.cf ? prog_.cf->ast.path : fn_.ast.source_path;
    }

    [[nodiscard]] auto encode_all() -> std::vector<EncodedVC> {
        std::vector<EncodedVC> out;

        // 1. Declare receiver + parameter symbols and type-range axioms
        SymEnv entry_env;
        if (fn_.ast.receiver) {
            const auto& r = *fn_.ast.receiver;
            if (!declare_param(r.name, r.type, entry_env)) {
                return make_all_unknown(std::format("unsupported receiver type '{}'", r.type.name));
            }
        }
        for (const auto& p : fn_.ast.params) {
            if (!declare_param(p.name, p.type, entry_env)) {
                return make_all_unknown(std::format("unsupported parameter type '{}'", p.type.name));
            }
        }
        old_env_ = entry_env;

        // 2. Encode entry assumptions: requires + receiver invariants
        std::vector<std::string> assumptions;
        for (const auto& rc : fn_.ast.requires_clauses) {
            auto v = encode_ast_expr(rc.cond, old_env_, {}, "true");
            if (!v || !unsupported_.empty()) {
                return make_all_unknown(unsupported_.empty() ? "unsupported expression in 'requires'" : unsupported_);
            }
            assumptions.push_back(v->term);
        }
        if (recv_st_) {
            for (const auto& ic : recv_st_->invariant_clauses) {
                std::string b = ic.binder.empty() ? "self" : ic.binder;
                auto inv_env = old_env_;
                alias_struct_fields(inv_env, b, fn_.ast.receiver->name, *recv_st_);
                auto v = encode_ast_expr(ic.cond, inv_env, {}, "true");
                if (!v || !unsupported_.empty()) {
                    return make_all_unknown(unsupported_.empty() ? "unsupported expression in entry 'invariant'" : unsupported_);
                }
                assumptions.push_back(v->term);
            }
        }

        // 3. Symbolically execute pure HIR body
        std::vector<SymPath> paths;
        paths.push_back(SymPath{"true", entry_env, false, {}});
        exec_stmts(fn_.body, paths, 0);
        if (!unsupported_.empty()) {
            return make_all_unknown(unsupported_);
        }

        std::vector<SymPath> exit_paths;
        for (auto& p : paths) {
            exit_paths.push_back(std::move(p));
        }
        if (exit_paths.empty()) {
            exit_paths.push_back(SymPath{"true", entry_env, false, {}});
        }

        // 4. Emit safety VCs (div-zero, bounds)
        for (const auto& ob : safety_obs_) {
            std::string vc = smt_implies(ob.pc, ob.cond);
            EncodedVC evc;
            evc.fn_name = display_fn_name();
            evc.file = file_;
            evc.line = ob.line;
            evc.kind = ob.kind;
            evc.expr_text = ob.expr_text;
            evc.model = model_;
            evc.smt2_query = build_smt_script(assumptions, vc);
            evc.sym_map = sym_map_;
            out.push_back(std::move(evc));
        }

        // 5. Emit per-clause `ensures` VCs
        for (const auto& ec : fn_.ast.ensures_clauses) {
            std::vector<std::string> path_vcs;
            bool ok = true;
            for (const auto& p : exit_paths) {
                auto eval_env = p.env;
                if (!ec.binder.empty()) {
                    eval_env[ec.binder] = p.ret_val;
                }
                auto v = encode_ast_expr(ec.cond, eval_env, p.ret_val, p.pc);
                if (!v || !unsupported_.empty()) {
                    ok = false;
                    break;
                }
                path_vcs.push_back(smt_implies(p.pc, v->term));
            }
            EncodedVC evc;
            evc.fn_name = display_fn_name();
            evc.file = file_;
            evc.line = ec.line;
            evc.kind = "ensures";
            evc.expr_text = ec.source_text;
            evc.model = model_;
            evc.sym_map = sym_map_;
            if (!ok) {
                evc.unsupported_reason = unsupported_.empty() ? "unsupported expression in 'ensures'" : unsupported_;
            } else {
                evc.smt2_query = build_smt_script(assumptions, smt_and_all(path_vcs));
            }
            out.push_back(std::move(evc));
        }

        // 6. Emit per-clause exit `mut` receiver `invariant` VCs
        if (fn_.ast.receiver && fn_.ast.receiver->intent == "mut" && recv_st_) {
            for (const auto& ic : recv_st_->invariant_clauses) {
                std::string b = ic.binder.empty() ? "self" : ic.binder;
                std::vector<std::string> path_vcs;
                bool ok = true;
                for (const auto& p : exit_paths) {
                    auto eval_env = p.env;
                    alias_struct_fields(eval_env, b, fn_.ast.receiver->name, *recv_st_);
                    auto v = encode_ast_expr(ic.cond, eval_env, p.ret_val, p.pc);
                    if (!v || !unsupported_.empty()) {
                        ok = false;
                        break;
                    }
                    path_vcs.push_back(smt_implies(p.pc, v->term));
                }
                EncodedVC evc;
                evc.fn_name = display_fn_name();
                evc.file = file_;
                evc.line = ic.line;
                evc.kind = "invariant";
                evc.expr_text = ic.source_text;
                evc.model = model_;
                evc.sym_map = sym_map_;
                if (!ok) {
                    evc.unsupported_reason = unsupported_.empty() ? "unsupported expression in exit 'invariant'" : unsupported_;
                } else {
                    evc.smt2_query = build_smt_script(assumptions, smt_and_all(path_vcs));
                }
                out.push_back(std::move(evc));
            }
        }

        return out;
    }

private:
    const ir::IrProgram& prog_;
    const ir::IrFnDecl& fn_;
    const frontend::StructDecl* recv_st_ = nullptr;
    IntModel model_;
    std::string file_{};
    std::vector<std::string> decls_{};
    std::vector<std::string> type_axioms_{};
    std::vector<std::pair<std::string, std::string>> sym_map_{};
    std::vector<SafetyObligation> safety_obs_{};
    SymEnv old_env_{};
    std::string unsupported_{};
    int fresh_id_ = 0;

    [[nodiscard]] auto display_fn_name() const -> std::string {
        if (fn_.ast.receiver) {
            return std::format("{}.{}", fn_.ast.receiver->type.name, fn_.ast.name);
        }
        return fn_.ast.name;
    }

    [[nodiscard]] auto int_sort() const -> std::string {
        return (model_ == IntModel::BitVec64) ? "(_ BitVec 64)" : "Int";
    }

    [[nodiscard]] auto smt_and(const std::string& a, const std::string& b) const -> std::string {
        if (a == "true") return b;
        if (b == "true") return a;
        if (a == "false" || b == "false") return "false";
        return std::format("(and {} {})", a, b);
    }

    [[nodiscard]] auto smt_or(const std::string& a, const std::string& b) const -> std::string {
        if (a == "true" || b == "true") return "true";
        if (a == "false") return b;
        if (b == "false") return a;
        return std::format("(or {} {})", a, b);
    }

    [[nodiscard]] auto smt_not(const std::string& a) const -> std::string {
        if (a == "true") return "false";
        if (a == "false") return "true";
        return std::format("(not {})", a);
    }

    [[nodiscard]] auto smt_implies(const std::string& a, const std::string& b) const -> std::string {
        if (a == "true") return b;
        if (a == "false" || b == "true") return "true";
        return std::format("(=> {} {})", a, b);
    }

    [[nodiscard]] auto smt_and_all(const std::vector<std::string>& vs) const -> std::string {
        std::string acc = "true";
        for (const auto& v : vs) acc = smt_and(acc, v);
        return acc;
    }

    [[nodiscard]] auto make_all_unknown(std::string reason) const -> std::vector<EncodedVC> {
        std::vector<EncodedVC> out;
        for (const auto& ec : fn_.ast.ensures_clauses) {
            out.push_back(EncodedVC{display_fn_name(), file_, ec.line, "ensures", ec.source_text, model_, "", reason, {}});
        }
        if (fn_.ast.receiver && fn_.ast.receiver->intent == "mut" && recv_st_) {
            for (const auto& ic : recv_st_->invariant_clauses) {
                out.push_back(EncodedVC{display_fn_name(), file_, ic.line, "invariant", ic.source_text, model_, "", reason, {}});
            }
        }
        if (out.empty()) {
            out.push_back(EncodedVC{display_fn_name(), file_, fn_.ast.line, "function", display_fn_name(), model_, "", reason, {}});
        }
        return out;
    }

    auto declare_scalar(const std::string& key, const std::string& disp, const std::string& tname, SymEnv& env) -> bool {
        if (tname == "bool") {
            std::string sym = "p_" + sanitize_smt_sym(key);
            decls_.push_back(std::format("(declare-const {} Bool)", sym));
            sym_map_.emplace_back(sym, disp);
            env[key] = SymVal{sym, "", "", true, false, false};
            return true;
        }
        if (is_supported_scalar_int(tname)) {
            std::string sym = "p_" + sanitize_smt_sym(key);
            decls_.push_back(std::format("(declare-const {} {})", sym, int_sort()));
            sym_map_.emplace_back(sym, disp);
            if (model_ == IntModel::Algebra) {
                if (auto b = int_bounds_for_type(tname)) {
                    type_axioms_.push_back(std::format("(assert (and (<= {} {}) (<= {} {})))", b->first, sym, sym, b->second));
                }
            } else if (tname.starts_with('u') || tname == "byte") {
                type_axioms_.push_back(std::format("(assert (bvsge {} {}))", sym, bv64_hex_lit(0)));
            }
            env[key] = SymVal{sym, "", "", false, false, false};
            return true;
        }
        return false;
    }

    auto declare_param(const std::string& name, const frontend::TypeRef& tr, SymEnv& env) -> bool {
        if (tr.is_optional || tr.is_fallible || tr.is_ptr || tr.is_mut_ptr ||
            tr.is_map || tr.is_fn || tr.is_tuple || !tr.smart_wrap.empty()) {
            return false;
        }
        if (tr.is_slice) {
            if (!tr.elem_type || !is_supported_scalar_int(tr.elem_type->name)) return false;
            std::string arr_sym = "p_" + sanitize_smt_sym(name);
            std::string len_sym = arr_sym + "__len";
            decls_.push_back(std::format("(declare-const {} (Array {} {}))", arr_sym, int_sort(), int_sort()));
            decls_.push_back(std::format("(declare-const {} {})", len_sym, int_sort()));
            sym_map_.emplace_back(len_sym, name + ".length()");
            if (model_ == IntModel::Algebra) {
                type_axioms_.push_back(std::format("(assert (and (<= 0 {}) (<= {} 9223372036854775807)))", len_sym, len_sym));
            } else {
                type_axioms_.push_back(std::format("(assert (bvsge {} {}))", len_sym, bv64_hex_lit(0)));
            }
            env[name] = SymVal{arr_sym, "", len_sym, false, true, false};
            return true;
        }
        if (declare_scalar(name, name, tr.name, env)) return true;
        if (prog_.cf) {
            if (const auto* st = frontend::json_support::find_struct_decl(*prog_.cf, tr.name, fn_.ast.package_name)) {
                for (const auto& f : st->fields) {
                    if (!declare_param(name + "." + f.name, f.type, env)) return false;
                }
                env[name] = SymVal{"__struct__" + name, "", "", false, false, false};
                return true;
            }
        }
        return false;
    }

    void alias_struct_fields(SymEnv& env, const std::string& alias, const std::string& orig, const frontend::StructDecl& st) const {
        for (const auto& f : st.fields) {
            auto it = env.find(orig + "." + f.name);
            if (it != env.end()) {
                env[alias + "." + f.name] = it->second;
            }
        }
        env[alias] = SymVal{"__struct__" + alias, "", "", false, false, false};
    }

    [[nodiscard]] auto encode_binop(std::string_view op, const SymVal& l, const SymVal& r,
                                    const std::string& pc, int line, std::string_view expr_txt,
                                    bool record_safety) -> std::optional<SymVal> {
        if (op == "&&") return SymVal{smt_and(l.term, r.term), "", "", true, false, false};
        if (op == "||") return SymVal{smt_or(l.term, r.term), "", "", true, false, false};
        if (op == "==" || op == "!=") {
            std::string eq = std::format("(= {} {})", l.term, r.term);
            if (l.is_option || r.is_option) {
                std::string lh = l.is_option ? l.opt_has : "true";
                std::string rh = r.is_option ? r.opt_has : "true";
                eq = std::format("(and (= {} {}) (=> {} (= {} {})))", lh, rh, lh, l.term, r.term);
            }
            return SymVal{op == "==" ? eq : smt_not(eq), "", "", true, false, false};
        }
        if (model_ == IntModel::BitVec64) {
            if (op == "+") return SymVal{std::format("(bvadd {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "-") return SymVal{std::format("(bvsub {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "*") return SymVal{std::format("(bvmul {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "/") {
                if (record_safety && r.term != bv64_hex_lit(0)) {
                    safety_obs_.push_back({"div-zero", std::string(expr_txt), line, pc, std::format("(not (= {} {}))", r.term, bv64_hex_lit(0))});
                }
                return SymVal{std::format("(bvsdiv {} {})", l.term, r.term), "", "", false, false, false};
            }
            if (op == "%") {
                if (record_safety && r.term != bv64_hex_lit(0)) {
                    safety_obs_.push_back({"div-zero", std::string(expr_txt), line, pc, std::format("(not (= {} {}))", r.term, bv64_hex_lit(0))});
                }
                return SymVal{std::format("(bvsrem {} {})", l.term, r.term), "", "", false, false, false};
            }
            if (op == "&") return SymVal{std::format("(bvand {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "|") return SymVal{std::format("(bvor {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "^") return SymVal{std::format("(bvxor {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "<<") return SymVal{std::format("(bvshl {} {})", l.term, r.term), "", "", false, false, false};
            if (op == ">>") return SymVal{std::format("(bvashr {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "<") return SymVal{std::format("(bvslt {} {})", l.term, r.term), "", "", true, false, false};
            if (op == "<=") return SymVal{std::format("(bvsle {} {})", l.term, r.term), "", "", true, false, false};
            if (op == ">") return SymVal{std::format("(bvsgt {} {})", l.term, r.term), "", "", true, false, false};
            if (op == ">=") return SymVal{std::format("(bvsge {} {})", l.term, r.term), "", "", true, false, false};
        } else {
            if (op == "+") return SymVal{std::format("(+ {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "-") return SymVal{std::format("(- {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "*") return SymVal{std::format("(* {} {})", l.term, r.term), "", "", false, false, false};
            if (op == "/") {
                if (record_safety && r.term != "0") {
                    safety_obs_.push_back({"div-zero", std::string(expr_txt), line, pc, std::format("(not (= {} 0))", r.term)});
                }
                return SymVal{std::format("(cfire_div {} {})", l.term, r.term), "", "", false, false, false};
            }
            if (op == "%") {
                if (record_safety && r.term != "0") {
                    safety_obs_.push_back({"div-zero", std::string(expr_txt), line, pc, std::format("(not (= {} 0))", r.term)});
                }
                return SymVal{std::format("(cfire_rem {} {})", l.term, r.term), "", "", false, false, false};
            }
            if (op == "<") return SymVal{std::format("(< {} {})", l.term, r.term), "", "", true, false, false};
            if (op == "<=") return SymVal{std::format("(<= {} {})", l.term, r.term), "", "", true, false, false};
            if (op == ">") return SymVal{std::format("(> {} {})", l.term, r.term), "", "", true, false, false};
            if (op == ">=") return SymVal{std::format("(>= {} {})", l.term, r.term), "", "", true, false, false};
        }
        unsupported_ = std::format("unsupported binary operator '{}'", op);
        return std::nullopt;
    }

    [[nodiscard]] auto encode_unop(std::string_view op, const SymVal& v) -> std::optional<SymVal> {
        if (op == "!" || op == "not") return SymVal{smt_not(v.term), "", "", true, false, false};
        if (op == "-") {
            return SymVal{(model_ == IntModel::BitVec64) ? std::format("(bvneg {})", v.term) : std::format("(- {})", v.term), "", "", false, false, false};
        }
        if (op == "~" && model_ == IntModel::BitVec64) {
            return SymVal{std::format("(bvnot {})", v.term), "", "", false, false, false};
        }
        unsupported_ = std::format("unsupported unary operator '{}'", op);
        return std::nullopt;
    }

    [[nodiscard]] auto encode_place_key_ast(const frontend::ExprPtr& e) const -> std::optional<std::string> {
        if (!e) return std::nullopt;
        if (const auto* id = std::get_if<frontend::IdentExpr>(&e->node)) return id->name;
        if (const auto* mem = std::get_if<frontend::MemberExpr>(&e->node)) {
            if (auto base = encode_place_key_ast(mem->object)) return *base + "." + mem->field;
        }
        return std::nullopt;
    }

    [[nodiscard]] auto encode_place_key_ir(const ir::IrExprPtr& e) const -> std::optional<std::string> {
        if (!e) return std::nullopt;
        if (const auto* lr = std::get_if<ir::IrLocalRef>(&e->node)) return lr->name;
        if (const auto* fa = std::get_if<ir::IrFieldAccess>(&e->node)) {
            if (fa->is_str_or_slice_len) return std::nullopt;
            if (auto base = encode_place_key_ir(fa->object)) return *base + "." + fa->field;
        }
        return std::nullopt;
    }

    [[nodiscard]] auto encode_ast_expr(const frontend::ExprPtr& e, const SymEnv& env,
                                       const SymVal& ret_val, const std::string& pc) -> std::optional<SymVal> {
        if (!e || !unsupported_.empty()) return std::nullopt;
        if (const auto* lit = std::get_if<frontend::LiteralExpr>(&e->node)) {
            if (lit->kind == frontend::TokenKind::KwTrue) return SymVal{"true", "", "", true, false, false};
            if (lit->kind == frontend::TokenKind::KwFalse) return SymVal{"false", "", "", true, false, false};
            if (lit->kind == frontend::TokenKind::KwNone) {
                return SymVal{int_lit_smt(0, model_), "false", "", false, false, true};
            }
            if (lit->kind == frontend::TokenKind::Int) {
                if (auto iv = parse_int_lexeme(lit->value)) {
                    return SymVal{int_lit_smt(*iv, model_), "", "", false, false, false};
                }
            }
            unsupported_ = std::format("unsupported literal '{}' in contract", lit->value);
            return std::nullopt;
        }
        if (const auto* id = std::get_if<frontend::IdentExpr>(&e->node)) {
            if (auto it = env.find(id->name); it != env.end()) return it->second;
            unsupported_ = std::format("unknown symbol '{}' in contract", id->name);
            return std::nullopt;
        }
        if (const auto* olde = std::get_if<frontend::OldExpr>(&e->node)) {
            return encode_ast_expr(olde->inner, old_env_, {}, pc);
        }
        if (const auto* mem = std::get_if<frontend::MemberExpr>(&e->node)) {
            if (auto key = encode_place_key_ast(e)) {
                if (auto it = env.find(*key); it != env.end()) return it->second;
            }
            if (auto obj = encode_ast_expr(mem->object, env, ret_val, pc)) {
                if (mem->field == "length" && obj->is_slice) {
                    return SymVal{obj->arr_len, "", "", false, false, false};
                }
            }
            unsupported_ = std::format("unsupported member '.{}' in contract", mem->field);
            return std::nullopt;
        }
        if (const auto* call = std::get_if<frontend::CallExpr>(&e->node)) {
            if (call->callee && call->args.empty()) {
                if (const auto* cm = std::get_if<frontend::MemberExpr>(&call->callee->node)) {
                    if (cm->field == "length") {
                        auto obj = encode_ast_expr(cm->object, env, ret_val, pc);
                        if (obj && obj->is_slice) return SymVal{obj->arr_len, "", "", false, false, false};
                    } else if (cm->field == "is_empty") {
                        auto obj = encode_ast_expr(cm->object, env, ret_val, pc);
                        if (obj && obj->is_slice) {
                            return SymVal{std::format("(= {} {})", obj->arr_len, int_lit_smt(0, model_)), "", "", true, false, false};
                        }
                    }
                }
            }
            unsupported_ = "unsupported call inside contract";
            return std::nullopt;
        }
        if (const auto* idx = std::get_if<frontend::IndexExpr>(&e->node)) {
            auto obj = encode_ast_expr(idx->object, env, ret_val, pc);
            auto ix = encode_ast_expr(idx->index, env, ret_val, pc);
            if (!obj || !ix || !obj->is_slice) {
                unsupported_ = "unsupported index expression in contract";
                return std::nullopt;
            }
            return SymVal{std::format("(select {} {})", obj->term, ix->term), "", "", false, false, false};
        }
        if (const auto* un = std::get_if<frontend::UnaryExpr>(&e->node)) {
            auto op = encode_ast_expr(un->operand, env, ret_val, pc);
            if (!op) return std::nullopt;
            return encode_unop(un->op, *op);
        }
        if (const auto* bin = std::get_if<frontend::BinaryExpr>(&e->node)) {
            auto l = encode_ast_expr(bin->left, env, ret_val, pc);
            auto r = encode_ast_expr(bin->right, env, ret_val, pc);
            if (!l || !r) return std::nullopt;
            return encode_binop(bin->op, *l, *r, pc, e->line, bin->op, false);
        }
        if (const auto* qe = std::get_if<frontend::QuantifierExpr>(&e->node)) {
            auto lo = encode_ast_expr(qe->start, env, ret_val, pc);
            auto hi = encode_ast_expr(qe->end, env, ret_val, pc);
            if (!lo || !hi) return std::nullopt;
            std::string qvar = std::format("__q_{}_{}", sanitize_smt_sym(qe->var_name), ++fresh_id_);
            auto qenv = env;
            qenv[qe->var_name] = SymVal{qvar, "", "", false, false, false};
            auto body = encode_ast_expr(qe->body, qenv, ret_val, pc);
            if (!body) return std::nullopt;
            std::string lo_cmp = (model_ == IntModel::BitVec64)
                ? std::format("(bvsle {} {})", lo->term, qvar)
                : std::format("(<= {} {})", lo->term, qvar);
            std::string hi_op = qe->inclusive ? (model_ == IntModel::BitVec64 ? "bvsle" : "<=")
                                              : (model_ == IntModel::BitVec64 ? "bvslt" : "<");
            std::string hi_cmp = std::format("({} {} {})", hi_op, qvar, hi->term);
            std::string range = smt_and(lo_cmp, hi_cmp);
            if (qe->is_forall) {
                return SymVal{std::format("(forall (({} {})) (=> {} {}))", qvar, int_sort(), range, body->term), "", "", true, false, false};
            }
            return SymVal{std::format("(exists (({} {})) (and {} {}))", qvar, int_sort(), range, body->term), "", "", true, false, false};
        }
        if (const auto* me = std::get_if<frontend::MatchExpr>(&e->node)) {
            auto tgt = encode_ast_expr(me->target, env, ret_val, pc);
            if (!tgt) return std::nullopt;
            // Build nested ite from arms right-to-left
            SymVal acc{"true", "", "", true, false, false};
            for (auto it = me->arms.rbegin(); it != me->arms.rend(); ++it) {
                const auto& arm = *it;
                auto aenv = env;
                std::string cond = "true";
                bool is_wild = (arm.variant_name == "_" && !arm.is_some && !arm.is_none);
                if (arm.is_some && tgt->is_option) {
                    cond = tgt->opt_has;
                    if (!arm.bindings.empty()) {
                        aenv[arm.bindings[0]] = SymVal{tgt->term, "", "", false, false, false};
                    }
                } else if (arm.is_none && tgt->is_option) {
                    cond = smt_not(tgt->opt_has);
                } else if (arm.literal_val == "true") {
                    cond = tgt->term;
                } else if (arm.literal_val == "false") {
                    cond = smt_not(tgt->term);
                } else if (!arm.literal_val.empty()) {
                    if (auto iv = parse_int_lexeme(arm.literal_val)) {
                        cond = std::format("(= {} {})", tgt->term, int_lit_smt(*iv, model_));
                    }
                } else if (!is_wild) {
                    unsupported_ = "unsupported match pattern in contract";
                    return std::nullopt;
                }
                if (arm.body.empty() || !arm.body.back()) {
                    unsupported_ = "empty match arm in contract";
                    return std::nullopt;
                }
                const auto* es = std::get_if<frontend::ExprStmt>(&arm.body.back()->node);
                if (!es || !es->expr) {
                    unsupported_ = "non-expression match arm in contract";
                    return std::nullopt;
                }
                auto aval = encode_ast_expr(es->expr, aenv, ret_val, pc);
                if (!aval) return std::nullopt;
                if (it == me->arms.rbegin()) {
                    acc = *aval;
                } else {
                    acc = SymVal{std::format("(ite {} {} {})", cond, aval->term, acc.term), "", "", aval->is_bool, false, false};
                }
            }
            return acc;
        }
        unsupported_ = "unsupported expression kind in contract";
        return std::nullopt;
    }

    [[nodiscard]] auto encode_ir_expr(const ir::IrExprPtr& e, const SymEnv& env,
                                      const std::string& pc) -> std::optional<SymVal> {
        if (!e || !unsupported_.empty()) return std::nullopt;
        return std::visit([&](const auto& ex) -> std::optional<SymVal> {
            using T = std::decay_t<decltype(ex)>;
            if constexpr (std::is_same_v<T, ir::IrLiteral>) {
                if (ex.kind == frontend::TokenKind::KwTrue) return SymVal{"true", "", "", true, false, false};
                if (ex.kind == frontend::TokenKind::KwFalse) return SymVal{"false", "", "", true, false, false};
                if (ex.kind == frontend::TokenKind::KwNone) return SymVal{int_lit_smt(0, model_), "false", "", false, false, true};
                if (ex.kind == frontend::TokenKind::Int) {
                    if (auto iv = parse_int_lexeme(ex.value)) {
                        return SymVal{int_lit_smt(*iv, model_), "", "", false, false, false};
                    }
                }
                unsupported_ = std::format("unsupported literal '{}'", ex.value);
                return std::nullopt;
            } else if constexpr (std::is_same_v<T, ir::IrLocalRef>) {
                if (auto it = env.find(ex.name); it != env.end()) return it->second;
                unsupported_ = std::format("unknown local '{}'", ex.name);
                return std::nullopt;
            } else if constexpr (std::is_same_v<T, ir::IrGlobalRef>) {
                for (const auto& gv : prog_.globals) {
                    if (gv.ast.is_mut) continue;
                    if (gv.cpp_symbol == ex.cpp_symbol ||
                        (gv.ast.name == ex.name && (ex.package_name.empty() || gv.ast.package_name == ex.package_name))) {
                        if (gv.value) return encode_ir_expr(gv.value, env, pc);
                    }
                }
                unsupported_ = std::format("unsupported global '{}'", ex.name);
                return std::nullopt;
            } else if constexpr (std::is_same_v<T, ir::IrFieldAccess>) {
                if (ex.is_str_or_slice_len) {
                    auto obj = encode_ir_expr(ex.object, env, pc);
                    if (obj && obj->is_slice) return SymVal{obj->arr_len, "", "", false, false, false};
                }
                if (auto key = encode_place_key_ir(e)) {
                    if (auto it = env.find(*key); it != env.end()) return it->second;
                }
                unsupported_ = std::format("unsupported field access '.{}'", ex.field);
                return std::nullopt;
            } else if constexpr (std::is_same_v<T, ir::IrIndex>) {
                auto obj = encode_ir_expr(ex.object, env, pc);
                auto ix = encode_ir_expr(ex.index, env, pc);
                if (!obj || !ix || !obj->is_slice) {
                    unsupported_ = "unsupported index expression";
                    return std::nullopt;
                }
                std::string ge0 = (model_ == IntModel::BitVec64)
                    ? std::format("(bvsge {} {})", ix->term, bv64_hex_lit(0))
                    : std::format("(<= 0 {})", ix->term);
                std::string ltl = (model_ == IntModel::BitVec64)
                    ? std::format("(bvslt {} {})", ix->term, obj->arr_len)
                    : std::format("(< {} {})", ix->term, obj->arr_len);
                safety_obs_.push_back({"bounds", "slice index", e->span.line, pc, smt_and(ge0, ltl)});
                return SymVal{std::format("(select {} {})", obj->term, ix->term), "", "", false, false, false};
            } else if constexpr (std::is_same_v<T, ir::IrUnary>) {
                auto op = encode_ir_expr(ex.operand, env, pc);
                if (!op) return std::nullopt;
                return encode_unop(ex.op, *op);
            } else if constexpr (std::is_same_v<T, ir::IrBinary>) {
                auto l = encode_ir_expr(ex.left, env, pc);
                auto r = encode_ir_expr(ex.right, env, pc);
                if (!l || !r) return std::nullopt;
                return encode_binop(ex.op, *l, *r, pc, e->span.line, ex.op, true);
            } else if constexpr (std::is_same_v<T, ir::IrMatchExpr>) {
                auto tgt = encode_ir_expr(ex.target, env, pc);
                if (!tgt) return std::nullopt;
                SymVal acc{"true", "", "", true, false, false};
                for (auto it = ex.arms.rbegin(); it != ex.arms.rend(); ++it) {
                    const auto& arm = *it;
                    std::string cond = "true";
                    if (!arm.patterns.empty()) {
                        const auto& pat = arm.patterns[0];
                        if (pat.literal_val == "true") cond = tgt->term;
                        else if (pat.literal_val == "false") cond = smt_not(tgt->term);
                        else if (pat.is_none && tgt->is_option) cond = smt_not(tgt->opt_has);
                        else if (pat.is_some && tgt->is_option) cond = tgt->opt_has;
                        else if (pat.variant_name != "_" && !pat.literal_val.empty()) {
                            if (auto iv = parse_int_lexeme(pat.literal_val)) {
                                cond = std::format("(= {} {})", tgt->term, int_lit_smt(*iv, model_));
                            }
                        }
                    }
                    if (arm.body.empty() || !arm.body.back()) {
                        unsupported_ = "empty match expression arm";
                        return std::nullopt;
                    }
                    const auto* es = std::get_if<ir::IrExprStmt>(&arm.body.back()->node);
                    if (!es || !es->expr) {
                        unsupported_ = "non-expression match expression arm";
                        return std::nullopt;
                    }
                    auto aval = encode_ir_expr(es->expr, env, pc);
                    if (!aval) return std::nullopt;
                    if (it == ex.arms.rbegin()) acc = *aval;
                    else acc = SymVal{std::format("(ite {} {} {})", cond, aval->term, acc.term), "", "", aval->is_bool, false, false};
                }
                return acc;
            } else {
                unsupported_ = "unsupported expression in function body";
                return std::nullopt;
            }
        }, e->node);
    }

    void exec_stmts(const std::vector<ir::IrStmtPtr>& stmts, std::vector<SymPath>& paths, int depth) {
        if (depth > 32) { unsupported_ = "path nesting too deep"; return; }
        for (const auto& s : stmts) {
            if (!s || !unsupported_.empty()) return;
            std::vector<SymPath> next_paths;
            for (auto& p : paths) {
                if (p.returned) {
                    next_paths.push_back(std::move(p));
                    continue;
                }
                std::visit([&](const auto& st) {
                    using T = std::decay_t<decltype(st)>;
                    if constexpr (std::is_same_v<T, ir::IrVarDecl>) {
                        if (!st.init) {
                            unsupported_ = "uninitialized variable in function body";
                            return;
                        }
                        auto v = encode_ir_expr(st.init, p.env, p.pc);
                        if (!v) return;
                        p.env[st.name] = *v;
                        next_paths.push_back(std::move(p));
                    } else if constexpr (std::is_same_v<T, ir::IrAssign>) {
                        auto key = encode_place_key_ir(st.target);
                        if (!key) { unsupported_ = "unsupported assignment target"; return; }
                        auto rhs = encode_ir_expr(st.value, p.env, p.pc);
                        if (!rhs) return;
                        if (st.op == "=") {
                            p.env[*key] = *rhs;
                        } else {
                            std::string bop = st.op.substr(0, st.op.size() - 1);
                            auto cur = p.env.find(*key);
                            if (cur == p.env.end()) { unsupported_ = "assign to unknown variable"; return; }
                            auto combined = encode_binop(bop, cur->second, *rhs, p.pc, s->span.line, st.op, true);
                            if (!combined) return;
                            p.env[*key] = *combined;
                        }
                        next_paths.push_back(std::move(p));
                    } else if constexpr (std::is_same_v<T, ir::IrReturn>) {
                        if (st.value) {
                            auto v = encode_ir_expr(st.value, p.env, p.pc);
                            if (!v) return;
                            if (fn_.ast.return_type.is_optional && !v->is_option) {
                                v->is_option = true;
                                v->opt_has = "true";
                            }
                            p.ret_val = *v;
                        }
                        p.returned = true;
                        next_paths.push_back(std::move(p));
                    } else if constexpr (std::is_same_v<T, ir::IrIf>) {
                        auto cond = encode_ir_expr(st.cond, p.env, p.pc);
                        if (!cond) return;
                        SymPath tp = p;
                        tp.pc = smt_and(p.pc, cond->term);
                        std::vector<SymPath> tlist{std::move(tp)};
                        exec_stmts(st.then_body, tlist, depth + 1);
                        for (auto& outp : tlist) next_paths.push_back(std::move(outp));

                        SymPath ep = p;
                        ep.pc = smt_and(p.pc, smt_not(cond->term));
                        std::vector<SymPath> elist{std::move(ep)};
                        if (!st.else_body.empty()) exec_stmts(st.else_body, elist, depth + 1);
                        for (auto& outp : elist) next_paths.push_back(std::move(outp));
                    } else if constexpr (std::is_same_v<T, ir::IrFor>) {
                        unsupported_ = "loop in function body (loop invariants required for static proof)";
                    } else if constexpr (std::is_same_v<T, ir::IrExprStmt>) {
                        (void)encode_ir_expr(st.expr, p.env, p.pc);
                        next_paths.push_back(std::move(p));
                    } else {
                        unsupported_ = "unsupported statement in function body";
                    }
                }, s->node);
                if (!unsupported_.empty()) return;
            }
            paths = std::move(next_paths);
            if (paths.size() > 64) {
                unsupported_ = "path explosion limit (64 paths) exceeded";
                return;
            }
        }
    }

    [[nodiscard]] auto build_smt_script(const std::vector<std::string>& assumptions, const std::string& vc) const -> std::string {
        std::ostringstream ss;
        ss << "(set-logic ALL)\n";
        if (model_ == IntModel::Algebra) {
            ss << "(define-fun cfire_div ((a Int) (b Int)) Int\n"
               << "  (ite (= b 0) 0\n"
               << "    (let ((q (div (abs a) (abs b))))\n"
               << "      (ite (= (< a 0) (< b 0)) q (- q)))))\n";
            ss << "(define-fun cfire_rem ((a Int) (b Int)) Int (- a (* b (cfire_div a b))))\n";
        }
        for (const auto& d : decls_) ss << d << "\n";
        for (const auto& ax : type_axioms_) ss << ax << "\n";
        for (const auto& a : assumptions) ss << "(assert " << a << ")\n";
        ss << "(assert (not " << vc << "))\n";
        ss << "(check-sat)\n";
        ss << "(get-model)\n";
        return ss.str();
    }
};

} // namespace detail

[[nodiscard]] inline auto encode_program_vcs(
    const ir::IrProgram& prog,
    const VerifyOptions& opts
) -> std::vector<EncodedVC> {
    std::vector<EncodedVC> all;
    for (const auto& fn : prog.functions) {
        if (fn.ast.is_stdlib || fn.ast.is_extern_c || fn.ast.body_stripped) continue;
        if (fn.ast.name.starts_with("__cfire_")) continue;
        const frontend::StructDecl* recv_st = nullptr;
        if (fn.ast.receiver && prog.cf) {
            recv_st = frontend::json_support::find_struct_decl(*prog.cf, fn.ast.receiver->type.name, fn.ast.package_name);
        }
        const bool has_contract = !fn.ast.requires_clauses.empty() || !fn.ast.ensures_clauses.empty() ||
                                  (recv_st && !recv_st->invariant_clauses.empty());
        if (!has_contract) continue;
        if (!opts.filter.empty() && fn.ast.name.find(opts.filter) == std::string::npos) continue;

        IntModel model = (opts.force_bv || detail::fn_uses_bitwise_ops(fn, recv_st))
            ? IntModel::BitVec64
            : IntModel::Algebra;
        detail::SmtFnEncoder enc(prog, fn, model);
        auto vcs = enc.encode_all();
        all.insert(all.end(), std::make_move_iterator(vcs.begin()), std::make_move_iterator(vcs.end()));
    }
    return all;
}

} // namespace cfire::verify
