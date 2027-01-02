# Planning & Execution Workflow

This directory maintains the active planning state and project backlog for the `cfire` programming language and toolchain.

## Core Files

1. [`backlog.md`](./backlog.md): Main engineering backlog (`CF-001` – `CF-197`, decisions `Q1` – `Q54`).
2. [`backlog-build-distribution.md`](./backlog-build-distribution.md): Topic-focused backlog for compiler/build performance, progressive compilation, caching, 6-target pre-compiled binary distribution, language/documentation consistency, release/installer/upgrade automation, and VM gate acceleration (`CF-198` – `CF-210` and `CF-240` – `CF-246`, decisions `Q55` – `Q61` and `Q70` – `Q74`).
3. [`flint.md`](./flint.md): Topic-focused downstream audit and backlog (`CF-211` – `CF-239`, decisions `Q62` – `Q69`).
4. [`backlog-ios-desktop-webui.md`](./backlog-ios-desktop-webui.md): Topic-focused backlog for full iOS ship-readiness (`ext:webui`, `core:os`, `core:keychain`, `core:build`), Apple/Windows packaging & CLI symmetry, 4-OS navigation/IPC origin security, professional OS primitives + native handle escape hatch, and `core:*` vs `ext:*` taxonomy realignment (`CF-247` – `CF-254`, decisions `Q75` – `Q80`).
5. [`roadmap-native-backend.md`](./roadmap-native-backend.md): Active native-backend & interop roadmap (Phases 6–9, decisions `Q104` – `Q108`): 100% `PureBackend` stdlib coverage, adaptive `cfire eject`, explicit `import c` vs `import cpp` + hard removal of `cpp { ... }`, direct `.ll` LLVM IR backend + standalone `wasm32`, and MCP/LSP DX parity.
6. [`backlog-build-tasks-and-signing.md`](./backlog-build-tasks-and-signing.md): Requirements & design backlog for eliminating project Makefiles (`CF-278` – `CF-283` implemented in `6374e02`; `CF-284` – `CF-288` downstream follow-ups fixed uncommitted; decisions `Q109` – `Q115`): named `build.Task` & `PostBuild` hooks, standalone CLI `SignIdentity`/`SignIdentifier`, `Executable` default `RunEnv`/`RunArgs`, `build.Workspace` monorepos, Flat-C11 cross-package `json.parse` fix, path-based `LinkLibs`, and class-level fixes (`sema` manifest field parity + `any` arrays, Flat-C11 shard method isolation + transitive ABI headers, workspace/cross-member CWD + relative CLI path resolution, manifest builder allowlist, and `may_init` + shared exit-cleanup drop-glue scaling).
7. [`backlog-contracts-and-verification.md`](./backlog-contracts-and-verification.md): Locked design backlog for the lightweight Tier 1 + Tier 2 Contracts & Verification Framework (`CF-289` – `CF-302`, decisions `Q116` – `Q121`): 5-mode `contracts` policy (`off`/`requires`/`requires-invariant`/`observe`/`enforce`), comma-separated clauses, pure `match`/`if-else` clauses, structural `Cloneable` & `old(...)`, annotation-free `[auto] contract:` fuzzing with loop-aware boundary seeds, HIR lowering, optional auto-hybrid (`Int`/auto-`BV64`) `cfire verify` SMT proofs with `cast-range` and machine-width `overflow` VCs **on by default** (zero new flags; **`CF-299` / `Q121`** implemented uncommitted), and future expansion items **`CF-300` – `CF-302`** (partial struct projection + param invariants, `f32`/`f64` verification & float fuzzing, nested slices/`str`/bounded loops). Future items anywhere in `docs/planning/` start at **`CF-303`** and **`Q122`**.
8. [`active.md`](./active.md): The live workbench tracking the currently active milestone and verification gates.
9. [`SENIOR_ENGINEER_REVIEW_GUIDELINES.md`](../SENIOR_ENGINEER_REVIEW_GUIDELINES.md): Mandatory architectural review checklist, memory/lifetime safety rules, and verification quality gates.

---

## Operating Protocol

Whenever work is performed on this repository, the following protocol **must** be followed:

```
[backlog.md / backlog-build-distribution.md / flint.md / backlog-ios-desktop-webui.md] ──(Promote)──> [active.md] ──(Implement & Verify)
```

### Quality Gates (Mandatory): three commands
Every gate is one of three `make` targets. They are split only so that iterating on a change stays fast; nobody has to work out which tests a change needs.

| Command | What it runs | Required |
| :--- | :--- | :--- |
| `make check` | Zero C++ compiler warnings (Makefile `CXXFLAGS`, checked from the build logs even when nothing rebuilt), `cfire fmt --check examples/`, `cfire check` on every example, the C++ unit/e2e/stdlib suites, the stdlib `.cf` suite, `cfire doc --check`, the GUIDE doc-tests and the `tests/conformance/` corpus. | Every commit. The pre-commit hook runs it and blocks the commit on failure (`make hooks` installs the hooks). |
| `make check-deep` | ASan/UBSan over every C++ suite and the conformance programs, TSan over the runtime and the concurrency programs, and the fuzz-corpus replay. | Before a CF item is marked done. |
| `make check-platforms` | `make test-vm-linux` and `make test-vm-windows`: the CI `linux` / `windows` jobs on the working tree in local UTM VMs ([`scripts/vm/README.md`](../../scripts/vm/README.md)). | Before a CF item is marked done, and before a release. |

`make check-all` runs the three in order and prints a summary table. **A CF item is marked `[x]` in `active.md` only with that summary pasted into its results**; a tier that cannot run (for example no VMs on this machine) is recorded as such, never silently skipped. The gates need only clang and make: no Python.

- **Conformance corpus**: every change to language semantics, diagnostics, or stdlib behavior adds or updates a file in [`tests/conformance/`](../../tests/conformance/README.md). A fix for a tracked hole removes its `xfail` line in the same change.

---

## Release & Auto-Versioning Workflow

1. **Auto-Patch on Green `main` CI**: Pushing commits to `main` triggers [`ci.yml`](../../.github/workflows/ci.yml); once `CI` succeeds, [`release.yml`](../../.github/workflows/release.yml) automatically bumps `patch` (`./scripts/release.sh patch`), pushes `chore(release): vX.Y.(Z+1)` + tag, publishes all 6 pre-compiled bundles with `SHA256SUMS.txt`, and deploys GitHub Pages.
2. **Rebase Before Pushing Again**: Always run `git pull --rebase` locally to pick up automated `chore(release): v...` commits created on `main`.
3. **Minor / Major Releases**: Use `gh workflow run release.yml -f bump=minor` (or `bump=major` / `custom` in the GitHub Actions UI), or run `make release BUMP=minor` locally before pushing (if `VERSION` already leads the latest git tag, CI tags and publishes that exact version without double-bumping).
