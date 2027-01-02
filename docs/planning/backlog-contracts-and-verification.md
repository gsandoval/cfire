# Lightweight Contracts & Verification Framework (`CF-289` – `CF-302`)

**Status:** Tier 1 Implemented & Committed (`77a8cc8`) · Tier 2 Implemented (`CF-294` – `CF-298`) · **`CF-299` (`Q121`) Implemented (uncommitted)**  
**ID Range:** `CF-289` – `CF-302` · **Design Decisions:** `Q116` – `Q121` (locked)  
**Tiers:** Tier 1 (Executable Contracts + Automatic Property Fuzzing: `CF-289` – `CF-293`) · Tier 2 (Optional Static SMT Verification via `z3`/`cvc5`: `CF-294` – `CF-299`)

---

## 1. Overview & Design Invariants

`cfire` aims to let authors and AI agents express function and type intent directly in source code—drawing inspiration from Ada/SPARK, Dafny, Verus, Lean 4, Anthropic's Rattle/AnTT, and C++26 Contracts (P2900)—without forcing proof tactics, dependent types, heavy annotations, or mandatory solver dependencies onto ordinary programs.

Six hard invariants govern the entire design:

1. **Zero `--release` overhead by default:** In `--release`, `contracts` defaults to `"off"`, stripping every contract clause before codegen so compiled binaries emit zero extra instructions.
2. **Zero impact on `T!` / `try` / `or` error propagation:** Contracts catch *programmer bugs* (like `assert`), never recoverable runtime errors. Function return types, ABI signatures, and `try`/`or` control flow are completely unchanged.
3. **Zero source annotations:** There are no `@no_fuzz`, `@fuzz_contract`, `@verify(...)`, or `@Cloneable` attributes. Behavior is inferred structurally from types, MIR instructions, and `build.cf`/CLI configuration.
4. **Single pure contract grammar:** One expression subset is shared identically by Tier 1 (runtime checks + auto-fuzzing) and Tier 2 (`cfire verify` SMT proofs). No separate specification mini-language.
5. **HIR-level lowering:** Tier 1 lowers in HIR (`src/ir/lower_impl.hpp`), so Flat-C11, LLVM, C++23, WASM, and iOS inherit contract checking identically with ~0 backend-specific codegen changes.
6. **Optional external solver:** `z3` or `cvc5` is strictly optional for `cfire verify`. Building, running, and running `cfire test` never require an SMT solver.

---

## 2. Locked Design Decisions (`Q116` – `Q120`)

| ID | Topic | Locked Decision | Rationale |
| :--- | :--- | :--- | :--- |
| **`Q116`** | Release-mode contract policy | Five explicit modes in `build.cf` (`build.Package{ contracts: "off" \| "requires" \| "requires-invariant" \| "observe" \| "enforce" }`) and CLI `--contracts=...`. Default **`off`** in `--release`; default **`enforce`** in `cfire test` and `--debug` (with `--contracts=off` override). | Avoids hidden production cost while supporting Ada/SPARK-style entry checks (`requires`), entry + struct-invariant hardening (`requires-invariant`), C++26 P2900-style production rollout (`observe`), and full fail-fast hardening (`enforce`). Named `requires` instead of `pre` so it cannot be misread as "pre-release". |
| **`Q117`** | Conditional logic syntax | Pure `match` and `if`/`else` expressions only inside contracts. No new `=>` implication operator and no `implies` contextual keyword. | Reuses 100% existing `cfire` grammar, avoids visual collision with `match` arm `=>` arrows, unwraps `Option`/`Result`/`enum` payloads with exhaustiveness checking, and lowers directly to MIR branches and SMT `ite`. |
| **`Q118`** | `old(...)` capture & structural `Cloneable` | Add structural `bool cloneable` and `bool trivially_copyable` to `TypeCapabilities` (`src/sema/type_capabilities.hpp`), plus built-in `Cloneable` generic constraint alongside `Comparable`/`Hashable` (derived from `!is_move_only`). `old(expr)` accepts any `cloneable` expression: `O(1)` stack copy for `trivially_copyable`, entry deep clone with `cfire/EXPENSIVE-OLD-CAPTURE` warning for heap types (`[]T`, `str`, `Map`), Sema error for move-only types. | Matches `cfire`'s existing structural capability matrix (no `@Cloneable` attribute needed), preserves expressiveness for heap snapshots, and keeps hidden `O(n)` allocations loud. |
| **`Q119`** | `[auto] contract:` property fuzzing | `cfire test` automatically synthesizes `[auto] contract: <fn>` tests for **all** contracted functions (`pub` and private) with zero source annotations. Non-generatable param types auto-skip cleanly; sparse preconditions report `skipped (covered by unit tests)` instead of failing. CLI escape hatch: `cfire test --no-contract-fuzz`. | Delivers immediate Day-1 fuzz coverage for every contracted function without annotation boilerplate or brittle false positives on handles/private helpers. |
| **`Q120`** | Tier 2 SMT integer model | Auto-hybrid with zero annotations: Algebra (`Int` + range bounds & overflow VCs) by default for fast 10–50 ms proofs on arithmetic/indexing; automatically switches any function whose MIR contains bitwise ops (`&`, `|`, `^`, `<<`, `>>`, `~`) to exact Bitvectors (`BV64`). CLI override: `cfire verify --bv`. | Fast interactive solver latency on typical business/math/audio code while preserving exact hardware-level proofs for bitwise/mask/packing functions—no solver-internals annotations required. |

### `Q116` Mode Matrix

| Mode | Default In | `requires` (`O(1)`) | `invariant` (`O(1)`) | `ensures` / `old()` / `decreases` / quantifiers | On Violation |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`off`** | `--release` | Stripped | Stripped | Stripped | N/A (zero instructions emitted) |
| **`requires`** | Opt-in | Checked at entry (only clauses without `forall`/`exists`) | Stripped | Stripped | Panic/abort with file, line, failing expression |
| **`requires-invariant`** | Opt-in | Checked at entry (no `forall`/`exists`) | Checked on construction + method entry/exit (no `forall`/`exists`) | Stripped | Panic/abort with file, line, failing expression |
| **`observe`** | Opt-in | Checked at entry | All checked | All checked | Log violation via stderr / violation hook without aborting |
| **`enforce`** | `cfire test`, `--debug` | Checked at entry | All checked | All checked | Panic/abort with file, line, failing expression |

---

## 3. Surface Language & Configuration Spec

### 3.1 Contract Clauses

Contextual keywords recognized only in contract positions (`requires`, `ensures`, `invariant`, `decreases`, `forall`, `exists`, `old`) so existing variable/field names remain valid. Multiple conditions may be written either with repeated keywords or as **Verus-style comma-separated clauses** under a single `requires`, `ensures |r|`, or `invariant |self|` (with optional trailing comma). Each comma-separated condition remains its own AST node with its own line/column span so runtime violations and Tier 2 proofs pinpoint the exact failing condition. `{ ... }` contract blocks are intentionally omitted to avoid confusion with statement blocks.

```cfire
package mathx

struct Wallet {
    balance: i64
    limit: i64

    invariant |self|
        self.balance >= 0,
        self.balance <= self.limit,
}

fn apply_discount(cents: i64, pct: i64) -> i64
    requires
        cents >= 0,
        cents <= 1_000_000_000,
        pct >= 0,
        pct <= 100,
    ensures |r|
        r >= 0,
        r <= cents,
{
    return cents - (cents * pct) / 100
}

fn (mut w: Wallet) withdraw(amount: i64)
    requires amount > 0 && amount <= w.balance
    ensures w.balance == old(w.balance) - amount
{
    w.balance = w.balance - amount
}

fn find(items: []i64, target: i64) -> i64?
    ensures |r| match r {
        Some(idx) => idx >= 0 && idx < items.length() && items[idx] == target,
        none      => forall i in 0..items.length() { items[i] != target },
    }
{
    for i in 0..items.length() {
        if items[i] == target {
            return i
        }
    }
    return none
}

fn is_sorted(items: []i64) -> bool
    ensures |ok| if ok {
        forall i in 1..items.length() { items[i - 1] <= items[i] }
    } else {
        exists i in 1..items.length() { items[i - 1] > items[i] }
    }
{
    for i in 1..items.length() {
        if items[i - 1] > items[i] {
            return false
        }
    }
    return true
}

fn gcd(a: i64, b: i64) -> i64
    requires a >= 0 && b >= 0
    decreases b
    ensures |r| r >= 0
{
    if b == 0 {
        return a
    }
    return gcd(b, a % b)
}
```

### 3.2 `build.cf` & CLI Flags

```cfire
// build.cf
Package := build.Package{
    name: "my_app",
    contracts: "off", // "off" | "requires" | "requires-invariant" | "observe" | "enforce" (default "off" in --release)
}
```

CLI surface:
- `--contracts=off|requires|requires-invariant|observe|enforce` — overrides `build.cf` for `cfire build`, `cfire run`, and `cfire test`.
- `cfire test --no-contract-fuzz` — keeps contract runtime checks active during tests while skipping synthesized `[auto] contract:` fuzz cases.
- `cfire verify [path] [--bv] [--solver=z3|cvc5] [--timeout-ms=N] [--json]` — runs Tier 2 static SMT verification.

---

## 4. Tier 1 — Executable Contracts & Auto-Fuzzing (`CF-289` – `CF-293`)

Estimated scope: ~1–2 weeks (~1,850 LOC), zero new external dependencies.

### `CF-289`: Lexer, AST & Parser
- **Files:** `src/lexer_*.hpp`, `src/ast.hpp`, `src/parser_impl.hpp`
- **Scope:**
  - Add contextual keyword handling for `requires`, `ensures`, `invariant`, `decreases`, `forall`, `exists`, and `old` without breaking existing identifiers outside contract clause position.
  - Attach contract clause vectors (`requires`, `ensures`, `decreases`) to `FnDecl`, `invariant` clauses (with `|self|` binder) to `StructDecl`, and `decreases` clauses to loop AST nodes.
  - Support Verus-style comma-separated clause lists (with optional trailing comma) under a single `requires`, `ensures |r|`, or `invariant |self|`, preserving per-clause AST nodes and line/column spans while keeping repeated keywords valid and omitting `{ ... }` contract blocks.
  - Support bounded quantifier expressions: `forall <ident> in <lo>..<hi> { <bool_expr> }` and `exists <ident> in <lo>..<hi> { <bool_expr> }` (plus inclusive `..=` ranges).
  - Support `old(<expr>)` expressions inside `ensures` clauses and `|<ret>|` optional return binder on `ensures`.
  - Allow standard `match` and `if`/`else` expressions inside contract clauses with zero new implication operator syntax (`Q117`).

### `CF-290`: Sema Purity, Structural `Cloneable` & Typechecking
- **Files:** `src/sema/type_capabilities.hpp`, `src/sema/analyze.hpp`, `src/sema/fn_checker.hpp`, `src/sema/expression_checker_impl.hpp`, `src/diagnostics_registry_impl.hpp`
- **Scope:**
  - Extend `TypeCapabilities` with structural `bool cloneable` (derived from `!is_move_only`) and `bool trivially_copyable` (scalars and pure-scalar structs).
  - Expose `Cloneable` as a built-in generic constraint alongside `Comparable` and `Hashable` in `src/sema/type_inference_impl.hpp`, `src/sema/analyze.hpp`, `src/codegen.hpp`, and `src/lsp/hover.hpp`.
  - Enforce contract purity (`cfire/IMPURE-CONTRACT`): forbid mutation, I/O, FFI/extern calls, non-deterministic calls, and calls to functions that mutate parameters or globals inside `requires`/`ensures`/`invariant`/`decreases`.
  - Typecheck `old(expr)` (`Q118`):
    - Reject `old(expr)` outside `ensures`.
    - Reject move-only types (`fs.File`, `sqlite.Db`, structs with `drop` or move-only fields) with an actionable hint suggesting a scalar projection (e.g., `old(f.pos())`).
    - Emit `cfire/EXPENSIVE-OLD-CAPTURE` warning when `old(expr)` captures a heap-allocated `cloneable` value (`[]T`, `str`, `Map`, structs containing them).
    - Allow `trivially_copyable` values and `O(1)` pure projections (`.length()`, `.is_empty()`, scalar fields) silently.
  - Typecheck pure `match` (exhaustiveness enforced), `if`/`else` (both branches `bool`), and bounded quantifiers (index variable typed from range bounds, body must be `bool`).
  - Typecheck `decreases` expressions (must be integer/ordered scalar expression).

### `CF-291`: HIR Lowering & 5-Mode Runtime Policy
- **Files:** `src/ir/lower.hpp`, `src/ir/lower_impl.hpp`, `src/build/schema.hpp`, `src/build/manifest.hpp`, `src/build/pch.hpp`, `src/cli/common_args.hpp`, `src/buildsys.hpp`, `src/build/test_cache.hpp`
- **Scope:**
  - Parse and validate `contracts` field (`"off" | "requires" | "requires-invariant" | "observe" | "enforce"`) in `build.cf` manifest schema and `--contracts=...` CLI flag.
  - Lower in HIR (`src/ir/lower_impl.hpp`) so Flat-C11, LLVM, C++23, WASM, and iOS inherit contract checking with zero backend-specific codegen changes.
  - In `off` mode: emit zero HIR instructions for contract clauses.
  - In `requires` mode: emit only entry `requires` checks that contain no `forall`/`exists` quantifiers (`O(1)` entry boundary guards); strip `ensures`, `invariant`, `old()`, and `decreases`.
  - In `requires-invariant` mode: emit `O(1)` entry `requires` checks AND `O(1)` `invariant` checks (struct construction + method entry/exit, skipping quantifiers); strip `ensures`, `old()`, and `decreases`.
  - In `enforce` and `observe` modes:
    - Function entry: evaluate `requires` checks, receiver `invariant`, and `old(...)` snapshots into hidden entry locals.
    - Every exit/return path (including early returns): check `ensures` (binding return value to `|r|` when present) and `mut` receiver `invariant`.
    - Loops: check `decreases` non-negative and strictly smaller than previous iteration.
    - Struct construction: wrap struct literals with synthetic invariant checker function.
    - Bounded `forall`/`exists`: lower directly to simple short-circuiting HIR loops inside an `IrMatchExpr`.
  - Violation handling:
    - `enforce` / `requires` / `requires-invariant`: panic/abort with exact file, line, function/struct name, clause kind, and failing expression text.
    - `observe`: report the same structured diagnostic to stderr without aborting execution.
  - Cache key hygiene: include the effective `contracts` mode in build/binary cache keys and test cache keys so modes never collide.

### `CF-292`: Automatic `[auto] contract:` Property Fuzzing & Shrinking
- **Files:** `src/cli/` test runner, test synthesis/harness modules
- **Scope:**
  - During `cfire test`, automatically synthesize deterministic-seed `[auto] contract: <fn_name>` test cases for **all** contracted functions (`pub` and private), zero annotations (`Q119`).
  - Input generator covers boundary values (`0`, `-1`, `1`, `INT_MIN`, `INT_MAX`, empty/singleton/small slices, empty/ASCII/UTF-8 strings, `NaN`/`Inf` for floats) plus deterministic PRNG-sampled values.
  - Shrink any failing counterexample to a minimal reproducing input and print the exact call arguments, failing clause, and replay seed.
  - Graceful auto-skip (no test failure):
    - Functions with non-generatable parameters (OS handles, sockets, raw pointers, closures, opaque externs).
    - Functions whose `requires` clause rejects all sampled inputs within the rejection-sampling cap → report `skipped (covered by unit tests)`.
  - Support `cfire test --no-contract-fuzz` to disable auto-fuzzing for a run while keeping runtime contract checks enabled on unit tests.

### `CF-293`: Formatter, LSP, Docgen & Conformance Corpus
- **Files:** `src/formatter_printer.hpp`, `src/lsp/hover.hpp`, `src/docgen/`, `tests/conformance/`
- **Scope:**
  - Canonical formatting for `requires`, `ensures`, `invariant`, `decreases`, `old(...)`, and `forall`/`exists` in `cfire fmt`.
  - Surface contract clauses and `Cloneable` capability in `cfire` LSP hover cards (`src/lsp/hover.hpp`).
  - Render contract signatures cleanly in `cfire doc` output.
  - Add conformance tests covering all 4 modes (`off`, `requires`, `enforce`, `observe`), `match`/`if-else` inside contracts, `old()` scalar/heap/move-only behavior, `invariant`, `decreases`, bounded quantifiers, `cfire/IMPURE-CONTRACT`, `cfire/EXPENSIVE-OLD-CAPTURE`, and `[auto] contract:` fuzz discovery/skip/shrink behavior.

---

## 5. Tier 2 — Optional Static SMT Verification (`CF-294` – `CF-298`)

Estimated scope: ~3–6 weeks (~2,500–3,000 LOC), optional external `z3` or `cvc5`.

### `CF-294`: `src/verify/` Core — MIR → SMT-LIB2 VC Generator & Auto-Hybrid Integer Encoder
- **New directory:** `src/verify/`
- **Scope:**
  - Translate pure MIR functions + attached contracts (`requires`, `ensures`, `invariant`, `decreases`, `old()`, bounded `forall`/`exists`) into SMT-LIB2 verification conditions (VCs).
  - Lower `match` and `if`/`else` expressions directly to SMT `ite` trees.
  - Map `old(...)` directly to entry SSA values with zero heap-clone reasoning overhead for scalars.
  - **Auto-hybrid integer encoding (`Q120`):**
    - Pre-scan each function's MIR before SMT emission.
    - No bitwise ops (`&`, `|`, `^`, `<<`, `>>`, `~`): emit Algebra (`Int` with type-range bounds and explicit signed/unsigned overflow check VCs).
    - Bitwise ops present (or `--bv` CLI flag set): emit exact fixed-width Bitvectors (`(_ BitVec 64)` / `32` / `8`).
  - Generate bounds-check VCs for indexing (`arr[i]`) and division-by-zero VCs (`a / b`, `a % b`) alongside user-written contracts.

### `CF-295`: External Solver Runner & Counterexample Decoder
- **Scope:**
  - Discover `z3` or `cvc5` on `PATH` (or `--solver=...`), invoke in a sandboxed subprocess with a per-function timeout (`--timeout-ms=N`, default e.g. `5000`).
  - Gracefully return a clear actionable install message if no solver is installed.
  - On `sat` (violation found), run `(get-model)` and map SMT model bindings back to concrete `cfire` parameter names/values, receiver fields, and the exact failing contract clause span.
  - Classify every VC outcome strictly as `PROVEN`, `COUNTEREXAMPLE`, or `UNKNOWN` (timeout or unsupported feature).

### `CF-296`: Content-Addressed Proof Cache & Hybrid `cfire test` Integration
- **Scope:**
  - Store proof verdicts keyed by SHA-256 of `(mir_hash, contract_hash, transitive_pure_callee_hashes, integer_mode, solver_version)` in `.cfire/verify-cache/`.
  - When valid cached `PROVEN` entries exist during `cfire test`, optionally report clauses as statically `PROVEN` and skip redundant fuzz sampling for already-proven functions while keeping runtime checks for `UNKNOWN`/unverified callees.

### `CF-297`: CLI `cfire verify` & MCP `cfire_verify` Tool
- **Scope:**
  - Implement `cfire verify [path] [--bv] [--solver=z3|cvc5] [--timeout-ms=N] [--json]`.
  - Human-readable summary table (`PROVEN` / `COUNTEREXAMPLE` / `UNKNOWN` with solver timing and integer mode used: `Int` vs `BV64`).
  - Structured `--json` output and matching `cfire_verify` MCP tool so AI agents can run closed-loop spec-driven edits and self-repair from concrete counterexamples.

### `CF-298`: Verification Conformance Corpus, Mock-Solver Unit Tests & Docs
- **Scope:**
  - Unit tests using a deterministic mock SMT runner so core CI (`make check` / `make check-deep`) validates VC generation, auto-hybrid `Int`/`BV64` selection, counterexample decoding, and cache invalidation with zero hard `z3` dependency.
  - Optional live-`z3` smoke tests when `z3` is installed in the environment.
  - Document Tier 1 contracts, `build.cf` `contracts` modes, structural `Cloneable`, and Tier 2 `cfire verify` in `docs/`.

---

## 6. Checked Numeric Conversion & Fixed-Width Overflow Verification (`CF-299`, Decision `Q121`)

**Status:** `Implemented (uncommitted)` — Locked `Q121`: both `cast-range` and machine-width `overflow` VCs **ON by default** with **zero new CLI flags**, exact `BV64` parameter axioms, wrapping/saturating/checked encoding, proof cache schema `v2`, and loop-aware boundary seeds in `[auto] contract:` fuzzing.  
**Decision ID:** `Q121` (locked) · **Triggered By:** Real-world downstream iOS production crash (`nomnom` Build 13)

### 6.1 Real-World Motivation & Observed Failure Class

During downstream production testing of `nomnom` (Build 13 on iOS), tapping **Play** crashed with `SIGABRT`:

```text
pkg/core/models.cf:163: panic: numeric conversion out of range
(value -212712110 out of range for 32-bit unsigned integer)
```

Root cause chain:
1. A Daily Map helper computed an `i32` seed hash (`seed * 31 + 17`) from a 9-digit date seed (`547,327,647`), silently overflowing signed 32-bit `i32` to a negative value (`-212,712,110`).
2. `make_rng(seed: i32)` then executed `u32(seed)`. Because `cfire` enforces checked numeric conversions at runtime, passing a negative `i32` to `u32(...)` panicked immediately.
3. Even if `make_rng` had carried a function-level contract (`requires seed >= 0` or `ensures |r| r.state != 0`), today's `cfire verify` (`CF-294`) could **not** have proven or refuted either step statically.

### 6.2 Exact Current Gaps in `src/verify/smt_encoder.hpp`

An audit of `src/verify/smt_encoder.hpp` identified three concrete gaps between `cfire`'s runtime numeric semantics and the Tier 2 SMT encoder:

1. **Numeric casts are unencoded (`smt_encoder.hpp:869-872`):** Checked primitive conversions (`u32(x)`, `i32(x)`, `u8(x)`, `usize(x)` lowered as `IrFnCall` or `IrBuiltinOp::ByteCast`) and explicit conversion methods (`IrBuiltinOp::WrappingAs`, `SaturatingAs`, `TryAs`) are not matched in `encode_ir_expr` and fall through to `UNKNOWN: "unsupported expression in function body"`. No `cast-range` VC is emitted.
2. **No fixed-width arithmetic overflow VCs (`smt_encoder.hpp:543-588`):**
   - In `IntModel::Algebra` (`Int`), `+`, `-`, `*`, and unary `-` emit unbounded mathematical operations (`+`, `-`, `*`). Although `Q120` originally described *"Int + range bounds & overflow VCs"*, only entry parameter range axioms (`int_bounds_for_type`) are emitted—intermediate arithmetic expressions never emit overflow VCs.
   - In `IntModel::BitVec64`, `+`, `-`, `*` emit 64-bit wrapping `(bvadd)` / `(bvsub)` / `(bvmul)` regardless of the operand's true width (`i8`/`i16`/`i32`/`u32`), so 32-bit signed overflow in `i32` arithmetic is neither modeled at 32 bits nor flagged.
   - In `BitVec64`, parameter axioms (`smt_encoder.hpp:477-479`) only emit `(bvsge sym #x0)` for unsigned types, omitting width-exact bounds for `i8`/`i16`/`i32`/`u8`/`u16`/`u32` (and over-constraining `u64` to `<= INT64_MAX`).
3. **Loop-body boundary (`smt_encoder.hpp:939-940`):** Functions containing `for` loops (such as `make_wall_props` or `make_maze`) still return `UNKNOWN: "loop in function body (loop invariants required for static proof)"`. Static SMT proof alone only covers loop-free helpers unless paired with Tier 1 `[auto] contract:` fuzzing (`CF-292`).

### 6.3 Evaluation Options (`Q121`)

| Dimension | Option A: `cast-range` VCs Only (Recommended Baseline) | Option B: `cast-range` + Width-Exact Overflow VCs | Option C: Sema Cast-Guard Lint + Stronger `[auto]` Fuzzing (No SMT Expansion) |
| :--- | :--- | :--- | :--- |
| **Catches `u32(negative_i32)` statically?** | **Yes** (`COUNTEREXAMPLE` on `make_rng` unless `requires seed >= 0` or `.wrapping_as[u32]()`) | **Yes** | Partially (lint flags unguarded `u32(i32_expr)`; fuzzer catches runtime panic on negative seeds) |
| **Catches `seed * 31 + 17` `i32` overflow statically?** | No (unless result feeds a checked cast and `Int` exceeds target range) | **Yes** (proves `i32.MIN <= seed * 31 + 17 <= i32.MAX` or produces counterexample `seed = 69273667`) | Only dynamically via `[auto]` boundary fuzzing (including inside loop-containing functions!) |
| **False-positive / annotation noise** | **Low** — only fires on narrowing or signed↔unsigned checked casts, which already panic at runtime | **High if always-on** (every unannotated `a + b` on `i32` fails with `INT32_MAX`); **Low if opt-in** (`--check-overflow`) | **Low** (especially if lint is opt-in or warns only on signed→unsigned casts without `.wrapping_as`) |
| **SMT solver latency (`z3` / `cvc5`)** | Negligible (`+1` linear range VC per cast; stays in fast `Int` mode) | Moderate–High (nonlinear `x * y` overflow VCs in `Int` or `bvsmulo` in BV can time out on complex math) | Zero (no solver required) |
| **Respects "zero source annotations" invariant?** | **Yes** (uses existing `.wrapping_as[T]()` / `.saturating_as[T]()` + `requires`) | **Yes** if configured via CLI/`build.cf` (`--check-overflow`) + existing `.wrapping_*` methods | **Yes** |
| **Covers loop-containing callers?** | No (still relies on `CF-292` `[auto]` fuzzing) | No (still relies on `CF-292` `[auto]` fuzzing) | **Yes** (Sema lint + fuzzing both run on functions with loops) |
| **Estimated scope** | ~250–350 LOC (`smt_encoder.hpp` + tests) | ~700–1,000 LOC (width-tracked `SymVal`, exact BV axioms, `--check-overflow` CLI/MCP/cache key + tests) | ~200–350 LOC (Sema cast lint + `[auto]` boundary seed expansion) |

#### Option Details

- **Option A — Checked-Cast Range VCs Only (`cast-range`):**
  - Teach `smt_encoder.hpp` to encode primitive numeric conversions (`i8`..`i64`, `u8`..`u64`, `isize`, `usize`, `byte`) plus `IrBuiltinOp::{WrappingAs, SaturatingAs}` (modeled without a failure VC; `SaturatingAs` clamped via `ite`, `WrappingAs` triggering `BitVec64`/width masking).
  - For every checked conversion `T(expr)` in a verified function, emit a `cast-range` safety VC (`target_min <= expr <= target_max`, mirroring `div-zero` and `bounds` in `safety_obs_`).
  - Fix the `BitVec64` parameter axiom width bounds (`smt_encoder.hpp:477-479`) so `i32`/`u32`/`u8` params have exact range axioms in both `Algebra` and `BitVec64`.
  - **Why consider:** Strictly aligns static verification with operations that are *guaranteed runtime panics* in `cfire` without turning every innocent `x + 1` into a proof obligation.

- **Option B — `cast-range` + Opt-In Width-Exact Overflow VCs (`--check-overflow`):**
  - Everything in Option A, **plus** track exact integer type (`frontend::TypeId`) on `SymVal` and emit `"overflow"` safety VCs on signed/unsigned `+`, `-`, `*`, unary `-`, and shift counts when `--check-overflow` is passed to `cfire verify` (and folded into the `.cfire/verify-cache/` key).
  - Exempt explicit `.wrapping_*` / `.saturating_*` / `.checked_*` operations (and require adding `wrapping_add`/`wrapping_sub`/`wrapping_mul` if not already exposed for hashing/PRNG use cases).
  - **Why consider:** Directly fulfills the original `Q120` vision (*"Int + range bounds & overflow VCs"*) and statically eliminates the entire class of `seed * 31 + 17` signed 32-bit overflows—while keeping default `cfire verify` fast and low-noise by gating overflow VCs behind `--check-overflow`.
  - **Key risk:** Nonlinear multiplication (`a * b`) overflow VCs can return `UNKNOWN` (timeout) in `z3`, and bit-exact 32-bit wrapping in `BV64` requires sign/zero-extension or true `(_ BitVec 32)` sorts.

- **Option C — Sema Cast-Guard Lint + Stronger `[auto]` Boundary Fuzzing (Skip SMT Overflow):**
  - Leave `cfire verify` limited to user contracts, `div-zero`, and `bounds` (optionally still adding silent pass-through encoding for widening casts like `i64(i32_expr)` so functions using widening casts stop returning `UNKNOWN`).
  - Add a lightweight Sema diagnostic warning (e.g. `cfire/UNCHECKED-SIGN-CAST`) when a signed integer expression is cast to an unsigned type (`u32(x)`, `usize(x)`) without an obvious dominating `x >= 0` check, suggesting `.wrapping_as[u32]()` or a guard.
  - Enhance `[auto] contract:` fuzzing (`CF-292`) with targeted multi-argument boundary tuples (`INT32_MAX / 2`, `547_327_647`-class large positives, `-1`, `INT32_MIN`) and optionally allow `cfire test --fuzz-all-pure` or contract-attached fuzzing on loop-containing pure functions.
  - **Why consider:** Lowest complexity, zero solver timeouts, and works even inside functions with loops (where `nomnom`'s `make_wall_props` actually lived).

### 6.4 Affected Files (Implemented)
- `src/verify/smt_encoder.hpp` — `cast-range` / `overflow` VC kinds ON by default, `IrFnCall` primitive cast & `IrBuiltinOp::{WrappingAs, SaturatingAs, TryAs, ByteCast, WrappingShl, WrappingShr}` + `wrapping_*`/`saturating_*`/`checked_*` encoding, exact `BV64` parameter width axioms, auto-`BV64` trigger on wrapping ops.
- `src/verify/verify_types.hpp`, `src/verify/verify_cache.hpp` — documented `cast-range`/`overflow` kinds and bumped cache key schema from `v1` to `v2`.
- `src/ir/lower_impl.hpp` — loop-aware width-appropriate boundary seeds (iterations `48..63`) in `synthesize_contract_fuzz_tests`.
- `src/cli/common_args.hpp`, `src/cli/check_commands.cpp`, `src/cli/mcp_and_ide_commands.cpp` — existing CLI/MCP wiring (unchanged; zero new CLI flags added).
- `tests/unit/test_verify.hpp`, `tests/unit/test_contracts.hpp` — mock-solver, live-`z3`, and boundary-fuzz regression tests modeled directly on the `seed * 31 + 17` → `u32(seed)` failure and the `seed * 2 + 1` soundness case.

### 6.5 Go / No-Go Evaluation Questions
Before promoting `CF-299` to `active.md`, decide:
1. **Worth implementing at all?** Does catching checked-cast panics and `i32` overflows statically in `cfire verify` justify maintaining cast/width semantics in `smt_encoder.hpp`, or is Tier 1 runtime enforcement + `[auto]` fuzzing already sufficient?
2. **Scope (`Q121`):** Option A (`cast-range` only), Option B (`cast-range` + opt-in `--check-overflow`), Option A + Option C's boundary-fuzzing upgrade, or Option C only?
3. **Ergonomics prerequisite:** If Option B is chosen, should `cfire` first confirm ergonomic wrapping arithmetic (`wrapping_add`/`wrapping_mul`) exists for intentional PRNG/hash code so users have a clean way to silence intentional wrapping?

---

## 7. Future Verification Expansion Backlog (`CF-300` – `CF-302`)

**Status:** Backlog (real gaps discovered while running `cfire verify` against downstream game `KEYR` at `1d27a84` + `CF-299`)

Running `cfire verify src/main.cf` on `KEYR` produced `3 proven, 1 counterexample, 7 unknown` (catching a real `i32` subtraction overflow on `chapter_of_level` at `level_num = -2147483648` in `8.7 ms`, while returning `UNKNOWN` for 7 contracts in `pkg/core/rules.cf`). The three gaps below are concrete compiler/encoder limitations worth tracking:

### `CF-300`: Partial/Opaque Struct Field Projection & Parameter Struct Invariants
- **Observed gap (`src/verify/smt_encoder.hpp:346-358`, `588-599`):** `declare_param` rejects an entire struct parameter (e.g., `LevelData`) if *any* field is unsupported (`str`, `[]str`, `[][]i32`), even when the function's contracts and body only inspect supported scalar fields (`rows`, `cols`) or slice `.length()`. Additionally, entry `invariant` assumptions are currently emitted only for the method receiver (`recv_st_`), not for plain struct parameters (`lv: LevelData`).
- **Proposed scope:**
  1. Model struct fields lazily or as opaque uninterpreted symbols when a field's type is unsupported, failing to `UNKNOWN` only if an unsupported operation is actually evaluated on that field.
  2. Emit entry `invariant` assumptions for every struct parameter whose invariant clauses encode cleanly (and expose `.length()` as a non-negative `usize`/`i64` symbol even on slices of opaque/struct elements).
- **KEYR impact:** Would unlock static proofs for `make_initial_grid`, `verify_board`, and `LevelData` bounds/row/col consistency.

### `CF-301`: `f32`/`f64` Finite-Range & Div-Zero Verification + Float/Struct `[auto] contract:` Fuzzing
- **Observed gap (`src/verify/smt_encoder.hpp:540-564`, `src/ir/lower_impl.hpp`):** `declare_scalar` only supports `bool` and integer primitives, so floating-point helpers (audio gain leveling like `volume_for(level, power, peak)` and layout/pan helpers like `cell_pan` / `safe_content_frame`) cannot be checked statically with `cfire verify`. Similarly, `[auto] contract:` fuzzing seeds integer boundaries well (`CF-299`), but lacks structured float-edge (`NaN`, `±Inf`, `-0.0`, subnormals) and invariant-aware struct generation.
- **Proposed scope:**
  1. Add optional finite-range `Real` (or IEEE-754 `(_ FloatingPoint 11 53)` / `(8 24)` behind a solver check) encoding for `f32`/`f64` pure helpers in `smt_encoder.hpp`, covering `div-zero` and finite-bounds VCs.
  2. Extend `synthesize_contract_fuzz_tests` with targeted float edge values and basic struct construction honoring primitive field ranges.
- **KEYR impact:** Covers `safe_content_frame`, `centered_btn_rect`, `cell_pan`, and `volume_for`.

### `CF-302`: Multi-Dimensional Slices (`[][]T`), `str` Length/Byte Modeling & Bounded Loop Unrolling
- **Observed gap (`src/verify/smt_encoder.hpp:571-588`, `939-940`):** `declare_param` accepts only 1D slices of scalar integers (`!tr.elem_type || !is_supported_scalar_int(tr.elem_type->name)`), rejecting `[][]i32` (`count_adjacent_lit`), `[]bool`, and `str` (`line_valid_mask_count`). Any function containing a `for` loop also returns `UNKNOWN: "loop in function body"`.
- **Proposed scope:**
  1. Lift `declare_param` to support 1D slices of `bool`, `str` modeled minimally as `(len >= 0, byte array)`, and nested `[][]int` (outer length + per-row length/array).
  2. Support bounded unrolling for small constant-bound or explicitly guarded loops (e.g., `0..rows` where `rows <= 8`) and/or lightweight user `loop_invariant` clauses.
- **KEYR impact:** Directly targets `count_adjacent_lit` (`[][]i32`) and `line_valid_mask_count` (`str`, `1..8` loop).

---

## 8. Explicit Non-Goals & Quality Gates

### Non-Goals
- Interactive proof tactics or manual lemma scripts (Lean 4 / Coq style).
- Full dependent type systems.
- General heap separation logic / arbitrary aliasing proofs.
- Making `z3` or `cvc5` a required dependency to compile, run, or test `cfire` programs.

### Quality Gates
Per [`docs/planning/README.md`](./README.md), each milestone must pass:
- `make check` — zero C++ warnings, formatting, examples, unit/e2e/stdlib suites, `cfire doc --check`, doc-tests, and `tests/conformance/`.
- `make check-deep` — ASan/UBSan, TSan, and fuzz-corpus replay.
- `make check-platforms` — Linux and Windows VM gates before marking a CF item complete.
