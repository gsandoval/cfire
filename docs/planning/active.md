# Active Workbench

All previously tracked waves (`CF-001` – `CF-277`, Phases 0–9) are **complete** and verified. Full item history lives in [`backlog.md`](./backlog.md), [`backlog-build-distribution.md`](./backlog-build-distribution.md), [`flint.md`](./flint.md), [`backlog-ios-desktop-webui.md`](./backlog-ios-desktop-webui.md), and [`roadmap-native-backend.md`](./roadmap-native-backend.md).

Next available IDs across `docs/planning/`: **`CF-304`** and **`Q123`**.

## Active Milestone
- **`CF-303` (`Q122`) `[x]`** — Native Apple App Extensions (`.appex`) & `info_plist` Array Entries ([`backlog-ios-desktop-webui.md`](./backlog-ios-desktop-webui.md)).
  - Scope: `build.AppleExtension`, `build.Apple.extensions`, `[]str` values in `info_plist`, sources-only and `.cf`-entry `.appex` compilation with `-fapplication-extension` / `-application-extension`, `.appex` `Info.plist` generation, per-extension provisioning/entitlements & inside-out signing, docs, and unit/iOS-sim integration tests.
  - Deferred: `watchOS` SDK target (`Watch/` companion app).
  - Verification summary (2026-12-29):
    | Gate | Result | Details |
    | :--- | :--- | :--- |
    | `make check` | PASS | Zero C++ warnings, `cfire fmt --check examples/`, 147/147 C++23 suites (incl. real iOS Simulator `WidgetKit` `.appex` pure-Swift & `.cf`-entry builds + `codesign --verify --strict`), 13/13 stdlib, `doc --check`, 47/47 GUIDE doc-tests, 317/317 conformance |
    | `make check-deep` | PASS | ASan/UBSan across all C++ suites & conformance, TSan, 9/9 fuzz-replay targets |
    | `make check-platforms` | PASS | Linux VM rc=0 (810.3s, 317/317 conformance), Windows VM rc=0 (904.8s, 317/317 conformance) |

## Completed Major Milestones
- **CF-001 – CF-139:** Security/storage integrity, compiler/Sema/codegen fixes, build system/installer/desktop `ext:webui`, Windows parity, `core:*` vs `ext:*` taxonomy realignment, `ext:ai` & `ai.Client` uniform interface, unified I/O architecture, regression net, diagnostics, resolved & typed AST.
- **CF-140 – CF-197:** Language audit resolution, conformance corpus, libFuzzer wiring, CI sanitizer matrix, closed builtin method surface, loan provenance, numeric/shift/slice safety, HTTP hardening, AST pretty-printer, doc integrity.
- **CF-198 – CF-254:** Build performance, progressive compilation & caching, 6-target portable release distribution, release/upgrade automation, Flint downstream refinements, iOS ship-readiness & 4-OS desktop WebUI parity.
- **CF-255 – CF-277:** Conformance `--strict` CI mode, LSP/IDE ergonomics, closed type checker & typed HIR/MIR, 1:1 per-file TU sharding & cached `cfire test`, expression-bodied closures, signed `i64` `.length()`, UTF-8-first `str` & `char`, bounds-safe `.get(i)` & lazy sequence pipelines.
- **Phases 0–9 (`roadmap-native-backend.md`):** Precompiled C-ABI runtime modules, self-hosted `.cf` stdlib, MIR Stages 3A–3C, Flat-C11 `PureBackend`, adaptive `cfire eject`, explicit `import c` / `import cpp` & hard removal of inline `cpp { ... }`, direct `.ll` LLVM IR backend + standalone `wasm32`, MCP tool parity & incremental LSP caching.

## Current Focus
- Repository hygiene, dead-code removal, CI/Docker/VM alignment, and structural refactoring across `src/codegen/` and `runtime/`.
