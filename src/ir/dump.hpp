#pragma once
// src/ir/dump.hpp — Human-Readable Typed HIR Printer (`cfire emit-ir`)

#include "ir.hpp"
#include <format>
#include <sstream>
#include <string>

namespace cfire::ir {

namespace detail {

inline auto type_str(const IrProgram& prog, frontend::TypeId t) -> std::string {
    if (!t.is_valid() || t.is_unknown()) return "unknown";
    if (!prog.cf) return std::format("#{}", t.index);
    return prog.cf->type_table.to_string(t);
}

inline void indent_pad(std::ostringstream& os, int depth) {
    for (int i = 0; i < depth; ++i) os << "  ";
}

[[nodiscard]] inline auto dump_expr_summary(const IrProgram& prog, const IrExprPtr& e) -> std::string {
    if (!e) return "<null>";
    std::string t = type_str(prog, e->type);
    return std::visit([&](const auto& ex) -> std::string {
        using T = std::decay_t<decltype(ex)>;
        if constexpr (std::is_same_v<T, IrLiteral>) return std::format("Lit({}: {})", ex.value, t);
        if constexpr (std::is_same_v<T, IrFormatString>) return std::format("FmtStr({} snippets: {})", ex.snippets.size(), t);
        if constexpr (std::is_same_v<T, IrLocalRef>) return std::format("Local({} -> {}: {})", ex.name, ex.cpp_name, t);
        if constexpr (std::is_same_v<T, IrGlobalRef>) return std::format("Global({} -> {}: {})", ex.name, ex.cpp_symbol, t);
        if constexpr (std::is_same_v<T, IrFnRef>) return std::format("FnRef({} -> {}: {})", ex.name, ex.cpp_symbol, t);
        if constexpr (std::is_same_v<T, IrDiscardRef>) return "Discard(_)";
        if constexpr (std::is_same_v<T, IrEnumVariantRef>) return std::format("EnumVar({}::{}: {})", ex.enum_name, ex.variant_name, t);
        if constexpr (std::is_same_v<T, IrStructLit>) return std::format("StructLit({}: {})", ex.type_name, t);
        if constexpr (std::is_same_v<T, IrTupleLit>) return std::format("TupleLit({} elems: {})", ex.elements.size(), t);
        if constexpr (std::is_same_v<T, IrArrayLit>) return std::format("ArrayLit({} elems: {})", ex.elements.size(), t);
        if constexpr (std::is_same_v<T, IrFieldAccess>) return std::format("Field(.{} deref={}: {})", ex.field, ex.deref_depth, t);
        if constexpr (std::is_same_v<T, IrIndex>) return std::format("Index(kind={}: {})", static_cast<int>(ex.kind), t);
        if constexpr (std::is_same_v<T, IrSliceRange>) return std::format("SliceRange(: {})", t);
        if constexpr (std::is_same_v<T, IrBuiltinCall>) return std::format("BuiltinCall({}: {})", ex.op_name, t);
        if constexpr (std::is_same_v<T, IrMake>) return std::format("Make(kind={}, key={}: {})", static_cast<int>(ex.kind), type_str(prog, ex.key_type), t);
        if constexpr (std::is_same_v<T, IrFnCall>) return std::format("FnCall({} -> {}: {})", ex.callee_name, ex.cpp_symbol, t);
        if constexpr (std::is_same_v<T, IrMethodCall>) return std::format("MethodCall(.{} -> {}: {})", ex.method_name, ex.cpp_symbol, t);
        if constexpr (std::is_same_v<T, IrEnumVariantCtor>) return std::format("EnumCtor({}::{}: {})", ex.enum_name, ex.variant_name, t);
        if constexpr (std::is_same_v<T, IrClosureCall>) return std::format("ClosureCall(: {})", t);
        if constexpr (std::is_same_v<T, IrForeignCall>) return std::format("ForeignCall({}: {})", ex.raw_callee_cpp, t);
        if constexpr (std::is_same_v<T, IrOwnCopy>) return std::format("OwnCopy({}: {})", dump_expr_summary(prog, ex.inner), t);
        if constexpr (std::is_same_v<T, IrDeref>) return std::format("Deref({}: {})", dump_expr_summary(prog, ex.inner), t);
        if constexpr (std::is_same_v<T, IrSeqCollect>) return std::format("SeqCollect({}: {})", dump_expr_summary(prog, ex.inner), t);
        if constexpr (std::is_same_v<T, IrMove>) return std::format("Move({}: {})", dump_expr_summary(prog, ex.inner), t);
        if constexpr (std::is_same_v<T, IrUnary>) return std::format("Unary({} {}: {})", ex.op, dump_expr_summary(prog, ex.operand), t);
        if constexpr (std::is_same_v<T, IrBinary>) return std::format("Binary({} {} {}: {})", dump_expr_summary(prog, ex.left), ex.op, dump_expr_summary(prog, ex.right), t);
        if constexpr (std::is_same_v<T, IrTry>) return std::format("Try({}: {})", dump_expr_summary(prog, ex.inner), t);
        if constexpr (std::is_same_v<T, IrOr>) return std::format("Or({}: {})", dump_expr_summary(prog, ex.inner), t);
        if constexpr (std::is_same_v<T, IrMatchExpr>) return std::format("MatchExpr(kind={}, arms={}: {})", static_cast<int>(ex.kind), ex.arms.size(), t);
        if constexpr (std::is_same_v<T, IrClosureExpr>) return std::format("Closure({} params -> {}: {})", ex.params.size(), type_str(prog, ex.return_type), t);
        if constexpr (std::is_same_v<T, IrForeignExpr>) return std::format("ForeignExpr({}: {})", ex.raw_cpp, t);
        return "<unknown>";
    }, e->node);
}

inline void dump_stmt(std::ostringstream& os, const IrProgram& prog, const IrStmtPtr& s, int depth) {
    if (!s) return;
    indent_pad(os, depth);
    std::visit([&](const auto& st) {
        using T = std::decay_t<decltype(st)>;
        if constexpr (std::is_same_v<T, IrVarDecl>) {
            os << std::format("var {} -> {} : {} = {}\n", st.name, st.cpp_name, type_str(prog, st.type), dump_expr_summary(prog, st.init));
        } else if constexpr (std::is_same_v<T, IrDestructureDecl>) {
            os << "destructure_var (";
            for (std::size_t i = 0; i < st.bindings.size(); ++i) {
                if (i > 0) os << ", ";
                os << st.bindings[i].cpp_name << ": " << type_str(prog, st.bindings[i].type);
            }
            os << ") = " << dump_expr_summary(prog, st.init) << "\n";
        } else if constexpr (std::is_same_v<T, IrDestructureAssign>) {
            os << std::format("destructure_assign {} {}\n", st.op, dump_expr_summary(prog, st.value));
        } else if constexpr (std::is_same_v<T, IrAssign>) {
            os << std::format("assign {} {} {}\n", dump_expr_summary(prog, st.target), st.op, dump_expr_summary(prog, st.value));
        } else if constexpr (std::is_same_v<T, IrExprStmt>) {
            os << std::format("expr {}\n", dump_expr_summary(prog, st.expr));
        } else if constexpr (std::is_same_v<T, IrReturn>) {
            os << std::format("return {}\n", dump_expr_summary(prog, st.value));
        } else if constexpr (std::is_same_v<T, IrDefer>) {
            os << "defer\n";
            for (const auto& b : st.body) dump_stmt(os, prog, b, depth + 1);
        } else if constexpr (std::is_same_v<T, IrBreak>) {
            os << "break\n";
        } else if constexpr (std::is_same_v<T, IrContinue>) {
            os << "continue\n";
        } else if constexpr (std::is_same_v<T, IrIf>) {
            os << std::format("if {}\n", st.unwrap_var.empty() ? dump_expr_summary(prog, st.cond) : std::format("unwrap {} := {}", st.unwrap_cpp_var, dump_expr_summary(prog, st.unwrap_init)));
            for (const auto& b : st.then_body) dump_stmt(os, prog, b, depth + 1);
            if (!st.else_body.empty()) {
                indent_pad(os, depth);
                os << "else\n";
                for (const auto& b : st.else_body) dump_stmt(os, prog, b, depth + 1);
            }
        } else if constexpr (std::is_same_v<T, IrFor>) {
            os << std::format("for kind={} item={} iter={}\n", static_cast<int>(st.kind), st.item_cpp_var, dump_expr_summary(prog, st.iter_expr));
            for (const auto& b : st.body) dump_stmt(os, prog, b, depth + 1);
        } else if constexpr (std::is_same_v<T, IrMatch>) {
            os << std::format("match kind={} target={} arms={}\n", static_cast<int>(st.kind), dump_expr_summary(prog, st.target), st.arms.size());
            for (const auto& arm : st.arms) {
                indent_pad(os, depth + 1);
                os << "arm:\n";
                for (const auto& b : arm.body) dump_stmt(os, prog, b, depth + 2);
            }
        } else if constexpr (std::is_same_v<T, IrAsyncScope>) {
            os << std::format("async.scope {} workers={}\n", st.scope_var, dump_expr_summary(prog, st.workers));
            for (const auto& b : st.body) dump_stmt(os, prog, b, depth + 1);
        } else if constexpr (std::is_same_v<T, IrForeignBlock>) {
            os << "cpp { ... }\n";
        }
    }, s->node);
}

} // namespace detail

[[nodiscard]] inline auto dump_ir(const IrProgram& prog) -> std::string {
    std::ostringstream os;
    os << std::format("IrProgram(test_mode={}, cpp_interop={})\n", prog.test_mode, prog.has_cpp_interop);
    for (const auto& st : prog.structs) {
        os << std::format("  struct {} [eq={} ord={} hash={} fmt={} to_string={}]\n",
            st.ast.name, st.caps.equatable, st.caps.ordered, st.caps.hashable, st.caps.formattable, st.caps.has_custom_to_string);
        for (std::size_t i = 0; i < st.ast.fields.size(); ++i) {
            frontend::TypeId ft = i < st.field_types.size() ? st.field_types[i] : frontend::TypeId::Unknown();
            os << std::format("    .{}: {}\n", st.ast.fields[i].name, detail::type_str(prog, ft));
        }
    }
    for (const auto& en : prog.enums) {
        os << std::format("  enum {} [eq={} ord={} hash={} fmt={}]\n",
            en.ast.name, en.caps.equatable, en.caps.ordered, en.caps.hashable, en.caps.formattable);
    }
    for (const auto& gv : prog.globals) {
        os << std::format("  global {} ({}) : {} = {}\n",
            gv.ast.name, gv.cpp_symbol, detail::type_str(prog, gv.type), detail::dump_expr_summary(prog, gv.value));
    }
    for (const auto& fn : prog.functions) {
        os << std::format("  fn {} -> {} {{\n", fn.cpp_symbol, detail::type_str(prog, fn.return_type));
        for (const auto& s : fn.body) detail::dump_stmt(os, prog, s, 2);
        os << "  }\n";
    }
    for (const auto& td : prog.tests) {
        os << std::format("  test \"{}\" {{\n", td.ast.name);
        for (const auto& s : td.body) detail::dump_stmt(os, prog, s, 2);
        os << "  }\n";
    }
    return os.str();
}

} // namespace cfire::ir
