# Roadmap: Native Backend, C-ABI Interop & `cpp { ... }` Retirement

**Status:** Active (Continuing from Phases 0–5; Decisions `Q81`–`Q85` locked 2026-12-18)  
**Predecessor:** Phases 0–4 (`8a3f4b8`) & Phase 5 (C-ABI Runtime, Self-Hosted `.cf` Stdlib, MIR Stages 3A–3C, and Flat-C11 `PureBackend` Seam)

---

## 1. Locked Architectural Decisions (`Q81`–`Q85`)

| ID | Decision | Summary |
| :--- | :--- | :--- |
| **`Q81`** | **Explicit `import c` vs `import cpp`** | `import c "<header.h>" as alias` parses headers in C11 mode and stays 100% on `PureBackend` (Flat-C11 / `.ll` LLVM IR) with zero C++ toolchain cost. `import cpp "<header.hpp>" as alias` explicitly opts into C++23 codegen (`--backend=cpp`). C++ libraries used on the fast path wrap thin `extern "C"` shims in `.cpp`/`.mm` files compiled via `build.CC` and imported with `import c`. |
| **`Q82`** | **Hard Removal of Inline `cpp { ... }`** | Once `import c`, `import cpp`, and tested `build.CC` `.cpp`/`.mm` + `extern "C"` bridge workflows land, inline `cpp { ... }` blocks are hard-removed from the grammar/compiler in a single clean cut with a targeted migration diagnostic pointing to `import c` + `build.CC` or `import cpp`. |
| **`Q83`** | **Adaptive `cfire eject`** | `cfire eject` emits standalone **C11 + CMake** by default (listing any `build.CC` `.cpp`/`.mm` bridge files as normal CMake sources, requiring no C++23 compiler for generated `.cf` code), and emits **C++23 + CMake** only when `import cpp` / `--backend=cpp` is active. |
| **`Q84`** | **Direct `.ll` LLVM IR Backend** | Emit modern opaque-pointer `.ll` LLVM IR from Stage 3C MIR with native `.cf` DWARF debug info (`--backend=llvm`), compiled and linked via the system `clang`/`lld` already validated by `cfire doctor` against cached `libcfire_*.a` archives. Preserves the ~10 MB portable `cfire` binary across all 6 release targets, iOS, and standalone `wasm32-unknown-unknown`. |
| **`Q85`** | **Folded-In DX Scope** | Include `--explain-backend` (fallback reason observability), MCP tool parity (`cfire_fix`, `cfire_build`, `cfire_emit_ir`), and module/body-level incremental LSP query caching alongside the core backend milestones. |

---

## 2. Verified Baseline (End of Phase 5)

- **Stdlib Split (40 `.cf` modules):** `30` pure/`.cf` + C-ABI (`CfOverCabi`), `9` `HeaderBacked` (`core:collections`, `core:json`, `core:net/http`, `core:net/websocket`, `core:sync`, `ext:ai`, `ext:db/sqlite`, `ext:tako`, `ext:webui`), `1` `ManifestOnly` (`core:build`).
- **MIR & Flat-C11 Seam:** Complete `HIR -> MIR 3A -> MIR 3B -> MIR 3C -> Flat-C11` pipeline in [`src/ir/`](../../src/ir/) and [`src/codegen/c11_emitter_impl.hpp`](../../src/codegen/c11_emitter_impl.hpp), backed by `runtime/cfire_abi.h`, `runtime/cfire_c11_rt.h`, and `runtime/src/rt_core.cpp`.
- **Measured `--backend=c` vs `--backend=cpp` Warm Build Speedups (`--no-bin-cache`):**
  - `control_flow.cf`: **230.7 ms** (`--backend=c`) vs **1,107.7 ms** (`--backend=cpp`) — **4.8x faster** (cold: 1,140.7 ms vs 1,977.3 ms).
  - Pure stdlib (`core:math` + `core:fs` + `core:crypto/sha256` + `core:encoding/hex`): **370.9 ms** vs **1,259.5 ms** — **3.4x faster**.
  - `cfire check`: **37.3 ms** (`control_flow.cf`), **482.3 ms** (`keyr/src/main.cf`).
- **Verification Coverage:** `311/311` strict conformance, `125/125` ASan/UBSan suites, TSan runtime + concurrency conformance, all 9 `fuzz-replay` harnesses, Linux VM (`rc=0`, LSan clean), Windows VM (`rc=0`, `74/74` unit + `311/311` conformance), and iOS simulator runs for `keyr` (`8/8`), `cleave` (`13/13`), and `refract` (`18/18` release).

---

## 3. Roadmap Phases (Phases 6–9)

### Phase 6 — 100% `PureBackend` Coverage, Backend Observability & Adaptive Eject
1. **Backend Observability (`--explain-backend` & `--verbose`):** Extend `EligibilityChecker` in [`src/codegen/c11_emitter_impl.hpp`](../../src/codegen/c11_emitter_impl.hpp) with multi-reason collection and driver logging in [`src/buildsys.hpp`](../../src/buildsys.hpp) so every `--backend=auto` fallback to C++23 prints exact root causes.
2. **Migrate Remaining 9 `HeaderBacked` Stdlib Modules to `CfOverCabi` + Cached `libcfire_*.a`:**
   - Core containers & serialization: `core:collections`, `core:json`
   - Concurrency & runtime sync: `core:sync` (including `async.scope`)
   - Networking & SQLite: `core:net/http`, `core:net/websocket`, `ext:db/sqlite`
   - Platform/UI/AI extensions: `ext:ai`, `ext:tako`, `ext:webui`
3. **Close All Remaining `EligibilityChecker` & C11 Emitter Gaps:**
   - Expand statement/expression/type/closure/test-mode lowering until all `311/311` strict conformance programs plus `keyr`, `cleave`, and `refract` compile cleanly on `--backend=c` with zero fallback.
4. **Adaptive `cfire eject` (`Q83`):**
   - Emit standalone C11 (`.c`/`.h`) + `CMakeLists.txt` + C-ABI runtime (plus any `build.CC` `.cpp`/`.mm` bridge sources) by default; retain C++23 + CMake eject only when `import cpp` / `--backend=cpp` is active.

### Phase 7 — First-Class `import c` / `import cpp`, `build.CC` Bridges & Hard Removal of `cpp { ... }`
1. **Explicit `import c` & `import cpp` (`Q81`):**
   - Add `import c "<header.h>" as alias` (C11 AST inspection via Clang, lowered directly to `PureBackend` C11/LLVM `extern` declarations with zero C++ compiler invocation).
   - Reserve `import cpp "<header.hpp>" as alias` as the explicit `--backend=cpp` opt-in for direct C++ headers.
2. **`build.CC` `.cpp` / `.mm` Bridge Workflows:**
   - Document and test end-to-end recipes for wrapping C++ and Objective-C++ libraries behind thin `extern "C"` C headers consumed via `import c` (SQLite, Postgres `libpq`, native C++ wrapper, and iOS Apple framework `.mm` bridge).
3. **Hard Removal of Inline `cpp { ... }` (`Q82`):**
   - Migrate remaining internal tests, conformance cases, examples, and docs off inline `cpp { ... }`.
   - Remove inline `cpp { ... }` from lexer, parser, Sema, and codegen with a clear migration diagnostic directing users to `import c` + `build.CC` or `import cpp`.

### Phase 8 — Direct `.ll` LLVM IR Backend (`--backend=llvm`) & Standalone `wasm32`
1. **`.ll` LLVM IR Emitter (`--backend=llvm`, `Q84`):**
   - Emit modern opaque-pointer (`ptr`) `.ll` LLVM IR directly from Stage 3C MIR with native `.cf` DWARF debug metadata (`file:line`), compiled and linked via system `clang`/`lld` against cached `libcfire_*.a` archives.
2. **Standalone `wasm32-unknown-unknown` Host:**
   - Add `runtime/cfire_web_host.h` so `wasm32-unknown-unknown` builds run standalone without Emscripten.
3. **Differential Cross-Platform Verification:**
   - Verify `--backend=llvm` parity against `--backend=c` across macOS, iOS simulators (`keyr`, `cleave`, `refract`), Linux VM (ASan/LSan/TSan), and Windows VM.

### Phase 9 — MCP Tool Parity & Incremental LSP Caching (`Q85`)
1. **MCP Parity (`src/mcp.hpp`):**
   - Add `cfire_fix`, `cfire_build`, and `cfire_emit_ir` tools alongside the existing 9 MCP tools.
2. **Incremental LSP Query Caching (`src/lsp/`):**
   - Add module- and function-body-level AST/Sema dependency caching in `cfire lsp` to bring large-app interactive diagnostics/hover (~482 ms on `keyr/src/main.cf`) down to sub-50 ms.

---

## 4. Explicitly Dropped / Parked Old Scope

- **Old Milestone 6 (`backlog.md` `CF-145`, `CF-146`, `CF-148`, `CF-149`) — Dropped (Already Done):** All four Sema/diagnostic items were verified as already implemented and tested in `src/sema/` and marked `[DONE]` in [`backlog.md`](./backlog.md).
- **Old Milestone 10 (`CF-252`, `CF-253`, `CF-134`, `CF-135`) — Parked on Demand:** WebUI modal/notification/permission bridges (`CF-252`, `CF-253`; note `ext:haptics` and `ext:platform` share sheets already shipped as standalone C-ABI modules) and deferred syntax (`CF-134` nested match patterns, `CF-135` labeled loops) remain parked until concrete downstream apps require them.
