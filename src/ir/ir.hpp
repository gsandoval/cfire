#pragma once
// src/ir/ir.hpp — Single-Tier Structured Typed HIR (AST -> Sema -> HIR -> VerifyIR -> CppEmitter)

#include "../sema/types.hpp"
#include "../sema/type_capabilities.hpp"
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace cfire::ir {

struct IrSpan {
    std::string source_path{};
    int line = 1;
    int col = 1;
};

enum class IrValueKind : std::uint8_t {
    RValue = 0,
    LValue,
    MutPlace,
    MoveValue
};

struct IrExpr;
struct IrStmt;
struct MirProgram;
using IrExprPtr = std::unique_ptr<IrExpr>;
using IrStmtPtr = std::unique_ptr<IrStmt>;

struct IrClosureExpr {
    std::vector<std::string> params{};
    std::vector<std::string> cpp_params{};
    std::vector<std::string> param_intents{};
    std::vector<frontend::TypeId> param_types{};
    std::vector<std::optional<frontend::TypeRef>> ast_param_types{};
    std::optional<frontend::TypeRef> ast_return_type{};
    frontend::TypeId return_type{};
    bool is_async = false;
    bool is_escaping = false;
    bool is_expr_body = false;
    std::vector<std::pair<std::string, IrExprPtr>> slot_captures{};
    std::vector<IrStmtPtr> body{};

    IrClosureExpr();
    ~IrClosureExpr();
    IrClosureExpr(IrClosureExpr&&) noexcept;
    auto operator=(IrClosureExpr&&) noexcept -> IrClosureExpr&;
};

struct IrMatchPattern {
    std::string enum_prefix{};
    std::string variant_name{};
    std::vector<std::string> bindings{};
    std::vector<std::string> cpp_bindings{};
    std::string literal_val{};
    bool is_slice_pattern = false;
    std::vector<std::string> slice_head{};
    std::vector<std::string> cpp_slice_head{};
    std::string slice_rest{};
    std::string cpp_slice_rest{};
    bool slice_has_rest = false;
    std::vector<std::string> slice_tail{};
    std::vector<std::string> cpp_slice_tail{};
    bool is_range = false;
    bool range_inclusive = false;
    std::string range_start{};
    std::string range_end{};
    bool is_some = false;
    bool is_none = false;
    bool is_ok = false;
    bool is_err = false;
    int line = 1;
};

struct IrMatchArm {
    std::vector<IrMatchPattern> patterns{};
    bool is_catchall_binding = false;
    IrExprPtr guard{};
    std::vector<IrStmtPtr> body{};
    int line = 1;
};

struct IrLiteral {
    frontend::TokenKind kind = frontend::TokenKind::Int;
    std::string value{};
};

struct IrFormatString {
    std::string raw_pattern{};
    struct Snippet {
        frontend::TypeId type{};
        IrExprPtr expr{};
    };
    struct Part {
        bool is_lit = false;
        std::string lit_raw{};
        std::size_t snippet_idx = 0;
        std::string fmt_spec{};
    };
    std::vector<Snippet> snippets{};
    std::vector<Part> parts{};
};

struct IrLocalRef {
    std::string name{};
    std::string cpp_name{};
    bool is_move = false;
};

struct IrGlobalRef {
    std::string name{};
    std::string cpp_symbol{};
    std::string package_name{};
};

struct IrFnRef {
    std::string name{};
    std::string cpp_symbol{};
    std::string package_name{};
};

struct IrDiscardRef {};

struct IrEnumVariantRef {
    std::string enum_name{};
    std::string variant_name{};
    bool has_payload = false;
};

struct IrStructLit {
    std::string type_name{};
    std::string cpp_type{};
    std::vector<frontend::TypeRef> type_args{};
    bool is_stdlib_struct = false;
    std::vector<std::string> stdlib_decl_order{};
    struct Field {
        std::string name{};
        IrExprPtr value{};
        bool unwrap_seq_to_slice = false;
        bool is_ptr_field = false;
    };
    std::vector<Field> fields{};
};

struct IrTupleLit {
    std::vector<IrExprPtr> elements{};
};

struct IrArrayLit {
    std::vector<IrExprPtr> elements{};
    frontend::TypeId elem_type{};
    bool coerce_vec = false;
};

struct IrFieldAccess {
    IrExprPtr object{};
    std::string field{};
    std::string cpp_field{};
    std::uint8_t deref_depth = 0;
    bool is_guard_value = false;
    bool is_namespace = false;
    bool is_assoc_const = false;
    std::string assoc_cpp_expr{};
    bool is_str_or_slice_len = false;
    bool is_str_len = false;
    bool is_user_field = false;
};

struct IrIndex {
    enum class TargetKind : std::uint8_t {
        Slice = 0,
        Array,
        Str,
        Map,
        SortedMap,
        Foreign
    };
    TargetKind kind = TargetKind::Slice;
    IrExprPtr object{};
    IrExprPtr index{};
    frontend::TypeId map_key_type{};
    std::optional<std::size_t> fixed_len{};
    bool trusted_loop_index = false;
};

struct IrSliceRange {
    IrExprPtr object{};
    IrExprPtr start{};
    IrExprPtr end{};
};

enum class IrBuiltinOp : std::uint8_t {
    Println = 0,
    Print,
    Eprintln,
    Eprint,
    Format,
    Panic,
    Assert,
    AssertEq,
    AssertNe,
    BoolCast,
    ByteCast,
    CharCast,
    StrCast,
    ByteSliceCast,
    U8SliceCast,
    MakeError,
    BlackBox,
    OwnFromRaw,
    PrimitiveParse,
    OrError,
    IgnoreError,
    WrappingShl,
    WrappingShr,
    CheckedShl,
    CheckedShr,
    WrappingAs,
    SaturatingAs,
    TryAs,
    CliParse,
    CliTryParse,
    SqliteTx,
    ScopeSpawn,
    StrBytePtr,
    StrBytePtrAt,
    DataPtr,
    BuiltinMethod
};

struct IrBuiltinCall {
    IrBuiltinOp op = IrBuiltinOp::BuiltinMethod;
    std::string op_name{};
    std::string extra_cpp{};
    IrExprPtr receiver{};
    std::vector<IrExprPtr> args{};
    std::vector<std::string> arg_intents{};
    std::vector<frontend::TypeRef> type_args{};
    std::optional<IrClosureExpr> block_arg{};
};

enum class IrMakeKind : std::uint8_t {
    Slice = 0,
    Array,
    Map,
    Set,
    SortedSet,
    SortedMap,
    Deque,
    PriorityQueue,
    MinQueue,
    Own,
    Shared,
    UserCtor,
    StdlibCtor,
    ForeignCtor
};

struct IrMake {
    IrMakeKind kind = IrMakeKind::UserCtor;
    frontend::TypeRef target_type{};
    frontend::TypeId key_type{};
    bool make_from_value = false;
    bool has_hash = false;
    bool has_eq = false;
    bool has_less = false;
    bool has_by = false;
    bool has_unique_by = false;
    std::string cpp_ctor_symbol{};
    std::string stdlib_ns{};
    struct Arg {
        std::string label{};
        std::string intent{};
        IrExprPtr value{};
    };
    std::vector<Arg> args{};
};

struct IrFnCall {
    std::string callee_name{};
    std::string cpp_symbol{};
    std::string package_name{};
    bool is_stdlib_fn = false;
    std::string stdlib_ns{};
    std::vector<frontend::TypeRef> type_args{};
    struct Arg {
        std::string label{};
        std::string intent{};
        IrExprPtr value{};
        bool collect_seq_view = false;
        bool wrap_to_bytes = false;
    };
    std::vector<Arg> args{};
    std::optional<IrClosureExpr> block_arg{};
};

struct IrMethodCall {
    std::string method_name{};
    std::string cpp_symbol{};
    std::string owner_type{};
    IrExprPtr receiver{};
    bool mut_receiver = false;
    bool is_user_method = false;
    std::uint8_t deref_depth = 0;
    std::vector<frontend::TypeRef> type_args{};
    struct Arg {
        std::string label{};
        std::string intent{};
        IrExprPtr value{};
        bool collect_seq_view = false;
        bool wrap_to_bytes = false;
    };
    std::vector<Arg> args{};
    std::optional<IrClosureExpr> block_arg{};
};

struct IrEnumVariantCtor {
    std::string enum_name{};
    std::string variant_name{};
    bool is_static_factory = false;
    std::vector<IrExprPtr> args{};
};

struct IrClosureCall {
    IrExprPtr callee{};
    struct Arg {
        std::string intent{};
        IrExprPtr value{};
    };
    std::vector<Arg> args{};
    std::optional<IrClosureExpr> block_arg{};
};

struct IrForeignCall {
    std::string raw_callee_cpp{};
    IrExprPtr raw_callee{};
    std::vector<frontend::TypeRef> type_args{};
    std::vector<std::string> cpp_param_types{};
    struct Arg {
        std::string intent{};
        std::string label{};
        IrExprPtr value{};
    };
    std::vector<Arg> args{};
    std::optional<IrClosureExpr> block_arg{};
    bool is_vendor = false;
    bool is_c_import = false;
    std::string c_return_type{};
};

struct IrOwnCopy {
    IrExprPtr inner{};
    bool is_text = false;
};

struct IrDeref {
    IrExprPtr inner{};
    std::uint8_t depth = 1;
};

struct IrSeqCollect {
    IrExprPtr inner{};
};

struct IrMove {
    IrExprPtr inner{};
};

struct IrUnary {
    std::string op{};
    IrExprPtr operand{};
};

struct IrBinary {
    std::string op{};
    IrExprPtr left{};
    IrExprPtr right{};
    bool uses_checked_cmp = false;
    bool str_concat = false;
};

struct IrTry {
    IrExprPtr inner{};
    frontend::TypeId unwrapped_type{};
};

struct IrOr {
    IrExprPtr inner{};
    std::string err_var{};
    std::string err_cpp_var{};
    std::vector<IrStmtPtr> handler_body{};
    IrExprPtr fallback_val{};
};

enum class IrMatchKind : std::uint8_t {
    Enum = 0,
    Optional,
    Fallible,
    Literal,
    Slice,
    Range,
    Bool,
    CatchAll
};

struct IrMatchExpr {
    IrMatchKind kind = IrMatchKind::CatchAll;
    IrExprPtr target{};
    frontend::TypeId target_type{};
    std::string enum_name{};
    bool is_move = false;
    bool is_if = false;
    frontend::TypeId result_type{};
    std::vector<IrMatchArm> arms{};
};

struct IrForeignExpr {
    std::string raw_cpp{};
    bool is_ident = false;
    bool is_member = false;
    IrExprPtr object{};
    std::string field{};
    bool is_namespace = false;
    bool is_c_import = false;
};

using IrExprVariant = std::variant<
    IrLiteral,
    IrFormatString,
    IrLocalRef,
    IrGlobalRef,
    IrFnRef,
    IrDiscardRef,
    IrEnumVariantRef,
    IrStructLit,
    IrTupleLit,
    IrArrayLit,
    IrFieldAccess,
    IrIndex,
    IrSliceRange,
    IrBuiltinCall,
    IrMake,
    IrFnCall,
    IrMethodCall,
    IrEnumVariantCtor,
    IrClosureCall,
    IrForeignCall,
    IrOwnCopy,
    IrDeref,
    IrSeqCollect,
    IrMove,
    IrUnary,
    IrBinary,
    IrTry,
    IrOr,
    IrMatchExpr,
    IrClosureExpr,
    IrForeignExpr>;

struct IrExpr {
    IrExprVariant node;
    IrSpan span{};
    frontend::TypeId type{};
    IrValueKind value_kind = IrValueKind::RValue;
    const frontend::Expr* ast_expr = nullptr;
};

[[nodiscard]] inline auto is_persistent_owner_place(const IrExprPtr& e) -> bool {
    if (!e) return false;
    return std::visit([](const auto& ex) -> bool {
        using T = std::decay_t<decltype(ex)>;
        if constexpr (std::is_same_v<T, IrLocalRef>) {
            return !ex.is_move;
        } else if constexpr (std::is_same_v<T, IrGlobalRef>) {
            return true;
        } else if constexpr (std::is_same_v<T, IrLiteral>) {
            return ex.kind == frontend::TokenKind::String || ex.kind == frontend::TokenKind::RawString;
        } else if constexpr (std::is_same_v<T, IrFieldAccess> || std::is_same_v<T, IrIndex>) {
            return is_persistent_owner_place(ex.object);
        } else if constexpr (std::is_same_v<T, IrDeref>) {
            return is_persistent_owner_place(ex.inner);
        }
        return false;
    }, e->node);
}

[[nodiscard]] inline auto is_provably_persistent_view_init(const IrExprPtr& e, bool is_str_view) -> bool {
    if (!e) return false;
    return std::visit([&](const auto& ex) -> bool {
        using T = std::decay_t<decltype(ex)>;
        if (is_str_view) {
            if constexpr (std::is_same_v<T, IrLiteral>) {
                return ex.kind == frontend::TokenKind::String || ex.kind == frontend::TokenKind::RawString;
            } else if constexpr (std::is_same_v<T, IrLocalRef>) {
                return !ex.is_move;
            } else if constexpr (std::is_same_v<T, IrGlobalRef>) {
                return true;
            } else if constexpr (std::is_same_v<T, IrSliceRange> ||
                                 std::is_same_v<T, IrFieldAccess> ||
                                 std::is_same_v<T, IrIndex>) {
                return is_persistent_owner_place(ex.object);
            }
            return false;
        } else {
            if constexpr (std::is_same_v<T, IrSliceRange>) {
                return is_persistent_owner_place(ex.object);
            } else if constexpr (std::is_same_v<T, IrMethodCall>) {
                return ex.method_name == "bytes" && ex.args.empty() && is_persistent_owner_place(ex.receiver);
            } else if constexpr (std::is_same_v<T, IrLocalRef>) {
                return !ex.is_move;
            } else if constexpr (std::is_same_v<T, IrGlobalRef>) {
                return true;
            }
            return false;
        }
    }, e->node);
}

// --- Statements ---

struct IrVarDecl {
    std::string name{};
    std::string cpp_name{};
    bool is_mut = false;
    frontend::TypeId type{};
    std::optional<frontend::TypeRef> ast_type{};
    IrExprPtr init{};
    bool force_owned_text = false;
    bool force_owned_slice = false;
    bool force_slice_view = false;
    bool force_str_view = false;
    bool force_int64 = false;
};

struct IrDestructureDecl {
    struct Binding {
        std::string name{};
        std::string cpp_name{};
        bool is_mut = false;
        frontend::TypeId type{};
    };
    std::vector<Binding> bindings{};
    IrExprPtr init{};
};

struct IrDestructureAssign {
    struct Target {
        bool is_discard = false;
        IrExprPtr expr{};
    };
    std::vector<Target> targets{};
    std::string op{"="};
    IrExprPtr value{};
};

struct IrAssign {
    IrExprPtr target{};
    std::string op{"="};
    IrExprPtr value{};
};

struct IrExprStmt {
    IrExprPtr expr{};
};

struct IrReturn {
    IrExprPtr value{};
};

struct IrDefer {
    IrExprPtr call{};
    std::vector<IrStmtPtr> body{};
};

struct IrBreak {};
struct IrContinue {};

struct IrIf {
    IrExprPtr cond{};
    std::string unwrap_var{};
    std::string unwrap_cpp_var{};
    bool unwrap_mut = false;
    frontend::TypeId unwrap_type{};
    IrExprPtr unwrap_init{};
    std::vector<IrStmtPtr> then_body{};
    std::vector<IrStmtPtr> else_body{};
};

enum class IrForKind : std::uint8_t {
    WhileCond = 0,
    UnwrapOptOrChan,
    Range,
    Slice,
    Array,
    StrRunes,
    MapKV,
    Set,
    Deque,
    Channel,
    Foreign
};

struct IrFor {
    IrForKind kind = IrForKind::WhileCond;
    std::string index_var{};
    std::string index_cpp_var{};
    std::string item_var{};
    std::string item_cpp_var{};
    frontend::TypeId index_type{};
    frontend::TypeId item_type{};
    IrExprPtr iter_expr{};
    IrExprPtr range_end{};
    bool range_inclusive = false;
    bool unwrap_mut = false;
    frontend::TypeId unwrap_type{};
    std::vector<IrStmtPtr> body{};
};

struct IrMatch {
    IrMatchKind kind = IrMatchKind::CatchAll;
    IrExprPtr target{};
    frontend::TypeId target_type{};
    std::string enum_name{};
    bool is_move = false;
    std::vector<IrMatchArm> arms{};
};

struct IrAsyncScope {
    IrExprPtr workers{};
    std::string scope_var{};
    std::string result_var{};
    std::string result_cpp_var{};
    bool result_mut = false;
    bool result_return = false;
    frontend::TypeId result_elem_type{};
    std::vector<IrStmtPtr> body{};
};

using IrStmtVariant = std::variant<
    IrVarDecl,
    IrDestructureDecl,
    IrDestructureAssign,
    IrAssign,
    IrExprStmt,
    IrReturn,
    IrDefer,
    IrBreak,
    IrContinue,
    IrIf,
    IrFor,
    IrMatch,
    IrAsyncScope>;

struct IrStmt {
    IrStmtVariant node;
    IrSpan span{};
    const frontend::Stmt* ast_stmt = nullptr;
};

inline IrClosureExpr::IrClosureExpr() = default;
inline IrClosureExpr::~IrClosureExpr() = default;
inline IrClosureExpr::IrClosureExpr(IrClosureExpr&&) noexcept = default;
inline auto IrClosureExpr::operator=(IrClosureExpr&&) noexcept -> IrClosureExpr& = default;

// --- Top-Level Declarations ---

struct IrStructDecl {
    frontend::StructDecl ast{};
    frontend::TypeCapabilities caps{};
    std::vector<frontend::TypeId> field_types{};
    std::vector<IrExprPtr> field_defaults{};
};

struct IrEnumDecl {
    frontend::EnumDecl ast{};
    frontend::TypeCapabilities caps{};
};

struct IrInterfaceDecl {
    frontend::InterfaceDecl ast{};
};

struct IrTypeAliasDecl {
    frontend::TypeAliasDecl ast{};
};

struct IrGlobalVarDecl {
    frontend::GlobalVarDecl ast{};
    std::string cpp_symbol{};
    frontend::TypeId type{};
    IrExprPtr value{};
};

struct IrFnDecl {
    frontend::FnDecl ast{};
    std::string cpp_symbol{};
    bool is_main = false;
    bool is_fallible = false;
    bool is_fallible_void = false;
    bool is_ptr_return = false;
    std::vector<frontend::TypeId> param_types{};
    frontend::TypeId receiver_type{};
    frontend::TypeId return_type{};
    std::string cpp_receiver_name{};
    std::vector<std::string> cpp_param_names{};
    std::vector<IrStmtPtr> body{};
};

struct IrTestDecl {
    frontend::TestDecl ast{};
    std::vector<frontend::TypeId> param_types{};
    std::vector<std::string> cpp_param_names{};
    std::vector<IrExprPtr> param_defaults{};
    struct BenchVariation {
        frontend::BenchParamVariation ast{};
        frontend::TypeId elem_type{};
        std::vector<IrExprPtr> values{};
        IrExprPtr source_expr{};
        IrExprPtr range_start{};
        IrExprPtr range_end{};
    };
    std::vector<BenchVariation> bench_variations{};
    std::vector<IrStmtPtr> body{};
};

struct IrProgram {
    const frontend::CheckedFile* cf = nullptr;
    bool test_mode = false;
    bool has_cpp_interop = false;
    std::vector<IrStructDecl> structs{};
    std::vector<IrEnumDecl> enums{};
    std::vector<IrInterfaceDecl> interfaces{};
    std::vector<IrTypeAliasDecl> type_aliases{};
    std::vector<IrGlobalVarDecl> globals{};
    std::vector<IrFnDecl> functions{};
    std::vector<IrTestDecl> tests{};
    std::shared_ptr<MirProgram> mir{};
};

} // namespace cfire::ir
