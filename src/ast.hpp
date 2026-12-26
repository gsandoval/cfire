#pragma once
// src/ast.hpp — C++23 AST Definitions for cfire (.cf)

#include "lexer.hpp"
#include <atomic>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <variant>
#include <vector>

namespace cfire::frontend {

struct Expr;
using ExprPtr = Expr*;

struct Stmt;
using StmtPtr = Stmt*;

// Monotonic Bump Arena Allocator for AST Nodes
class AstArena {
public:
    AstArena() = default;
    ~AstArena() { reset(); }

    AstArena(const AstArena&) = delete;
    AstArena& operator=(const AstArena&) = delete;
    AstArena(AstArena&&) noexcept = default;
    AstArena& operator=(AstArena&&) noexcept = default;

    template <typename T, typename... Args>
    [[nodiscard]] auto alloc(Args&&... args) -> T* {
        void* mem = allocate_bytes(sizeof(T), alignof(T));
        T* obj = ::new (mem) T(std::forward<Args>(args)...);
        if constexpr (!std::is_trivially_destructible_v<T>) {
            destructors_.push_back({
                .fn = [](void* p) { static_cast<T*>(p)->~T(); },
                .obj = obj
            });
        }
        return obj;
    }

    void reset() {
        for (auto it = destructors_.rbegin(); it != destructors_.rend(); ++it) {
            it->fn(it->obj);
        }
        destructors_.clear();
        for (auto& chunk : chunks_) {
            std::free(chunk.data);
        }
        chunks_.clear();
        current_chunk_ = 0;
        current_offset_ = 0;
    }

    [[nodiscard]] auto total_allocated_bytes() const noexcept -> std::size_t {
        std::size_t total = 0;
        for (const auto& c : chunks_) total += c.capacity;
        return total;
    }

private:
    struct Chunk {
        uint8_t* data = nullptr;
        std::size_t capacity = 0;
    };

    struct DestructorNode {
        void (*fn)(void*);
        void* obj;
    };

    auto allocate_bytes(std::size_t size, std::size_t align) -> void* {
        if (current_chunk_ < chunks_.size()) {
            std::size_t aligned_offset = (current_offset_ + (align - 1)) & ~(align - 1);
            if (aligned_offset + size <= chunks_[current_chunk_].capacity) {
                void* ptr = chunks_[current_chunk_].data + aligned_offset;
                current_offset_ = aligned_offset + size;
                return ptr;
            }
        }

        std::size_t new_cap = std::max<std::size_t>(64 * 1024, size + align);
        void* mem = nullptr;
#if !defined(_WIN32)
        if (::posix_memalign(&mem, std::max<std::size_t>(alignof(std::max_align_t), align), new_cap) != 0) {
            mem = std::malloc(new_cap);
        }
#else
        mem = std::malloc(new_cap);
#endif
        uint8_t* new_data = static_cast<uint8_t*>(mem);
        std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(new_data);
        std::uintptr_t aligned_addr = (addr + (align - 1)) & ~static_cast<std::uintptr_t>(align - 1);
        std::size_t aligned_offset = static_cast<std::size_t>(aligned_addr - addr);
        chunks_.push_back(Chunk{.data = new_data, .capacity = new_cap});
        current_chunk_ = chunks_.size() - 1;
        current_offset_ = aligned_offset + size;
        return new_data + aligned_offset;
    }

    std::vector<Chunk> chunks_;
    std::vector<DestructorNode> destructors_;
    std::size_t current_chunk_ = 0;
    std::size_t current_offset_ = 0;
};

inline thread_local AstArena* g_current_arena = nullptr;

struct ArenaScope {
    AstArena* prev = nullptr;
    explicit ArenaScope(AstArena* a) : prev(g_current_arena) { g_current_arena = a; }
    ~ArenaScope() { g_current_arena = prev; }

    ArenaScope(const ArenaScope&) = delete;
    ArenaScope& operator=(const ArenaScope&) = delete;
};

struct TypeRef {
    std::string name{};
    std::string raw_name{}; // Source spelling preserving '.' vs '::'
    bool is_slice = false;
    bool is_array = false;
    std::string array_len{};
    bool is_map = false;
    std::shared_ptr<TypeRef> key_type = nullptr;
    std::shared_ptr<TypeRef> elem_type = nullptr;
    std::vector<TypeRef> type_args{}; // Uniform first-class multi-argument generic type application
    bool is_fallible = false; // T!
    bool is_optional = false; // T?
    bool is_mut_ptr = false;  // *mut T
    bool is_ptr = false;      // *T
    bool is_borrow = false;   // &T (explicit borrowed view)
    bool is_mut_borrow = false; // &mut T
    bool is_tuple = false;    // (T1, T2, ...)
    std::vector<TypeRef> tuple_types{};
    bool is_fn = false;       // fn(T1, T2) -> R
    std::vector<TypeRef> fn_params{};
    std::vector<std::string> fn_param_intents{};
    std::shared_ptr<TypeRef> fn_ret = nullptr;
    std::string smart_wrap{}; // "own" or "shared"
};

struct ImportAttr {
    std::string name{};
    std::vector<std::string> args{};
};

struct ImportDecl {
    bool is_cpp = false;
    bool is_c = false;
    std::string path{};
    std::string alias{};
    std::vector<ImportAttr> attrs{};
    int line = 1;
    std::string source_path{};
    std::string package_name{};
    std::string resolved_pkg_name{};

    [[nodiscard]] auto is_foreign() const noexcept -> bool { return is_c || is_cpp; }
};

struct StructField {
    std::string name{};
    TypeRef type{};
    ExprPtr default_val = nullptr;
    std::string raw_tag{};
    std::unordered_map<std::string, std::string> tags{};
    int line = 1;
    std::string doc{};

    [[nodiscard]] auto get_tag(const std::string& key) const -> std::optional<std::string> {
        if (auto it = tags.find(key); it != tags.end()) return it->second;
        return std::nullopt;
    }
};

[[nodiscard]] inline auto parse_struct_tags(std::string_view raw_tag)
    -> std::vector<std::pair<std::string, std::string>> {
    std::vector<std::pair<std::string, std::string>> out;
    std::size_t i = 0;
    const std::size_t n = raw_tag.size();
    auto is_word = [](char c) noexcept {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    };
    while (i < n) {
        while (i < n && !is_word(raw_tag[i])) ++i;
        if (i >= n) break;
        std::size_t k_start = i;
        while (i < n && is_word(raw_tag[i])) ++i;
        std::string_view key = raw_tag.substr(k_start, i - k_start);
        if (i + 1 < n && raw_tag[i] == ':' && raw_tag[i + 1] == '"') {
            i += 2;
            std::size_t v_start = i;
            while (i < n && raw_tag[i] != '"') ++i;
            if (i < n && raw_tag[i] == '"') {
                std::string_view val = raw_tag.substr(v_start, i - v_start);
                out.emplace_back(std::string(key), std::string(val));
                ++i;
            }
        }
    }
    return out;
}

// Parse integer literals (`0x`, `0b`, `0o`, decimal, optional sign) for compiler bounds and CTFE.
template <typename T>
[[nodiscard]] inline auto parse_int_literal(std::string_view sv) noexcept -> std::optional<T> {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) sv.remove_suffix(1);
    if (sv.empty()) return std::nullopt;
    bool neg = false;
    if (sv.front() == '-') {
        if constexpr (std::is_unsigned_v<T>) return std::nullopt;
        neg = true;
        sv.remove_prefix(1);
    } else if (sv.front() == '+') {
        sv.remove_prefix(1);
    }
    if (sv.empty()) return std::nullopt;
    int base = 10;
    if (sv.size() >= 3 && sv[0] == '0') {
        if (sv[1] == 'x' || sv[1] == 'X') { base = 16; sv.remove_prefix(2); }
        else if (sv[1] == 'b' || sv[1] == 'B') { base = 2; sv.remove_prefix(2); }
        else if (sv[1] == 'o' || sv[1] == 'O') { base = 8; sv.remove_prefix(2); }
    }
    if (sv.empty()) return std::nullopt;
    std::uint64_t uval = 0;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), uval, base);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) return std::nullopt;
    if constexpr (std::is_signed_v<T>) {
        if (neg) {
            constexpr std::uint64_t max_mag = static_cast<std::uint64_t>(std::numeric_limits<T>::max()) + 1ULL;
            if (uval > max_mag) return std::nullopt;
            if (uval == max_mag) return std::numeric_limits<T>::min();
            return static_cast<T>(-static_cast<std::int64_t>(uval));
        }
        if (uval > static_cast<std::uint64_t>(std::numeric_limits<T>::max())) return std::nullopt;
        return static_cast<T>(uval);
    } else {
        if (uval > static_cast<std::uint64_t>(std::numeric_limits<T>::max())) return std::nullopt;
        return static_cast<T>(uval);
    }
}

struct TypeParam {
    std::string name{};
    std::vector<std::string> constraints{}; // optional interface/concept bounds `T: A + B`
};

struct ContractClause {
    std::string binder{};      // e.g. "r" for `ensures |r|`, "self" for `invariant |self|`
    ExprPtr cond = nullptr;
    std::string source_text{}; // concise rendered expr text for violation diagnostics
    int line = 1;
    int col = 1;
};

struct StructDecl {
    std::string name{};
    std::vector<TypeParam> type_params{};
    std::vector<StructField> fields{};
    std::vector<ContractClause> invariant_clauses{};
    int line = 1;
    std::string source_path{};
    std::string package_name{};
    bool is_pub = false;
    std::string doc{};
    bool is_stdlib = false;
    bool has_drop = false;
    bool is_move_only = false;
    bool has_custom_eq = false;
    bool has_custom_cmp = false;
};

struct EnumVariant {
    std::string name{};
    std::vector<TypeRef> payload_types{};
    int line = 1;
    std::string doc{};
};

struct EnumDecl {
    std::string name{};
    std::vector<TypeParam> type_params{};
    std::vector<EnumVariant> variants{};
    int line = 1;
    std::string source_path{};
    std::string package_name{};
    bool is_pub = false;
    std::string doc{};
    bool is_stdlib = false;
};

struct TypeAliasDecl {
    std::string name{};
    std::vector<TypeParam> type_params{};
    TypeRef target{};
    int line = 1;
    std::string source_path{};
    std::string package_name{};
    bool is_pub = false;
    std::string doc{};
    bool is_stdlib = false;
};

struct InterfaceMethodSig {
    std::string name{};
    std::vector<TypeRef> param_types{};
    TypeRef return_type{"void"};
    bool is_mut_receiver = false;
    std::vector<std::string> param_names{};
    std::vector<std::string> param_intents{}; // "in", "mut", "move"
    int line = 0;
    int col = 0;
};

struct InterfaceDecl {
    std::string name{};
    std::vector<InterfaceMethodSig> methods{};
    int line = 1;
    std::string package_name{};
    std::string source_path{};
    bool is_pub = false;
    std::string doc{};
    bool is_stdlib = false;
};

struct ReceiverDecl {
    std::string intent = "in"; // "in" or "mut"
    std::string name{};
    TypeRef type{};
    bool has_explicit_in = false;
    bool has_deprecated_mut_pos = false;
    int line = 1;
    int col = 1;
};

struct ParamDecl {
    std::string intent = "in"; // "in", "mut", "move"
    std::string name{};
    TypeRef type{};
    int line = 1;
    int col = 1;
    bool has_explicit_in = false;
    bool has_deprecated_mut_pos = false;
    ExprPtr default_val{};
    bool is_variadic = false;
};

// --- Semantic Resolution & Symbol Kinds ---

enum class SymbolKind {
    Local,
    Param,
    Global,
    Function,
    Struct,
    EnumVariant,
    Field,
    Method,
    CoreNamespace
};

struct Resolution {
    SymbolKind kind = SymbolKind::Local;
    std::string canonical_name{};   // e.g. "cfire::os::stdin_file", "cfire_pkg_foo__bar", "cfire_method_baz"
    std::string type_name{};        // inferred or declared type name
    std::string owner_type{};       // for Field, Method, EnumVariant (e.g. "Point", "Shape")
    std::string package_name{};     // for package-scoped symbols
    int decl_line = 0;              // 1-based declaration line
    bool is_mut = false;
    bool is_optional = false;
    bool is_smart_ptr = false;
    bool is_raw_ptr = false;
    bool is_auto_deref = false;     // true if access requires auto-deref (*obj)
    std::uint8_t auto_deref_depth = 0; // number of (*...) dereferences needed
};

[[nodiscard]] inline auto sanitize_cpp_ident(std::string_view id) -> std::string {
    static const std::unordered_set<std::string_view> kCppReserved = {
        "short", "long", "signed", "unsigned", "class", "template", "operator",
        "export", "delete", "new", "private", "protected", "public", "virtual",
        "override", "final", "typename", "namespace", "using", "this", "throw",
        "catch", "union", "goto", "register", "volatile", "friend", "explicit",
        "mutable", "inline", "constexpr", "consteval", "constinit", "co_await",
        "co_return", "co_yield", "concept", "requires", "stdout", "stderr", "stdin",
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor",
        "case", "char", "char8_t", "char16_t", "char32_t", "compl", "const_cast",
        "decltype", "default", "do", "double", "dynamic_cast", "extern", "float",
        "int", "noexcept", "not", "not_eq", "nullptr", "or", "or_eq",
        "reinterpret_cast", "sizeof", "static_assert", "static_cast", "switch",
        "thread_local", "typedef", "typeid", "void", "wchar_t", "xor", "xor_eq",
        "NULL", "EOF", "errno"
    };
    if (kCppReserved.contains(id)) {
        return std::string(id) + "_cf_";
    }
    return std::string(id);
}

// --- Expressions ---

struct IdentExpr {
    std::string name{};
    std::optional<Resolution> resolution{};
};

struct ExprSnippetResult {
    std::shared_ptr<AstArena> arena;
    ExprPtr expr = nullptr;
};

struct LiteralExpr {
    TokenKind kind = TokenKind::Int;
    std::string value{};
    mutable std::vector<ExprSnippetResult> interp_snippets{};
};

struct UnaryExpr {
    std::string op{}; // "!", "*", "&", "&mut"
    ExprPtr operand{};
};

struct BinaryExpr {
    ExprPtr left{};
    std::string op{};
    ExprPtr right{};
};

struct MemberExpr {
    ExprPtr object{};
    std::string field{};
    bool is_namespace = false; // `::`
    std::optional<Resolution> resolution{};
};

struct IndexExpr {
    ExprPtr object{};
    ExprPtr index{};
};

struct SliceExpr {
    ExprPtr object{};
    ExprPtr start = nullptr; // nil means 0
    ExprPtr end = nullptr;   // nil means .size()
};

struct StructLitField {
    std::string name{};
    ExprPtr value{};
};

struct StructLitExpr {
    std::string type_name{};
    std::vector<TypeRef> type_args{};
    std::vector<StructLitField> fields{};
};

struct ArrayLitExpr {
    std::vector<ExprPtr> elements{};
    mutable uint32_t resolved_elem_type_id = 0;
};

struct ClosureExpr {
    std::vector<std::string> params{};
    std::vector<std::string> param_intents{};
    std::vector<std::optional<TypeRef>> param_types{};
    std::optional<TypeRef> return_type{};
    bool is_async = false;
    bool is_escaping = false;
    bool is_expr_body = false;
    std::vector<StmtPtr> body{};
    // `scope.spawn |mut codes[i]| { codes[i] = v }`: the task may write that one element and
    // nothing else of `codes`. Each entry is (slice variable, index expression).
    std::vector<std::pair<std::string, ExprPtr>> slot_captures{};
    mutable std::vector<uint32_t> resolved_param_types{};
    mutable uint32_t resolved_return_type_id = 0;
};

struct CallArg {
    std::string intent{}; // "", "mut", "move"
    std::string label{};  // optional named arg `level: 3`
    ExprPtr value{};
    int line = 1;
    int col = 1;
};

struct CallExpr {
    ExprPtr callee{};
    std::vector<TypeRef> type_args{};
    std::vector<CallArg> args{};
    std::optional<ClosureExpr> block_arg{};
    std::optional<Resolution> resolution{};
    // `make(T, args...)` with the type as the first argument (stored in type_args[0]); false for the
    // retired bracket form `make[T](args...)`.
    bool make_type_first = false;
    // Set by Sema: `make(own[T], v)` where `v` is already a `T` (so T's declared constructor is not called).
    mutable bool make_from_value = false;
};

struct TryExpr {
    ExprPtr inner{};
};

struct OrExpr {
    ExprPtr inner{};
    std::string err_var{};
    std::vector<StmtPtr> handler_body{};
    ExprPtr fallback_val = nullptr;
    mutable uint32_t resolved_type_id = 0;
};

struct TupleExpr {
    std::vector<ExprPtr> elements{};
};

struct MatchPattern {
    std::string enum_prefix{};
    std::string variant_name{};
    std::vector<std::string> bindings{};
    std::string literal_val{};
    bool is_slice_pattern = false;
    std::vector<std::string> slice_head{};
    std::string slice_rest{};
    bool slice_has_rest = false;
    std::vector<std::string> slice_tail{};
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

struct MatchArm {
    std::string enum_prefix{}; // optional `Shape::`
    std::string variant_name{};
    std::vector<std::string> bindings{};
    std::string literal_val{}; // for primitive/string literals e.g. "\"GET\""
    ExprPtr guard = nullptr;

    // Slice pattern matching:
    bool is_slice_pattern = false;
    std::vector<std::string> slice_head{};
    std::string slice_rest{}; // e.g. "tail" in "..tail", or empty if no rest or ".._"
    bool slice_has_rest = false;
    std::vector<std::string> slice_tail{};

    bool is_range = false;
    bool range_inclusive = false;
    std::string range_start{};
    std::string range_end{};
    bool is_some = false;
    bool is_none = false;
    bool is_ok = false;
    bool is_err = false;

    std::vector<MatchPattern> patterns{}; // all patterns in this arm (including or-patterns)

    std::vector<StmtPtr> body{};
    int line = 1;

    [[nodiscard]] auto to_pattern() const -> MatchPattern {
        MatchPattern p;
        p.enum_prefix = enum_prefix;
        p.variant_name = variant_name;
        p.bindings = bindings;
        p.literal_val = literal_val;
        p.is_slice_pattern = is_slice_pattern;
        p.slice_head = slice_head;
        p.slice_rest = slice_rest;
        p.slice_has_rest = slice_has_rest;
        p.slice_tail = slice_tail;
        p.is_range = is_range;
        p.range_inclusive = range_inclusive;
        p.range_start = range_start;
        p.range_end = range_end;
        p.is_some = is_some;
        p.is_none = is_none;
        p.is_ok = is_ok;
        p.is_err = is_err;
        p.line = line;
        return p;
    }
};

struct MatchExpr {
    ExprPtr target{};
    bool is_move = false;
    std::vector<MatchArm> arms{};
    int line = 1;
    int col = 1;
    // `if c { a } else { b }` in expression position, parsed as a match on `c` with a `true`
    // arm and a `_` arm. Sema requires both branches to have the same type.
    bool is_if = false;
    // Set by Sema when every arm yields the same primitive type: codegen gives the lowered lambda an
    // explicit return type, so a literal arm (`_ => 0`) converts instead of clashing with `i64(...)`.
    mutable std::string result_type{};
    mutable uint32_t resolved_type_id = 0;
};

struct OldExpr {
    ExprPtr inner{};
    mutable uint32_t resolved_type_id = 0;
};

struct QuantifierExpr {
    bool is_forall = true;
    std::string var_name{};
    ExprPtr start{};
    ExprPtr end{};
    bool inclusive = false;
    ExprPtr body{};
    int line = 1;
    int col = 1;
    mutable uint32_t resolved_var_type_id = 0;
};

using ExprVariant = std::variant<
    IdentExpr,
    LiteralExpr,
    UnaryExpr,
    BinaryExpr,
    MemberExpr,
    IndexExpr,
    SliceExpr,
    StructLitExpr,
    ArrayLitExpr,
    ClosureExpr,
    CallExpr,
    TryExpr,
    OrExpr,
    TupleExpr,
    MatchExpr,
    OldExpr,
    QuantifierExpr>;

inline std::atomic<uint64_t> g_expr_id_seq{1};

struct Expr {
    ExprVariant node;
    int line = 1;
    int col = 1;
    uint64_t id = 0;
    mutable uint32_t resolved_type_id = 0;

    Expr() = default;
    Expr(ExprVariant n, int l, int c, uint64_t i = 0) : node(std::move(n)), line(l), col(c), id(i) {}
};

template <typename T>
[[nodiscard]] inline auto make_expr(T&& v, int line, int col) -> ExprPtr {
    uint64_t nid = g_expr_id_seq.fetch_add(1, std::memory_order_relaxed);
    if (g_current_arena) {
        return g_current_arena->alloc<Expr>(ExprVariant{std::forward<T>(v)}, line, col, nid);
    }
    static thread_local AstArena fallback_arena;
    return fallback_arena.alloc<Expr>(ExprVariant{std::forward<T>(v)}, line, col, nid);
}

// --- Statements ---

struct VarDeclStmt {
    std::string name{};
    bool is_mut = false;
    std::optional<TypeRef> type{};
    ExprPtr init = nullptr;
    int line = 1;
    int col = 1;
    mutable uint32_t resolved_type_id = 0;
};

struct AssignStmt {
    ExprPtr target{};
    std::string op{}; // "=" or "+="
    ExprPtr value{};
    int line = 1;
};

struct DeferStmt {
    ExprPtr call{};
    int line = 1;
    std::vector<StmtPtr> body{};
};

struct ReturnStmt {
    ExprPtr value = nullptr;
    int line = 1;
};

struct BreakStmt {
    int line = 1;
};

struct ContinueStmt {
    int line = 1;
};

struct IfStmt {
    ExprPtr cond{};
    std::vector<StmtPtr> then_body{};
    std::vector<StmtPtr> else_body{};
    int line = 1;

    // Conditional unwrap: `if [mut] val := expr [; guard] { ... }`
    std::string unwrap_var{};
    bool unwrap_mut = false;
    ExprPtr unwrap_init = nullptr;
    mutable uint32_t resolved_unwrap_type_id = 0;
};

struct ForStmt {
    std::string index_var{};
    std::string item_var{};
    ExprPtr iter_expr{};
    std::vector<StmtPtr> body{};
    int line = 1;
    ExprPtr range_end = nullptr;
    bool range_inclusive = false;

    // Conditional unwrap: `for [mut] val := expr { ... }`
    bool is_unwrap = false;
    bool unwrap_mut = false;
    std::vector<ContractClause> decreases_clauses{};
    mutable uint32_t resolved_index_type_id = 0;
    mutable uint32_t resolved_item_type_id = 0;
    mutable uint32_t resolved_unwrap_type_id = 0;
};

struct MatchStmt {
    ExprPtr target{};
    bool is_move = false;
    std::vector<MatchArm> arms{};
    int line = 1;
    int col = 1;
};

struct AsyncScopeStmt {
    ExprPtr workers{};
    std::string scope_var{};
    std::vector<StmtPtr> body{};
    int line = 1;
    // `results:= async.scope(...) |s| { ... }` / `return async.scope(...)...`: the values the
    // spawned tasks return, as `[]T` in spawn order. `result_var` names the new variable ("" for none).
    std::string result_var{};
    bool result_mut = false;
    bool result_return = false;
    int result_col = 1;
    // Set by Sema: the element type `T` of the result (`i32`), so codegen can declare the vector.
    mutable std::string result_elem_type{};
    mutable uint32_t resolved_result_elem_type_id = 0;
};

struct ExprStmt {
    ExprPtr expr{};
    int line = 1;
};

struct DestructureVarDeclStmt {
    std::vector<std::pair<std::string, bool>> bindings{}; // (name, is_mut)
    ExprPtr init = nullptr;
    int line = 1;
    int col = 1;
    mutable std::vector<uint32_t> resolved_binding_types{};
};

struct DestructureAssignStmt {
    std::vector<ExprPtr> targets{};
    std::string op{"="};
    ExprPtr value = nullptr;
    int line = 1;
};

using StmtVariant = std::variant<
    VarDeclStmt,
    AssignStmt,
    DeferStmt,
    ReturnStmt,
    BreakStmt,
    ContinueStmt,
    IfStmt,
    ForStmt,
    MatchStmt,
    AsyncScopeStmt,
    ExprStmt,
    DestructureVarDeclStmt,
    DestructureAssignStmt>;

struct Stmt {
    StmtVariant node;
    int line = 1;

    Stmt() = default;
    Stmt(StmtVariant n, int l) : node(std::move(n)), line(l) {}
};

template <typename T>
[[nodiscard]] inline auto make_stmt(T&& v, int line) -> StmtPtr {
    if (g_current_arena) {
        return g_current_arena->alloc<Stmt>(StmtVariant{std::forward<T>(v)}, line);
    }
    static thread_local AstArena fallback_arena;
    return fallback_arena.alloc<Stmt>(StmtVariant{std::forward<T>(v)}, line);
}

// --- Top-Level Declarations ---

// Calls `visit(e)` for every expression in `stmts`, outer expressions first; returning false skips that
// expression's children. Closure bodies are included (a slot capture checks every use inside the task).
template <typename F>
void visit_exprs(const std::vector<StmtPtr>& stmts, F&& visit);

template <typename F>
void visit_expr_tree(const ExprPtr& e, F&& visit) {
    if (!e || !visit(e)) return;
    std::visit([&](const auto& ex) {
        using T = std::decay_t<decltype(ex)>;
        if constexpr (std::is_same_v<T, UnaryExpr>) {
            visit_expr_tree(ex.operand, visit);
        } else if constexpr (std::is_same_v<T, BinaryExpr>) {
            visit_expr_tree(ex.left, visit);
            visit_expr_tree(ex.right, visit);
        } else if constexpr (std::is_same_v<T, MemberExpr>) {
            visit_expr_tree(ex.object, visit);
        } else if constexpr (std::is_same_v<T, IndexExpr>) {
            visit_expr_tree(ex.object, visit);
            visit_expr_tree(ex.index, visit);
        } else if constexpr (std::is_same_v<T, SliceExpr>) {
            visit_expr_tree(ex.object, visit);
            visit_expr_tree(ex.start, visit);
            visit_expr_tree(ex.end, visit);
        } else if constexpr (std::is_same_v<T, StructLitExpr>) {
            for (const auto& f : ex.fields) visit_expr_tree(f.value, visit);
        } else if constexpr (std::is_same_v<T, ArrayLitExpr> || std::is_same_v<T, TupleExpr>) {
            for (const auto& el : ex.elements) visit_expr_tree(el, visit);
        } else if constexpr (std::is_same_v<T, ClosureExpr>) {
            visit_exprs(ex.body, visit);
        } else if constexpr (std::is_same_v<T, CallExpr>) {
            visit_expr_tree(ex.callee, visit);
            for (const auto& a : ex.args) visit_expr_tree(a.value, visit);
            if (ex.block_arg) visit_exprs(ex.block_arg->body, visit);
        } else if constexpr (std::is_same_v<T, TryExpr>) {
            visit_expr_tree(ex.inner, visit);
        } else if constexpr (std::is_same_v<T, OrExpr>) {
            visit_expr_tree(ex.inner, visit);
            visit_expr_tree(ex.fallback_val, visit);
            visit_exprs(ex.handler_body, visit);
        } else if constexpr (std::is_same_v<T, MatchExpr>) {
            visit_expr_tree(ex.target, visit);
            for (const auto& arm : ex.arms) {
                visit_expr_tree(arm.guard, visit);
                visit_exprs(arm.body, visit);
            }
        } else if constexpr (std::is_same_v<T, OldExpr>) {
            visit_expr_tree(ex.inner, visit);
        } else if constexpr (std::is_same_v<T, QuantifierExpr>) {
            visit_expr_tree(ex.start, visit);
            visit_expr_tree(ex.end, visit);
            visit_expr_tree(ex.body, visit);
        }
    }, e->node);
}

template <typename F>
void visit_exprs(const std::vector<StmtPtr>& stmts, F&& visit) {
    for (const auto& s : stmts) {
        if (!s) continue;
        std::visit([&](const auto& st) {
            using T = std::decay_t<decltype(st)>;
            if constexpr (std::is_same_v<T, VarDeclStmt> || std::is_same_v<T, DestructureVarDeclStmt>) {
                visit_expr_tree(st.init, visit);
            } else if constexpr (std::is_same_v<T, AssignStmt>) {
                visit_expr_tree(st.target, visit);
                visit_expr_tree(st.value, visit);
            } else if constexpr (std::is_same_v<T, DestructureAssignStmt>) {
                for (const auto& t : st.targets) visit_expr_tree(t, visit);
                visit_expr_tree(st.value, visit);
            } else if constexpr (std::is_same_v<T, DeferStmt>) {
                visit_expr_tree(st.call, visit);
                visit_exprs(st.body, visit);
            } else if constexpr (std::is_same_v<T, ReturnStmt>) {
                visit_expr_tree(st.value, visit);
            } else if constexpr (std::is_same_v<T, IfStmt>) {
                visit_expr_tree(st.cond, visit);
                visit_expr_tree(st.unwrap_init, visit);
                visit_exprs(st.then_body, visit);
                visit_exprs(st.else_body, visit);
            } else if constexpr (std::is_same_v<T, ForStmt>) {
                visit_expr_tree(st.iter_expr, visit);
                visit_expr_tree(st.range_end, visit);
                visit_exprs(st.body, visit);
            } else if constexpr (std::is_same_v<T, MatchStmt>) {
                visit_expr_tree(st.target, visit);
                for (const auto& arm : st.arms) {
                    visit_expr_tree(arm.guard, visit);
                    visit_exprs(arm.body, visit);
                }
            } else if constexpr (std::is_same_v<T, AsyncScopeStmt>) {
                visit_expr_tree(st.workers, visit);
                visit_exprs(st.body, visit);
            } else if constexpr (std::is_same_v<T, ExprStmt>) {
                visit_expr_tree(st.expr, visit);
            }
        }, s->node);
    }
}

struct FnDecl {
    std::optional<ReceiverDecl> receiver{};
    std::string name{};
    std::vector<TypeParam> type_params{};
    std::vector<ParamDecl> params{};
    bool is_async = false;
    TypeRef return_type{"void"};
    std::vector<ContractClause> requires_clauses{};
    std::vector<ContractClause> ensures_clauses{};
    std::vector<ContractClause> decreases_clauses{};
    std::vector<StmtPtr> body{};
    int line = 1;
    std::string package_name{};
    std::string source_path{};
    std::string ctor_type{};  // owning type name for `fn (T) make(...)` and static `fn (T) name(...)`
    bool is_static_method = false;
    std::vector<TypeParam> owner_type_params{};
    bool is_pub = false;
    bool is_extern_c = false;
    std::string extern_link_name{};
    std::string doc{};
    bool is_stdlib = false;
    bool body_stripped = false;
};

struct GlobalVarDecl {
    std::string name{};
    bool is_mut = false;
    std::optional<TypeRef> type{};
    ExprPtr value{};
    int line = 1;
    std::string package_name{};
    std::string source_path{};
    mutable uint32_t resolved_type_id = 0;
    bool is_pub = false;
    std::string doc{};
    bool is_stdlib = false;
};

struct BenchParamVariation {
    std::string name{};
    TypeRef inferred_type{"i64"};
    std::vector<ExprPtr> values{};
    ExprPtr source_expr{};
    ExprPtr range_start{};
    ExprPtr range_end{};
    bool range_inclusive = false;
    int line = 1;
    mutable uint32_t resolved_elem_type_id = 0;
};

struct TestDecl {
    std::string name{};
    std::vector<StmtPtr> body{};
    int line = 1;
    bool is_fuzz = false;
    bool is_bench = false;
    std::vector<ParamDecl> params{};
    std::vector<BenchParamVariation> bench_variations{};
    std::string source_path{};
    std::string package_name{};
};

struct FileAST {
    std::string path{};
    std::string package_name{};
    std::vector<ImportDecl> imports{};
    std::vector<StructDecl> structs{};
    std::vector<EnumDecl> enums{};
    std::vector<InterfaceDecl> interfaces{};
    std::vector<FnDecl> functions{};
    std::vector<GlobalVarDecl> global_vars{};
    std::vector<TestDecl> tests{};
    std::shared_ptr<AstArena> arena = nullptr;
    std::vector<std::shared_ptr<AstArena>> child_arenas{};
    std::unordered_map<std::string, std::vector<std::string>> pkg_imports{};
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> pkg_import_aliases{};
    std::unordered_map<std::string, std::vector<std::string>> pkg_nonlocal_imports{};
    std::unordered_map<std::string, std::vector<std::string>> pkg_cpp_imports{};
    std::vector<std::string> resolved_source_files{};
    std::vector<std::string> resolved_build_cfs{};
    std::vector<ImportDecl> file_imports{};
    std::unordered_map<std::string, std::unordered_set<std::string>> sibling_test_idents{};
    std::vector<TypeAliasDecl> type_aliases{};
    std::string module_doc{};
};

} // namespace cfire::frontend
