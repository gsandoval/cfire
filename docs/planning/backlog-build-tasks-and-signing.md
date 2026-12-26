# `build.cf` Gaps & Requirements — Replacing Project Makefiles (`CF-278` – `CF-288`)

**Status:** `CF-278` – `CF-288` Implemented (`CF-278` – `CF-283` in `6374e02`; `CF-284` – `CF-288` uncommitted pending verification & commit)  
**ID Range:** `CF-278` – `CF-288` · **Design Questions:** `Q109` – `Q115`  
**Motivating Downstream Case Study:** `/Users/memo/Programming/mechadrop` (`studio/` native CLI + HTTP/MCP server, `storefront/` Tako web app, and monorepo root orchestration)

---

## 1. Problem Statement

`cfire`'s declarative `build.cf` manifest (`core:build`) already handles single-target compilation (`build.Executable`, `build.Library`), parameterized testing (`build.Test`), native linkage (`Includes`, `Defines`, `Libraries`, `PkgConfig`, `Frameworks`), external C/C++ deps (`build.CC`, `build.CMake`, etc.), and pre-build codegen (`build.Step` / `build.Command`).

However, real downstream projects (like `mechadrop`) still have to wrap `cfire` inside GNU `Makefile`s because of **six concrete gaps**:
1. No named runnable tasks or post-build hooks (`install-plugin`, `smoke`, `e2e`, asset bundling).
2. `SignIdentity` only signs `.app`/`.ipa` bundles—not standalone macOS CLI binaries that require a stable `--identifier` for persistent Keychain ACLs.
3. No default run environment/arguments on `build.Executable` (`cfire run` parity with `build.Test`'s `Env`/`Args`).
4. No monorepo / multi-project workspace orchestration from a root `build.cf`.
5. A Flat-C11 sharded-codegen bug on cross-package empty structs (`json.parse[storefront.AdminEmptyReq]`) forces Tako apps to pass `--backend cpp` via a `Makefile` instead of using the default `PureBackend`.
6. No path-based `LinkLibs` manifest field mirroring CLI `--link-lib <archive.a>` for externally generated static archives like `libtako-*.a`.

Closing `CF-278` – `CF-283` enables pure-`cfire` repositories to eliminate `Makefile` boilerplate completely while preserving `cfire`'s deterministic, hermetic, cross-platform build model.

---

## 2. Detailed Requirements

### `CF-278`: Named Tasks & Post-Build Hooks (`build.Task`, `PostBuild`, `cfire task`)

**Gap Today:** `build.Step` / `build.Command` (`src/build/manifest.hpp`) populates `pre_build_commands` only—every step runs unconditionally before compilation whenever inputs are newer than outputs. There is no way to declare on-demand workflow commands or actions that run *after* an executable is built.

#### Requirements
1. **Declarative `build.Task` primitive in `core:build`:**
   ```cfire
   InstallPlugin := build.Task("install-plugin", {
       Description: "Install MechaDrop V2 Antigravity plugin",
       DependsOn: [App],
       Steps: [
           { Command: "mkdir", Args: ["-p", "${HOME}/.gemini/config/plugins/mechadrop"] },
           { Command: "cp", Args: ["../plugin/plugin.json", "${HOME}/.gemini/config/plugins/mechadrop/"] },
       ],
       WorkDir: ".",
       Env: { MECHADROP_MODE: "release" },
   })

   Smoke := build.Task("smoke", {
       Description: "Run isolated offline pipeline smoke test",
       DependsOn: [App],
       Command: "${target.App.out}",
       Args: ["--repo", "..", "--db", "/tmp/mechadrop_smoke.db", "--runs-dir", "/tmp/mechadrop_smoke_runs", "smoke"],
       Env: { MECHADROP_TEST_MOCK: "1" },
   })
   ```
2. **CLI Surface:**
   - `cfire task <name> [-- <extra-args...>]` — resolves `DependsOn` targets/tasks in topological order (detecting cycles with a clear diagnostic), builds any depended `Executable`/`Library`/`Test` targets first, then executes the task command(s) streaming stdout/stderr directly to the terminal.
   - `cfire task --list` (or `cfire task` with no args) — prints declared task names and `Description` strings.
   - `cfire task <name> --dry-run` — prints the exact resolved dependency graph, env overrides, working directory, and commands without executing.
3. **Target-Level `PostBuild` Hooks:**
   - Optional `PostBuild: [StepTarget | TaskTarget]` on `build.Executable` / `build.Library` that executes strictly *after* linking (and before cache commit if deterministic, or as a post-materialization step if side-effecting).
4. **Template Variable Expansion (Closed, Safe Set):**
   - Support explicit placeholders in `Command`, `Args`, `WorkDir`, and `Env`: `${manifest_dir}`, `${out_dir}`, `${target.<Name>.out}`, `${os}`, `${arch}`, `${cfire_bin}`, and `${env.<VAR>}` (explicitly rejecting raw shell injection / unquoted `/bin/sh -c` unless the user explicitly invokes `sh`).
5. **Cross-Platform Built-In File Ops (Optional / Stretch):**
   - To avoid macOS/Linux-only `cp`/`rm`/`mkdir` commands on Windows, consider lightweight portable task actions or allow `build.os()` branching inside `build.cf` (already supported!).

---

### `CF-279`: Standalone CLI Codesigning (`SignIdentity` + `SignIdentifier`)

**Gap Today:** `build.Executable` parses `SignIdentity`, but `src/build/apple_bundle.hpp` only invokes `codesign` for `.app`/`.ipa` bundles. Standalone macOS CLI executables (`Subsystem: "cli"`) ignore `SignIdentity`, forcing Makefiles to shell out to `codesign --force --sign ... --identifier ...` so macOS Keychain (`core:keychain`) doesn't re-prompt on every rebuild.

#### Requirements
1. **New Manifest Fields on `build.Executable`:**
   - `SignIdentity: str` (existing) — signing certificate CN / SHA-1, or `"-"` for ad-hoc signing.
   - `SignIdentifier: str` — fixed Mach-O designated-requirement identifier (`codesign --identifier <val>`), e.g., `"dev.mechadrop.cli"`. Falls back to `BundleId` if set, otherwise target name.
   - `SignRequired: bool` (default `false` for dev builds, `true` under `--release` or explicit opt-in) — when `false` and the certificate is unavailable in the active Keychain (e.g., CI or sandboxed agent shell), emit a single clear warning (`note: skipping codesign ...`) and succeed; when `true`, fail the build cleanly.
   - `Entitlements: str` (existing) — honor on standalone CLI binaries as well (`--entitlements <path>`).
2. **CLI Flag Parity:**
   - Honor `--sign <identity>` and `--sign-identifier <id>` on `cfire build` for standalone CLI targets, overriding manifest values.
3. **Cache Key Hygiene:**
   - Include `sign_identity`, `sign_identifier`, and `entitlements` hash in the binary cache key (`src/build/binary_cache.hpp`) so signed and unsigned binaries never collide in cache.
4. **Verification & Cross-Platform Symmetry:**
   - On macOS, run `codesign --verify --strict <bin>` after signing.
   - On Windows (follow-up), map `SignIdentity` to `signtool.exe` when configured.

---

### `CF-280`: Default Run Profiles on `build.Executable` (`RunEnv`, `RunArgs`, `RunWorkDir`)

**Gap Today:** `build.Test` already accepts `Env` and `Args`, but `build.Executable` has no default runtime configuration for `cfire run`. Launching a local server with default flags/env still requires remembering long CLI invocations or wrapping them in a `Makefile`.

#### Requirements
1. **Manifest Fields on `build.Executable`:**
   - `RunEnv: { KEY: "VAL" }` — default environment variables injected by `cfire run` (process environment variables always take precedence over `RunEnv` defaults so `PORT=9000 cfire run` overrides `RunEnv.PORT`).
   - `RunArgs: []str` — default arguments passed when `cfire run` is invoked with no trailing `-- <args>`; explicit CLI args after `--` replace `RunArgs`.
   - `RunWorkDir: str` — optional working directory relative to `build.cf` (default: caller CWD).
2. **Named Executable Selection:**
   - `cfire run [target_name] [-- args...]` works cleanly when a `build.cf` declares multiple executables (e.g., `App` and `SmokeTool`).

---

### `CF-281`: Monorepo / Multi-Project Workspace Manifest (`build.Workspace`)

**Gap Today:** `cfire` resolves a single `build.cf` per invocation. Multi-component repos (`mechadrop/studio/engine` + `mechadrop/storefront`) cannot run `cfire check`, `cfire test`, or `cfire build` across all member projects from the repository root without a root `Makefile`.

#### Requirements
1. **Root `build.cf` Workspace Declaration:**
   ```cfire
   package build
   import "core:build"

   Workspace := build.Workspace({
       Members: ["studio/engine", "storefront"],
   })
   ```
2. **Root Command Fan-Out:**
   - Running `cfire check`, `cfire test`, `cfire build`, `cfire fmt --check`, or `cfire clean` in a directory containing a `build.Workspace` manifest iterates members in declaration/dependency order, runs each member in its own directory context, aggregates exit status, and prints a concise per-member summary table.
   - Support `--member <path|name>` (repeatable) to target a subset without `cd`.
   - Allow root-level `build.Task` entries to depend on member targets (e.g., `DependsOn: ["studio/engine:mechadrop", "storefront:storefront"]`) for cross-repo E2E harnesses.

---

### `CF-282`: Flat-C11 Sharded Codegen Bug on Cross-Package Empty Structs (`json.parse`)

**Gap Today:** `storefront` is 100% pure `.cf` (zero `import cpp`), yet `cfire build ./.tako/gen/storefront/main.cf` fails on the default Flat-C11 `PureBackend` with `cfire/INTERNAL-BACKEND-ERROR`, forcing `storefront/Makefile` to pass `--backend cpp`.

#### Verified Root Cause
- When `tako`-generated `.tako/gen/storefront/main.cf` calls `json.parse[storefront.AdminEmptyReq](...)` (or `storefront.StoreEmptyReq` — any zero-field struct imported from another local package), the Flat-C11 sharded emitter generates:
  ```c
  // ./.tako/gen/storefront/.cfire/gen/shards/main/main.c:10462
  static cfire_status_t cfire_json_parse_h511bdac237bb(
      cfire_json_value _jv, cfire_str_view _jkey,
      cfire_ty_h511bdac237bb* _out, cfire_error* _err);
  ```
- The hashed type `cfire_ty_h511bdac237bb` is **never forward-declared or `typedef`'d** in `main.c` or its shared shard header, causing clang to reject the generated C11 file (`error: unknown type name 'cfire_ty_h511bdac237bb'`).

#### Requirements
1. Ensure the Flat-C11 shard header/type-collection pass registers and emits `typedef struct { uint8_t _empty; } cfire_ty_<hash>;` for every struct type referenced by synthesized `cfire_json_parse_*` / `cfire_json_stringify_*` helpers—including **cross-package** and **zero-field (empty) structs**.
2. Add a conformance + sharded C11 unit test covering `json.parse[other_pkg.EmptyReq]` and `json.stringify(other_pkg.EmptyReq{})` across packages.
3. Verify `storefront/.tako/gen/storefront/main.cf` compiles cleanly on default `--backend auto` (Flat-C11) with **zero `--backend cpp` flag**.

---

### `CF-283`: Path-Based Static Archives in `build.cf` (`LinkLibs`) & `tako` Zero-Makefile Alignment

**Gap Today:** Linking a pre-built static archive by file path (`--link-lib .tako/lib/libtako-darwin-arm64.a`) is a CLI-only flag; `build.cf` `Libraries` expects `-l<name>` library names rather than explicit `.a` file paths. Separately, `tako dev` does not yet align seamlessly when `CFIRE_HAS_LIBTAKO` or `libtako` paths are resolved.

#### Requirements
1. **Support `LinkLibs: []str` on `build.Executable`, `build.Library`, `build.Test`, and `build.Package`:**
   - Accepts relative or absolute paths to `.a` / `.lib` archives (mirroring CLI `--link-lib`).
   - Triggers the exact same `libtako` auto-detection already in `src/buildsys.hpp:2898-2916` (auto-injecting `-DCFIRE_HAS_LIBTAKO=1`, suppressing `tako_local.cpp`, and adding required platform system frameworks/libs).
2. **Coordinate with `tako` (downstream follow-up in `/Users/memo/Programming/tako`):**
   - Once `CF-282` is fixed, `tako dev` (`pkg/devserver/devserver.go`) will build `.cf` services cleanly on default Flat-C11 with zero `--backend cpp` and zero manual `--define CFIRE_HAS_LIBTAKO=1` (since `cfire` auto-defines it from `--link-lib`).
   - Update `tako build` (`cmd/tako/build.go`) to recognize generated `main.cf` alongside `main.go`.

---

## 3. Open Design Questions (To Lock Before Promoting to `active.md`)

| ID | Question | Recommended Default |
|---|---|---|
| **Q109** | Should `build.Task` commands invoke OS executables directly (`argv` array, no shell) or support an opt-in `Shell: true` mode? | Direct `argv` by default (portable, safe, zero quoting bugs); opt-in `Shell: str` only if explicitly needed. |
| **Q110** | Should `build.Task` support input/output incremental caching like `build.Step`, or always run when invoked? | Always run by default when invoked via `cfire task <name>`; skip only if both `Inputs` and `Outputs` are declared and up-to-date (bypassable with `--force`). |
| **Q111** | When `SignIdentity` is set on a CLI `build.Executable`, should `cfire test` sign test binaries too? | No—only `cfire build` / `cfire run` executables sign by default, keeping `cfire test` fast and sandbox-safe. |
| **Q112** | How should `build.Task` handle cross-platform file copy/mkdir/rm (e.g., `install-plugin` on macOS/Linux/Windows)? | Start with `build.os()` branching + direct commands; consider a tiny declarative `build.Copy` / `build.Remove` helper only if Windows duplication becomes painful. |
| **Q113** | Should `cfire run` auto-apply `RunEnv` & `RunArgs` always, or require a flag like `--profile`? | Always apply `RunEnv` as defaults (process env overrides), apply `RunArgs` only when no `-- <args>` are passed on CLI. |
| **Q114** | For `build.Workspace`, should member discovery allow globs (`Members: ["*/engine"]`) or explicit paths only? | Explicit paths only in V1 for deterministic ordering and fast startup. |
| **Q115** | How should `build.cf` express dynamic task values without colliding with `cfire` string interpolation (`"{...}"`)? | Provide native compile-time helpers (`build.env(key [, def])`, `build.out(Target)`, `build.manifest_dir()`, `build.cfire_bin()`) and support runtime `${manifest_dir}`, `${out_dir}`, `${target.<Name>.out}`, `${os}`, `${arch}`, `${cfire_bin}`, and `${env.<VAR>}` inside raw strings (backticks `` `...` ``). |

## 3.1 Implementation Notes (Refinements Discovered During Implementation)

- **`CF-282` actual root cause:** All cross-package structs (both empty and non-empty) passed to `json.parse[pkg.Struct]` / `json.parse_strict[pkg.Struct]` failed on Flat-C11 (`cfire_ty_h...`) and LLVM (`unsupported type in json.parse`) because `cd->type_args[0]` carried the qualified name while `find_concrete_struct_direct` (`c11_helpers.hpp`) and `find_struct_meta_direct` (`llvm_emitter_core.hpp`) missed `pkg.Leaf` / `pkg::Leaf` / `cfire_pkg_<pkg>__<Leaf>` matching (even though the concrete C struct was emitted). Both backends now resolve qualified cross-package structs/enums directly and fall back to unwrapping the `Fallible` destination type `dst_t`.
- **`CF-279` & `CF-278` post-materialization ordering:** Standalone CLI codesigning (`codesign_macos_cli_binary`) and `PostBuild` hooks run strictly *post-materialization* (after `build_native` / cache restore) so `BinaryCache` & `SourceFastCache` store clean unsigned binaries and never serve an unsigned artifact as signed. For `build.cf` targets, signing resolves `args` -> `ExecutableSpec` -> `BuildPlan` so cache hits and multiple executables sharing one `Entry` always apply their own `SignIdentity` / `SignIdentifier` / `SignRequired`.
- **`CF-283` merge fix:** `src/buildsys.hpp` previously assigned `plan.extra_link_libs = extra_link_libs` after `analyze_and_emit_impl`, clobbering manifest `LinkLibs`; all four merge points now deduplicate and append CLI `--link-lib` alongside `build.cf` `LinkLibs`, and Apple `libtako` framework injection is gated on `lib.find("libtako") != npos`.

---

## 4. Non-Goals

- Turning `build.cf` into an arbitrary Turing-complete scripting runtime (keep `build.cf` strictly compile-time constant manifest evaluation with deterministic diagnostics).
- Replacing `tako`'s cloud provisioning/dev-server lifecycle (`tako dev`, `tako deploy`)—`cfire` owns compilation, testing, signing, and local tasks; `tako` owns cloud topology, codegen, and live dev reload.

---

## 5. Verification & Quality Gates (When Implemented)

Every promoted item (`CF-278` – `CF-283`) must satisfy [`docs/planning/README.md`](./README.md):
- Unit + integration tests in `tests/unit/test_toolchain_and_sharding.cpp` and `tests/unit/test_c11_backend.cpp`.
- Conformance test(s) under `tests/conformance/` (especially cross-package empty-struct `json.parse` for `CF-282`).
- Updated `cfire doc --check` and `GUIDE.md` manifest documentation.
- Downstream proof: `mechadrop/studio/engine` builds, signs (`dev.mechadrop.cli`), runs tests, runs `smoke`, and installs its Antigravity plugin via `cfire` alone—zero `Makefile` required.
- Full `make check`, `make check-deep`, and `make check-platforms` (macOS + Linux + Windows VM gates) green before marking `[x]` in `active.md`.

---

## 6. Follow-Up Bugs Discovered During Downstream Migration (`CF-284` – `CF-287`)

The four issues below were uncovered while migrating `/Users/memo/Programming/mechadrop` (`build.Workspace` + `studio/engine/build.cf` + `storefront/build.cf`) onto `cfire 0.15.9 (6374e02)` with all project `Makefile`s removed.

### `CF-284`: `cfire check` (`sema`) Rejects New `build.cf` Manifest Fields (`cfire/UNKNOWN-FIELD`) & Mixed `DependsOn`

- **Status:** `[x]` Fixed (uncommitted; class fix: full `manifest.hpp` ↔ `builtin_methods.hpp` parity + `TypeId::Foreign()` heterogeneous array checking for `any`-typed `StdlibStruct` fields + `cfire check` kitchen-sink test)
- **Symptom:** Running `cfire check` (or workspace `cfire check`) on a `build.cf` using the new `CF-278` – `CF-283` fields fails with `cfire/UNKNOWN-FIELD` (`SignIdentifier`, `SignRequired`, `RunArgs`, `RunEnv`, `RunWorkDir`, `PostBuild`, `LinkLibs`, `Backend`, `Timeout`, `MemLimit`, `Entitlements`, `ProvisioningProfile`, `Version`, `BuildNumber`, `Resources`, `SceneDelegate`, etc.), even though `cfire build`, `cfire test`, `cfire run`, and `cfire task` parse and execute them cleanly. Separately, mixing `Target` bindings and `"member:target"` strings in `build.Task.DependsOn` (e.g. `DependsOn: [App, "../studio/engine:mechadrop"]`) fails `cfire check` with `cfire/TYPE-MISMATCH` (`array literal element expects 'build.Target', got 'str'`).
- **Root Cause:** `src/sema/builtin_methods.hpp:590-651` hardcodes `StdlibStruct` field tables for `build.Package`, `build.Executable`, `build.App`, `build.Library`, and `build.Test`, which were not updated when `src/build/manifest.hpp` added the new fields.
- **Requirements:**
  1. Sync every field accepted by `src/build/manifest.hpp` (both PascalCase and `snake_case` aliases) into `src/sema/builtin_methods.hpp` for `build.Package`, `build.Executable`, `build.App`, `build.Library`, `build.Test`, `build.Task`, and `build.Workspace`.
  2. Allow heterogeneous `Target`/`TaskTarget`/`TestTarget`/`str` entries inside `build.Task.DependsOn` and `PostBuild` array literals under `cfire check` (or treat `core:build` manifest list fields expecting `any` elements permissively).
  3. Add a unit test asserting `cfire check build.cf` exits 0 on a manifest exercising all `CF-278` – `CF-283` fields and mixed `DependsOn`.

### `CF-285`: Flat-C11 Sharded Codegen Calls Undeclared `cfire_ws_conn_destroy` in `std_core_time.c`

- **Status:** `[x]` Fixed (uncommitted; class fix: receiver-type filtering in `collect_shard_refs()` across all 5 `MirOperand` local/place forms prevents unqualified method-name collisions leaking user types into stdlib shards; `collect_all_types()` runs before `#include "abi/cfire_*_abi.h"` with all 8 `uses_*()` predicates scanning `ordered_types_`; also fixed Sema `infer_expr_type_id_sema` to resolve user `fn` / local callable bindings before non-intrinsic builtin names like `assert_true`, fixing `try assert_true(...)` returning `void!` in `e2e_storefront.cf`)
- **Symptom:** Building a pure `.cf` binary that imports `core:net/websocket` alongside `core:time` (reproducer: `/Users/memo/Programming/mechadrop/storefront/tests/e2e_storefront.cf`) on the default Flat-C11 `PureBackend` fails with `cfire/INTERNAL-BACKEND-ERROR`:
  ```text
  tests/.cfire/gen/shards/e2e_storefront/std_core_time.c:352:17: error: call to undeclared function 'cfire_ws_conn_destroy'; ISO C99 and later do not support implicit function declarations [-Wimplicit-function-declaration]
    352 |     if (*(p)) { cfire_ws_conn_destroy(*(p)); *(p) = NULL; }
  ```
- **Root Cause:** The Flat-C11 sharded emitter places a generated drop helper for `websocket.Conn` (`cfire_ws_conn_destroy`) into an unrelated stdlib shard (`std_core_time.c`) that does not `#include <abi/cfire_websocket_abi.h>`. (Currently worked around in `mechadrop/storefront/build.cf` by pinning `Backend: "cpp"` on `E2ERunner`.)
- **Requirements:**
  1. Ensure any Flat-C11 shard emitting a `core:net/websocket` (or other runtime handle) destructor either includes the corresponding runtime ABI header (`<abi/cfire_websocket_abi.h>`) or declares the destructor prototype in the shared shard header, and avoid emitting unrelated user-type drop helpers into cached stdlib shards (`std_core_time.c`).
  2. Add a sharded Flat-C11 conformance/unit test covering a user struct containing `websocket.Conn` in a program that also imports `core:time`.
  3. Verify `mechadrop/storefront/tests/e2e_storefront.cf` builds cleanly on default `--backend auto` (Flat-C11) so `Backend: "cpp"` can be removed from `storefront/build.cf`.

### `CF-286`: `build.Workspace` Fan-Out Runs Member Commands in Workspace Root CWD Instead of Member Directory

- **Status:** `[x]` Fixed (uncommitted; class fix: both `try_run_workspace_fanout` and `DepKind::WorkspaceTarget` now execute inside `abs_mdir` with target `"."`, resolving relative CLI path flags against the caller's original CWD)
- **Symptom:** Running `cfire test` from a `build.Workspace` root (`/Users/memo/Programming/mechadrop`) executes `cfire test storefront` with `cwd = /Users/memo/Programming/mechadrop` rather than `/Users/memo/Programming/mechadrop/storefront`. Member tests that open relative project paths (e.g. `./web/templates/layout.html`) fail under workspace `cfire test` even though `cd storefront && cfire test` passes 160/160.
- **Root Cause:** `src/build/tasks.hpp:901-911` (`try_run_workspace_fanout`) passes `mdir.string()` as the positional target while invoking `run_direct_argv_live(child_argv, ws_root, {})` with `work_dir = ws_root`.
- **Requirements:**
  1. Execute each workspace member sub-invocation with `work_dir = mdir` and target `"."` (matching `CF-281`: *"runs each member in its own directory context"*), while keeping forwarded path flags or relative `--output` overrides sensible.
  2. Add a workspace fan-out regression test where a member `build.Test` reads a relative `./fixture.txt` inside its own member directory and assert `cfire test` passes from the workspace root.

### `CF-287`: Top-Level `var := build.env(...)` (and Value Helpers) Rejected as Unknown Builder in `build.cf`

- **Status:** `[x]` Fixed (uncommitted; class fix: replaced `is_manifest_builder_call`'s negative exclusion list with an explicit positive allowlist of declarative builders so every current/future value-returning helper routes through `eval_expr`)
- **Symptom:** Writing a reusable top-level manifest binding such as `tako_bin := build.env("TAKO", "/Users/memo/go/bin/tako")` or `cur_os := build.os()` in `build.cf` fails manifest parsing with:
  ```text
  error parsing build.cf: .../build.cf:5: unknown build manifest builder 'build.env' (cfire/INVALID-BUILD-VALUE)
  ```
  Forcing users to repeat `build.env(...)` inline inside every target/task field.
- **Root Cause:** `src/build/manifest.hpp:1090-1095` (`is_manifest_builder_call`) intercepts *any* top-level `build.<field>(...)` call as a declarative builder before falling through to constant variable evaluation (`eval_expr`), rather than routing value-returning helpers (`build.env`, `build.os`, `build.arch`, `build.manifest_dir`, `build.cfire_bin`, `build.out`) to constant variable binding.
- **Requirements:**
  1. Exclude value-returning helpers (`env`, `os`, `arch`, `manifest_dir`, `cfire_bin`, `out`) from `is_manifest_builder_call` in `src/build/manifest.hpp` so top-level `x := build.env(...)` (and `if build.os() == ...` expressions) bind into manifest local variables and can be referenced across multiple targets/tasks.
  2. Add a manifest-parsing unit test covering top-level `build.env(...)`, `build.os()`, `build.arch()`, and `build.manifest_dir()` variable bindings reused across `build.Executable`, `build.Test`, and `build.Task`.

### `CF-288`: $O(\text{Exits} \times \text{Locals})$ Drop-Glue Codegen Explosion on Functions with Many `try` Statements

- **Status:** `[x]` Fixed (uncommitted; class fix: forward `may_init` bitset dataflow in `src/ir/drop_glue.hpp` + shared zero-safe exit-cleanup blocks `_cf_ret_cleanup` / `_cf_panic_cleanup` in Flat-C11 and `%cf.ret.cleanup` in LLVM, keeping custom user `fn drop()` structs inline at their exact exit blocks)
- **Symptom:** Compiling `/Users/memo/Programming/mechadrop/storefront/tests/e2e_storefront.cf` on `--backend c` produced **791,818 lines** in `main.c` (**758,613** `cfire_drop_*` lines inside `cfire_f_c537f62f47b3_run_e2e`), stalling `clang -O2` past 120s.
- **Root Cause:** `DropElaborator::elaborate_fn` (`src/ir/drop_glue.hpp`) emitted drops for every `initialized_somewhere` local in the function at every `MirTermReturn` and `MirTermPanic` block, duplicating hundreds of drop calls across hundreds of `try` error exits in both Flat-C11 and LLVM.
