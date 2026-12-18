#pragma once
// src/ir/mir_dump.hpp — Human-Readable MIR Printer (`cfire emit-ir --stage=3a|3b|mir`)

#include "mir.hpp"
#include <format>
#include <sstream>
#include <string>

namespace cfire::ir {

namespace mir_dump_detail {

[[nodiscard]] inline auto mir_type_str(const MirProgram& prog, frontend::TypeId t) -> std::string {
    if (!t.is_valid() || t.is_unknown()) return "unknown";
    if (!prog.cf_types) return std::format("#{}", t.index);
    return prog.cf_types->type_table.to_string(t);
}

[[nodiscard]] inline auto ownership_str(MirOwnershipKind k) -> const char* {
    switch (k) {
        case MirOwnershipKind::Owned: return "owned";
        case MirOwnershipKind::Borrow: return "borrow";
        case MirOwnershipKind::MutBorrow: return "mut_borrow";
        case MirOwnershipKind::MoveOnly: return "move_only";
    }
    return "owned";
}

[[nodiscard]] inline auto dump_place(const MirPlace& p) -> std::string {
    std::string out = std::format("%{}", p.base);
    for (const auto& pr : p.projections) {
        std::visit([&](const auto& proj) {
            using T = std::decay_t<decltype(proj)>;
            if constexpr (std::is_same_v<T, MirProjField>) out += "." + proj.name;
            else if constexpr (std::is_same_v<T, MirProjTupleElem>) out += std::format(".{}", proj.idx);
            else if constexpr (std::is_same_v<T, MirProjIndex>) out += std::format("[%{0}]", proj.index_local);
            else if constexpr (std::is_same_v<T, MirProjDeref>) out += ".*";
            else if constexpr (std::is_same_v<T, MirProjDowncast>) out += std::format(" as {}", proj.variant_name);
        }, pr);
    }
    return out;
}

[[nodiscard]] inline auto dump_operand(const MirProgram& prog, const MirOperand& op) -> std::string {
    return std::visit([&](const auto& x) -> std::string {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, MirConstInt>) return x.value;
        if constexpr (std::is_same_v<T, MirConstFloat>) return x.value;
        if constexpr (std::is_same_v<T, MirConstBool>) return x.value ? "true" : "false";
        if constexpr (std::is_same_v<T, MirConstChar>) return x.value;
        if constexpr (std::is_same_v<T, MirConstByte>) return x.value;
        if constexpr (std::is_same_v<T, MirConstStr>) return std::format("\"{}\"", x.value);
        if constexpr (std::is_same_v<T, MirConstNone>) return "none";
        if constexpr (std::is_same_v<T, MirOpCopy>) return std::format("copy %{}", x.local);
        if constexpr (std::is_same_v<T, MirOpMove>) return std::format("move %{}", x.local);
        if constexpr (std::is_same_v<T, MirOpBorrow>) return std::format("&%{}", x.local);
        if constexpr (std::is_same_v<T, MirOpMutBorrow>) return std::format("&mut %{}", x.local);
        if constexpr (std::is_same_v<T, MirOpPlaceRead>) {
            return std::format("{} {}", x.is_move ? "move" : "copy", dump_place(x.place));
        }
        if constexpr (std::is_same_v<T, MirOpFnSym>) return std::format("fn @{}", prog.sym_name(x.sym));
        if constexpr (std::is_same_v<T, MirOpGlobalSym>) return std::format("global @{}", prog.sym_name(x.sym));
        if constexpr (std::is_same_v<T, MirOpEnumTag>) return std::format("tag @{}::{}", prog.sym_name(x.enum_sym), x.variant_name);
        return "<op>";
    }, op);
}

[[nodiscard]] inline auto dump_rvalue(const MirProgram& prog, const MirRValue& rv) -> std::string {
    return std::visit([&](const auto& r) -> std::string {
        using T = std::decay_t<decltype(r)>;
        if constexpr (std::is_same_v<T, MirRvUse>) return dump_operand(prog, r.operand);
        if constexpr (std::is_same_v<T, MirRvMaterializeOwned>) {
            return std::format("materialize_owned({}, text={})", dump_operand(prog, r.operand), r.is_text);
        }
        if constexpr (std::is_same_v<T, MirRvUnary>) return std::format("{}({})", r.op, dump_operand(prog, r.operand));
        if constexpr (std::is_same_v<T, MirRvBinary>) {
            return std::format("{} {} {}", dump_operand(prog, r.left), r.op, dump_operand(prog, r.right));
        }
        if constexpr (std::is_same_v<T, MirRvCast>) {
            return std::format("cast({}, {}, {})", r.op, dump_operand(prog, r.operand), mir_type_str(prog, r.target_type));
        }
        if constexpr (std::is_same_v<T, MirRvMakeStruct>) {
            return std::format("make_struct @{} ({} fields)", prog.sym_name(r.struct_sym), r.fields.size());
        }
        if constexpr (std::is_same_v<T, MirRvMakeTuple>) return std::format("make_tuple({} elems)", r.elems.size());
        if constexpr (std::is_same_v<T, MirRvMakeArray>) return std::format("make_array({} elems)", r.elems.size());
        if constexpr (std::is_same_v<T, MirRvMakeEnum>) {
            return std::format("make_enum @{}::{} ({} payload)", prog.sym_name(r.enum_sym), r.variant_name, r.payload.size());
        }
        if constexpr (std::is_same_v<T, MirRvSliceRange>) return std::format("slice_range({})", dump_operand(prog, r.object));
        if constexpr (std::is_same_v<T, MirRvLen>) return std::format("len({})", dump_operand(prog, r.object));
        if constexpr (std::is_same_v<T, MirRvIsSome>) return std::format("is_some({})", dump_operand(prog, r.opt));
        if constexpr (std::is_same_v<T, MirRvUnwrapSome>) return std::format("unwrap_some({})", dump_operand(prog, r.opt));
        if constexpr (std::is_same_v<T, MirRvIsOk>) return std::format("is_ok({})", dump_operand(prog, r.res));
        if constexpr (std::is_same_v<T, MirRvUnwrapOk>) return std::format("unwrap_ok({})", dump_operand(prog, r.res));
        if constexpr (std::is_same_v<T, MirRvUnwrapErr>) return std::format("unwrap_err({})", dump_operand(prog, r.res));
        if constexpr (std::is_same_v<T, MirRvEnumDiscriminant>) return std::format("discriminant({})", dump_operand(prog, r.enum_val));
        if constexpr (std::is_same_v<T, MirRvErrorPushFrame>) {
            return std::format("error_push_frame({}, {}:{})", dump_operand(prog, r.err), r.fn_name, r.line);
        }
        if constexpr (std::is_same_v<T, MirRvFmtBufInit>) return "cfire_fmt_buf_init()";
        if constexpr (std::is_same_v<T, MirRvFmtBufFinish>) return std::format("cfire_fmt_buf_finish(%{})", r.buf);
        if constexpr (std::is_same_v<T, MirRvCursorInit>) {
            return std::format("cursor_init(kind={}, {})", static_cast<int>(r.kind), dump_operand(prog, r.iterable));
        }
        if constexpr (std::is_same_v<T, MirRvCursorNext>) {
            return std::format("cursor_next(%{}, kind={})", r.cursor, static_cast<int>(r.kind));
        }
        if constexpr (std::is_same_v<T, MirRvMakeContainer>) {
            return std::format("make_container(kind={}, {})", static_cast<int>(r.kind), mir_type_str(prog, r.target_type));
        }
        if constexpr (std::is_same_v<T, MirRvMakeClosure>) {
            return std::format("make_closure(#{}, fn=@{}, env=@{}, captures={})",
                r.closure_id, prog.sym_name(r.fn_sym), prog.sym_name(r.env_struct_sym), r.captures.size());
        }
        if constexpr (std::is_same_v<T, MirRvMakePendingClosure>) {
            return std::format("make_pending_closure(#{})", r.pending_idx);
        }
        if constexpr (std::is_same_v<T, MirRvOpaqueForeign>) {
            return std::format("foreign_expr({})", r.raw);
        }
        return "<rv>";
    }, rv);
}

[[nodiscard]] inline auto dump_stmt(const MirProgram& prog, const MirStmt& st) -> std::string {
    return std::visit([&](const auto& s) -> std::string {
        using T = std::decay_t<decltype(s)>;
        if constexpr (std::is_same_v<T, MirStmtAssign>) {
            return std::format("{} = {}", dump_place(s.place), dump_rvalue(prog, s.rvalue));
        }
        if constexpr (std::is_same_v<T, MirStmtStorageLive>) return std::format("StorageLive(%{})", s.local);
        if constexpr (std::is_same_v<T, MirStmtStorageDead>) return std::format("StorageDead(%{})", s.local);
        if constexpr (std::is_same_v<T, MirStmtDeferPush>) return std::format("DeferPush(bb{})", s.cleanup_bb);
        if constexpr (std::is_same_v<T, MirStmtFmtAppendLit>) return std::format("cfire_fmt_buf_lit(%{}, \"{}\")", s.buf, s.text);
        if constexpr (std::is_same_v<T, MirStmtFmtAppendVal>) {
            return std::format("cfire_fmt_buf_val(%{}, {})", s.buf, dump_operand(prog, s.value));
        }
        if constexpr (std::is_same_v<T, MirStmtAsyncScopeOp>) {
            const char* kstr = "Create";
            switch (s.kind) {
                case MirStmtAsyncScopeOp::Kind::Create: kstr = "Create"; break;
                case MirStmtAsyncScopeOp::Kind::Post: kstr = "Post"; break;
                case MirStmtAsyncScopeOp::Kind::Defer: kstr = "Defer"; break;
                case MirStmtAsyncScopeOp::Kind::Finish: kstr = "Finish"; break;
                case MirStmtAsyncScopeOp::Kind::Release: kstr = "Release"; break;
            }
            return std::format("cfire_async_scope_{}(scope=%{})", kstr, s.scope_local);
        }
        if constexpr (std::is_same_v<T, MirStmtPendingMatch>) return std::format("PendingMatch(#{})", s.pending_idx);
        if constexpr (std::is_same_v<T, MirStmtPendingAsyncScope>) return std::format("PendingAsyncScope(#{})", s.pending_idx);
        if constexpr (std::is_same_v<T, MirStmtForeignBlock>) return "ForeignBlock { ... }";
        if constexpr (std::is_same_v<T, MirStmtDrop>) {
            return std::format("Drop({}, size={}, align={}, fn=@{})",
                dump_place(s.place), s.size, s.align, prog.sym_name(s.drop_fn_sym));
        }
        return "<stmt>";
    }, st);
}

[[nodiscard]] inline auto dump_term(const MirProgram& prog, const MirTerminator& tm) -> std::string {
    return std::visit([&](const auto& t) -> std::string {
        using T = std::decay_t<decltype(t)>;
        if constexpr (std::is_same_v<T, MirTermNone>) return "<none>";
        if constexpr (std::is_same_v<T, MirTermGoto>) return std::format("goto -> bb{}", t.target);
        if constexpr (std::is_same_v<T, MirTermBranch>) {
            return std::format("if {} -> bb{} else bb{}", dump_operand(prog, t.cond), t.then_bb, t.else_bb);
        }
        if constexpr (std::is_same_v<T, MirTermSwitchInt>) {
            std::string arms;
            for (const auto& [v, bb] : t.targets) arms += std::format("{}:bb{}, ", v, bb);
            return std::format("switchInt {} [{}otherwise:bb{}]", dump_operand(prog, t.discr), arms, t.otherwise);
        }
        if constexpr (std::is_same_v<T, MirTermCall>) {
            std::string callee = std::visit([&](const auto& c) -> std::string {
                using C = std::decay_t<decltype(c)>;
                if constexpr (std::is_same_v<C, MirCallDirect>) return std::format("@{}", prog.sym_name(c.sym));
                if constexpr (std::is_same_v<C, MirCallMethod>) return std::format(".{}", c.name);
                if constexpr (std::is_same_v<C, MirCallBuiltin>) return std::format("builtin::{}", c.name);
                if constexpr (std::is_same_v<C, MirCallClosure>) return std::format("(%{})()", c.callee_local);
                if constexpr (std::is_same_v<C, MirCallForeign>) return std::format("foreign({})", c.raw);
                return "<call>";
            }, t.callee);
            std::string dst = t.dest ? (dump_place(*t.dest) + " = ") : "";
            return std::format("{}call {}({} args) -> bb{}", dst, callee, t.args.size(), t.next_bb);
        }
        if constexpr (std::is_same_v<T, MirTermReturn>) {
            return t.value ? std::format("return {}", dump_operand(prog, *t.value)) : std::string("return");
        }
        if constexpr (std::is_same_v<T, MirTermPanic>) return std::format("panic({})", dump_operand(prog, t.msg));
        if constexpr (std::is_same_v<T, MirTermUnreachable>) return "unreachable";
        return "<term>";
    }, tm);
}

} // namespace mir_dump_detail

[[nodiscard]] inline auto dump_mir(const MirProgram& prog) -> std::string {
    std::ostringstream os;
    const char* st_name = (prog.stage == MirStage::Stage3C) ? "3C" : ((prog.stage == MirStage::Stage3B) ? "3B" : "3A");
    os << std::format("MirProgram(stage={}, abi={}, test_mode={}, cpp_interop={}, syms={})\n",
        st_name, mir_target_abi_name(prog.target_abi), prog.test_mode, prog.has_cpp_interop, prog.sym_names.size());

    for (const auto& sm : prog.structs) {
        os << std::format("  struct @{} [fields={} eq={} hash={} ord={} fmt={} arb={} json={} cli={} sqlite={}]\n",
            prog.sym_name(sm.struct_sym), sm.fields.size(), sm.caps.equatable, sm.caps.hashable,
            sm.caps.ordered, sm.caps.formattable, sm.caps.emit_arbitrary, sm.caps.emit_json,
            sm.caps.emit_cli, sm.caps.emit_sqlite);
    }
    for (const auto& em : prog.enums) {
        os << std::format("  enum @{} [variants={} tagged={} eq={} hash={} ord={} fmt={}]\n",
            prog.sym_name(em.enum_sym), em.variants.size(), em.is_tagged_union,
            em.caps.equatable, em.caps.hashable, em.caps.ordered, em.caps.formattable);
    }
    for (const auto& ce : prog.closure_envs) {
        os << std::format("  closure_env #{} struct=@{} fn=@{} drop=@{} fields={} escaping={} async={}\n",
            ce.id, prog.sym_name(ce.env_struct_sym), prog.sym_name(ce.fn_sym),
            ce.drop_sym == kInvalidId ? "none" : prog.sym_name(ce.drop_sym),
            ce.fields.size(), ce.is_escaping, ce.is_async);
    }
    for (const auto& gv : prog.globals) {
        os << std::format("  global @{} : {} mut={}\n",
            prog.sym_name(gv.sym), mir_dump_detail::mir_type_str(prog, gv.type), gv.is_mut);
    }
    for (const auto& fn : prog.functions) {
        os << std::format("  fn @{} -> {} [lifted={}] {{\n",
            prog.sym_name(fn.sym), mir_dump_detail::mir_type_str(prog, fn.return_type), fn.is_lifted_closure);
        for (const auto& l : fn.locals) {
            os << std::format("    local %{} ({}) : {} [{}{}]\n",
                l.id, l.debug_name, mir_dump_detail::mir_type_str(prog, l.type),
                mir_dump_detail::ownership_str(l.ownership),
                l.is_persistent_view ? ", persistent_view" : "");
        }
        for (const auto& bb : fn.blocks) {
            os << std::format("    bb{} ({}):\n", bb.id, bb.label);
            for (const auto& s : bb.stmts) {
                os << "      " << mir_dump_detail::dump_stmt(prog, s) << "\n";
            }
            os << "      " << mir_dump_detail::dump_term(prog, bb.terminator) << "\n";
        }
        os << "  }\n";
    }
    for (const auto& td : prog.tests) {
        os << std::format("  test \"{}\" fn=@{} fd_canary={} bench={} fuzz={}\n",
            td.test_name, prog.sym_name(td.fn_sym), td.check_fd_leak, td.is_bench, td.is_fuzz);
    }
    for (const auto& mi : prog.mono_instances) {
        os << std::format("  mono @{} <= @{} ({})\n",
            prog.sym_name(mi.instance_sym), prog.sym_name(mi.origin_sym), mi.is_fn ? "fn" : "type");
    }
    for (const auto& lay : prog.layouts) {
        os << std::format("  layout {} [size={}, align={}, stride={}, drop={}]\n",
            mir_dump_detail::mir_type_str(prog, lay.type), lay.size, lay.align, lay.stride, lay.needs_drop);
    }
    for (const auto& dg : prog.drop_glues) {
        os << std::format("  drop_glue @{} [size={}, align={}, fields={}]\n",
            prog.sym_name(dg.sym), dg.size, dg.align, dg.field_drops.size());
    }
    return os.str();
}

} // namespace cfire::ir
