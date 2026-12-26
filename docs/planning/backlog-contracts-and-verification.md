# Lightweight Contracts & Verification Framework (`CF-289` – `CF-298`)

**Status:** Tier 1 Implemented & Committed (`77a8cc8`) · Tier 2 Implemented (`CF-294` – `CF-298`)  
**ID Range:** `CF-289` – `CF-298` · **Design Decisions:** `Q116` – `Q120`  
**Tiers:** Tier 1 (Executable Contracts + Automatic Property Fuzzing: `CF-289` – `CF-293`) · Tier 2 (Optional Static SMT Verification via `z3`/`cvc5`: `CF-294` – `CF-298`)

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

## 6. Explicit Non-Goals & Quality Gates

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
