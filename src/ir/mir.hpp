#pragma once
// src/ir/mir.hpp — Backend-Agnostic Lowered MIR (Stage 3A & Stage 3B)
//
// Invariants:
// - ZERO `cpp_*` strings and ZERO raw AST pointers (`Expr*`, `Stmt*`, `TypeRef`).
// - Canonical integer IDs for symbols (`SymId`), locals (`LocalId`), CFG basic blocks
//   (`BlockId`), and lifted closures (`ClosureId`), paired only with `frontend::TypeId`
//   and source `IrSpan`.

#include "ir.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace cfire::ir {

using LocalId = std::uint32_t;
using SymId = std::uint32_t;
using BlockId = std::uint32_t;
using ClosureId = std::uint32_t;

inline constexpr std::uint32_t kInvalidId = 0xFFFFFFFFu;

enum class MirStage : std::uint8_t {
    Stage3A = 0,
    Stage3B = 1,
    Stage3C = 2
};

enum class MirTargetAbi : std::uint8_t {
    SysV = 0,
    Win64 = 1,
    DarwinArm64 = 2,
    Wasm32 = 3
};

[[nodiscard]] inline auto host_mir_target_abi() noexcept -> MirTargetAbi {
#if defined(__EMSCRIPTEN__) || defined(__wasm32__)
    return MirTargetAbi::Wasm32;
#elif defined(_WIN32)
    return MirTargetAbi::Win64;
#elif defined(__APPLE__) && (defined(__arm64__) || defined(__aarch64__))
    return MirTargetAbi::DarwinArm64;
#else
    return MirTargetAbi::SysV;
#endif
}

[[nodiscard]] inline auto mir_target_abi_from_triple(std::string_view triple) noexcept -> MirTargetAbi {
    if (triple.empty()) return host_mir_target_abi();
    if (triple.find("wasm") != std::string_view::npos) return MirTargetAbi::Wasm32;
    if (triple.find("windows") != std::string_view::npos ||
        triple.find("mingw") != std::string_view::npos ||
        triple.find("msvc") != std::string_view::npos) {
        return MirTargetAbi::Win64;
    }
    if ((triple.find("apple") != std::string_view::npos ||
         triple.find("darwin") != std::string_view::npos ||
         triple.find("ios") != std::string_view::npos) &&
        (triple.find("arm64") != std::string_view::npos ||
         triple.find("aarch64") != std::string_view::npos)) {
        return MirTargetAbi::DarwinArm64;
    }
    return MirTargetAbi::SysV;
}

[[nodiscard]] inline auto mir_target_abi_name(MirTargetAbi abi) noexcept -> std::string_view {
    switch (abi) {
        case MirTargetAbi::SysV: return "SysV";
        case MirTargetAbi::Win64: return "Win64";
        case MirTargetAbi::DarwinArm64: return "DarwinArm64";
        case MirTargetAbi::Wasm32: return "Wasm32";
    }
    return "SysV";
}

enum class MirOwnershipKind : std::uint8_t {
    Owned = 0,
    Borrow = 1,
    MutBorrow = 2,
    MoveOnly = 3
};

struct MirLocalDecl {
    LocalId id = kInvalidId;
    std::string debug_name{};
    frontend::TypeId type{};
    bool is_mut = false;
    bool is_param = false;
    bool is_temp = false;
    MirOwnershipKind ownership = MirOwnershipKind::Owned;
    bool is_persistent_view = false;
    IrSpan span{};
};

struct MirProjField {
    std::uint32_t idx = 0;
    std::string name{};
};
struct MirProjTupleElem {
    std::uint32_t idx = 0;
};
struct MirProjIndex {
    LocalId index_local = kInvalidId;
    bool is_mut_access = false;
};
struct MirProjDeref {};
struct MirProjDowncast {
    std::uint32_t variant_idx = 0;
    std::string variant_name{};
};

using MirProjection = std::variant<
    MirProjField,
    MirProjTupleElem,
    MirProjIndex,
    MirProjDeref,
    MirProjDowncast>;

struct MirPlace {
    LocalId base = kInvalidId;
    std::vector<MirProjection> projections{};
    SymId global_sym = kInvalidId;
};

struct MirConstInt { std::string value{}; };
struct MirConstFloat { std::string value{}; };
struct MirConstBool { bool value = false; };
struct MirConstChar { std::string value{}; };
struct MirConstByte { std::string value{}; };
struct MirConstStr { std::string value{}; bool is_raw = false; };
struct MirConstNone {};
struct MirOpCopy { LocalId local = kInvalidId; };
struct MirOpMove { LocalId local = kInvalidId; };
struct MirOpBorrow { LocalId local = kInvalidId; };
struct MirOpMutBorrow { LocalId local = kInvalidId; };
struct MirOpPlaceRead { MirPlace place{}; bool is_move = false; };
struct MirOpFnSym { SymId sym = kInvalidId; };
struct MirOpGlobalSym { SymId sym = kInvalidId; };
struct MirOpEnumTag {
    SymId enum_sym = kInvalidId;
    std::uint32_t variant_idx = 0;
    std::string variant_name{};
};

using MirOperand = std::variant<
    MirConstInt,
    MirConstFloat,
    MirConstBool,
    MirConstChar,
    MirConstByte,
    MirConstStr,
    MirConstNone,
    MirOpCopy,
    MirOpMove,
    MirOpBorrow,
    MirOpMutBorrow,
    MirOpPlaceRead,
    MirOpFnSym,
    MirOpGlobalSym,
    MirOpEnumTag>;

struct MirFmtSpec {
    char fill = ' ';
    char align = '\0';
    char sign = '\0';
    char type = '\0';
    bool alt = false;
    bool zero = false;
    std::int32_t width = -1;
    std::int32_t prec = -1;
};

struct MirRvUse { MirOperand operand; };
struct MirRvMaterializeOwned {
    MirOperand operand;
    bool is_text = false;
};
struct MirRvUnary {
    std::string op{};
    MirOperand operand;
};
struct MirRvBinary {
    std::string op{};
    MirOperand left;
    MirOperand right;
    bool checked_cmp = false;
    bool str_concat = false;
};
struct MirRvCast {
    std::string op{};
    MirOperand operand;
    frontend::TypeId target_type{};
};
struct MirRvMakeStruct {
    SymId struct_sym = kInvalidId;
    std::vector<frontend::TypeId> type_args{};
    std::vector<std::pair<std::string, MirOperand>> fields{};
};
struct MirRvMakeTuple {
    std::vector<MirOperand> elems{};
};
struct MirRvMakeArray {
    std::vector<MirOperand> elems{};
    frontend::TypeId elem_type{};
    bool coerce_vec = false;
};
struct MirRvMakeEnum {
    SymId enum_sym = kInvalidId;
    std::uint32_t variant_idx = 0;
    std::string variant_name{};
    std::vector<frontend::TypeId> type_args{};
    std::vector<MirOperand> payload{};
};
struct MirRvSliceRange {
    MirOperand object;
    std::optional<MirOperand> start{};
    std::optional<MirOperand> end{};
};
struct MirRvLen {
    MirOperand object;
    bool is_str = false;
};
struct MirRvIsSome { MirOperand opt; };
struct MirRvUnwrapSome { MirOperand opt; };
struct MirRvIsOk { MirOperand res; };
struct MirRvUnwrapOk { MirOperand res; };
struct MirRvUnwrapErr { MirOperand res; };
struct MirRvEnumDiscriminant { MirOperand enum_val; };
struct MirRvErrorPushFrame {
    MirOperand err;
    std::string file{};
    int line = 1;
    std::string fn_name{};
};
struct MirRvFmtBufInit {};
struct MirRvFmtBufFinish { LocalId buf = kInvalidId; };
struct MirRvCursorInit {
    IrForKind kind = IrForKind::Slice;
    MirOperand iterable;
    std::optional<MirOperand> range_end{};
    bool inclusive = false;
};
struct MirRvCursorNext {
    LocalId cursor = kInvalidId;
    IrForKind kind = IrForKind::Slice;
};
struct MirRvMakeContainer {
    IrMakeKind kind = IrMakeKind::Slice;
    frontend::TypeId target_type{};
    frontend::TypeId key_type{};
    std::vector<MirOperand> args{};
    std::vector<std::string> arg_labels{};
};
struct MirRvMakeClosure {
    ClosureId closure_id = kInvalidId;
    SymId env_struct_sym = kInvalidId;
    SymId fn_sym = kInvalidId;
    SymId drop_sym = kInvalidId;
    std::vector<MirOperand> captures{};
};
struct MirRvMakePendingClosure {
    std::uint32_t pending_idx = kInvalidId;
};
struct MirRvOpaqueForeign {
    std::string raw{};
    bool is_c_import = false;
};

using MirRValue = std::variant<
    MirRvUse,
    MirRvMaterializeOwned,
    MirRvUnary,
    MirRvBinary,
    MirRvCast,
    MirRvMakeStruct,
    MirRvMakeTuple,
    MirRvMakeArray,
    MirRvMakeEnum,
    MirRvSliceRange,
    MirRvLen,
    MirRvIsSome,
    MirRvUnwrapSome,
    MirRvIsOk,
    MirRvUnwrapOk,
    MirRvUnwrapErr,
    MirRvEnumDiscriminant,
    MirRvErrorPushFrame,
    MirRvFmtBufInit,
    MirRvFmtBufFinish,
    MirRvCursorInit,
    MirRvCursorNext,
    MirRvMakeContainer,
    MirRvMakeClosure,
    MirRvMakePendingClosure,
    MirRvOpaqueForeign>;

struct MirStmtAssign {
    MirPlace place{};
    MirRValue rvalue;
    IrSpan span{};
};
struct MirStmtStorageLive {
    LocalId local = kInvalidId;
    IrSpan span{};
};
struct MirStmtStorageDead {
    LocalId local = kInvalidId;
    IrSpan span{};
};
struct MirStmtDeferPush {
    BlockId cleanup_bb = kInvalidId;
    IrSpan span{};
};
struct MirStmtFmtAppendLit {
    LocalId buf = kInvalidId;
    std::string text{};
    IrSpan span{};
};
struct MirStmtFmtAppendVal {
    LocalId buf = kInvalidId;
    MirOperand value;
    MirFmtSpec spec{};
    IrSpan span{};
};
struct MirStmtAsyncScopeOp {
    enum class Kind : std::uint8_t {
        Create = 0,
        Post,
        Defer,
        Finish,
        Release
    };
    Kind kind = Kind::Create;
    LocalId scope_local = kInvalidId;
    std::optional<MirOperand> arg{};
    std::optional<MirPlace> dest{};
    IrSpan span{};
    frontend::TypeId result_elem_type{};
};
struct MirStmtPendingMatch {
    std::uint32_t pending_idx = kInvalidId;
    IrSpan span{};
};
struct MirStmtPendingAsyncScope {
    std::uint32_t pending_idx = kInvalidId;
    IrSpan span{};
};
struct MirStmtDrop {
    MirPlace place{};
    frontend::TypeId type{};
    std::size_t size = 0;
    std::size_t align = 1;
    SymId drop_fn_sym = kInvalidId;
    IrSpan span{};
};

using MirStmt = std::variant<
    MirStmtAssign,
    MirStmtStorageLive,
    MirStmtStorageDead,
    MirStmtDeferPush,
    MirStmtFmtAppendLit,
    MirStmtFmtAppendVal,
    MirStmtAsyncScopeOp,
    MirStmtPendingMatch,
    MirStmtPendingAsyncScope,
    MirStmtDrop>;

struct MirCallDirect {
    SymId sym = kInvalidId;
    std::vector<frontend::TypeId> type_args{};
};
struct MirCallMethod {
    std::string name{};
    std::optional<MirOperand> receiver{};
    bool is_mut_recv = false;
    frontend::TypeId owner_type{};
    std::vector<frontend::TypeId> type_args{};
};
struct MirCallBuiltin {
    IrBuiltinOp op = IrBuiltinOp::BuiltinMethod;
    std::string name{};
    std::optional<MirOperand> receiver{};
    std::vector<frontend::TypeId> type_args{};
    std::optional<LocalId> closure_arg{};
    std::string assert_expr{};
};
struct MirCallClosure {
    LocalId callee_local = kInvalidId;
    std::optional<MirPlace> callee_place{};
};
struct MirCallForeign {
    std::string raw{};
    bool is_c_import = false;
    std::vector<std::string> c_param_types{};
    std::string c_return_type{};
};

using MirCallTarget = std::variant<
    MirCallDirect,
    MirCallMethod,
    MirCallBuiltin,
    MirCallClosure,
    MirCallForeign>;

struct MirTermNone {};
struct MirTermGoto { BlockId target = kInvalidId; };
struct MirTermBranch {
    MirOperand cond;
    BlockId then_bb = kInvalidId;
    BlockId else_bb = kInvalidId;
};
struct MirTermSwitchInt {
    MirOperand discr;
    std::vector<std::pair<std::int64_t, BlockId>> targets{};
    BlockId otherwise = kInvalidId;
};
struct MirTermCall {
    MirCallTarget callee;
    std::vector<MirOperand> args{};
    std::vector<std::string> arg_labels{};
    std::optional<MirPlace> dest{};
    BlockId next_bb = kInvalidId;
    IrSpan span{};
};
struct MirTermReturn {
    std::optional<MirOperand> value{};
    IrSpan span{};
};
struct MirTermPanic {
    MirOperand msg;
    IrSpan span{};
};
struct MirTermUnreachable {};

using MirTerminator = std::variant<
    MirTermNone,
    MirTermGoto,
    MirTermBranch,
    MirTermSwitchInt,
    MirTermCall,
    MirTermReturn,
    MirTermPanic,
    MirTermUnreachable>;

struct MirBasicBlock {
    BlockId id = kInvalidId;
    std::string label{};
    std::vector<MirStmt> stmts{};
    MirTerminator terminator{};
};

struct MirPendingMatchPattern {
    SymId enum_sym = kInvalidId;
    std::uint32_t variant_idx = 0;
    std::string variant_name{};
    std::vector<LocalId> binding_locals{};
    std::string literal_val{};
    bool is_slice_pattern = false;
    std::vector<LocalId> slice_head_locals{};
    LocalId slice_rest_local = kInvalidId;
    bool slice_has_rest = false;
    std::vector<LocalId> slice_tail_locals{};
    bool is_range = false;
    bool range_inclusive = false;
    std::string range_start{};
    std::string range_end{};
    bool is_some = false;
    bool is_none = false;
    bool is_ok = false;
    bool is_err = false;
    IrSpan span{};
};

struct MirPendingMatchArm {
    std::vector<MirPendingMatchPattern> patterns{};
    bool is_catchall_binding = false;
    BlockId guard_entry_bb = kInvalidId;
    BlockId guard_exit_bb = kInvalidId;
    std::optional<MirOperand> guard_result{};
    BlockId body_entry_bb = kInvalidId;
    BlockId body_exit_bb = kInvalidId;
    bool body_falls_through = true;
    IrSpan span{};
};

struct MirPendingMatchData {
    IrMatchKind kind = IrMatchKind::CatchAll;
    MirOperand target;
    frontend::TypeId target_type{};
    SymId enum_sym = kInvalidId;
    bool is_move = false;
    bool is_expr = false;
    std::optional<LocalId> result_local{};
    BlockId after_bb = kInvalidId;
    std::vector<MirPendingMatchArm> arms{};
    IrSpan span{};
};

struct MirClosureCaptureRef {
    LocalId inner_local = kInvalidId;
    LocalId outer_local = kInvalidId;
    std::string debug_name{};
    frontend::TypeId type{};
    bool is_mut = false;
    std::optional<MirPlace> outer_place{};
};

struct MirFn;

struct MirPendingClosureData {
    std::uint32_t idx = kInvalidId;
    std::optional<LocalId> dest_local{};
    bool is_async = false;
    bool is_escaping = false;
    bool is_expr_body = false;
    frontend::TypeId fn_type{};
    frontend::TypeId return_type{};
    std::vector<MirClosureCaptureRef> captures{};
    std::shared_ptr<MirFn> body_fn{};
    IrSpan span{};
};

struct MirPendingAsyncScopeData {
    LocalId scope_local = kInvalidId;
    MirOperand workers;
    std::optional<LocalId> result_local{};
    frontend::TypeId result_elem_type{};
    bool result_return = false;
    BlockId body_entry_bb = kInvalidId;
    BlockId body_exit_bb = kInvalidId;
    BlockId after_bb = kInvalidId;
    IrSpan span{};
};

struct MirClosureEnvDef {
    ClosureId id = kInvalidId;
    SymId env_struct_sym = kInvalidId;
    SymId fn_sym = kInvalidId;
    SymId drop_sym = kInvalidId;
    bool is_async = false;
    bool is_escaping = false;
    struct Field {
        std::string name{};
        frontend::TypeId type{};
        bool is_mut_ref = false;
        bool materialized_owned = false;
    };
    std::vector<Field> fields{};
};

struct MirValidationMeta {
    bool has_rules = false;
    bool has_min = false;
    std::string min_raw{};
    double min_num = 0.0;
    bool has_max = false;
    std::string max_raw{};
    double max_num = 0.0;
    bool has_min_len = false;
    std::size_t min_len = 0;
    bool has_max_len = false;
    std::size_t max_len = 0;
    bool non_empty = false;
    std::vector<std::string> oneof{};
};

struct MirFieldMeta {
    std::string name{};
    frontend::TypeId type{};
    std::string raw_tag{};
    std::string json_key{};
    std::string cli_long{};
    std::string cli_short{};
    std::string cli_help{};
    std::string db_column{};
    std::string default_val{};
    std::string desc{};
    MirValidationMeta validation{};
};

struct MirCapabilityPlan {
    bool equatable = false;
    bool ordered = false;
    bool hashable = false;
    bool formattable = false;
    bool has_custom_to_string = false;
    bool has_custom_eq = false;
    bool has_custom_less = false;
    bool has_custom_hash = false;
    bool emit_arbitrary = false;
    bool emit_json = false;
    bool emit_cli = false;
    bool emit_sqlite = false;
};

struct MirStructMeta {
    SymId struct_sym = kInvalidId;
    std::string name{};
    std::string package_name{};
    bool is_generic = false;
    bool is_generic_template = false;
    bool is_move_only = false;
    bool has_drop = false;
    std::vector<std::string> type_params{};
    std::vector<MirFieldMeta> fields{};
    MirCapabilityPlan caps{};
};

struct MirEnumVariantMeta {
    std::uint32_t discriminant = 0;
    std::string name{};
    std::vector<frontend::TypeId> payload_types{};
};

struct MirEnumMeta {
    SymId enum_sym = kInvalidId;
    std::string name{};
    std::string package_name{};
    bool is_generic = false;
    bool is_generic_template = false;
    bool is_tagged_union = false;
    std::vector<std::string> type_params{};
    std::vector<MirEnumVariantMeta> variants{};
    MirCapabilityPlan caps{};
};

struct MirFn {
    SymId sym = kInvalidId;
    std::string debug_name{};
    std::string package_name{};
    bool is_main = false;
    bool is_global_init = false;
    bool is_extern_c = false;
    bool is_stdlib = false;
    bool is_lifted_closure = false;
    bool is_generic_template = false;
    bool is_fallible = false;
    bool is_fallible_void = false;
    bool is_ptr_return = false;
    std::vector<std::string> type_params{};
    frontend::TypeId return_type{};
    std::optional<LocalId> receiver_local{};
    std::vector<LocalId> param_locals{};
    std::vector<MirLocalDecl> locals{};
    std::vector<MirBasicBlock> blocks{};
    std::vector<MirPendingMatchData> pending_matches{};
    std::vector<MirPendingClosureData> pending_closures{};
    std::vector<MirPendingAsyncScopeData> pending_async_scopes{};
    IrSpan span{};
};

struct MirGlobal {
    SymId sym = kInvalidId;
    std::string debug_name{};
    std::string package_name{};
    frontend::TypeId type{};
    bool is_mut = false;
    std::optional<MirRValue> init{};
    IrSpan span{};
};

struct MirTestDescriptor {
    SymId sym = kInvalidId;
    SymId fn_sym = kInvalidId;
    std::string test_name{};
    bool is_fuzz = false;
    bool is_bench = false;
    bool check_fd_leak = true;
    std::uint32_t fuzz_runs = 0;
    std::vector<SymId> auto_json_struct_syms{};
    IrSpan span{};
};

struct MirTypeLayout {
    frontend::TypeId type{};
    std::size_t size = 0;
    std::size_t align = 1;
    std::size_t stride = 0;
    std::vector<std::size_t> field_offsets{};
    bool needs_drop = false;
    bool is_abi_type = false;
};

struct MirMonoInstance {
    SymId instance_sym = kInvalidId;
    SymId origin_sym = kInvalidId;
    std::vector<frontend::TypeId> type_args{};
    std::string mangled_name{};
    bool is_fn = true;
};

struct MirDropGlueFn {
    frontend::TypeId type{};
    SymId sym = kInvalidId;
    std::size_t size = 0;
    std::size_t align = 1;
    std::vector<std::pair<std::string, frontend::TypeId>> field_drops{};
};

struct MirProgram {
    MirStage stage = MirStage::Stage3A;
    MirTargetAbi target_abi = host_mir_target_abi();
    bool test_mode = false;
    bool has_cpp_interop = false;
    std::vector<std::string> sym_names{};
    std::vector<MirStructMeta> structs{};
    std::vector<MirEnumMeta> enums{};
    std::vector<MirClosureEnvDef> closure_envs{};
    std::vector<MirGlobal> globals{};
    std::vector<MirFn> functions{};
    std::vector<MirTestDescriptor> tests{};
    std::vector<MirTypeLayout> layouts{};
    std::vector<MirMonoInstance> mono_instances{};
    std::vector<MirDropGlueFn> drop_glues{};
    std::vector<std::pair<IrSpan, std::string>> stage3c_errors{};
    // Type-table reference used strictly for pretty-printing & verification of TypeId values.
    const frontend::CheckedFile* cf_types = nullptr;

    [[nodiscard]] auto intern_sym(std::string_view name) -> SymId {
        for (std::uint32_t i = 0; i < sym_names.size(); ++i) {
            if (sym_names[i] == name) return i;
        }
        SymId id = static_cast<SymId>(sym_names.size());
        sym_names.emplace_back(name);
        return id;
    }

    [[nodiscard]] auto find_sym(std::string_view name) const noexcept -> SymId {
        for (std::uint32_t i = 0; i < sym_names.size(); ++i) {
            if (sym_names[i] == name) return i;
        }
        return kInvalidId;
    }

    [[nodiscard]] auto sym_name(SymId id) const -> std::string_view {
        return id < sym_names.size() ? std::string_view(sym_names[id]) : std::string_view("<invalid-sym>");
    }
};

} // namespace cfire::ir
