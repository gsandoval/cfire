<p align="center">
  <img src="docs/assets/cfire_logo_horizontal.svg" alt="cfire logo" width="280" />
</p>

<h1 align="center"><code>cfire</code> (<code>.cf</code>)</h1>

<p align="center">
  <strong>Clean systems programming. Native speed. Zero lock-in.</strong><br/>
  <em>Typed MIR &rarr; LLVM IR, Flat-C11, or ISO C++23 &bull; Contracts &amp; SMT verification &bull; Direct C/C++ interop &bull; 41-module stdlib &bull; macOS, Linux, Windows, iOS &amp; wasm32.</em>
</p>

---

`cfire` (*sapphire*) is a native systems language and toolchain (implemented in ISO C++23) that lowers through verified typed MIR to **LLVM IR** (`--backend=llvm`), **Flat-C11** (`--backend=c`), or **ISO C++23** (`import cpp` / `--backend=cpp`). It pairs Go/Odin-grade readability with static intent & loan checks, Tier 1/2 contracts (`cfire verify`), zero-wrapper C/C++ header ingestion, and adaptive `cfire eject` to standalone C11 or C++23 + CMake.

## Core Pillars
1. **Direct Native Backends:** Typed MIR (`hir` → `3a` → `3b` → `mir`) lowers to **LLVM IR**, **Flat-C11** (default `auto` for pure `.cf` / `import c`), or **ISO C++23** (`import cpp`). Zero GC; deterministic drop glue.
2. **Intent, Loan & Contract Safety:** Immutable by default, call-site `mut`/`move`, lexical loan tracking, `T!`/`T?` (no nulls/exceptions), Tier 1 contracts (`requires`/`ensures`/`invariant`/`decreases`, 5 runtime modes, `[auto] contract:` fuzzing), and optional Tier 2 SMT proofs (`cfire verify` with default-on `cast-range` and `overflow` VCs).
3. **Zero-Wrapper C/C++ Interop & `build.cf`:** Clang AST ingestion for `import c "<hdr.h>"` (Flat-C11/LLVM) and `import cpp "<hdr.hpp>"` (C++23), plus declarative `build.CC`/`CMake`/`Make`/`Ninja`/`Git`/`Archive` deps.
4. **41-Module Explicit Stdlib:** Separated into zero-setup `core:*` (28 modules) and opt-in native `ext:*` (13 modules).
5. **Zero Lock-In:** `cfire eject` exports standalone ISO C11 (default) or ISO C++23 + `CMakeLists.txt`.

## Standard Library (41 Modules)

| Tier | Modules | Linking |
| :--- | :--- | :--- |
| **`core:*` (28)** | `build`, `cli`, `collections`, `crypto/{aes,blake3,hmac,sha256}`, `encoding/{base64,csv,hex}`, `fs`, `json`, `keychain`, `log`, `math`, `net`, `net/{http,ipc,tls,url,websocket}`, `os`, `rand`, `regex`, `sync`, `sync/context`, `time`, `unicode` | Zero external setup (built-in / OS baseline; vendored `simdjson` for `core:json`). |
| **`ext:*` (13)** | `ai`, `audio`, `audio/synth`, `compress/zstd`, `crypto/sodium`, `db/sqlite`, `gfx/{raster,surface}`, `haptics`, `net/ssh`, `platform`, `tako`, `webui` | Linked only when imported (vendored `sqlite3` / `stb_*`; system `libsodium`, `libssh`). |

Full signatures, options, and lowering rules: [`docs/STDLIB_REFERENCE.md`](docs/STDLIB_REFERENCE.md) / [`docs/reference.html`](docs/reference.html).

## Quick Start

```bash
# Install (SHA-256 verified)
curl -fsSL https://cfire.memo.engineer/install.sh | sh        # macOS / Linux
# Windows PowerShell: irm https://cfire.memo.engineer/install.ps1 | iex

# Build from source & verify environment
make test && sudo make install
./cfire doctor && ./cfire setup --yes

# Run, build (LLVM IR / Flat-C11 / C++23), cross-compile
./cfire run examples/01-hello-core/main.cf
./cfire build examples/01-hello-core/main.cf -o hello
./cfire build --backend=llvm examples/01-hello-core/main.cf -o hello_llvm
./cfire build --target=wasm examples/01-hello-core/main.cf -o web/app.html
./cfire run --ios examples/17-webui-studio/main.cf

# Check, test (unit + fuzz + doc-tests + [auto] contract), verify (SMT), eject
./cfire check examples/01-hello-core/main.cf
./cfire test examples/09-stdlib-test-pointers/main.cf
./cfire verify src/main.cf
./cfire eject examples/01-hello-core/main.cf dist/

# Format, eval, LSP/MCP, docs
./cfire fmt --check examples/
./cfire eval -e "1 + 2 * 3"
./cfire ide --all && ./cfire mcp
./cfire doc --check
```

## Documentation

- **Site & Overview:** [`docs/index.html`](docs/index.html)
- **Language Guide (19 Chapters):** [`docs/guide.html`](docs/guide.html) / [`docs/GUIDE.md`](docs/GUIDE.md)
- **Stdlib & Diagnostics Reference:** [`docs/reference.html`](docs/reference.html) / [`docs/STDLIB_REFERENCE.md`](docs/STDLIB_REFERENCE.md)
- **LLM Context Snapshot:** [`docs/LLMS.txt`](docs/LLMS.txt)

