# The `cfire` Language & Systems Programming Guide

**cfire** (*sapphire*) lowers through verified typed MIR to **LLVM IR** (`--backend=llvm`), **Flat-C11** (`--backend=c`), or **ISO C++23** (`import cpp` / `--backend=cpp`). It pairs immutable-by-default bindings, call-site `mut`/`move` markers, value-based errors (`T!`), lexical structured concurrency (`async.scope`), Tier 1/2 contracts (`cfire verify`), and zero-wrapper C/C++ interop (`import c`, `import cpp`) across macOS, Linux, Windows, iOS, and WebAssembly (`wasm32`).

---

# Part I: Getting Started & Tooling

## Chapter 1: Installation & Platform Setup

### Toolchain Pipeline
`cfire` ships as a single native binary running five stages:

1. **Lexer / Parser**: Produces a typed AST with statement-level error recovery.
2. **Clang AST Bridge (`clang_bridge`)**: Parses `import c` / `import cpp` headers via `clang -Xclang -ast-dump=json`.
3. **Semantic & Safety Checks (`sema`)**: Resolves imports/types, `match` exhaustiveness, call-site `mut`/`move`, slice loans (`cfire/USE-AFTER-FREE`, `cfire/ITERATOR-INVALIDATION`), and bans raw pointers in `.cf` (`cfire/RAW-POINTER`).
4. **HIR / MIR Lowering (`ir`)**: Monomorphizes generics, lowers contracts, and inserts deterministic drop glue.
5. **Codegen (`codegen` / `buildsys`)**: Emits **LLVM IR**, **Flat-C11**, or **ISO C++23** against the precompiled C-ABI + self-hosted `.cf` runtime.

> [!NOTE]
> Compiler lookup order: `CFIRE_CXX` → `CXX` → `clang++-18`/`clang++` → `g++-14`/`g++`. Output binaries are standalone native Mach-O, ELF, PE/COFF, WASM, or iOS `.app` artifacts (no GC, no VM).

### Quick Install (macOS, Linux & Windows)
- **macOS & Linux** (`~/.local/bin/cfire`, `~/.local/share/cfire/runtime`; add `-s -- --setup` to install optional native libs and warm the PCH):
  ```bash
  curl -fsSL https://cfire.memo.engineer/install.sh | sh
  ```
- **Windows PowerShell** (`x86_64`/`arm64`, `%LOCALAPPDATA%\Programs\cfire\`; set `$env:CFIRE_SETUP = '1'` to run `cfire setup --yes`):
  ```powershell
  irm https://cfire.memo.engineer/install.ps1 | iex
  ```
```bash
cfire --version
# Output: cfire 0.15.14 (5c06d4a, ISO C++23 systems toolchain)
cfire upgrade --check
```

### Health Check & Optional Dependencies (`cfire doctor` / `cfire setup`)
```bash
cfire doctor          # Verify compiler, runtime/, PCH, pkg-config, ext:* libs, SDKs
cfire doctor --json
cfire setup --yes     # Install missing native libs + warm C++23 PCH (--wasm adds em++)
```

### Building from Source & Containers
- **macOS**: `xcode-select --install`, then `git clone https://github.com/gsandoval/cfire.git && cd cfire && make -j4 && ./cfire install --user && cfire setup --yes`. (Use `./cfire install --portable <dir>` for a relocatable bundle.)
- **Ubuntu 24.04+ / Debian 12+**: `sudo apt-get update && sudo apt-get install -y clang make`, then `sudo make install && cfire setup --yes`.
- **Arch**: `sudo pacman -S clang make pkgconf simdjson zstd sqlite openssl alsa-lib webkit2gtk-4.1`, then `sudo make install`.
- **Docker**: `docker build -t cfire:latest . && docker run --rm cfire:latest run examples/01-hello-core/main.cf`.
- **Windows / WSL2**: Native `winget install LLVM.LLVM` + `install.ps1` (or MSYS2 `CLANG64` for full C packages); WSL2 uses the Ubuntu package list plus `pkg-config libzstd-dev libsodium-dev libssh-dev libgtk-3-dev libwebkit2gtk-4.1-dev libasound2-dev libssl-dev`.

### The Two Stdlib Namespaces (`core:*`, `ext:*`)
`cfire` organizes 41 built-in modules by link requirements:
- **`core:*` (28 modules, zero external setup)**: Built-in C++23 or baseline OS APIs (`core:unicode`, `core:regex`, `core:collections`, `core:math`, `core:rand`, `core:json`, `core:encoding/*`, `core:fs`, `core:os`, `core:time`, `core:sync`, `core:sync/context`, `core:cli`, `core:log`, `core:keychain`, `core:build`, `core:net`, `core:net/url`, `core:net/tls`, `core:net/http`, `core:net/ipc`, `core:net/websocket`, `core:crypto/*`). String/sort helpers are methods on `str`, `[]T`, `[N]T`.
- **`ext:*` (13 opt-in modules)**: Linked only when imported (`ext:ai`, `ext:audio`, `ext:audio/synth`, `ext:compress/zstd`, `ext:crypto/sodium`, `ext:db/sqlite`, `ext:gfx/raster`, `ext:gfx/surface`, `ext:haptics`, `ext:net/ssh`, `ext:platform`, `ext:tako`, `ext:webui`).
- **Other C / C++ libraries** (raylib, SDL, custom code): Use `import c "<header.h>"` (Flat-C11 / LLVM IR) or `import cpp "<header.hpp>"` (C++23) with `build.CC` / `build.CMake` in `build.cf` (Chapter 11). `cfire` no longer bundles raylib.

#### Vendored-First Modules (`runtime/vendor/`)

| Module | Vendored Source | Override | WebAssembly (`--web`) |
| :--- | :--- | :--- | :--- |
| `core:json` | `runtime/vendor/simdjson/` | System `simdjson` only via explicit `PkgConfig`/link/`~/.local` | Vendored scalar fallback |
| `ext:db/sqlite` | `runtime/vendor/sqlite3/` | System `sqlite3`, or `sqlcipher` for `open_encrypted` | In-memory / WASM shim |

#### System Libraries & OS Backends

| Module | Native Backend | Fallback When Absent |
| :--- | :--- | :--- |
| `core:net/tls`, `core:net/http` | `libssl`/`libcrypto` (`dlopen`) | Apple `NSURLSession`; WinHTTP/Schannel; browser XHR (WASM) |
| `ext:audio`, `ext:audio/synth` | `AVFAudio` (iOS), `AudioToolbox` (macOS), ALSA `dlopen` (Linux), WASAPI/WaveOut | `WebAudio` (WASM); headless software mixer |
| `ext:gfx/raster` | Vendored `stb_image` / `stb_truetype` | Same CPU RGBA8 rasterizer everywhere |
| `ext:gfx/surface` | Metal, WGL GL 3.3, GLX GL 3.3, WebGL2 | CPU parity via `ext:gfx/raster` |
| `ext:haptics` | `CoreHaptics`/UIKit (iOS), `NSHapticFeedbackManager` (macOS) | Safe no-op (`is_supported() == false`) |
| `ext:platform` | `UIActivityViewController`, `NSSharingServicePicker`, Explorer, `xdg-open`, Web Share | Typed error on headless targets |
| `core:keychain` | `Security.framework`, Windows Credential Manager, Linux `secret-tool` | **None** (returns `Err`; in-memory store only under `CFIRE_TEST_MODE`) |
| `ext:compress/zstd` | `libzstd` | Apple `libcompression`; RFC 1951 (WASM) |
| `ext:crypto/sodium` | `libsodium` (**required**) | **None** (build fails; `runtime/src/sodium.cpp`) |
| `ext:net/ssh` | `libssh` (**required**) | **None** (build fails; `enable_mock_server()` is test-only) |
| `ext:ai` (OCR/PDF) | `Vision`/`PDFKit`/`NaturalLanguage`, `libtesseract.so.5`/`pdftotext` | Built-in C++23 PDF/Office/ODF/image readers |
| `ext:webui` | `WKWebView`, `WebKitGTK` (`webkit2gtk-4.1`), `WebView2` | Headless dispatcher (`CFIRE_HEADLESS_TEST=1`) |

### WebAssembly & iOS Cross-Compilation
- **WebAssembly (`--web` / `--target=wasm`)**: Install Emscripten (`em++` in `PATH`) via `emsdk`. Compiles with `-std=c++23 -O2 -msimd128`. Default profile is `cli`; pass `--web-profile=canvas` for an HTML5 canvas + `MEMFS` shell. (`ext:webui` targets desktop/iOS only.)
- **iOS (`--ios` / `--target=ios-sim` / `--target=ios`)**: Requires macOS + Xcode (`xcrun --sdk iphonesimulator --show-sdk-path`). `cfire build --target=ios-sim app.cf -o build/MyApp` produces a signed `.app` bundle; `cfire run --ios app.cf` launches it on the Simulator and streams stdout/stderr. Use `--ios-device` with `--sign` for physical devices.

### Editor (LSP) & AI Agents (MCP)
```bash
cfire ide --all        # Configure VS Code, Antigravity, Cursor, Windsurf, Zed, Neovim, CLion
cfire ide --status
cfire lsp              # JSON-RPC 2.0 LSP over stdio
cfire mcp --setup      # Register cfire MCP in detected AI clients (--print-config for JSON)
```
MCP tools (`cfire mcp`): `cfire_stdlib_list`, `cfire_stdlib_lookup`, `cfire_check`, `cfire_test`, `cfire_eval`, `cfire_outline`, `cfire_inspect`, `cfire_rename`, `cfire_fix`, `cfire_build` (supports `backend`, `explain_backend`), `cfire_emit_ir` (`hir`/`3a`/`3b`/`3c`/`c`/`llvm`/`cpp`), and `cfire_doc_llm` (`LLMS.txt`).

---

## Chapter 2: Quickstart & Toolchain Tour

### One-Shot Evaluation (`cfire eval`)
`cfire eval` wraps snippets in `package main`, auto-imports stdlib prefixes, and runs compiled native code:
```bash
cfire eval -e "2.0 * math.PI * 10.0"
# Output: 62.83185307179586

cfire eval 'nums := [10, 20, 30]; println("count={} first={}", nums.length(), nums[0])'
# Output: count=3 first=10
```

### First Program (`hello.cf`)
```cfire
package main

import "core:time"

fn main() {
    started_ms := time.now_ms()
    host := "  cfire-node-01  ".trim()
    println("[{}] node={} ready", started_ms, host)
}
```
```bash
cfire run hello.cf
# Output: [1730462400123] node=cfire-node-01 ready
```
- Start files with `package <name>`. Stdlib imports carry `core:`/`ext:`; last segment is the alias unless renamed with `as`.
- `:=` creates an **immutable** binding; use `mut` to reassign.

### Backends, IR Inspection & Ejecting to CMake
```bash
cfire check hello.cf                      # Type, intent, loan & contract checks
cfire run --sanitize hello.cf             # Run with ASan + UBSan
cfire build hello.cf -o ./bin/hello       # Release (-O2) binary
cfire build --backend=llvm hello.cf -o ./bin/hello_llvm
cfire emit-ir --stage=llvm hello.cf       # Inspect HIR/MIR/LLVM IR (hir|3a|3b|3c|mir|mono|llvm)
cfire emit-cpp hello.cf                   # Inspect generated ISO C++23
cfire eject hello.cf dist/                # Export standalone C11 or C++23 + CMake
```

| `--backend` | Output & Pipeline | When to Use |
| :--- | :--- | :--- |
| `auto` *(default)* | Typed MIR → **Flat-C11** (`PureBackend`) for eligible pure `.cf` & `import c`; falls back to **ISO C++23** when needed | Everyday builds. Pass `--explain-backend` to see the exact choice and any fallback reason. |
| `c` | Strict **ISO C11** (`main.c` + `cfire_c11_rt.h`) | Fastest compile times, portable C11 toolchains, strict C-only verification. |
| `llvm` | Direct opaque-pointer **LLVM IR** → native machine code | Direct machine-code generation without going through C or C++ source. |
| `cpp` | **ISO C++23** (PCH-accelerated) | Required for `import cpp` headers, C++ classes/templates, or Objective-C++ bridges. |

#### Inspecting Generated Code (`emit-cpp`)
Every statement carries `#line` directives so `lldb` and ASan/UBSan point straight to `.cf` lines:
```cpp
// Generated by cfire 0.15.14 — ISO C++23
#include "cfire_prelude.hpp"
#include "core/str.hpp"
#include "core/time.hpp"

auto main(int argc, char** argv) -> int {
    cfire::runtime::init_args(argc, argv);
#line 7 "hello.cf"
    const std::int64_t started_ms = cfire::time::now_ms();
#line 8 "hello.cf"
    const std::string host = cfire::str::trim(std::string("  cfire-node-01  "));
#line 9 "hello.cf"
    std::println("[{}] node={} ready", started_ms, host);
    return 0;
}
```

#### Adaptive `cfire eject` (Zero Lock-In)
`cfire eject hello.cf dist/` exports a self-contained CMake project you can build with vanilla `clang`/`gcc`/`cmake`:
- **Pure `.cf` / `import c` (default)**: `CMakeLists.txt`, `main.c`, and `cfire_c11_rt.h`.
- **`import cpp` / `--backend=cpp`**: `CMakeLists.txt`, `main.cpp`, and `runtime/` headers.

---

## Chapter 3: Workspaces, CLI & Build System

### Scaffolding (`cfire new` / `cfire init`)
```bash
cfire new my-cli               # --template cli (default)
cfire new --template webui app # Hybrid WebView app (adds ui/index.html, targets native + ios-sim)
cfire new --template tako tool # Local AWS-compatible service scaffold (ext:tako)
```
Every template generates `build.cf`, `main.cf`, `main_test.cf`, and `.gitignore`.

### Workspace Layout & Resolution
```text
my-service/
├── build.cf        # Declarative build graph
├── cfire.lock      # Pinned remote dep hashes
├── main.cf         # Entry package (`package main`)
├── main_test.cf    # Tests (excluded from build/run)
├── pkg/checksum/   # Local package (`import "./pkg/checksum"`)
└── vendor/fastcrc/ # Local C/C++/CMake deps
```
1. **Same-directory merge**: Sibling `.cf` files sharing `package <name>` share symbols without imports. `*_test.cf` files compile only in `cfire test`.
2. **OS filename suffixes**: Files ending in `_darwin`/`_macos`, `_ios`, `_linux`, `_windows`, `_wasm`, or `_unix` (before optional `_test`) compile **only** on matching targets.
3. **Imports**: `./pkg/name` resolves local packages; `core:*`/`ext:*` resolve stdlib (incl. built-in `ext:tako`).

### Declarative Build Files (`build.cf`)
`build.cf` v2 uses typed `snake_case` struct literals. Native linkage fields (`backend`, `contracts`, `deps`, `pre_build`, `sources`, `includes`, `defines`, `cflags`, `ldflags`, `pkg_config`, `libraries`, `link_libs`, `frameworks`, `swift_bridging_header`) apply uniformly to `build.Package`, `build.Executable`, and `build.Test`:

```cfire
package build

import "core:build"

gen_tables := build.Task{
    name:    "gen-tables",
    command: "python3",
    args:    ["scripts/gen_tables.py"],
    inputs:  ["scripts/schema.json"],
    outputs: ["src/generated_tables.cf"],
}

c_support := build.CC{
    dir:      "./vendor/fastcrc",
    sources:  ["fastcrc.c"],
    includes: ["."],
    defines:  { FASTCRC_SEED: "42" },
}

kv_store := build.CMake{
    dir:      "./vendor/libkv_cmake",
    target:   "kvstore",
    includes: ["include"],
    defines:  { KV_SALT: "42" },
}

remote_engine := build.Git{
    url:      "https://github.com/example/engine.git",
    ref:      "v1.2.0",
    driver:   "CMake",
    target:   "engine_core",
    includes: ["include"],
}

app := build.Executable{
    name:      "service-app",
    entry:     "src/main.cf",
    subsystem: "cli",
    out_dir:   "build",
    targets:   ["native", "wasm", "ios-sim"],
    icon:      "assets/icon.png",
    deps:      [c_support, kv_store, remote_engine],
    pre_build: [gen_tables],
    apple: build.Apple{
        app_name:  "ServiceApp",
        bundle_id: "com.example.serviceapp",
    },
    web: build.Web{
        profile: "auto",
    },
}
```

| Struct / Field | Key Fields & Purpose |
| :--- | :--- |
| `build.Package` | Manifest-wide defaults for `backend`, `contracts`, `deps`, `pre_build`, and native linkage fields. |
| `build.Executable` | `name`, `entry`, `out_dir`, `subsystem` (`cli`/`gui`), `targets`, `backend` (`auto`/`c`/`llvm`/`cpp`), `contracts` (`off`/`requires`/`requires-invariant`/`observe`/`enforce`), `icon`, `version`, `resources`, `portable`, `static_link`, `universal`, `deps`, `pre_build`, `post_build`, `run`, `sign`, `apple`, `web`. |
| `build.Test` | `name`, `entry`, `args`, `params`, `env`, `work_dir`, `inputs`, `filter`, `fuzz_runs`, `seed`, `bench_time`, `timeout`, `mem_limit`, `release`, `sanitize`, `contracts`, plus native linkage fields. |
| `build.Workspace` | `members: []str` — root monorepo fan-out for `check`, `test`, `build`, `fmt`, `clean` (filter with `--member`). |
| `build.Task` / `build.Step` | `name`, `description`, `depends_on`, `command`, `args`, `steps: [build.Step{ command, args, work_dir, env }]`, `work_dir`, `env`, `inputs`, `outputs`. Executed directly (no implicit shell). |
| `build.Run` / `build.Web` | `run: { args, env, work_dir }`; `web: { profile: "auto"\|"canvas"\|"cli" }`. |
| `build.Sign` | `identity`, `identifier`, `required`, `team_id`, `entitlements`, `provisioning_profile`. |
| `build.Apple` / `build.AppleExtension` | `bundle_id`, `app_name`, `build_number`, `macos_min`, `ios_min`, `device_family`, `orientations`, `url_schemes`, `privacy_manifest`, `scene_delegate`, `info_plist`, `extensions: [build.AppleExtension{ ... }]` (`.appex` signed inside-out into `PlugIns/`). |
| `build.CC` / `CMake` / `Make` / `Ninja` / `Autotools` | Local native builds (`dir`, `target`, `sources`, `includes`, `defines`, `cflags`, `swift_bridging_header`, `static_link`). |
| `build.Git` / `build.Archive` | Remote pinned deps (`url`, `ref`, `sha256`, `policy`, `driver`, `target`, plus native fields). |
| Helpers | `build.os()`, `build.arch()`, `build.env(key [, def])`, `build.out(target)`, `build.manifest_dir()`, `build.cfire_bin()`. |

### CLI Command Reference

| Command | Key Flags | Purpose |
| :--- | :--- | :--- |
| `init` / `new <dir>` | `--template cli\|tako\|webui`, `--force` | Scaffold a project. |
| `run [target\|file.cf]` | `--web`, `--ios`, `--ios-device`, `--device`, `--backend`, `--contracts`, `--timeout`, `--mem-limit`, `--sanitize`, `--sign`, `--expect-alive`, `--screenshot` | Build and run native, WASM, iOS Simulator, or physical iOS device apps. |
| `build [target\|file.cf]` | `-o`, `--target wasm\|ios-sim\|ios\|<triple>`, `--backend auto\|c\|llvm\|cpp`, `--explain-backend`, `--contracts`, `--portable`, `--static`, `--universal`, `--ipa`, `--sign`, `--sign-identifier`, `--macos-min`, `--ios-min`, `--member`, `--no-shard`, `--no-cache` | Compile optimized binary, macOS/iOS `.app`/`.ipa`, or WebAssembly bundle. |
| `check [path]` | `--json`, `--fix`, `--verify-cpp` | Type, intent, loan, contract & header check. |
| `verify [path]` | `--bv`, `--solver auto\|z3\|cvc5`, `--timeout-ms`, `--filter`, `--no-cache`, `--json` | Static SMT verification of contracts (default-on `cast-range` & `overflow` VCs). |
| `test [target\|path]` | `--contracts`, `--release`, `--debug`, `--sanitize`, `--changed`, `--no-cache`, `--no-bin-cache`, `--fuzz`, `--fuzz-runs`, `--seed`, `--bench-time`, `--filter`, `--arg k=v`, `--timeout`, `--mem-limit`, `--json` | Run `test`, `[auto] contract:`, `fuzz`, doc-tests, and JSON round-trip checks. |
| `bench [target\|path]` | `--json`, `--filter`, `--arg k=v`, `--bench-time`, `--timeout`, `--mem-limit` | Run statistical `bench` micro-benchmarks. |
| `fix [path]` | `--dry-run`, `--json`, `--only <codes>` | Apply auto-fixes (missing imports, `mut`, `match` arms, retired APIs). |
| `task [name]` | `--list`, `--dry-run`, `--force` | Run declarative `build.Task` targets in topological order. |
| `clean [path]` | `--cache`, `--all`, `--dry-run`, `--json`, `--member` | Remove project `.cfire/`/outputs (and user cache with `--cache`). |
| `eval <code\|-e expr>` | `-e` | Compile and run a one-shot snippet. |
| `serve [path]` | `--port`, `--no-open` | Serve WASM assets with COOP/COEP headers. |
| `fmt [path]` | `--check`, `--member` | Format `.cf` files canonically. |
| `refactor rename <loc> <new>` | `--diff`, `--apply`, `--json` | Workspace-wide semantic rename. |
| `inspect <target>` / `outline` | `--json` | Query stdlib/diagnostics/C headers or dump token-compressed AST outline. |
| `emit-ir` / `emit-cpp` / `eject` | `--stage=hir\|3a\|3b\|3c\|mir\|mono\|llvm`, `--backend=auto\|c\|cpp` | Dump HIR/MIR/LLVM IR, C++23 source, or export standalone CMake project. |
| `demangle` (`symbolize`) | `--bin <exe>`, `--load-addr`, `--project-root` | Demangle crash symbols and map DWARF offsets to `.cf` `file:line`. |
| `vendor` / `config` / `install` | `--user`, `--prefix`, `--portable`; `list\|get\|set\|unset` | Offline dep vendoring, `~/.cfire/config.json`, and self-relocating install. |
| `doctor` / `setup` / `upgrade` | `--json`; `--yes`, `--wasm`; `--check`, `--version`, `--force` | Environment check, native dep setup, SHA-256 verified self-update. |
| `doc` / `lsp` / `mcp` / `ide` | `--check`, `--llm`; `--setup`, `--print-config`; `--all`, `--status`, `--global` | Docs sync, LSP daemon, MCP server, and editor setup. |

---

# Part II: Core Language & Safety

## Chapter 4: Primitives, Collections & Control Flow

### Bindings, Scalar Types & Numeric Conversions
1. **Immutable by default (`:=`)**: `count := 42` binds an immutable `i64`; opt into mutation with `mut`.
2. **Explicit conversions (`i32(x)`, `f64(x)`)**: Narrowing never happens silently.
3. **String interpolation**: Double-quoted strings interpolate `{expr}` and format specs (`"{scaled:.2f}"`, `"{mask:04x}"`). Escape braces with `\{`/`\}` (double braces `{{`/`}}` are rejected: `cfire/INVALID-INTERPOLATION`); backtick strings (`` `...` ``) are raw literals.

```cfire
package main

MAX_RETRIES: i32 = 5

fn main() {
    // 1. Immutable inferred bindings (lower to 'const' in C++23)
    count := 42                  // inferred as i64
    ratio := 3.14159             // inferred as f64
    mask := 0xFF_00              // hex literal with digit separator
    raw_sql := `SELECT id, email FROM users WHERE active = 1`

    // 2. Mutable bindings require 'mut'
    mut accumulator: i64 = 0
    accumulator += count
    accumulator <<= 1

    // 3. Constructor-style numeric conversions & native string interpolation
    scaled := f64(accumulator) * ratio
    pixel_x := f32(count) * 1.5
    low_byte := u8(mask & 0xFF)

    summary := "retries={MAX_RETRIES} acc={accumulator}"
    println("{} scaled={:.2f} px={:.1f} byte={} mask=0x{:x} sql_len={}",
        summary, scaled, pixel_x, low_byte, mask, raw_sql.length())
}
```
```text
# Output:
retries=5 acc=84 scaled=263.89 px=63.0 byte=0 mask=0xff00 sql_len=44
```

#### Scalar Types & Conversion Constructors

| `cfire` Type | Cast | Representation | Zero | C++23 Type |
| :--- | :--- | :--- | :---: | :--- |
| `i8`, `i16`, `i32`, `i64` | `i8(x)`..`i64(x)` | Signed ints (`i64` default literal) | `0` | `std::int8_t`..`std::int64_t` |
| `u8` / `byte` | `u8(x)`, `byte(x)` | 8-bit unsigned (`0..255`) | `0` | `std::uint8_t` |
| `u16`, `u32`, `u64` | `u16(x)`..`u64(x)` | Unsigned 16/32/64-bit ints | `0` | `std::uint16_t`..`std::uint64_t` |
| `usize`, `isize` | `usize(x)`, `isize(x)` | Pointer-sized unsigned / signed | `0` | `std::size_t`, `std::ptrdiff_t` |
| `f32`, `f64` | `f32(x)`, `f64(x)` | IEEE-754 float (`f64` default) | `0.0` | `float`, `double` |
| `bool` | `bool(x)` | `true` / `false` | `false` | `bool` |
| `str` | `"{x}"` / `str(x)` | Owned UTF-8 (`s[a..b]` is a view) | `""` | `std::string` |

Only lossless widenings are implicit (`u8→i32`, `i32→i64`, `u32→i64`). Narrowing or sign flips require `i32(x)`/`u32(x)` (checked panic on overflow; use `.wrapping_as[T]()`, `.saturating_as[T]()`, or `.try_as[T]()` for explicit semantics). Literals adopt the target/peer type and are range-checked (`cfire/LITERAL-OUT-OF-RANGE`).

### Slices (`[]T`), Arrays (`[N]T`) & `core:collections`
Slices (`[]T`) and fixed arrays (`[N]T`) are built in. Associative/ordered containers (`Map`, `Set`, `SortedMap`, `SortedSet`, `Deque`, `PriorityQueue`, `MinQueue`) live in `core:collections` and construct via `make(...)`:

```cfire
package main

import "core:collections"

fn main() {
    // 1. Dynamic Slice ([]i32 -> std::vector<int32_t>)
    mut scores: []i32 = [98, 84]
    scores.push(91)
    top_two := scores[0..2]

    // 2. Fixed-Size Stack Array ([3]f64 -> std::array<double, 3>)
    weights: [3]f64 = [1.0, 2.5, 0.75]

    // 3. Hash Map (collections.Map[str, i32])
    mut ports := make(collections.Map[str, i32])
    ports["http"] = 8080
    ports["https"] = 8443

    // Safe lookup: .get(key) returns V? without inserting a default key!
    http_port := ports.get("http") or 80
    smtp_port := ports.get("smtp") or 25
    println("top_two={} weight0={} http={} smtp={} has_tls={}",
        top_two.length(), weights[0], http_port, smtp_port, ports.contains("https"))
}
```
```text
# Output:
top_two=2 weight0=1 http=8080 smtp=25 has_tls=true
```

> [!TIP]
> `ports["missing"]` panics on reads (writes insert/update). Use `ports.get("missing") or default` for non-panicking `V?` lookup, and `ports.entries()` for `[]MapEntry[K, V]`.

- **Bounds & indexing**: Constant OOB/negative indices fail at compile time (`cfire/INDEX-OUT-OF-BOUNDS`); runtime indexing is checked. Any integer type indexes. `.length()` and `.index_of()` return signed `i64`.
- **Mixed-sign safety**: Mixed signed/unsigned arithmetic and tautological unsigned `< 0` comparisons are rejected statically; cross-sign comparisons compare true values.
- **Derived traits**: Tuples, pure value structs, and enums derive `==`, hashing (for `Map`/`Set`), and formatting (honoring custom `fn (x: T) to_string() -> str`). Ordered collections (`SortedSet`, `SortedMap`, `PriorityQueue`, `MinQueue`) take `by:` or `less:` for structs.

### Unified `for` Loops, Ranges & Conditionals
One `for` keyword covers ranges (`0..n`, `1..=n`), collections, channels, and `while`-style conditions:

```cfire
package main

fn main() {
    // 1. Half-open range (0..5 iterates 0, 1, 2, 3, 4)
    mut sum_exclusive: i64 = 0
    for i in 0..5 {
        sum_exclusive += i
    }

    // 2. Inclusive range (1..=5 iterates 1, 2, 3, 4, 5)
    mut sum_inclusive: i64 = 0
    for i in 1..=5 {
        if i == 3 {
            continue
        }
        sum_inclusive += i
    }

    // 3. Collection iteration over []T, [N]T, str, or Channel[T]
    items: []str = ["alpha", "beta", "gamma"]
    mut joined := ""
    for item in items {
        if !joined.is_empty() {
            joined = joined + ","
        }
        joined = joined + item
    }

    // 4. Conditional (while-style) loop
    mut countdown := 3
    for countdown > 0 {
        if countdown == 1 {
            break
        }
        countdown -= 1
    }

    println("excl={} incl={} items={} countdown={}",
        sum_exclusive, sum_inclusive, joined, countdown)
}
```
```text
# Output:
excl=10 incl=12 items=alpha,beta,gamma countdown=1
```

#### `if` as a Value, Indexed Loops & Map Entries
`if c { a } else { b }` is also an expression. The `else` branch is required, and both branches must have the same type (a bare number adapts to the other branch's numeric type). `for i, x in xs` visits each index with its element, and `for k, v in m` visits each map entry once. Map iteration order is unspecified.

```cfire
package main

import "core:collections"

fn main() {
    temps: []i64 = [12, -3, 25]
    mut labels: []str = []
    for i, t in temps {
        kind := if t < 0 { "freezing" } else if t < 20 { "mild" } else { "hot" }
        labels.push("{i}:{kind}")
    }

    mut stock := make(collections.Map[str, i64])
    stock.insert("apples", 3)
    stock.insert("pears", 5)
    mut total: i64 = 0
    for entry in stock.entries() {
        total += if entry.key.starts_with("a") { entry.value * 2 } else { entry.value }
    }
    println("{} total={}", str.join(labels, " "), total)
}
```
```text
# Output:
0:mild 1:freezing 2:hot total=11
```

### Heap Ownership (`own[T]`, `shared[T]`) — No Raw Pointers

| Type | Constructor | Semantics | C++23 |
| :--- | :--- | :--- | :--- |
| `own[T]` | `make(own[T], val)` | Unique move-only RAII ownership | `std::unique_ptr<T>` |
| `shared[T]` | `make(shared[T], val)` | Atomic ref-counted shared ownership | `std::shared_ptr<T>` |

Raw pointers (`*T`, `&x`, `*p`) and `&T` references are banned in `.cf` (`cfire/RAW-POINTER`, `cfire/REFERENCE-TYPE`):
- **Read without copying**: parameters are read-only views by default (`s[a..b]`, `s.bytes()[a..b]`); use `mut` to mutate. Views auto-copy when returned or assigned to an owned binding.
- **Element reference**: store an index (`cursor := 2; xs[cursor] += 1`).
- **Parallel writes**: return values from `async.scope`, or capture `|mut xs[i]|` (Chapter 10).
- **Locked access**: `guard.value` on `sync.MutexGuard[T]` (Chapter 10).
- **C/C++ boundaries**: `[]T`/`str` auto-coerce to buffer pointers; `own[T]` crosses via `.release()` / `own[T].from_raw(p)` (Chapter 11).

```cfire
package main

type Packet struct {
    sequence: i64
    payload:  str
}

fn main() {
    // 1. Unique heap ownership (std::unique_ptr<Packet>)
    unique_pkt := make(own[Packet], Packet{sequence: 1, payload: "SYN"})

    // 2. Shared reference-counted ownership (std::shared_ptr<Packet>)
    shared_pkt := make(shared[Packet], Packet{sequence: 2, payload: "ACK"})
    shared_clone := shared_pkt

    // 3. An index where C++ would keep a pointer into the buffer
    mut vals: []i32 = [10, 20]
    mut cursor := 0
    vals[cursor] += 5
    cursor = 1
    vals[cursor] = 99

    println("seq1={} seq2={} a={} b={}",
        unique_pkt.sequence, shared_clone.sequence, vals[0], vals[1])
}
```
```text
# Output:
seq1=1 seq2=2 a=15 b=99
```

---

## Chapter 5: Functions, Call-Site Intent & Loan Safety

### Call-Site `mut` & `move` Intent
Parameters are immutable views by default (`str` and `[]T` pass zero-copy; copies occur only when stored or returned). Mutation and ownership transfer must be marked at **both** declaration and call site:

| Modifier | Default | Call Site | Lowering |
| :--- | :---: | :--- | :--- |
| *(none)* | **Yes** | `f(x)` | Read-only value / `const T&` / view |
| `mut` | No | `f(mut x)` | `T&`; caller binding must be `mut` |
| `move` | No | `f(move x)` | Ownership transfer; invalidates `x` in caller |

```cfire
package main

type Buffer struct {
    Entries: []str
}

// 1. Immutable reference (default): read-only borrow (const Buffer&)
fn entry_count(buf: Buffer) -> i64 {
    return buf.Entries.length()
}

// 2. 'mut' and 'move' intents: mutates 'buf' in place and consumes 'msg'
fn append_entry(prefix: str, mut buf: Buffer, move msg: str) -> i64 {
    formatted := "[{prefix}] {msg}"
    buf.Entries.push(move formatted)
    return buf.Entries.length()
}

// 3. Multi-return tuple: returns count, success flag, and first entry
fn summarize(buf: Buffer) -> (i64, bool, str) {
    if buf.Entries.length() > 0 {
        return (buf.Entries.length(), true, buf.Entries[0])
    }
    return (0, false, "<empty>")
}

fn main() {
    mut log := Buffer{}
    payload := "handshake verified"

    // Call site documents that 'log' is mutated and 'payload' is moved:
    _ = append_entry("NET", mut log, move payload)

    (total, ok, head) := summarize(log)
    println("count={} total={} ok={} head={}", entry_count(log), total, ok, head)
}
```
```text
# Output:
count=1 total=1 ok=true head=[NET] handshake verified
```

> [!TIP]
> Missing `mut` at a call site triggers `cfire/MUT-CALLSITE`; `cfire fix` inserts it automatically.

### Closures, Trailing Blocks & Generics
When the last parameter is `fn(...)`, pass a trailing block `|arg| { ... }`:

```cfire
package main

fn for_each_above(items: []i32, threshold: i32, visit: fn(i32)) {
    for x in items {
        if x >= threshold {
            visit(x)
        }
    }
}

fn main() {
    mut total: i32 = 0
    scores: []i32 = [10, 50, 25, 80]

    // Generic function + trailing closure syntax
    for_each_above(scores, 30) |score| {
        total += score
    }

    // Expression-bodied closures (`|params| expr`) for concise callbacks
    desc := scores.sorted_by(|a, b| a > b)
    println("filtered_sum={} top={}", total, desc[0])
}
```
```text
# Output:
filtered_sum=130 top=80
```

Single-expression closures omit braces (`|a, b| a > b`, `|| 42`). Explicit `-> Ret` closures and trailing blocks require `{ ... }` with `return`. Generics (`[T]`) monomorphize with zero boxing.

### Lexical Loan Tracking (No `'a` Annotations)
`cfire` tracks slice/string views (`s[a..b]`, `xs[a..b]`) and active `for` loops lexically:

```cfire
package main

fn main() {
    mut nums: []i32 = [10, 20, 30]

    // 1. Taking a view records an active loan on 'nums'
    view := nums[0..2]
    println("first_in_view={}", view[0])

    // 2. Because 'view' is never read again after line 9, its loan ends!
    //    Mutating 'nums' here is 100% safe and accepted:
    nums.push(40)
    println("new_len={}", nums.length())
}
```

Reading `view[0]` after `nums.push(40)` fails with `cfire/USE-AFTER-FREE`; mutating `nums` inside `for x in nums` fails with `cfire/ITERATOR-INVALIDATION`.

#### Intent & Loan Rules Summary

| Diagnostic | Cause | Fix |
| :--- | :--- | :--- |
| `cfire/MUT-CALLSITE` | Missing `mut` at call site | Write `f(mut x)` (or `cfire fix`) |
| `cfire/MOVE-CALLSITE` | Missing `move` at call site | Write `f(move x)` |
| `cfire/IMMUTABLE-MUT-ARG` | Immutable binding passed to `mut` param | Declare `mut x := ...` |
| `cfire/MUT-RECEIVER` | `mut` method on immutable receiver | Declare `mut s := ...` |
| `cfire/MUT-ALIAS` | Same variable passed twice with `mut` | Pass distinct variables |
| `cfire/USE-AFTER-MOVE` | Use after `move x` | Read before move or borrow `mut` |
| `cfire/USE-AFTER-FREE` | Reading view after owner mutation | Finish reading before mutating, or re-slice |
| `cfire/RAW-POINTER` / `REFERENCE-TYPE` | `*T`, `&x`, `*p`, `&T` outside interop | Use views, `mut`, indices, `own`/`shared`, or `import c` |
| `cfire/ITERATOR-INVALIDATION` | Mutating collection during `for x in col` | Collect changes and apply after loop |

---

## Chapter 6: Structs, Tags, Enums & Interfaces

### Structs, Defaults & Receiver Methods
Structs support default field values, named construction in any order, read-only receivers (`fn (e: T)`), and mutable receivers (`fn (mut e: T)`):

```cfire
package main

type Endpoint struct {
    Host:       str  = "127.0.0.1"
    Port:       u16  = 8080
    TlsEnabled: bool = false
    Requests:   i64  = 0
}

// 1. Read-only receiver: borrows 'e' as 'const Endpoint&'
fn (e: Endpoint) scheme() -> str {
    if e.TlsEnabled {
        return "https"
    }
    return "http"
}

// 2. Mutable receiver: mutates 'e' in place ('Endpoint&')
fn (mut e: Endpoint) record_hit(count: i64) {
    e.Requests += count
}

fn main() {
    default_ep := Endpoint{}
    mut prod_ep := Endpoint{Host: "api.cfire.dev", Port: 443, TlsEnabled: true}
    prod_ep.record_hit(42)

    println("default={}://{}:{} prod={}://{}:{} hits={}",
        default_ep.scheme(), default_ep.Host, default_ep.Port,
        prod_ep.scheme(), prod_ep.Host, prod_ep.Port, prod_ep.Requests)
}
```
```text
# Output:
default=http://127.0.0.1:8080 prod=https://api.cfire.dev:443 hits=42
```

### Compile-Time Struct Tags (`json`, `sql`, `cli`, `desc`, `validate`)
Struct fields carry backtick tags reflected at compile time (untagged fields reflect by name):

| Tag | Consumers | Example & Effect |
| :--- | :--- | :--- |
| `json` | `core:json`, `ext:webui`, `ext:ai` | `` `json:"user_id"` `` — maps JSON key |
| `sql` | `ext:db/sqlite` | `` `sql:"user_id"` `` — maps SQLite column |
| `cli`, `env`, `default` | `core:cli` | `` `cli:"--port,-p" env:"PORT" default:"8080"` `` — binds flags/env/defaults |
| `desc` | `core:cli`, `ext:ai` | `` `desc:"Listen port"` `` — `--help` text & JSON Schema `description` |
| `validate` | `core:json`, `ext:ai` | `` `validate:"min=1,max=5"` `` — JSON Schema + runtime bounds (`min`, `max`, `min_len`, `max_len`, `non_empty`, `oneof=a\|b`) |

```cfire
package main

import "core:json"

type UserRecord struct {
    Id:     i64  `json:"id"     sql:"id"     desc:"Unique user identifier"`
    Email:  str  `json:"email"  sql:"email"  desc:"Verified email address"`
    Active: bool `json:"active" sql:"active" desc:"Account status"`
}

fn main() {
    u := UserRecord{Id: 7, Email: "dev@cfire.io", Active: true}
    payload := json.stringify(u)
    schema := json.schema[UserRecord]()
    println("json={}", payload)
    println("has_desc={}", schema.contains("Unique user identifier"))
}
```
```text
# Output:
json={"id":7,"email":"dev@cfire.io","active":true}
has_desc=true
```

### Generic Structs & Algebraic Enums
Structs and enums accept type parameters and optional constraints (`[T]` or `[T: Constraint]`):

```cfire
package main

type Box[T] struct {
    Item: T
}

type Outcome[T, E] enum {
    Success(T),
    Failure(E),
}

fn main() {
    b := Box[str]{Item: "hello generic world"}
    res := Outcome[i32, str]::Success(42)
    println("boxed={} ok={}", b.Item, match res {
        Outcome::Success(val) => val,
        Outcome::Failure(err) => -1,
    })
}
```

### Enums, Patterns, Guards & Exhaustive `match`
`match` handles enums (with typed payloads), integers, strings, slices, `T?` (`Some`/`none`), and `T!` (`Ok`/`Err`):
- **Exhaustiveness** (`cfire/NON-EXHAUSTIVE-MATCH`) and **reachability** (`cfire/UNREACHABLE-MATCH-ARM`) are checked at compile time.
- **Or-patterns** (`"GET" | "HEAD" =>`), **range patterns** (`0..10`, `10..=20`), and **slice patterns** (`[]`, `[only]`, `[h, ..mid, last]`).
- **Guards** (`Pattern if cond =>`): bindings are in scope inside `cond`; guarded arms do not satisfy exhaustiveness alone.
- Clusters of 3+ prefixed integer constants warn `cfire/PREFER-ENUM` with an LSP quick-fix to convert to an `enum`.

```cfire
package main

type HttpMethod enum {
    Get,
    Post,
    Put,
    Delete,
}

fn is_idempotent(m: HttpMethod) -> bool {
    return match m {
        HttpMethod::Get | HttpMethod::Put | HttpMethod::Delete => true,
        HttpMethod::Post                                       => false,
    }
}

fn route(path: str) -> str {
    return match path {
        "/" | "/index" | "/home" => "landing",
        "/about"                 => "about",
        _                        => "404",
    }
}
```

```cfire
package main

type Event enum {
    Connected(str),
    Data([]byte),
    Resize(i32, i32),
    Disconnected(i32),
}

fn describe_event(e: Event) -> str {
    return match e {
        Event::Resize(w, h) if w == h => "square:{w}x{h}",
        Event::Connected(addr)        => "connected:" + addr,
        Event::Data(payload)          => "bytes:{payload.length()}",
        Event::Resize(w, h)           => "resize:{w}x{h}",
        Event::Disconnected(code)     => "closed:{code}",
    }
}

fn classify_path(segments: []str) -> str {
    match segments {
        []                   => { return "root" }
        [only]               => { return "single:" + only }
        [first, ..mid, last] => { return "{first}->..({mid.length()})..->{last}" }
    }
    return "unreachable"
}

fn main() {
    ev := Event::Resize(1920, 1080)
    parts: []str = ["api", "v1", "users", "profile"]
    println("event={} route={}", describe_event(ev), classify_path(parts))
}
```
```text
# Output:
event=resize:1920x1080 route=api->..(2)..->profile
```

Range patterns, guarded pattern bindings, optional `Some`/`none` arms, and fallible `Ok`/`Err` arms compose seamlessly:

```cfire
package main

fn bucket(score: i64) -> str {
    return match score {
        0..60   => "retry",
        60..=89 => "pass",
        90..=100 => "honors",
        n if n < 0 => "invalid",
        _       => "bonus",
    }
}

fn describe_opt(v: i64?) -> str {
    return match v {
        Some(n) if n > 10 => "high:{n}",
        Some(n)           => "low:{n}",
        none              => "none",
    }
}

fn positive_ratio(num: i64, den: i64) -> i64! {
    if den == 0 {
        return error("zero divisor")
    }
    return num / den
}

fn main() {
    res: i64! = positive_ratio(20, 4)
    res_msg := match res {
        Ok(q)  => "ok:{q}",
        Err(e) => "err:{e.message()}",
    }
    opt: i64? = 42
    println("{} {} {}", bucket(95), describe_opt(opt), res_msg)
}
```
```text
# Output:
honors high:42 ok:5
```

### Structural Interfaces
Interfaces are structural (no `implements` keyword) and lower to zero-overhead C++20 `concept` constraints:

```cfire
package main

type Measurable interface {
    fn weight_kg() -> f64
}

type Crate struct {
    Items:    i32
    UnitMass: f64
}

fn (c: Crate) weight_kg() -> f64 {
    return f64(c.Items) * c.UnitMass
}

fn shipping_cost[T: Measurable](parcel: T, rate_per_kg: f64) -> f64 {
    return parcel.weight_kg() * rate_per_kg
}

fn main() {
    box := Crate{Items: 8, UnitMass: 2.5}
    println("total_cost=${:.2f}", shipping_cost(box, 1.75))
}
```
```text
# Output:
total_cost=$35.00
```

---

## Chapter 7: Error Handling, Optionals, Null Safety & Defer

### Separating Errors (`T!`) from Absence (`T?`)
No exceptions or null pointers. Errors and optional values are flat value types:

| Type | Meaning | Construct | Handle |
| :--- | :--- | :--- | :--- |
| `T!` / `void!` | Fallible result (`cfire::Error`) | `val` / `return error("msg")` | `try expr`, `expr or default`, `expr or err { ... return }` |
| `T?` | Optional value | `val` / `none` | `expr or default`, `if x := opt`, `if opt != none` |

### `try`, Error Traces & `or`
`try expr` records the `.cf` frame (`file`, `line`, `fn`), runs active `defer` blocks LIFO, and returns the error. Unhandled errors print `err.trace()` (`err.message()` stays clean). Use `or` for inline defaults or diverging recovery blocks:

```cfire
package main


fn parse_port(raw: str) -> u16! {
    cleaned := raw.trim()
    if cleaned.is_empty() {
        return error("port string is empty")
    }
    if cleaned == "8080" {
        return u16(8080)
    }
    if cleaned == "443" {
        return u16(443)
    }
    return error("unsupported port: " + cleaned)
}

fn lookup_limit(tier: str) -> i64? {
    if tier == "pro" { return 10000 }
    if tier == "free" { return 100 }
    return none
}

fn build_endpoint(host: str, raw_port: str) -> str! {
    // 'try' unwraps u16 on success or immediately returns the Error to the caller
    port := try parse_port(raw_port)
    return "{host}:{port}"
}

fn compute_quota(tier: str, raw_port: str) -> i64 {
    // Form 1: Inline default value on an optional (T?)
    base := lookup_limit(tier) or 50

    // Form 2: Diverging recovery block on a fallible (T!) with bound 'err'
    port := parse_port(raw_port) or err {
        println("warn: recovering from invalid port ({})", err.message())
        return base
    }

    return base + i64(port)
}

fn main() {
    ep := build_endpoint("127.0.0.1", " 8080 ") or "0.0.0.0:80"
    q1 := compute_quota("pro", "443")
    q2 := compute_quota("guest", "bad")
    println("ep={} q1={} q2={}", ep, q1, q2)
}
```
```text
# Output:
warn: recovering from invalid port (unsupported port: bad)
ep=127.0.0.1:8080 q1=10443 q2=50
```

> [!IMPORTANT]
> **Divergence rule (`cfire/NON-DIVERGING-OR-BLOCK`)**: In `x := fallible() or err { ... }`, the block must exit via `return`, `break`, `continue`, `panic(...)`, or `exit(...)`.

### No Null Values: Absence Is `T?`
Accessing a `T?` without unwrapping fails with `cfire/UNWRAPPED-OPTIONAL` or `cfire/NULL-DEREF` until narrowed (`if x := opt`, `if opt != none`, early `return`, `assert(opt != none)`):

```cfire
package main

type Session struct {
    id: i32
}

fn find_session(id: i32) -> Session? {
    if id == 42 {
        return Session{id: 42}
    }
    return none
}

fn session_id(id: i32) -> i32 {
    // Error if uncommented: [cfire/UNWRAPPED-OPTIONAL] the session may be absent
    // return find_session(id).id
    if s := find_session(id) {
        return s.id
    }
    return -1
}

fn main() {
    println("active={} empty={}", session_id(42), session_id(7))
}
```
```text
# Output:
active=42 empty=-1
```

### Choosing `T!` vs `T?` & Bridging
- **`T!`**: Parsing (`i64.parse`, `json.parse[T]`, `csv.parse`, `cli.parse[T]`), decoders, regex compile, and I/O (no `try_parse` twins).
- **`T?`**: Valid absence — lookups (`m.get`, `os.getenv`), searches (`index_of`), pops (`xs.pop()`).
- **Bridge**: `opt.or_error(msg, code = 0) -> T!` (lazy message); `res.ignore_error() -> T?` (non-`void` only). Raw C++ `.has_value()` / `.value()` / `.value_or()` / `.error()` are rejected (`cfire/UNKNOWN-METHOD`).

```cfire
package main

import "core:os"

fn load_port(env_name: str, cli_raw: str) -> i32! {
    if cli_raw != "" {
        return try i32.parse(cli_raw)
    }
    raw := try os.getenv(env_name).or_error("missing port environment variable")
    return try i32.parse(raw)
}

fn main() {
    os.setenv("GUIDE_DEMO_PORT", "8080")
    from_env := load_port("GUIDE_DEMO_PORT", "") or -1
    bad_optional := i32.parse("not-a-number").ignore_error() or 3000
    println("env={} fallback={}", from_env, bad_optional)
}
```
```text
# Output:
env=8080 fallback=3000
```

### Deterministic Cleanup with `defer`
`defer stmt` and `defer { ... }` run LIFO on block exit, early `return`, or `try` error propagation (`return` inside `defer` is rejected: `cfire/RETURN-IN-DEFER`):

```cfire
package main

import "core:fs"
import "ext:db/sqlite"

fn export_snapshot(db_path: str, log_path: str) -> void! {
    mut db := try sqlite.open(db_path)
    defer db.close() // Registered 1st -> Executes 2nd (LIFO)

    mut log_file := try fs.open(log_path, fs.OpenMode::Write)
    defer {
        _ = log_file.flush()
        log_file.close() // Registered 2nd -> Executes 1st (LIFO)
    }

    try db.exec("CREATE TABLE IF NOT EXISTS events (id INT, name TEXT)")
    try db.exec("INSERT INTO events VALUES (1, 'boot')")
    _ = try log_file.write_text("snapshot_ok\n")
}

fn main() {
    export_snapshot(":memory:", "/tmp/cfire_guide_defer.log") or err {
        println("export failed: {}", err.message())
        return
    }
    text := try fs.read_text("/tmp/cfire_guide_defer.log")
    _ = fs.remove("/tmp/cfire_guide_defer.log")
    print("{}", text)
}
```
```text
# Output:
snapshot_ok
```

---

# Part III: Core Stdlib & Concurrency

## Chapter 8: Strings, Buffers, Unicode, Regex & Containers

### UTF-8 Strings, Unicode `char` Scalars & Regular Expressions
`str` is owned UTF-8, indexed by Unicode scalar values (`char`): `s.length()` returns scalar count (`i64`), `s[i]` yields `char`, `s[a..b]` is a zero-copy view, and `for ch in s` streams `char`s. Use single quotes for `char` (`'L'`, `'🦀'`, `'\u{1F980}'`) and `b'L'` for ASCII `byte` (`u8`). Call `s.bytes()` for an $O(1)$ raw `[]byte` view (`str.from_utf8(bs)` / `str.from_utf8_lossy(bs)` convert back):

| Module | Function / Method | Signature | What It Does |
| :--- | :--- | :--- | :--- |
| builtin | `s.split(sep)` / `s.split_n(sep, n)` / `s.lines()` / `str.join(items, sep = "")` | `fn(sep: str) -> []str` / `fn(Seq[T], str) -> str where T: Formattable` | Splits `s` on `sep` (or newlines), or formats any `Formattable` slice/array/`SeqView[T]` into one `str` (honoring `to_string() -> str`). |
| builtin | `s.trim()` / `trim_start()` / `trim_end()` | `fn() -> str` | View without leading and/or trailing ASCII whitespace (`' '`, `'\t'`, `'\n'`, `'\r'`); loan-tracked like `s[a..b]`. |
| builtin | `s.strip_prefix(p)` / `strip_suffix(p)` | `fn(p: str) -> str?` | View after the prefix / before the suffix, or `none` when it is absent. |
| builtin | `s.replace(from, to)` / `replace_all(from, to)` / `replace_range(a, b, repl)` | `-> str` / `fn(a: i64, b: i64, repl: str)` | Copy with first / all matches replaced, or in-place code-point range replacement on `mut` `str`. |
| builtin | `s.starts_with(p)` / `ends_with(p)` / `contains(p)` | `fn(p: str) -> bool` / `contains(str \| char)` | Prefix, suffix, and substring/character containment checks. |
| builtin | `s.index_of(sub)` / `last_index_of(sub)` | `fn(sub: str \| char) -> i64?` | The 0-based code-point offset of `sub` or `ch`, or `none` when absent (no `-1` sentinels). |
| builtin | `s.to_upper()` / `to_lower()` / `repeat(n)` | `fn() -> str` / `fn(n: i64) -> str` | ASCII case conversion and `n`-fold repetition. |
| builtin | `s.chars()` / `s.bytes()` / `str.from_utf8(bs)` / `str.from_bytes_unchecked(bs)` | `-> []char` / `-> []byte` / `-> str!` / `-> str` | Unicode scalar slice, $O(1)$ zero-copy raw byte view, validated byte-slice conversion (`from_utf8_lossy` for lossy), and unchecked raw-byte conversion for binary payloads (e.g. WAV via `http.Response.bytes`). |
| builtin | `embed_str(path)` / `embed_bytes(path)` | `-> str` / `-> []byte` | Compile-time asset embedding from a string-literal path relative to the source file (invalidates `cfire test` cache on file change). |
| builtin | `char.from_u32(n)` / `ch.len_utf8()` / `ch.is_digit()` | `fn(n: u32) -> char?` / `-> i64` / `-> bool` | Checked code-point construction, UTF-8 width, and ASCII/whitespace character predicates. |
| builtin | `i32.parse(s)` / `f64.parse(s)` / `bool.parse(s)` | `fn(s: str) -> T!` | Parses a whole literal of the target type; returns an `Error` on empty, invalid, or out-of-range input. |
| `core:unicode` | `unicode.is_valid_utf8` / `rune_count` | `fn(s: str) -> bool` / `fn(s: str) -> usize` | Validates RFC 3629 UTF-8 byte sequences (`s.length()` is preferred for everyday scalar counts). |
| `core:unicode` | `unicode.runes` / `encode_rune` | `fn(s: str) -> []u32` / `fn(r: u32) -> str` | Raw `u32` codepoint helpers (prefer `s.chars()` and `str(ch)`). |
| `core:unicode` | `unicode.to_lower` / `to_upper` | `fn(s: str) -> str` | Full Unicode case folding across Latin, Greek, and Cyrillic scripts. |
| `core:unicode` | `unicode.is_letter` / `is_digit` / `is_space` | `fn(r: u32) -> bool` | Unicode general category classification predicates on a 32-bit code point. |
| `core:regex` | `regex.compile` | `fn(pattern: str) -> Regex!` | Compiles an ECMAScript regular expression (`std::regex`), returning an error on invalid syntax. |
| `core:regex` | `regex.is_match` / `find` / `find_all` | `fn(pat: str, text: str) -> bool!` / `str?!` / `[]str!` | One-shot forms: tests for a match, or extracts the first or all non-overlapping matches. |
| `core:regex` | `re.is_match(text)` / `re.find(text)` / `re.find_all(text)` | `-> bool` / `-> str?` / `-> []str` | The same on a compiled `Regex` from `regex.compile`, for patterns used in a loop. |
| `core:regex` | `regex.replace_all` | `fn(pat: str, text: str, replacement: str) -> str!` | Replaces every match of `pat` in `text` with `replacement`. |

```cfire
package main

import "core:regex"
import "core:unicode"

fn main() -> void! {
    raw := "  node_01, node_02, node_03  "
    parts := raw.trim().split(", ")
    joined := str.join(parts, "|")

    banner := "cfire 🔥"
    chars := banner.chars()

    cleaned := try regex.replace_all(`[0-9]+`, joined, "#")
    println("joined={} chars={} bytes={} regex={}",
        joined, banner.length(), banner.bytes().length(), cleaned)
    println("last={} last_cp=U+{:X} valid_utf8={}",
        chars[chars.length() - 1], u32(banner[banner.length() - 1]), unicode.is_valid_utf8(banner))
}
```
```text
# Output:
joined=node_01|node_02|node_03 chars=7 bytes=10 regex=node_#|node_#|node_#
last=🔥 last_cp=U+1F525 valid_utf8=true
```

Here is a small line parser in that style: slices go straight into `parse`, a helper takes `str`, and a `char` literal compares with `line[0]`:

```cfire
package main

fn amount(s: str) -> i64 {
    return i64.parse(s.trim()) or 0
}

fn main() {
    lines := ["L68", "R48", " L5"]
    mut dial: i64 = 50
    for raw in lines {
        line := raw.trim()
        if line[0] == 'L' {
            dial = (dial - amount(line[1..])).rem_euclid(100)
        } else {
            dial = (dial + amount(line[1..])).rem_euclid(100)
        }
    }
    println("dial={}", dial)
}
```
```text
# Output:
dial=25
```

### Zero-Copy Byte Access & Bounds Checks
Slices of `str` or `[]T` are zero-copy views; at `import c`/`import cpp` calls they pass as buffer pointers directly (Chapter 11):

| Expression | Receiver | Result | Behavior |
| :--- | :--- | :--- | :--- |
| `s.bytes()` | `str` | `[]byte` | $O(1)$ zero-copy byte slice view (`std::span<const uint8_t>`) of `s`'s UTF-8 octets. |
| `s[a..b]` | `str` | `str` view | A zero-copy view of code points `a..b` (a `cfire::str_ref`). |
| `xs[a..b]` | `[]T` | `[]T` view | A zero-copy view of elements `a..b` (a `std::span<T>`). |
| `c_fn(xs)` / `c_fn(s)` | `[]T` / `str` | `T*` / `const char*` | At an `import cpp` call, the buffer pointer the C function expects. |

Compile-time checks catch negative/constant OOB indices (`cfire/INDEX-OUT-OF-BOUNDS`) and constant integer div/mod by zero (`cfire/DIVIDE-BY-ZERO`).

```cfire
package main

fn main() {
    packet := "PING:1024"
    // A zero-copy view of the payload after "PING:"
    payload := packet[5..]
    raw_bytes := packet.bytes()

    samples: []f32 = [0.25, 0.5, 0.75, 1.0]
    head := samples[0..2]

    println("bytes={} first_payload_byte={} first_sample={:.2f}",
        raw_bytes.length(), i32(payload.bytes()[0]), head[0])
}
```
```text
# Output:
bytes=9 first_payload_byte=49 first_sample=0.25
```

### Hash & Sorted Collections, Queues, Deques & Sorting
`core:collections` provides `Set`, `Map`, `SortedSet`, `SortedMap`, `PriorityQueue`, `MinQueue`, and `Deque` via `make(...)`. Sorted types take `less:`/`by:`; hash and sorted types take `unique_by:` or `eq:`+`hash:`:

| Module | Type / Function | Operations / Signature | C++23 Backing |
| :--- | :--- | :--- | :--- |
| `core:collections` | `collections.Set[T]` / `Map[K, V]` | `make(collections.Set[T], unique_by:/eq:/hash:)`, `.insert`/`.upsert`, `.union`/`.intersection`/`.difference`/`.symmetric_difference`, `.is_subset`/`.is_superset`/`.is_disjoint`, `.extend`, `.contains`, `.remove`, `.length()`, `.is_empty()`, `.to_slice()` | `std::unordered_set` / `unordered_map` |
| `core:collections` | `collections.SortedSet[T]` / `SortedMap[K, V]` | `make(..., less:/by:, unique_by:/eq:/hash:)`, set algebra (`Set` methods) + `.first()`, `.last()`, `.upsert()`, `.is_empty()`, `.to_slice()` | `std::set` / `std::map` (dual-index when `unique_by:`/`eq:` combined with sort) |
| `core:collections` | `collections.PriorityQueue[T]` | `.push(v)`, `.pop() -> T?`, `.peek() -> T?`, `.top() -> T`, `.is_empty() -> bool`, `.length() -> i64`, `.clear()` | `std::priority_queue<T>` (largest first) |
| `core:collections` | `collections.MinQueue[T]` | same as `PriorityQueue[T]`, smallest first (`MinQueue[(i64, i64)]` for Dijkstra `(cost, node)` states) | `std::priority_queue<T, std::vector<T>, std::greater<T>>` |
| `core:collections` | `collections.Deque[T]` | `.push_front(v)`, `.push_back(v)`, `.pop_front() -> T?`, `.pop_back() -> T?`, `.front() -> T?`, `.back() -> T?`, `.get(i) -> T?`, `.is_empty() -> bool`, `.length() -> i64`, `.clear()` | `std::deque<T>` |
| builtin | `xs.sort()` / `xs.reverse()` | sorts `xs` ascending or reverses it in place (needs a `mut` binding) | `std::sort` / `std::reverse` |
| builtin | `xs.sort_by(less)` / `xs.sort_by_key(key)` | `fn(less: fn(T, T) -> bool)` / `fn(key: fn(T) -> K)` — custom or keyed sort in place (needs a `mut` binding) | `std::sort` |
| builtin | `xs.sorted()` / `xs.sorted_by(less)` / `xs.sorted_by_key(key)` / `xs.reversed()` | non-mutating copies returning `[]T` (moves rvalue temporaries in place with zero extra copy) | `cfire::bm::sorted*` / `reversed` |
| builtin | `xs.is_sorted()` / `xs.binary_search(v)` | `fn() -> bool` / `fn(v: T) -> i64?` | `std::is_sorted` / `std::lower_bound` |
| builtin | `xs.get(i)` / `xs.contains(v)` / `index_of(v)` / `first()` / `last()` | `-> T?` (non-panicking bounds) / `-> bool` / `-> i64?` / `-> T?` | non-panicking access and search |
| builtin | `xs.filter(pred)` / `xs.map(fn)` / `.collect()` | lazy zero-alloc `SeqView[T]` transforms; materialize on `.collect()`, `: []T`, call arg, or return | `FilterView` / `MapView` / `collect` |
| builtin | `xs.any(p)` / `all(p)` / `fold(init, f)` / `sum()` / `min()` / `max()` / `count()` | single-pass zero-alloc reducers on sequences and lazy `SeqView[T]` pipelines | `cfire::bm::seq_for_each` |
| builtin | `xs.insert(i, v)` / `remove(i)` / `swap_remove(i)` / `pop()` / `truncate(n)` / `extend(other)` | mutators; out-of-range indices panic; every one invalidates loans | `std::vector` |

```cfire
package main

import "core:collections"

fn main() {
    mut latencies: []i64 = [42, 7, 19, 88, 12]
    latencies.sort()
    idx := latencies.binary_search(19) or { return }
    safe_oob := latencies.get(99) or -1

    // Zero-alloc fused filter -> map -> reduce pipeline (no intermediate vector)
    top_fast_ms := latencies.filter(|x| x < 50).map(|x| x * 2).max() or 0
    mut counts := make(collections.Map[str, i64])
    counts["ok"] += 3
    counts["warn"] += 1
    top_tag := counts.entries().sorted_by_key(|e| -e.value)[0]

    mut pq := make(collections.PriorityQueue[i64])
    for v in latencies { pq.push(v) }
    mut open := make(collections.MinQueue[(i64, str)])
    open.push((5, "far"))
    open.push((1, "near"))
    (cost, name) := open.pop() or (0, "")

    mut dq := make(collections.Deque[str])
    dq.push_back("worker-1")
    dq.push_front("leader-0")

    mut seen := make(collections.SortedSet[str])
    seen.insert("us-east")
    seen.insert("eu-west")

    front := dq.pop_front() or ""
    println("min={} oob={} top2x={} tag={}:{} idx_of_19={} max_pq={} nearest={}:{} front={} regions={}",
        latencies[0], safe_oob, top_fast_ms, top_tag.key, top_tag.value, idx, pq.top(), name, cost, front, seen.length())
}
```
```text
# Output:
min=7 oob=-1 top2x=84 tag=ok:3 idx_of_19=2 max_pq=88 nearest=near:1 front=leader-0 regions=2
```

---

## Chapter 9: Filesystem, OS, Time, CLI & Logging

### File I/O, Clocks & Entropy (`core:fs`, `core:time`, `core:rand`)
One portable interface across Linux, macOS, Windows, and iOS (auto-resolving sandbox `Documents/` and bundle paths on `--ios`):

| Module | Function / Method | Signature | Description |
| :--- | :--- | :--- | :--- |
| `core:fs` | `fs.read_text` / `write_text` / `append_text` | `fn(path: str) -> str!` / `fn(path: str, text: str) -> void!` | One-shot UTF-8 text file read, write, and append. |
| `core:fs` | `fs.read_bytes` / `write_bytes` / `append_bytes` | `fn(path: str) -> []byte!` / `fn(path: str, data: []byte) -> void!` | One-shot binary file read, write, and append. |
| `core:fs` | `fs.open(path, mode)` / `fs.create_new(path, mode)` | `fn(path: str, mode: OpenMode) -> File!` / `fn(path: str, mode: u32 = 0o600) -> File!` | Opens or exclusively creates (`O_CREAT\|O_EXCL` / `CREATE_NEW`) a streaming `File` handle supporting `.read_text()`, `.read_bytes()`, `.read_into()`, `.read_exact()`, `.read_text_until()`, `.read_bytes_until()`, `.read_line()`, `.read_lines()`, `.write_text()`, `.write_bytes()`, `.seek()`, `.tell()`, `.flush()`, `.sync()`, and `.close()`. |
| `core:fs` | `fs.stat` / `realpath` / `ERR_EXISTS` / `ERR_NOT_FOUND` / `ERR_PERMISSION` | `fn(path: str) -> FileInfo!` / `str!` / `const i32` | Metadata inspection (`FileInfo{size, mtime_ms, mode, is_dir, is_symlink}`), canonical real path resolution, and portable error codes via `err.code()`. |
| `core:fs` | `fs.exists` / `is_dir` / `is_file` / `file_size` / `copy_file` / `mkdir_all` / `mkdtemp` / `remove` / `list_dir` | `fn(path: str) -> ...` | Path inspection, file copying, recursive directory creation, unique temp directory creation (`fs.mkdtemp`), removal, and directory listing. |
| `core:os` | `os.stdin` / `os.stdout` / `os.stderr` / `os.pipe` | `fn() -> fs.File` / `fn() -> (fs.File, fs.File)!` | Non-owning `fs.File` stream handles for stdio (`0`, `1`, `2`) and owning `(reader, writer)` OS pipe pairs. |
| `core:os` | `os.getenv` / `os.setenv` / `os.cwd` / `os.chdir` / `os.name` / `os.arch` / `os.preferred_languages` | `fn(...) -> ...` | Reads/sets environment variables, queries or changes working directory (`chdir`), identifies OS/arch (`name`/`arch`), and reads ordered OS UI locales. |
| `core:time` | `time.now_ms` / `now` / `parse_rfc3339` / `sleep_ms` | `fn() -> i64` / `Time` / `Time!` | Monotonic millisecond clock, wall-clock `Time` with `.local()`, `.utc()`, `.format(pattern)`, offset-aware `.format_rfc3339()`, and thread sleep. |
| `core:rand` | `rand.u64` / `range_i64` / `f64_unit` / `bytes` | `fn(n: usize) -> []byte` | Thread-local `MT19937_64` draws and OS-entropy CSPRNG byte slices (`rand.bytes`). |
| `core:math` | `math.PI` / `E` / `TAU` / `SQRT_2` and `math.atan2` / `hypot` / `gcd` / `lcm` | `f64` constants / multi-input functions | Constants and functions with no natural receiver; single-value math is a method (`x.sqrt()`, `x.sin()`, `x.clamp(lo, hi)`, `a.checked_add(b)`). |

```cfire
package main

import "core:fs"
import "core:math"
import "core:os"
import "core:rand"
import "core:time"

fn main() -> void! {
    t0 := time.now_ms()
    tmp := "/tmp/cfire_sys_demo.txt"
    defer { _ = fs.remove(tmp) }

    mut f := try fs.open(tmp, fs.OpenMode::Write)
    _ = try f.write_text("host=" + (os.getenv("USER") or "ci") + "\n")
    f.close()

    content := try fs.read_text(tmp)
    token := rand.bytes(16)
    elapsed := time.now_ms() - t0
    println("has_host={} token_bytes={} hypot={:.1f} elapsed>={}",
        content.contains("host="), token.length(), (9.0 + 16.0).sqrt(), elapsed >= 0)
}
```
```text
# Output:
has_host=true token_bytes=16 hypot=5.0 elapsed>=true
```

### Safe Subprocesses (`cfire/SHELL-INJECTION-RISK`)
Dynamic strings passed to `os.exec` / `os.exec_output` fail compile-time check with `cfire/SHELL-INJECTION-RISK`. Use `os.command(binary, args)` instead — it invokes `posix_spawnp` directly with no shell:

```cfire
package main

import "core:os"

fn main() -> void! {
    // Spawns /bin/echo directly via posix_spawnp — shell metacharacters are inert literals
    res := try os.command("echo", ["hello; uname -a", "safe-argv"])
    println("exit={} output={}", res.exit_code, res.stdout.trim())
}
```
```text
# Output:
exit=0 output=hello; uname -a safe-argv
```

### CLI Parsing & Structured Logging (`core:cli`, `core:log`)
Tag a struct with `cli:"..."`, `env:"..."`, `default:"..."`, `desc:"..."` and parse via `cli.parse[T]()`:

| Module | Function / Method | Signature | Description |
| :--- | :--- | :--- | :--- |
| `core:cli` | `cli.parse[T](args)` | `fn[T](args: []str? = none) -> T!` | Parses `argc`/`argv` (or an explicit `[]str` slice) into struct `T` using `cli`, `env`, and `default` tags. |
| `core:cli` | `cli.help[T](prog_name)` | `fn[T](prog_name: str = "") -> str` | Generates a formatted `--help` usage screen from struct `T`'s compile-time reflection tags. |
| `core:log` | `log.set_level(lvl)` / `set_format(fmt)` | `fn(Level)` / `fn(Format)` | Configures minimum severity (`Level::Debug`, `Info`, `Warn`, `Error`) and output format (`Format::Text` or `Format::Json`). |
| `core:log` | `log.debug` / `info` / `warn` / `error` | `fn(msg: str, ...kv_pairs)` | Emits a timestamped log record with variadic `"key", "value"` structured attributes. |

```cfire
package main

import "core:cli"
import "core:log"

type ServerFlags struct {
    Host:    str `cli:"--host,-h" default:"127.0.0.1" desc:"Bind address"`
    Port:    u16 `cli:"--port,-p" default:"9090"      desc:"Listen port"`
    Workers: i32 `cli:"--workers" default:"4"         desc:"Worker thread count"`
}

fn main() -> void! {
    flags := try cli.parse[ServerFlags](["--port", "8088", "--workers", "8"])
    log.set_format(log.Format::Json)
    log.info("server configured", "host", flags.Host, "port", "{flags.Port}", "workers", "{flags.Workers}")
}
```
```text
# Output:
"level":"INFO","msg":"server configured","host":"127.0.0.1","port":"8088","workers":"8"
```

---

## Chapter 10: Structured Concurrency & Channels

### Lexical `async.scope`
`async.scope(workers: N) |scope| { ... }` creates a bounded worker pool that joins at the closing `}`, so tasks can borrow outer immutable bindings directly without `shared_ptr`:
- **Return results**: `results := async.scope ...` yields `[]T` in spawn order.
- **Disjoint writes**: `scope.spawn |mut xs[i]| { ... }` grants exclusive access to one element (`cfire/SLOT-CAPTURE`).

```cfire
package main

fn compute_shard_checksum(shard_id: i32, scale: i32) -> i32 {
    return (shard_id + 1) * scale
}

fn run_parallel_shards(shard_count: usize, scale: i32) -> []i32 {
    // Each task returns its shard's checksum; the scope's value is all of them, in spawn order
    return async.scope(workers: 4) |scope| {
        for i in 0..shard_count {
            shard_idx := i32(i)
            scope.spawn || {
                return compute_shard_checksum(shard_idx, scale)
            }
        } // Implicit barrier: all tasks finish before the scope yields its values
    }
}

// The same result written in place: each task owns one element of `totals`
fn scale_in_place(mut totals: []i32, factor: i32) {
    async.scope(workers: 4) |scope| {
        for i, t in totals {
            scope.spawn |mut totals[i]| {
                totals[i] = t * factor
            }
        }
    }
}

fn main() {
    shards := run_parallel_shards(4, 10)
    println("shards=[{}, {}, {}, {}]", shards[0], shards[1], shards[2], shards[3])
    mut totals: []i32 = [1, 2, 3, 4]
    scale_in_place(mut totals, 5)
    println("totals=[{}, {}, {}, {}]", totals[0], totals[1], totals[2], totals[3])
}
```
```text
# Output:
shards=[10, 20, 30, 40]
totals=[5, 10, 15, 20]
```

### MPMC Channels (`core:sync`)
`make(sync.Channel[T], capacity)` provides a typed, thread-safe queue compatible with `for item in ch`:

| Function / Method | Signature | Behavior |
| :--- | :--- | :--- |
| `make(sync.Channel[T], cap)` | `-> Channel[T]` | Creates a thread-safe channel handle (copying the handle shares the underlying queue); `cap = 0` is unbuffered. |
| `ch.send(val)` | `fn (ch: Channel[T]) send(val: T)` | Enqueues `val` and wakes one blocked receiver thread. |
| `ch.recv()` | `fn (ch: Channel[T]) recv() -> T?` | Blocks until an item is available, or returns `none` when closed and drained. |
| `ch.recv_ctx(ctx)` | `fn (ch: Channel[T]) recv_ctx(ctx: Context) -> T!` | Blocks until an item arrives, the channel closes, or `ctx` is cancelled/times out. |
| `ch.close()` | `fn (ch: Channel[T]) close()` | Marks the channel closed and wakes all blocked `recv` and `for item in ch` consumers. |

```cfire
package main

import "core:sync"

fn main() {
    ch := make(sync.Channel[i64])
    mut total: i64 = 0

    async.scope(workers: 1) |scope| {
        scope.spawn || {
            for i in 1..=4 {
                ch.send(i * 10)
            }
            ch.close()
        }
    }

    for val in ch {
        total += val
    }

    println("channel_sum={}", total)
}
```
```text
# Output:
channel_sum=100
```

### `Mutex[T]` & `Atomic[T]` (`core:sync`)
Tasks cannot mutate shared outer variables directly (`cfire/SPAWN-SHARED-MUT`, `cfire/ESCAPING-CAPTURE-MUT`). Wrap shared state in `sync.Mutex[T]` or `sync.Atomic[T]`:

| Function / Method | Signature | Behavior |
| :--- | :--- | :--- |
| `make(sync.Mutex[T], v)` | `-> Mutex[T]` | A mutex protecting the value `v`. `make(sync.Mutex[void])` is a pure lock with `lock()` / `unlock()`. |
| `mu.lock()` | `fn (m: Mutex[T]) lock() -> MutexGuard[T]` | Blocks until the lock is free. Read or write the value through the guard as `g.value` (`g.value += 1`); the lock is released when `g` goes out of scope. |
| `mu.try_lock()` | `fn (m: Mutex[T]) try_lock() -> MutexGuard[T]?` | Like `lock()`, but `none` instead of blocking. |
| `mu.with_lock(f)` | `fn (m: Mutex[T]) with_lock(f: fn(mut T) -> R) -> R` | Runs `f` on the value while holding the lock: `mu.with_lock(\|mut v\| { v += 1 })`. |
| `mu.get()` / `mu.set(v)` | `-> T` / `fn(v: T)` | Copies the value out, or replaces it, under the lock. |
| `make(sync.Atomic[T], v)` | `-> Atomic[T]` | A lock-free integer counter: `load()`, `store(v)`, `add(d)`, `sub(d)`. |

```cfire
package main

import "core:sync"

fn main() {
    total := make(sync.Mutex[i64], 0)
    hits := make(sync.Atomic[i64], 0)

    async.scope |s| {
        for w in 0..4 {
            s.spawn || {
                for i in 0..250 {
                    mut g := total.lock()
                    g.value += 2
                    hits.add(1)
                }
            }
        }
    }

    total.with_lock(|mut v| { v += 1 })
    println("total={} hits={}", total.get(), hits.load())
}
```
```text
# Output:
total=2001 hits=1000
```

### Cancellation & Deadlines (`core:sync/context`)
Cancelling a parent `Context` cancels all children and wakes blocked `recv_ctx` / `sleep_ctx` calls:

| Function / Method | Signature | Behavior |
| :--- | :--- | :--- |
| `context.background()` | `fn background() -> Context` | Returns a root, non-cancellable `Context`. |
| `context.with_cancel(parent)` | `fn with_cancel(parent: Context) -> (Context, fn(reason: str = ""))` | Creates a child `Context` and a `cancel(reason)` closure. |
| `context.with_timeout(parent, ms)` | `fn with_timeout(parent: Context, ms: i64) -> (Context, fn(reason: str = ""))` | Creates a child `Context` that automatically cancels after `ms` milliseconds. |
| `ctx.is_cancelled()` / `ctx.done()` | `fn (ctx: Context) is_cancelled() -> bool` | Non-blocking atomic check returning `true` once cancelled or expired. |
| `ctx.reason()` | `fn (ctx: Context) reason() -> str` | Returns the string reason passed to `cancel(reason)` (or `"timeout"`). |
| `ctx.wait()` / `ctx.wait_for(ms)` | `fn (ctx: Context) wait_for(ms: i64) -> bool` | Blocks the calling thread until `ctx` cancels or `ms` elapses (`true` if cancelled). |
| `time.sleep_ctx(ctx, ms)` | `fn sleep_ctx(ctx: Context, ms: i64) -> bool` | Sleeps for `ms` milliseconds or wakes immediately if `ctx` cancels (`false` if cancelled). |

```cfire
package main

import "core:sync"
import "core:sync/context"
import "core:time"

fn main() {
    root := context.background()
    (ctx, cancel) := context.with_timeout(root, 50)
    defer cancel("cleanup")

    ch := make(sync.Channel[str])

    async.scope(workers: 2) |scope| {
        scope.spawn || {
            msg := ch.recv_ctx(ctx) or " aborted:{ctx.reason()}"
            ch.send(msg)
        }
    }

    result := ch.recv() or "none"
    println("cancelled={} result={}", ctx.is_cancelled(), result)
}
```
```text
# Output:
cancelled=true result= aborted:deadline exceeded
```

---

## Chapter 11: C/C++ Interop & Native Dependencies

### Choosing an Interop Strategy
No FFI marshaling, wrapper generators, or ABI thunks — `cfire` parses headers directly via Clang AST:

| Mechanism | Backend Impact | Best For |
| :--- | :--- | :--- |
| `import c "hdr.h"` | Stays on fast **Flat-C11** / **LLVM IR** | Plain C headers and `extern "C"` shims over `.c`/`.cpp`/`.mm` code |
| `import cpp "hdr.hpp"` | Switches to **ISO C++23** (`--backend=cpp`) | C++ classes, templates, overloaded functions, RAII handle wrappers |
| `build.CC` / `CMake` / `Make` / `Ninja` / `Autotools` | Links cached static archives (`.a`) | Local C/C++/ObjC/Swift source trees & subprojects |
| `build.Git` / `build.Archive` | Pinned via `cfire.lock` | Remote native dependencies |

### Zero-Wrapper ABI Coercion

| `.cf` Type / Expression | C / C++23 Parameter | Boundary Conversion |
| :--- | :--- | :--- |
| `i8`..`i64`, `u8`..`u64`, `f32`, `f64`, `bool` | Matching scalar | Zero-cost pass-through |
| `str` → `const char*` | `const char*` | Auto NUL-terminated pointer (copies only if sliced view) |
| `[]T` / `[N]T` / `str` → `T*` / `void*` | `T*` | Buffer pointer (`[]byte` → `char*`) |
| `mut x: T` → out-pointer | `T*` / `T&` | Auto `&x` on `import c`; `T&` on `import cpp` |
| `own[T]` | `T*` | `.release()` / `own[T].from_raw(p)` |

Inline `cpp { ... }` blocks are removed. Put platform `#ifdef`, C++, or Objective-C++ helpers in `.c`/`.cpp`/`.mm` files via `build.CC`, and expose a C header via `import c` to stay on Flat-C11/LLVM IR:

```c
// bridge.h
#pragma once
#include <stdint.h>
int32_t host_arch_bits(void);
int32_t host_worker_slots(int32_t multiplier);
```

```cfire
package main

import c "bridge.h"

fn main() {
    bits := c.host_arch_bits()
    slots := c.host_worker_slots(2)
    println("arch_bits={} worker_slots>={}", bits, slots >= 2)
}
```

### Importing Headers & Bitwise Flag Enums (`import cpp`)
Declare preprocessor defines and linker flags in `build.cf` (`defines`, `pkg_config`, `libraries`, `frameworks`, `includes`) or via CLI (`-D`, `--define`, `--pkg-config`). Legacy `@pkg(...)` and `@define(...)` attributes are retired (`cfire/RETIRED-API`). Inspect any foreign header with `cfire inspect "cpp zstd.h"`.

```cfire
package main

import cpp "math.h"

fn query_math_runtime() -> (f64, f64) {
    hyp := cpp.hypot(3.0, 4.0)
    mx  := cpp.fmax(1.5, 2.5)
    return (hyp, mx)
}

fn main() {
    (hyp, mx) := query_math_runtime()
    println("hypot_ok={} fmax_ok={}", hyp == 5.0, mx > 2.0)
}
```
```text
# Output:
hypot_ok=true fmax_ok=true
```
```cfire
package build
import "core:build"

app := build.Executable{
    name:       "zstd-tool",
    entry:      "main.cf",
    defines:    { _USE_MATH_DEFINES: "1" },
    pkg_config: ["libzstd"],
}
```

C enum bitflags support `|`, `&`, `^`, `~`, `|=`, `&=`, and formatting directly without casts:
```cfire
// With `import cpp "raylib.h" as rl` and `pkg_config: ["raylib"]` in `build.cf`:
mut flags := rl.ConfigFlags::FLAG_WINDOW_RESIZABLE | rl.ConfigFlags::FLAG_VSYNC_HINT
flags |= rl.ConfigFlags::FLAG_MSAA_4X_HINT
```

### Move-Only C++23 RAII Wrappers for Custom Deleters
Safe `.cf` code has no raw pointers (`cfire/RAW-POINTER`); never pass foreign C handles to `own[T].from_raw(p)`. Wrap handles with custom deleters (`sqlite3_close`, `ssh_free`, etc.) in a move-only C++23 header, expose its folder via `includes` in `build.cf`, import with `import cpp`, and hold by value:

```cpp
// csrc/cipher_handle.hpp
#pragma once
#include <utility>

struct DemoCSession;
inline auto demo_session_open(int seed) -> DemoCSession*;
inline void demo_session_free(DemoCSession* ctx);

class CipherHandle {
public:
    CipherHandle() = default;
    explicit CipherHandle(DemoCSession* raw) noexcept : ptr_(raw) {}
    ~CipherHandle() { reset(); }

    CipherHandle(const CipherHandle&) = delete;
    auto operator=(const CipherHandle&) -> CipherHandle& = delete;

    CipherHandle(CipherHandle&& other) noexcept
        : ptr_(std::exchange(other.ptr_, nullptr)) {}
    auto operator=(CipherHandle&& other) noexcept -> CipherHandle& {
        if (this != &other) {
            reset();
            ptr_ = std::exchange(other.ptr_, nullptr);
        }
        return *this;
    }

    void reset() noexcept {
        if (ptr_ != nullptr) {
            demo_session_free(std::exchange(ptr_, nullptr));
        }
    }
    [[nodiscard]] auto valid() const noexcept -> bool { return ptr_ != nullptr; }

private:
    DemoCSession* ptr_{nullptr};
};

[[nodiscard]] inline auto open_cipher(int seed) -> CipherHandle {
    return CipherHandle(demo_session_open(seed));
}
```

```cfire
// With `includes: ["csrc"]` in `build.cf` and `import cpp "cipher_handle.hpp"`:
mut handle := cpp.open_cipher(7)
// `~CipherHandle()` runs `demo_session_free` deterministically on scope exit.
```

### Opaque Non-Owning Handle Aliases
For non-owning C pointer tokens stored and passed back across FFI (e.g. WebView handles, cursors), alias the pointer in a C++ header instead of writing `*T` in `.cf`:

```cpp
// csrc/opaque_handle.hpp
#pragma once
struct ForeignContext;
using ContextHandle = ForeignContext*;
```

Because `import cpp "opaque_handle.hpp"` imports `ContextHandle` as a nominal value handle, `.cf` code can hold and pass `h: cpp.ContextHandle` directly without introducing raw pointer syntax into `.cf`.

### Orchestrating C, CMake & Make Libraries in `build.cf`
Declare native deps (`build.CC`, `build.CMake`, `build.Make`) and attach them via `deps`. `cfire` caches static archives in `.cfire/cache/deps/`, forwards `includes`/`defines` to Clang AST, and links automatically:

```cfire
package build

import "core:build"

fast_crc := build.CC{
    dir:      "./c_deps/fastcrc",
    sources:  ["fastcrc.c"],
    includes: ["."],
    defines:  { FASTCRC_SEED: "42" },
}

kv_store := build.CMake{
    dir:      "./vendor/libkv_cmake",
    target:   "kvstore",
    includes: ["include"],
    defines:  { KV_SALT: "42" },
}

vec_math := build.Make{
    dir:      "./vendor/libmath_make",
    target:   "vecmath",
    includes: ["include"],
    defines:  { MATH_SCALE_BIAS: "1.0" },
}

app := build.Executable{
    name:  "hybrid-build-demo",
    entry: "main.cf",
    deps:  [fast_crc, kv_store, vec_math],
}
```

Import plain C headers with `import c` to stay on Flat-C11 / LLVM IR (use `import cpp` for C++ headers):
```cfire
package main

import c "fastcrc.h"
import c "kvstore.h"
import c "vecmath.h"

fn main() {
    payload := "cfire-hybrid"
    crc := c.fastcrc32(payload, u32(payload.length()))
    hash := c.kv_hash_key(payload)
    dot := c.vm_dot2d(2.0, 3.0, 4.0, 5.0)
    println("crc=0x{:x} kv_hash={} dot={:.1f}", crc, hash, dot)
}
```

---

## Chapter 12: Contracts, Verification, Testing & Diagnostics

### Tier 1 Contracts (`requires`, `ensures`, `invariant`, `decreases`)
Write pure, side-effect-free specifications directly on functions, structs, and loops (`cfire/CONTRACT-ERROR`, `cfire/IMPURE-CONTRACT`, `cfire/EXPENSIVE-OLD-CAPTURE`):

| Clause | Placement | Meaning |
| :--- | :--- | :--- |
| `requires expr, ...` | Function signature | Precondition checked on entry. Comma-separated shorthand for multiple clauses. |
| `ensures [\|r\|] expr, ...` | Function signature | Postcondition checked on return (`\|r\|` binds return value; `old(expr)` captures entry value of `Cloneable` state). |
| `invariant \|self\| expr` | Struct body | Structural invariant enforced after construction and mutating methods. |
| `decreases expr` | Function / `for` loop | Non-negative termination measure strictly decreasing per call/iteration. |
| `forall i in a..b { ... }` / `exists` | Inside contracts | Bounded integer quantifiers over pure predicates. |

```cfire
package main

type Wallet struct {
    balance: i64
    invariant |self| self.balance >= 0
}

fn (mut w: Wallet) withdraw(amount: i64)
    requires amount > 0, amount <= w.balance
    ensures w.balance == old(w.balance) - amount
{
    w.balance -= amount
}

fn clamp_pct(v: i64) -> i64
    ensures |r| r >= 0 && r <= 100
{
    if v < 0 { return 0 }
    if v > 100 { return 100 }
    return v
}

fn main() {
    mut w := Wallet{balance: 100}
    w.withdraw(40)
    println("balance={} pct={}", w.balance, clamp_pct(140))
}
```
```text
# Output:
balance=60 pct=100
```

#### Runtime Contract Modes (`--contracts` / `build.cf`)
Configure via CLI `--contracts=<mode>` or `contracts: "<mode>"` on `build.Package`, `build.Executable`, or `build.Test`. Default is `enforce` in `DevDebug` (`cfire test`, `cfire run`) and `off` in `Release` (`cfire build`):

| Mode | Checked Clauses | On Failure |
| :--- | :--- | :--- |
| `off` | None (zero runtime cost) | — |
| `requires` | `requires` only | Trap / panic |
| `requires-invariant` | `requires` + `invariant` | Trap / panic |
| `observe` | All clauses | Log violation, continue |
| `enforce` | All clauses (`requires`, `ensures`, `invariant`, `decreases`) | Trap / panic |

When contracts are enabled, `cfire test` also synthesizes `[auto] contract:` fuzz tests using width-aware integer boundary seeds (`MIN`, `MIN+1`, `-1`, `0`, `1`, `MAX-1`, `MAX`, etc.). Pass `--no-contract-fuzz` to skip them.

### Tier 2 Static SMT Verification (`cfire verify`)
`cfire verify` translates pure contracted functions into SMT-LIB2 verification conditions (auto-hybrid `Int` / auto-`BV64`) and checks them with optional `z3` or `cvc5`:

```bash
cfire verify src/main.cf
cfire verify --bv --solver=z3 --timeout-ms=5000 --filter=clamp
cfire verify --no-cache --json src/main.cf
```
- **Default-on safety VCs**: `cast-range` (narrowing/sign-changing casts) and machine-width integer `overflow` (`+`, `-`, `*`, unary `-`, signed `/` / `%`, shifts) are verified **by default** — no extra flag needed.
- **Explicit arithmetic & casts**: Use `.wrapping_add`/`.wrapping_sub`/`.wrapping_mul`, `.saturating_*`, `.checked_*`, `.wrapping_as[T]()`, `.saturating_as[T]()`, or `.try_as[T]()` when wrapping, clamping, or checked semantics are intentional (emits zero spurious overflow VCs).
- **Proof caching**: Results cache under `.cfire/verify-cache/` (bypass with `--no-cache`).

### Unit Tests, Doc-Tests & Resource-Leak Canaries (`cfire test`)
`cfire test` runs co-located `test "name" { ... }` blocks (stripped from `cfire build`), fenced ```` ```cf ```` doc-tests in `///` comments containing `assert`/`assert_eq`, `[auto] json round-trip:` invariants, `[auto] contract:` fuzz tests, and per-test OS file-descriptor leak detection:

```cfire
package main

/// Computes the N-th Fibonacci number.
/// ```cf
/// assert_eq(fibonacci(0), 0)
/// assert_eq(fibonacci(10), 55)
/// ```
fn fibonacci(n: i32) -> i64 {
    if n <= 1 {
        return i64(n)
    }
    mut prev: i64 = 0
    mut curr: i64 = 1
    for _ in 2..=n {
        next := prev + curr
        prev = curr
        curr = next
    }
    return curr
}

test "fibonacci base cases" {
    assert_eq(fibonacci(0), 0, "F(0) must equal 0")
    assert_eq(fibonacci(1), 1, "F(1) must equal 1")
}

test "fibonacci sequence progression" {
    assert_eq(fibonacci(10), 55, "F(10) must equal 55")
    assert(fibonacci(12) > fibonacci(11), "sequence must be strictly increasing")
}
```

```bash
# Run all test, fuzz, doc-test, and [auto] invariant blocks in the workspace
cfire test
cfire test --release
cfire test --filter "base cases"
cfire test --json
```

### Parameterized `test`, `fuzz` & `bench`
All three declarations share `|...|` parameter headers:
- **Variations (`|param in expr|`)**: Literal lists, ranges (`1..=5`), or runtime iterables (`|path in try get_input_files()|`). Multiple `in` params form a Cartesian product.
- **Typed params (`|param: T [= default]|`)**: Bind from `--arg key=val`, args after `--`, or `params` in `build.Test` (`os.args()` holds clean user args).
- **Input-aware caching (`build.Test`)**: Declare `build.Test{ name: "day5", entry: "day5.cf", params: { path: ["day5_sample.txt", "day5_input.txt"] }, inputs: ["day5_*.txt"], env: { MODE: "ci" } }` in `build.cf`. Changes to `inputs`, `env`, or path-like args invalidate cached results.

`fuzz "name" |...|` runs 16 boundary seeds plus seeded SplitMix64 draws and shrinks failures. `bench "name" |param in [...]|` reports `min`, `p50`, `mean ± stddev%`, `p99`, and `ops/s` with `black_box(x)`:

```cfire
package main

import "core:encoding/hex"

fuzz "hex round-trip invariant" |raw: []byte| {
    encoded := hex.encode(raw)
    decoded := try hex.decode(encoded)
    assert_eq(decoded.length(), raw.length())
}

bench "hex encode throughput" |size in [64, 1024, 16384]| {
    payload := make([]byte, usize(size))
    black_box(hex.encode(payload))
}
```

```bash
# Run fuzz tests with custom iteration count and deterministic seed:
cfire test --fuzz-runs 500 --seed 1337

# Run statistical benchmarks:
cfire bench
cfire bench --bench-time 250 --filter "hex encode"
```

### Sanitizers (`--sanitize`) & Auto-Fix (`cfire fix`)
Pass `--sanitize` to `cfire test` or `cfire run` to link ASan + UBSan with `#line` mapping to `.cf` lines. Run `cfire fix [--dry-run]` to auto-insert missing imports, `mut`/`move` markers, and `match` arms:

```bash
cfire test --sanitize
cfire run --sanitize src/main.cf
```

And when the compiler flags missing stdlib imports, missing call-site `mut` / `move` markers, or non-exhaustive `match` arms, run `cfire fix` to rewrite your source file automatically:
```bash
cfire fix --dry-run src/main.cf
cfire fix src/main.cf
```

### Complete `cfire/*` Diagnostics Reference
Every diagnostic has a stable `cfire/*` code, shown after the message and emitted as structured JSON by `cfire check --json <file.cf>`. The detailed rules, with rejected and accepted examples, are in [`reference.html`](reference.html). This table lists every code the compiler can report:

<!-- cfire:diagnostics-table:begin (generated by `cfire doc`; do not edit) -->
| Code | Category | Meaning |
| :--- | :--- | :--- |
| `cfire/AMBIGUOUS-INTERPOLATION` | Syntax | An interpolation `{...}` that starts with a number literal must be parenthesized. |
| `cfire/ARITY-MISMATCH` | Types | A call passes the wrong number of arguments. |
| `cfire/ASSIGN-IMMUTABLE` | Mutability | Assignment to a binding declared without `mut`. |
| `cfire/BREAK-OUTSIDE-LOOP` | Detailed rule | `break` or `continue` Outside of a `for` Loop |
| `cfire/CONTRACT-ERROR` | Contracts | An invalid contract clause, `old(...)` used outside `ensures` or on a move-only type, `ensures |r|` on a `void` function, or non-integer `decreases`/quantifier bounds. |
| `cfire/DANGLING-POINTER` | Detailed rule | Inner-Scope Address Escaping to an Outer Pointer (retired with raw pointers) |
| `cfire/DANGLING-RETURN` | Detailed rule | Returning a Pointer to Function-Local Storage (retired with raw pointers) |
| `cfire/DANGLING-TEMPORARY` | Memory safety | A view or pointer borrows from a temporary that is destroyed at the end of the statement. |
| `cfire/DEPRECATED-API` | Migration | A stdlib function that was renamed or replaced before 0.16 (`fs.read_all`, `os.read_stdin`, ...). |
| `cfire/DEPRECATED-DISCARD` | Migration | `_ := expr` is not a discard form; write `_ = expr`. |
| `cfire/DEPRECATED-IN-PARAM` | Migration | Explicit `in` intent; parameters are read-only by default. |
| `cfire/DEPRECATED-INTENT-POS` | Migration | `x: mut T` intent placement; write `mut x: T`. |
| `cfire/DEPRECATED-MAP-TYPE` | Migration | Raw `map[K]V` type syntax is rejected; use `make(collections.Map[K, V])` (`cfire fix` migrates automatically). |
| `cfire/DEPRECATED-SEPARATOR` | Syntax | `::` used where `.` is required (only enum variants use `::`). |
| `cfire/DIVIDE-BY-ZERO` | Detailed rule | Compile-Time Division or Modulo by Constant Zero |
| `cfire/DUPLICATE-DECLARATION` | Declarations | Two declarations of the same type, function, method, parameter, or local variable in the same scope. |
| `cfire/DYNAMIC-INTERFACE-UNSUPPORTED` | Types | A slice or array of interface values; interfaces lower to C++ concepts. |
| `cfire/EMBED-FILE-NOT-FOUND` | Compile-time embedding | A file path passed to `embed_bytes(...)` or `embed_str(...)` does not exist relative to the source file. |
| `cfire/EMBED-FILE-TOO-LARGE` | Compile-time embedding | A file passed to `embed_bytes(...)` or `embed_str(...)` exceeds the 64 MiB compile-time embed limit. |
| `cfire/EMBED-NON-CONSTANT-PATH` | Compile-time embedding | `embed_bytes(...)` or `embed_str(...)` requires a string literal file path known at compile time. |
| `cfire/ERROR` | Tooling | An internal error with no more specific code. |
| `cfire/ESCAPING-CAPTURE-MUT` | Concurrency | An escaping closure mutates a captured outer variable. |
| `cfire/EXPENSIVE-OLD-CAPTURE` | Contracts | `old(...)` captures a heap-allocated cloneable value (`[]T`, `str`, `Map`, or struct with heap fields) and clones it on function entry (warning). |
| `cfire/FIELD-NAME-CASE` | Detailed rule | Struct Field Is Not snake_case |
| `cfire/FILE-NOT-FOUND` | Tooling | A file named on the command line or imported does not exist. |
| `cfire/IMMUTABLE-MUT-ARG` | Detailed rule | Passing Immutable Binding as `mut` Argument |
| `cfire/IMPURE-CONTRACT` | Contracts | A mutating, I/O, extern C, or otherwise impure operation is used inside a `requires`, `ensures`, `invariant`, or `decreases` clause. |
| `cfire/INDEX-OUT-OF-BOUNDS` | Detailed rule | Compile-Time Out-of-Bounds or Negative Constant Sequence Index |
| `cfire/INTERNAL-BACKEND-ERROR` | Tooling | Internal compiler error: the C++ backend rejected generated code for a pure .cf program that Sema accepted (please report). |
| `cfire/INVALID-ASSIGN-TARGET` | Types | An assignment or destructuring assignment target is not an assignable variable, field, or index expression. |
| `cfire/INVALID-ATTRIBUTE` | Attributes | An attribute on a declaration is unknown, misplaced, or has invalid arguments. |
| `cfire/INVALID-BUILD-VALUE` | Build manifest | A field or argument in `build.cf` cannot be evaluated as a compile-time constant manifest value. |
| `cfire/INVALID-DEFER` | Control flow | A `defer` statement must defer a function/method call or a `{ ... }` block. |
| `cfire/INVALID-EXPR` | Types | A non-value identifier (builtin callable, type name, or module namespace) was used where a value expression is required. |
| `cfire/INVALID-IMPORT` | Imports | A module imported under a non-canonical path or wrong tier prefix (`core:` vs `ext:`). |
| `cfire/INVALID-INDEX` | Types | Indexing a value that is not a string, slice, array or map. |
| `cfire/INVALID-INTERPOLATION` | Syntax | An interpolation `{...}` that is not a valid expression. |
| `cfire/INVALID-MAKE` | Detailed rule | Invalid `make(T, ...)` Arguments |
| `cfire/INVALID-MEMBER` | Types | A field access on a non-struct value (primitive, slice, array, str, container, tuple, enum, interface, or function) that has no fields. |
| `cfire/INVALID-MOVE` | Detailed rule | No-Op `move` on Rvalue or Scalar `Copy` Variable |
| `cfire/INVALID-OR-BLOCK-CONTEXT` | Detailed rule | Block `or { ... }` Inside Short-Circuit Operand or `for` Condition |
| `cfire/INVALID-RELEASE` | Detailed rule | `release` on a Shared Pointer |
| `cfire/INVALID-SMART-PTR-CTOR` | Construction | `own(v)` / `shared(v)` called as functions; write `make(own[T], v)`. |
| `cfire/INVALID-STRUCT-TAG` | Detailed rule | Duplicate or Malformed Struct Reflection Tag |
| `cfire/INVALID-TRY-CONTEXT` | Detailed rule | `try` Inside Short-Circuit Operand or `for` Condition |
| `cfire/IR-VERIFIER-ERROR` | Compiler | Internal compiler error: the lowered Typed HIR failed a structural or semantic invariant before C++ emission. |
| `cfire/ITERATOR-INVALIDATION` | Detailed rule | Structural Mutation or Move of Collection During `for` Iteration |
| `cfire/JSON-UNSUPPORTED-TYPE` | Detailed rule | Unsupported Type in Typed `core:json` Call |
| `cfire/LITERAL-OUT-OF-RANGE` | Numbers | An integer literal that does not fit its target type. |
| `cfire/MISSING-IMPORT` | Imports | A stdlib module is used without being imported. |
| `cfire/MISSING-RETURN` | Control flow | A function with a return type can fall off its end. |
| `cfire/MIXED-SIGN-ARITH` | Numbers | Binary or compound arithmetic mixing signed and unsigned integers that do not safely widen. |
| `cfire/MOVE-CALLSITE` | Detailed rule | Missing Call-Site `move` Marker |
| `cfire/MOVE-REQUIRED` | Ownership | Copying a move-only `own[T]` value or struct containing `own[T]` without `move`. |
| `cfire/MUT-ALIAS` | Detailed rule | Mutable Aliasing Across Call-Site Arguments (Law of Exclusivity) |
| `cfire/MUT-CALLSITE` | Detailed rule | Missing Call-Site `mut` Marker |
| `cfire/MUT-RECEIVER` | Detailed rule | Calling `mut` Method on Immutable Receiver |
| `cfire/NO-EFFECT-STMT` | Detailed rule | Pure Expression Statement With No Side Effects |
| `cfire/NON-BOOL-CONDITION` | Types | A condition (`if`, `for`, `&&`, `||`, `!`) that is not `bool`. |
| `cfire/NON-DIVERGING-OR-BLOCK` | Detailed rule | Non-Diverging Error Recovery Block on Value Binding |
| `cfire/NON-EXHAUSTIVE-MATCH` | Detailed rule | Non-Exhaustive `match` Statement Over Algebraic `enum` |
| `cfire/NOT-FORMATTABLE` | Formatting | Passing a non-formattable value (closure, raw pointer, function, or opaque handle) to `println`, `print`, `format`, or `{...}` string interpolation. |
| `cfire/NULL-DEREF` | Detailed rule | Member Access on an Optional Variable That May Be `none` |
| `cfire/OPTIONAL-OR-ERR` | Detailed rule | Binding Error Variable `or err` on Optional `T?` |
| `cfire/PREFER-ENUM` | Style | A cluster of related integer constants that should be an enum (warning). |
| `cfire/PREFER-MAKE` | Migration | Empty-brace construction of a stdlib container (`collections.Set[T]{}`); write `make(collections.Set[T])` (warning; fixed by `cfire fix`). |
| `cfire/PRIVATE-SYMBOL` | Visibility | Cross-package reference to a non-`pub` symbol; mark the declaration `pub` in its owning package. |
| `cfire/RAW-POINTER` | Ownership | Raw pointer syntax (`*T`, `&x`, `*p`, `.data()`) outside C++ interop. |
| `cfire/RECURSIVE-TYPE` | Types | A struct contains itself directly or through an optional without heap indirection. |
| `cfire/REDUNDANT-CALLSITE-INTENT` | Detailed rule | Redundant `mut` Annotation on a Read-Only Parameter |
| `cfire/REDUNDANT-DEREF` | Style | `(*p).field` on a smart pointer; write `p.field`. |
| `cfire/REDUNDANT-OR` | Detailed rule | Redundant `or` on Non-Fallible, Non-Optional Expression |
| `cfire/REDUNDANT-PUB` | Visibility | `pub` on a declaration in `package main`, which cannot be imported (warning). |
| `cfire/REDUNDANT-TRY` | Detailed rule | Redundant `try` on Non-Fallible Expression |
| `cfire/REFERENCE-TYPE` | Ownership | A `&T` / `&mut T` type; parameters are views by default and `mut` by intent. |
| `cfire/RETIRED-API` | Detailed rule | API Retired in Uniform-API Migrations |
| `cfire/RETURN-IN-DEFER` | Detailed rule | `return` Statement Inside `defer { ... }` Block |
| `cfire/SCOPE-RESULT` | Concurrency | A value-producing `async.scope` whose spawned tasks return no value or different types. |
| `cfire/SEMA-ERROR` | Tooling | A semantic error with no more specific code. |
| `cfire/SHELL-INJECTION-RISK` | Detailed rule | Dynamic String Concatenation or Interpolation in Shell Command |
| `cfire/SHIFT-OUT-OF-RANGE` | Numbers | A constant shift count outside the operand's bit width. |
| `cfire/SLOT-CAPTURE` | Concurrency | A slot capture `|mut xs[i]|` used outside `scope.spawn`, or a task that uses its slice other than `xs[i]`, or a slice resized while tasks write it. |
| `cfire/SPAWN-SHARED-MUT` | Concurrency | A spawned task writes through a pointer other tasks can reach. |
| `cfire/SQL-INJECTION-RISK` | Detailed rule | Dynamic String Concatenation or Interpolation in SQL Query |
| `cfire/STDLIB-ABI-LEAK` | Stdlib ABI | `extern "C"`, `abi.*` types, and variadic `...` parameters are restricted to `runtime/std/` internals and cannot appear in user code or exposed `pub` stdlib APIs. |
| `cfire/SYNTAX` | Syntax | The source does not parse. |
| `cfire/TRY-IN-DEFER` | Detailed rule | `try` Inside `defer` Block |
| `cfire/TRY-IN-NON-FALLIBLE-FN` | Detailed rule | `try` Inside Non-Fallible Function |
| `cfire/TRY-ON-OPTIONAL` | Detailed rule | Using `try` on Optional `T?` Instead of `or` |
| `cfire/TYPE-CAPABILITY` | Types | A type lacks an equality, ordering, hashing, or formatting capability required by an operator, sequence method (`sort`, `contains`, `sum`, `min`, `max`), `str.join`, or collection constructor (`SortedSet`, `SortedMap`, `PriorityQueue`, `MinQueue`, `Set`, `Map`). |
| `cfire/TYPE-ERROR` | Tooling | The C++ backend rejected generated code; Sema should have caught it (please report). |
| `cfire/TYPE-MISMATCH` | Types | A value of one type is used where another is required. |
| `cfire/UNDECLARED-IDENT` | Names | A name that is not declared, or a module used under the wrong alias. |
| `cfire/UNDECLARED-TYPE` | Names | A type name that is not a builtin, a type declared in the package, or a type parameter in scope. |
| `cfire/UNHANDLED-RESULT` | Errors | A fallible `T!` value used without `try` or `or`. |
| `cfire/UNKNOWN-ARG-LABEL` | Detailed rule | Unknown Labeled Argument |
| `cfire/UNKNOWN-ENUM-VARIANT` | Names | A variant that the enum does not declare. |
| `cfire/UNKNOWN-FIELD` | Names | A field or associated item that the type does not have. |
| `cfire/UNKNOWN-METHOD` | Names | A method that the receiver type does not have (closed builtin surface). |
| `cfire/UNKNOWN-MODULE` | Imports | An import path that names no known module. |
| `cfire/UNKNOWN-STDLIB-FN` | Names | A function that the stdlib module does not export. |
| `cfire/UNKNOWN-STDLIB-TYPE` | Names | A type that the stdlib module does not export, or a `build.*` type outside `build.cf`. |
| `cfire/UNKNOWN-TYPE` | Types | An expression whose type cannot be inferred (error in pure .cf, warning in C++ interop). |
| `cfire/UNREACHABLE-MATCH-ARM` | Detailed rule | Unreachable `match` Arm Shadowed by Earlier Pattern |
| `cfire/UNRESOLVED-PACKAGE` | Imports | A local package import that cannot be found. |
| `cfire/UNSATISFIED-CONSTRAINT` | Generics | A type argument that does not satisfy the interface constraint. |
| `cfire/UNSIGNED-COMPARE` | Numbers | A relational comparison against an unsigned value that is always true or always false (such as `u < 0` or `u >= 0`). |
| `cfire/UNUSED-IMPORT` | Hygiene | An import that is never referenced in its file (warning; removable with `cfire fix`). |
| `cfire/UNUSED-PARAM` | Hygiene | A parameter that is never read in its function or closure body; prefix with `_` to silence (warning). |
| `cfire/UNUSED-SYMBOL` | Hygiene | A private top-level type, function, global, or method that is never referenced; prefix with `_` or remove (warning). |
| `cfire/UNUSED-VAR` | Hygiene | A local variable binding that is never read; prefix with `_` or remove (warning). |
| `cfire/UNWRAPPED-OPTIONAL` | Errors | An optional `T?` value used where its non-optional `T` value is required without unwrapping (`or` / `if x := ...`). |
| `cfire/USE-AFTER-FREE` | Detailed rule | Use of a Slice View After Owner Invalidation |
| `cfire/USE-AFTER-MOVE` | Detailed rule | Use of Value After Explicit `move` |
| `cfire/WRONG-ARG-COUNT` | Types | A builtin called with the wrong number of arguments. |
<!-- cfire:diagnostics-table:end -->

---

# Part IV: Networking, Data, UI & AI

## Chapter 13: HTTP, SSE, WebSockets & TLS

### Unified Networking Stack
`core:net*` provides TCP, TLS 1.3, HTTP/1.1, SSE, WebSockets, and local IPC across all targets:

| Module | Primary Types | Desktop (macOS / Linux) | iOS (`--ios`) | Web (`--web`) | Restricted Sandbox Fallback |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `core:net` | `TcpListener`, `TcpStream`, `SocketPair` | POSIX `socket` / `bind` / `connect` (`AF_INET`) | POSIX `socket` (`AF_INET`) | Unsupported (use HTTP/WS) | In-process shared-memory ring buffer for loopback (`127.0.0.1` / `localhost`) when `EPERM`/`EACCES` occurs |
| `core:net/url` | `Url` | Native zero-allocation RFC 3986 parser | Native RFC 3986 parser | Native RFC 3986 parser | Native RFC 3986 parser |
| `core:net/tls` | `TlsStream`, `TlsListener`, `PemPair` | Runtime `dlopen` of `libssl` / `libcrypto` (OpenSSL 1.3+) | Apple `Foundation` / `Network.framework` | Browser TLS stack | In-process TLS stream framing over loopback |
| `core:net/http` | `Client`, `Server`, `Router`, `Request`, `Response`, `SseEvent` | Native `core:net` + `core:net/tls` (with `curl` fallback for external HTTPS if OpenSSL is absent) | Native `NSURLSession` synchronous bridge for external HTTPS; native `core:net` for local loopback | Browser `emscripten_fetch` synchronous XHR bridge | In-process router registry for `127.0.0.1` / `localhost` servers |
| `core:net/websocket` | `WebSocket`, `WsPair`, `WsServer`, `Frame` | RFC 6455 frame engine over `TcpStream` / `TlsStream` | RFC 6455 frame engine | RFC 6455 frame engine | In-memory `websocket.pair()` full-duplex channel |
| `core:net/ipc` | `Listener`, `Conn`, `PeerCred` | Private `0600` `AF_UNIX` streams + `SO_PEERCRED` / `LOCAL_PEERPID` | Owner-only Named Pipes (`PIPE_REJECT_REMOTE_CLIENTS`) + `EqualSid` | Unavailable (`connect` / `listen` return explicit error) | In-process local IPC loop |

### HTTP Router & Streaming SSE (`core:net/http`)
`router.dispatch(...)` tests middleware and routes in memory; `make(http.Server, 0)` binds an ephemeral loopback port:

| Function / Method | Signature | Description |
| :--- | :--- | :--- |
| `http.get` | `fn(url: str, headers = {}, verify_peer: bool = true, timeout_ms: i64 = 30000) -> Response!` | Sends an `HTTP GET` request over `http://` or `https://` with an end-to-end deadline (`0` disables; `verify_peer: false` accepts self-signed certificates). |
| `http.post` / `http.request` | `fn(url: str, body: str, ..., timeout_ms: i64 = 30000) -> Response!` | Sends an `HTTP POST` or custom HTTP verb (`PUT`, `PATCH`, `DELETE`) with headers and an end-to-end `timeout_ms` deadline. |
| `http.post_sse` | `fn(url: str, body: str, headers: collections.Map[str, str] = ..., on_event: fn(SseEvent) -> bool, ..., timeout_ms: i64 = 30000) -> Response!` | Streams `text/event-stream` chunks in real time, invoking `on_event` for each frame until the stream ends or `on_event` returns `false`. |
| `make(http.Router)` | `-> Router` | Constructs a pattern-matching router supporting static paths, `:param` segments, and `*` wildcards. |
| `router.get` / `post` / `put` / `delete_` | `fn(pattern: str, handler: fn(Request) -> Response)` | Registers a route handler for the specified HTTP method and path pattern. |
| `router.use` | `fn(middleware: fn(Request) -> i32)` | Runs before route dispatch (`0` continues; non-zero HTTP status code short-circuits). |
| `router.dispatch` | `fn(req: Request) -> Response` | Executes middleware and route matching in memory without opening a network socket. |
| `make(http.Server, port, host: "0.0.0.0")` / `http.serve_in_background` | `-> HttpServer!` | Binds a multi-threaded HTTP/1.1 or HTTPS (TLS 1.3) server (`0` picks an ephemeral port via `server.port()`, `host: "127.0.0.1"` binds loopback only); move-safe even after starting background serving. |
| `ipc.listen` / `ipc.connect` / `conn.peer_credentials` | `-> ipc.Listener!` / `ipc.Conn!` / `ipc.PeerCred!` | Same-machine private IPC (`core:net/ipc`) using `0600` `AF_UNIX` sockets on POSIX and owner-only Named Pipes on Windows with OS-verified peer PID/UID/same-user credentials (`PeerCred{pid, same_user, uid}`). |

```cfire
package main

import "core:net/http"

fn main() -> void! {
    mut router := make(http.Router)

    // Middleware: return 0 to continue or an HTTP status code to halt dispatch
    router.use(|req: http.Request| -> i32 {
        if req.path == "/forbidden" { return i32(403) }
        return i32(0)
    })

    // Parameterized GET route: /users/:id?format=compact
    router.get("/users/:id", |req: http.Request| -> http.Response {
        uid := req.param("id")
        fmt := req.query("format")
        return http.Response.json(200, "{\"id\":\"" + uid + "\",\"format\":\"" + fmt + "\"}")
    })

    // Server-Sent Events (SSE) endpoint returning text/event-stream frames
    router.post("/v1/stream", |req: http.Request| -> http.Response {
        mut res := http.Response.text(200, "event: token\ndata: {\"chunk\":\"hello\"}\n\nevent: done\ndata: [DONE]\n\n")
        res.set_header("Content-Type", "text/event-stream")
        return res
    })

    // 1. Zero-socket in-memory dispatch for fast unit tests
    synth := router.dispatch(http.Request{ method: "GET", path: "/users/42?format=full" })
    println("In-memory status={}, body={}", synth.status, synth.body)

    // 2. Live loopback server on an ephemeral port
    mut server := try make(http.Server, 0)
    defer server.stop()
    server.serve_in_background(router)

    base := "http://127.0.0.1:{server.port()}"
    live := try http.get(base + "/users/99?format=compact")
    println("Live GET status={}, body={}", live.status, live.body)

    // 3. Consume SSE stream in real time
    mut chunks: []str = []
    try http.post_sse(base + "/v1/stream", "{}", |ev: http.SseEvent| -> bool {
        chunks.push(ev.event + ":" + ev.data)
        return ev.data != "[DONE]"
    })
    println("SSE events ({}): {}", chunks.length(), chunks[0])
}
```
```text
# Output:
In-memory status=200, body={"id":"42","format":"full"}
Live GET status=200, body={"id":"99","format":"compact"}
SSE events (2): token:{"chunk":"hello"}
```

### WebSockets & Self-Signed TLS 1.3 (`core:net/websocket`, `core:net/tls`)
Mount WebSockets via `router.ws("/path", ...)` and generate ephemeral in-memory RSA-2048 certs via `tls.generate_self_signed_pem("localhost")`:

| Function / Method | Signature | Description |
| :--- | :--- | :--- |
| `tls.available()` | `fn() -> bool` | Returns `true` if the OpenSSL 1.3 dynamic bridge (`libssl` / `libcrypto`) is available on the host. |
| `tls.generate_self_signed_pem(cn)` | `fn(cn: str = "localhost") -> PemPair!` | Generates an ephemeral RSA-2048 X.509 v3 certificate and private key in memory (`.cert_pem`, `.key_pem`). |
| `websocket.pair()` | `fn() -> WsPair` | Returns a connected in-memory `WsPair { client, server }` for zero-socket RFC 6455 frame testing. |
| `websocket.connect(url)` | `fn(url: str) -> WebSocket!` | Performs an RFC 6455 HTTP `Upgrade: websocket` handshake over `ws://` or `wss://`. |
| `ws.send_text(msg)` / `ws.recv_text()` | `fn(str) -> void!` / `fn() -> str!` | Sends or receives a UTF-8 text WebSocket frame (`0x1`) with automatic RFC 6455 §5.3 client masking. |
| `ws.send_binary(b)` / `ws.recv_binary()` | `fn([]byte) -> void!` / `fn() -> []byte!` | Sends or receives a binary WebSocket frame (`0x2`). |

```cfire
package main

import "core:net/http"
import "core:net/tls"
import "core:net/websocket"

fn main() -> void! {
    mut router := make(http.Router)
    router.ws("/ws/echo", |req: http.Request, mut ws: websocket.WebSocket| {
        msg := ws.recv_text() or ""
        if msg != "" {
            _ = ws.send_text("echo:" + msg)
        }
        _ = ws.close()
    })

    mut srv := try make(http.Server, 0)
    defer srv.stop()
    srv.serve_in_background(router)

    mut client := try websocket.connect("ws://127.0.0.1:{srv.port()}/ws/echo")
    defer { _ = client.close() }
    try client.send_text("cfire-frame")
    reply := try client.recv_text()
    println("WS reply: {}", reply)

    if tls.available() {
        pem := try tls.generate_self_signed_pem("localhost")
        mut tls_router := make(http.Router)
        tls_router.get("/secure", |req: http.Request| -> http.Response {
            return http.Response.text(200, "TLS-1.3-OK")
        })
        mut tls_srv := try make(http.Server, 0, tls: http.TlsConfig{cert_pem: pem.cert_pem, key_pem: pem.key_pem})
        defer tls_srv.stop()
        tls_srv.serve_in_background(tls_router)

        sec := try http.get("https://127.0.0.1:{tls_srv.port()}/secure", verify_peer: false)
        println("HTTPS status={}, body={}", sec.status, sec.body)
    }
}
```
```text
# Output:
WS reply: echo:cfire-frame
HTTPS status=200, body=TLS-1.3-OK
```

### SSH, PTY, SFTP & Port Forwarding (`ext:net/ssh`)
Wraps required system `libssh` with RAII `Session` and `Channel` handles:

| Function / Method | Signature | Description |
| :--- | :--- | :--- |
| `ssh.connect` | `fn(host: str, port: u16 = u16(22), user: str = "", timeout_ms: i64 = i64(10000)) -> Session!` | Opens an SSHv2 session with configurable timeout and host-key inspection (`.host_key_fingerprint()`, `.is_known_host()`, `.write_known_host()`). |
| `auth_*` | `auth_agent()` / `auth_publickey_file(path, pass)` / `auth_publickey_mem(pem, pass)` / `auth_password(pw)` | Authenticates the session via SSH agent, key file, in-memory PEM key, or password. |
| `sess.exec` | `fn(command: str) -> ExecResult!` | Executes a remote command and captures stdout, stderr, and exit code. |
| `sess.open_pty` | `fn(term: str = "xterm-256color", cols: i32 = i32(80), rows: i32 = i32(24)) -> Channel!` | Opens an interactive PTY channel supporting `.read_text()`, `.write_text()`, `.read_bytes()`, `.write_bytes()`, `.resize_pty(cols, rows)`, and `.is_eof()`. |
| `sess.sftp_*` | `sftp_write_text` / `sftp_read_text` / `sftp_write_bytes` / `sftp_read_bytes` / `sftp_list_dir` / `sftp_mkdir` / `sftp_remove` | Performs SFTP file/directory operations and returns `SftpEntry` listings. |
| `sess.open_forward` | `fn(remote_host: str, remote_port: u16, source_host: str = "127.0.0.1", source_port: u16 = u16(0)) -> Channel!` | Opens a direct TCP port-forwarding tunnel over the SSH session. |
| `ssh.enable_mock_server` | `fn(enabled: bool = true)` | Deterministic loopback mock server hook for `cfire test` (`CFIRE_TEST_MODE` only). |

```cfire
package main

import "ext:net/ssh"

fn deploy_and_check(host: str, user: str) -> void! {
    mut sess := try ssh.connect(host, u16(22), user, i64(10000))
    defer sess.close()
    try sess.auth_agent()

    res := try sess.exec("uname -s")
    println("Remote OS: {}", res.stdout)

    try sess.sftp_write_text("/tmp/release.txt", "ready\n", u32(0o644))
    mut pty := try sess.open_pty("xterm-256color", i32(80), i32(24))
    defer pty.close()
    try pty.resize_pty(i32(120), i32(36))
    _ = try pty.write_text("exit\n")
}

fn main() {
    _ = deploy_and_check
    println("ext:net/ssh example type-checked")
}
```

---

## Chapter 14: JSON, SQLite, Zstd & Cryptography

### Typed JSON & Schema Synthesis (`core:json`)
Parses and serializes structs, slices, maps, and `T?` directly via compile-time reflection (use `json.parse_dynamic` for untyped DOM):

| Function | Signature | Description |
| :--- | :--- | :--- |
| `json.parse[T]` | `fn[T](raw: str) -> T!` | Parses a UTF-8 JSON string into struct, slice, map, or primitive `T`. Honors `json` and `validate` field tags. |
| `json.parse_strict[T]` | `fn[T](raw: str) -> T!` | Same as `json.parse[T]`, but returns an error on any unknown JSON field in `T` or nested structs/slices. |
| `json.stringify[T]` | `fn[T](val: T, pretty: bool = false) -> str` | Serializes `val` to compact (`pretty = false`) or 2-space indented (`pretty = true`) JSON. |
| `json.schema[T]` | `fn[T]() -> str` | Generates a Draft 2020-12 JSON Schema object describing `T`'s fields and `required` constraints. |
| `json.parse_dynamic` | `fn(raw: str) -> json.Value!` | Parses untyped JSON into a navigable `json.Value` DOM tree (`.get(k)`, `.at(i)`, `.as_str()`, `.as_f64()`). |

```cfire
package main

import "core:json"

type Metric struct {
    Name:  str   `json:"name"`
    Value: f64   `json:"value"`
    Tags:  []str `json:"tags"`
    Note:  str?  `json:"note"`
}

fn main() -> void! {
    raw := "{\"name\":\"cpu.load\",\"value\":92.5,\"tags\":[\"prod\",\"us-east\"],\"note\":null}"
    m := try json.parse[Metric](raw)
    println("Parsed: {} = {:.1f} (tags={}, has_note={})", m.Name, m.Value, m.Tags.length(), m.Note != none)

    encoded := json.stringify(m)
    schema  := json.schema[Metric]()
    println("Encoded: {}", encoded)
    println("Schema has properties: {}", schema.contains("\"properties\""))

    dom := try json.parse_dynamic(raw)
    println("Dynamic lookup: name={}, tag[0]={}", dom["name"].as_str(), dom["tags"][0].as_str())
}
```
```text
# Output:
Parsed: cpu.load = 92.5 (tags=2, has_note=false)
Encoded: {"name":"cpu.load","value":92.5,"tags":["prod","us-east"],"note":null}
Schema has properties: true
Dynamic lookup: name=cpu.load, tag[0]=prod
```

### Embedded SQLite WAL & Vector Search (`ext:db/sqlite`)
Embeds SQLite 3 in WAL mode with struct row mapping (`sql`/`json` tags), transactions (`db.tx`), and SIMD vector functions (`vec_cosine_similarity`, `vec_l2_distance`).

> [!IMPORTANT]
> Dynamic SQL strings in `exec`/`query`/`query_one` fail with `cfire/SQL-INJECTION-RISK`. Bind values via `?1`, `?2`, or use `db.exec_script` for trusted multi-statement migrations.

| Function / Method | Signature | Description |
| :--- | :--- | :--- |
| `sqlite.open(path)` | `fn(path: str) -> DB!` | Opens a SQLite 3 database at `path` (or `":memory:"`), enables `WAL`, and registers `vec_cosine_similarity` & `vec_l2_distance`. |
| `db.exec(sql, ...args)` | `fn(sql: str, ...args) -> i64!` | Binds variadic arguments (`i32`, `i64`, `f64`, `bool`, `str`, `[]byte`, `[]f32`) to `?1`, `?2`, ... and returns affected rows. |
| `db.exec_script(sql)` | `fn(sql: str) -> void!` | Runs trusted multi-statement SQL scripts (such as schema migrations) without the compile-time constant check required by `exec`/`query`. |
| `db.query[T](sql, ...args)` | `fn[T](sql: str, ...args) -> []T!` | Executes a `SELECT` query and maps each row into struct `T` via `` `sql:"..."` `` / `` `json:"..."` `` tags. |
| `db.query_one[T](sql, ...args)` | `fn[T](sql: str, ...args) -> T?!` | Returns the first matching row as `T?` (`none` if the result set is empty). |
| `db.tx(fn_body)` | `fn(body: fn() -> void!) -> void!` | Wraps `body()` in `BEGIN IMMEDIATE` ... `COMMIT`, automatically issuing `ROLLBACK` on error. |

```cfire
package main

import "ext:db/sqlite"

type DocHit struct {
    Id:    i64 `sql:"id"`
    Title: str `sql:"title"`
    Score: f64 `sql:"score"`
}

fn main() -> void! {
    mut db := try sqlite.open(":memory:")
    defer db.close()

    try db.exec("CREATE TABLE docs (id INTEGER PRIMARY KEY, title TEXT, embedding BLOB)")

    v1: []f32 = [0.95, 0.05, 0.0]
    v2: []f32 = [0.10, 0.90, 0.0]
    v3: []f32 = [0.85, 0.15, 0.0]
    // Atomic transaction inserting 3 normalized 3D embeddings as IEEE-754 f32 BLOBs
    try db.tx(|| -> void! {
        try db.exec("INSERT INTO docs (title, embedding) VALUES (?1, ?2)", "Kernel Scheduler", v1)
        try db.exec("INSERT INTO docs (title, embedding) VALUES (?1, ?2)", "HTTP Router",      v2)
        try db.exec("INSERT INTO docs (title, embedding) VALUES (?1, ?2)", "SQLite WAL Engine", v3)
    })

    // Query top-2 nearest documents using the built-in SIMD vec_cosine_similarity SQL function
    query_vec: []f32 = [1.0, 0.0, 0.0]
    hits := try db.query[DocHit](
        "SELECT id, title, vec_cosine_similarity(embedding, ?1) AS score FROM docs ORDER BY score DESC LIMIT 2",
        query_vec
    )

    for hit in hits {
        println("#{} {} (cosine={:.4f})", hit.Id, hit.Title, hit.Score)
    }
}
```
```text
# Output:
#1 Kernel Scheduler (cosine=0.9986)
#3 SQLite WAL Engine (cosine=0.9848)
```

### Compression, Encryption & Hashing (`ext:compress/zstd`, `core:crypto/*`)

| Module | Function | Signature | Description |
| :--- | :--- | :--- | :--- |
| `ext:compress/zstd` | `zstd.compress_str` / `decompress_str` | `fn(data: str, level: i32 = 3) -> []byte!` / `fn(frame: []byte) -> str!` | Compresses/decompresses RFC 8878 Zstandard frames with XXH64 checksum verification. |
| `core:crypto/sha256` | `sha256.hash` / `sha256.hash_hex` | `fn(data: str) -> [32]byte` / `str` | FIPS 180-4 SHA-256 digest as a 32-byte array or 64-char hex string. |
| `core:crypto/blake3` | `blake3.hash` / `blake3.hash_hex` | `fn(data: str) -> [32]byte` / `str` | Cryptographic BLAKE3 hash (plus `keyed_hash_hex` for 32-byte keyed MACs). |
| `core:crypto/hmac` | `hmac.sha256_hex` / `hmac.verify` | `fn(key: str, msg: str) -> str` / `bool` | RFC 2104 `HMAC-SHA256` with constant-time `O(N)` tag comparison. |
| `core:crypto/aes` | `aes.encrypt_gcm` / `aes.decrypt_gcm` | `fn(key: []byte, nonce: []byte, plaintext: []byte, aad: []byte = {}) -> []byte!` | NIST SP 800-38D `AES-256-GCM` authenticated encryption (32-byte key, 12-byte IV, 16-byte tag). |
| `ext:crypto/sodium` | `pwhash` / `blake2b` / `aead_xchacha20poly1305_*` | `libsodium`-backed (`-lsodium`) | Memory-hard Argon2id KDF, BLAKE2b hashing, subkey derivation, and XChaCha20-Poly1305 AEAD (requires system `libsodium`). |
| `core:encoding/base64` | `base64.encode` / `decode` / `encode_url` / `decode_url` | `fn(...)` | RFC 4648 standard and URL-safe Base64 encoding and decoding. |
| `core:encoding/hex` | `hex.encode` / `hex.decode` | `fn(...)` | Lowercase hexadecimal encoding and decoding. |
| `core:encoding/csv` | `csv.parse` / `csv.stringify` | `fn(...)` | RFC 4180 CSV record parsing and formatting. |

```cfire
package main

import "ext:compress/zstd"
import "core:crypto/aes"
import "core:crypto/hmac"
import "core:crypto/sha256"
import "core:encoding/hex"

fn main() -> void! {
    payload := "ts=1730419200 level=INFO msg=\"request completed\" latency_ms=4.2\n"
    compressed := try zstd.compress_str(payload, 3)
    restored   := try zstd.decompress_str(compressed)
    println("Zstd round-trip match: {} (frame={} bytes)", restored == payload, compressed.length())

    key := sha256.hash_bytes("master-secret-passphrase")
    nonce := try hex.decode("000102030405060708090a0b")
    aad   := try hex.decode("feedface")

    ciphertext := try aes.encrypt_gcm(key, nonce, compressed, aad)
    decrypted  := try aes.decrypt_gcm(key, nonce, ciphertext.ciphertext, ciphertext.tag, aad)
    final_str  := try zstd.decompress_str(decrypted)

    mac := hmac.sha256_hex("webhook-secret", final_str)
    println("AES-GCM + Zstd verified: {}, HMAC valid: {}", final_str == payload, hmac.verify("webhook-secret", final_str, mac))
}
```
```text
# Output:
Zstd round-trip match: true (frame=73 bytes)
AES-GCM + Zstd verified: true, HMAC valid: true
```

---

## Chapter 15: Graphics & Native UI Options

### Choosing a UI Stack
| Need | Use | Platforms |
| :--- | :--- | :--- |
| Forms, dashboards, editors, mobile apps | `ext:webui` (Chapter 18) | macOS, iOS, Linux, Windows |
| Immediate-mode 2D GPU canvas | `ext:gfx/surface` (Metal / GL 3.3 / WebGL2 + CPU fallback) | macOS, iOS, Linux, Windows, WASM |
| Offscreen RGBA8 raster & PNG/JPEG | `ext:gfx/raster` (vendored `stb_image` / `stb_truetype`) | All targets |
| External 3D / game engines (raylib, SDL) | `import c` / `import cpp` + `build.cf` (Chapter 11) | Wherever supported |
| Browser console / canvas shell | `cfire run --web` (`--web-profile=canvas`) | WebAssembly |

`vendor:raylib` and `vendor:raygui` are retired (`cfire/RETIRED-API`); import raylib via `import cpp` / `pkg_config` instead.

### 2D Rasterizer & GPU Surface (`ext:gfx/raster`, `ext:gfx/surface`)
`ext:gfx/raster` draws anti-aliased SDF shapes, icons, and UTF-8 text to RGBA8 images. `ext:gfx/surface` adds an adaptive 0/30/120 Hz GPU window loop, physics (`Spring`, `MomentumScroll`), custom shaders, and CPU parity (`render_offscreen(false)`):

| Module | Key Functions / Methods | Description |
| :--- | :--- | :--- |
| `ext:gfx/raster` | `raster.create(w, h, fill)`, `draw_rect`, `draw_rounded_rect`, `draw_circle`, `draw_line`, `draw_arc`, `draw_tri`, `draw_icon`, `draw_text` | CPU RGBA8 SDF drawing with `Color` helpers (`rgba`, `rgb`, `from_hex`) and embedded fallback font. |
| `ext:gfx/raster` | `encode_png`, `encode_jpeg`, `decode_image`, `save_png`, `save_jpeg`, `load_image`, `measure_text`, `wrap_text` | Cached PNG/JPEG codecs, font metrics, word wrapping, and QA helpers (`luma_spread`, `mean_abs_diff`). |
| `ext:gfx/surface` | `surface.run(title, w, h, on_frame, on_lifecycle)`, `set_frame_mode`, `request_active_frames`, `request_ambient_fps` | Adaptive 0/30/120 Hz native GPU window loop with low-power awareness and touch/key input queue (`pop_input`). |
| `ext:gfx/surface` | `begin_frame`, `push_rect`, `push_rounded_rect`, `push_glow_rect`, `push_circle`, `push_grid`, `push_icon`, `push_text`, `push_clip`, `push_texture` | Immediate-mode 2-PSO Fast/Rich SDF command list with custom shader effects (`register_custom_effect`). |
| `ext:gfx/surface` | `make_spring`, `make_scroll`, `init_headless`, `render_offscreen(prefer_gpu)`, `shutdown_headless` | Built-in UI physics and headless GPU/CPU parity rendering for automated `cfire test` verification. |

```cfire
package main

import "ext:gfx/raster"
import "ext:gfx/surface"

fn main() -> void! {
    // 1. CPU 2D SDF drawing + PNG encoding via ext:gfx/raster
    mut img := raster.create(128, 64, raster.from_hex(0x0B162B))
    img.draw_rounded_rect(8.0, 8.0, 112.0, 48.0, 8.0, 1.5, raster.from_hex(0x162440), raster.from_hex(0xF97316))
    img.draw_icon(32.0, 32.0, 18.0, raster.Icon::Star, 2.0, raster.rgb(1.0, 0.8, 0.2))
    img.draw_text(52.0, 26.0, 14.0, raster.Align::Left, raster.font_id(raster.FontRole::Bold), raster.rgb(1.0, 1.0, 1.0), "cfire")
    png_bytes := try raster.encode_png(img)

    // 2. Headless GPU-parity canvas via ext:gfx/surface (CPU fallback)
    surface.init_headless(128.0, 64.0, 2.0)
    defer surface.shutdown_headless()
    surface.begin_frame(surface.from_hex(0x0B162B))
    surface.push_rect(surface.rect(8.0, 8.0, 112.0, 48.0), 8.0, 1.5, surface.from_hex(0x142038), surface.from_hex(0x3B82F6))
    surface.push_circle(64.0, 32.0, 12.0, 2.0, surface.from_hex(0xF97316), surface.rgb(1.0, 1.0, 1.0))
    rendered := try surface.render_offscreen(false)

    println("raster={}x{} png_ok={} surface={}x{}", img.width, img.height, png_bytes.length() > 0, rendered.width, rendered.height)
}
```
```text
# Output:
raster=128x64 png_ok=true surface=256x128
```

### Tactile Haptics & OS Share (`ext:haptics`, `ext:platform`)

| Module | Functions | Platform Behavior |
| :--- | :--- | :--- |
| `ext:haptics` | `is_supported()`, `init()`, `on_lifecycle(active)`, `impact(style)`, `selection()`, `notify(kind)`, `transient(intensity, sharpness)`, `set_continuous(active, intensity, sharpness)` | Real actuators on iOS/macOS; `is_supported() == false` safe no-op on Linux, Windows, and WASM. |
| `ext:platform` | `is_share_supported()`, `share_file(path, title)`, `share_text(text, title)`, `reveal_file(path)` | Opens `UIActivityViewController` / `NSSharingServicePicker` / Web Share / file explorer; returns clean typed errors on headless targets. |

```cfire
package main

import "ext:haptics"
import "ext:platform"

fn notify_export(path: str) {
    haptics.init()
    if haptics.is_supported() {
        haptics.notify(0)
        haptics.transient(f32(0.8), f32(0.6))
    }
    if platform.is_share_supported() {
        _ = platform.share_file(path, "Export") or {}
    } else {
        _ = platform.reveal_file(path) or {}
    }
}

fn main() {
    _ = notify_export
    println("ext:haptics and ext:platform example type-checked")
}
```

---

## Chapter 16: Audio Synthesis & Real-Time DSP

### Lock-Free 64-Voice Mixer (`ext:audio`)
64-voice stereo `f32` mixer, procedural SFX, real-time SPSC streams, RIFF/WAV codec, and portable deterministic math (`-ffp-contract=off` + libm-free kernels for identical sample bytes across platforms and backends):

| Target Platform | Hardware Backend | Mixer Architecture | Headless / CI Fallback |
| :--- | :--- | :--- | :--- |
| **macOS & iOS (`__APPLE__`)** | `AudioToolbox.framework` (`AudioQueueNewOutput`) | 64-voice lock-free `f32` stereo mixer + 32-stream ring buffers with linear pitch resampling and constant-power stereo panning | Automatic software mixer when `CFIRE_HEADLESS_TEST=1` or no audio output device is present |
| **Linux (`__linux__`)** | Runtime `dlopen("libasound.so.2")` (ALSA PCM non-blocking thread) | Identical 64-voice lock-free `f32` stereo mixer | Automatic fallback if `libasound.so.2` or `/dev/snd` is unavailable |
| **WebAssembly (`__EMSCRIPTEN__`)** | Browser `AudioContext` + `ScriptProcessorNode` (auto-resumed on gesture) | Identical 64-voice `f32` stereo mixer | Software buffer advancement in headless Node/WASM |

| Category | Function / Method | Signature | Description |
| :--- | :--- | :--- | :--- |
| **Lifecycle & Metering** | `audio.init` / `audio.close` | `fn(sample_rate: i32 = 48000, channels: i32 = 2) -> void!` / `fn()` | Starts and stops the hardware audio device and mixer thread. |
| **Lifecycle & Metering** | `audio.rms_level` / `audio.peak_level` | `fn() -> f32` / `fn() -> f32` | Returns live master RMS (`rms_level`) or Peak (`peak_level`) amplitude in `[0.0, 1.0]`. |
| **Music Theory Helpers** | `audio.note` / `midi_hz` / `semitones` / `db` / `chord_notes` / `transpose_notes` / `scale_notes` | `fn(...)` | Converts note names (`"F#4"`), MIDI numbers, semitone ratios, decibels, chord symbols (`chord_notes("Cmaj7", 3)`, `"Am3"`), transpositions, and scales (`Scale::PentatonicMinor`, etc.). |
| **Procedural Synthesis** | `audio.gen_tone` / `gen_chirp` / `gen_sfx` | `fn(...) -> Wave` | Synthesizes PolyBLEP waveforms (`Sine`, `Square`, `Saw`, `Triangle`, `Noise`), frequency sweeps, or game SFX (`Tap`, `Coin`, `Laser`, `Explosion`, `PowerUp`, `Jump`, `Alert`). |
| **Studio `Wave` DSP Chain** | `.lowpass` / `.highpass` / `.bandpass` / `.filter_ex` / `.filter_sweep` / `.saturate` / `.soft_limit` / `.normalize` / `.gain_db` / `.fade_in` / `.fade_out` / `.trim_silence` / `.set_pan` / `.stereo_widen` / `.chorus` / `.chorus_ex` / `.reverb` / `.reverb_ex` / `.echo` / `.delay_ex` / `.mix` / `.append` / `.slice` / `.clone` / `.reverse` / `.pitch_shift` / `.peak_db` / `.rms_db` / `.wrap_loop` | `mut self: Wave` | In-place studio EQ, swept biquad filters, tanh saturation, dynamics, stereo widening, quadrature chorus, ping-pong echo/delay, Schroeder-diffused 4×4 Hadamard FDN reverb (equal-power dry/wet, auto-tail by default), resampling mix/append, slicing, deep cloning, reversing, pitch shifting, loudness metrics, and seamless loop tail wrapping. |
| **Anti-Repetition Playback** | `audio.sound_bank(waves, cooldown_ms)` / `sound.play_ex(PlayOpts{...})` / `bank.play(PlayOpts{...})` | `SoundBank` / `Sound` | No-immediate-repeat variation pool with per-trigger pitch/gain jitter, `.len()`, `.set_volume()`, and cooldown throttling. |
| **RIFF/WAV Codec** | `audio.encode_wav` / `decode_wav` / `save_wav` / `load_wav` | `fn(...)` | Encodes/decodes 8/16/24-bit PCM and 32-bit float RIFF/WAV in memory or on disk. |
| **Polyphonic `Sound`** | `audio.load_sound_from_wave` / `sound.play` | `fn(wave: Wave) -> Sound` | Uploads PCM frames into the mixer and triggers polyphonic playback with `.set_volume`, `.set_pitch`, `.set_pan`, `.set_looping`. |
| **Real-Time `Stream`** | `audio.open_stream` / `needs_data` / `push_samples` / `play` / `pause` / `resume` / `is_playing` / `stop` / `close` | `Stream` methods | Lock-free SPSC ring buffer for real-time custom DSP synthesis. |

### Streaming Real-Time DSP & Encoding RIFF/WAV Files
```cfire
package main

import "ext:audio"
import "core:fs"

fn main() -> void! {
    try audio.init(48000, 2)
    defer audio.close()
    audio.set_master_volume(0.85)

    // 1. Procedural SFX with polyphonic pitch and stereo pan parameters
    coin_wave := audio.gen_sfx(audio.SfxPreset::Coin)
    coin_sfx  := audio.load_sound_from_wave(coin_wave)
    coin_sfx.set_volume(0.9)
    coin_sfx.set_pitch(1.15)
    coin_sfx.set_pan(-0.25) // Slightly left of center
    coin_sfx.play()

    // 2. Real-time push DSP stream (48 kHz stereo interleaved f32)
    stream := try audio.open_stream(48000, 2)
    chirp  := audio.gen_chirp(220.0, 880.0, 0.05, audio.Waveform::Triangle, 0.5)
    if stream.needs_data(2048) {
        stream.push_samples(chirp.samples)
    }

    // 3. In-memory RIFF/WAV encoding and disk round-trip verification
    wav_bytes := audio.encode_wav(chirp)
    wav_path  := "chirp_test.wav"
    defer { _ = fs.remove(wav_path) }
    try audio.save_wav(chirp, wav_path)

    decoded := try audio.load_wav(wav_path)
    println("WAV bytes: {}, frames: {}, channels: {}, rms>=0: {}",
        wav_bytes.length(), decoded.frame_count(), decoded.channels, audio.rms_level() >= 0.0)
}
```
```text
# Output:
WAV bytes: 9644, frames: 2400, channels: 2, rms>=0: true
```

### Instruments, SFX Designer & Sequencer (`ext:audio/synth`)
40 editable, JSON-serializable instrument profile presets (`DrumProfile`, `KeyProfile`, `PluckProfile`, `VoiceProfile`, `SynthProfile`):

| Profile Family | Struct | Starter Presets (40 Total) |
| :--- | :--- | :--- |
| **Drums (12)** | `DrumProfile` | `kick_808`, `kick_acoustic`, `kick_sub`, `snare_crisp`, `snare_lofi`, `hihat_closed`, `hihat_open`, `clap_909`, `tom_floor`, `woodblock`, `rimshot`, `ui_click_mech` |
| **Keys, Organ & Mallets (9)** | `KeyProfile` | `piano_felt`, `piano_grand`, `rhodes`, `organ_hammond`, `marimba`, `kalimba`, `vibraphone`, `glass_chime`, `ui_crystal` |
| **Plucked Strings (6)** | `PluckProfile` | `guitar_nylon`, `guitar_steel`, `harp`, `pizzicato`, `upright_bass`, `koto` |
| **Formant Voices & Barks (6)** | `VoiceProfile` | `choir_pad`, `solo_vocal`, `whisper_voice`, `robot_vocoder`, `char_bark_friendly`, `char_bark_gruff` |
| **Analog / FM Synths (7)** | `SynthProfile` | `warm_pad`, `bowed_strings`, `brass_stab`, `analog_bass`, `synth_pluck`, `fm_bell`, `sci_fi_ui` |

Choose the composition workflow that fits your game or app:

| Workflow | Entry Point | Core Methods |
| :--- | :--- | :--- |
| **3-Layer SFX Designer** | `synth.design(duration_sec, sample_rate)` | `trim_tail_db`, `.add_transient(ms, hz, q, gain_db, noise, offset_sec, pan)`, `.add_drum(drum, offset, gain_db, pan, velocity)`, `.add_note(inst, note, offset, dur, gain_db, pan, velocity)`, `.add_chord(inst, notes, offset, dur, strum_sec, gain_db, pan, velocity)`, `.add_wave(w, offset, gain_db, pan)`, `.render(seed)`, `.render_variants(count, jitter, seed)` (pair with `audio.sound_bank`). |
| **Beat Sequencer & Seamless Loops** | `synth.sequence(bpm, beats, sample_rate)` | `seq.swing`, `seq.swing_div`, `seq.dry_voices`, `.loop_sec()`, `.set_track(name)`, `.drum_grid(drum, pattern, step_beats, gain_db, pan)` (`X`=accent, `x`=hit, `o`=ghost, `.`=rest; `\|`, spaces ignored), `.note(..., gain_db, pan)`, `.chord(..., gain_db, pan)`, `.arpeggio(..., gain_db, pan)`, `.progression(..., gain_db, pan)`, `.render(loop_seamless, seed)`, `.render_unwrapped(seed)`, `.render_track(name, loop_seamless, seed)`, `.render_track_unwrapped(name, seed)`. |
| **Real-Time Polyphonic Synth** | `synth.poly_synth(sample_rate, max_voices)` | Per-voice patch snapshots & isolated aux reverb sends (incl. real-time drums, stereo choir & dual-string pluck): `.set_instrument(inst)`, `.set_volume(vol)`, `.set_reverb(ReverbOpts)`, `.note_on_with(id, inst, note, vel)`, `.note_on_hz_with(id, inst, hz, vel)`, `.trigger_drum(id, drum, vel)`, `.note_on(id, note, vel)`, `.note_off(id)`, `.set_pitch_bend(semis)`, `.set_sustain_pedal(down)`, `.all_notes_off()`, `.render_block(frames)`, `.pump(stream, target_frames, chunk)`. |

```cfire
package main

import "core:json"
import "ext:audio"
import "ext:audio/synth"

fn main() -> void! {
    // 1. Beat-synced seamless loop with studio Wave DSP post-processing
    mut seq := synth.sequence(96.0, 4.0)
    seq.swing = 0.14
    seq.drum_grid(synth.kick_808(), "X.......x..x....")
    mut felt := synth.piano_felt()
    felt.warmth = 0.78
    seq.chord(synth.Instrument::Key(felt), 0.0, audio.chord_notes("Cmaj7"), 3.5, 0.03)
    mut loop_wave := seq.render(true)
    loop_wave.lowpass(12000.0)
    loop_wave.normalize(-1.5)

    // 2. Layered 3-stage UI click bank (Transient + Body + Tail)
    mut click_design := synth.design(0.08)
    click_design.add_transient(5.0, 3400.0, 2.0, -9.0)
    click_design.add_drum(synth.ui_click_mech(), 0.0, -3.0)
    click_design.add_note(synth.Instrument::Key(synth.ui_crystal()), "G6", 0.004, 0.045, -14.0)
    variants := click_design.render_variants(4)

    // 3. Expressive formant character bark + JSON profile round-trip
    bark := synth.char_bark_friendly().render_bark("Ready?", "E4", 1.1)
    encoded := json.stringify(felt)
    decoded := try json.parse[synth.KeyProfile](encoded)

    println("loop_frames={} variants={} bark_ok={} json_ok={}",
        loop_wave.frame_count(), variants.length(), bark.frame_count() > 0, decoded.warmth > 0.77)
}
```
```text
# Output:
loop_frames=120000 variants=4 bark_ok=true json_ok=true
```

---

## Chapter 17: LLMs, Multimodal RAG & MCP

### Unified Cloud & Local Inference (`ext:ai`)

| Constructor | Default Base URL | Auth Env Var | Capabilities |
| :--- | :--- | :--- | :--- |
| `ai.openai(api_key = "")` | `https://api.openai.com/v1` | `OPENAI_API_KEY` | `/chat/completions`, `/embeddings`, SSE streaming, `json_schema`, tools, vision/PDF/audio |
| `ai.anthropic(api_key = "")` | `https://api.anthropic.com/v1` | `ANTHROPIC_API_KEY` | `/v1/messages`, SSE streaming, tool use, native image/PDF blocks |
| `ai.gemini(api_key = "")` | `https://generativelanguage.googleapis.com/v1beta` | `GEMINI_API_KEY` | `:generateContent`, `:streamGenerateContent`, `:embedContent`, `responseSchema`, `inlineData` |
| `ai.ollama(host = "http://127.0.0.1:11434")` | `http://127.0.0.1:11434` | `OLLAMA_HOST` | Local `/v1/chat/completions` & `/api/embed` (vision, tools, structured JSON schema) |
| `ai.local()` / `ai.apple()` | On-device (`NaturalLanguage` / `Vision` / `Tesseract` / SIMD) | None (offline) | Cross-platform on-device `NLEmbedding`/trigram embeddings, `NLLanguageRecognizer`/script classifier, `Vision`/`Tesseract` OCR, local synthesis |
| `ai.mock(handler)` / `ai.mock_sequence(turns)` | In-memory deterministic test double | None (offline) | Offline unit testing for multi-turn `ai.Agent` tool loops and validation retries |

### Tool Calling, `validate:"..."` & `generate_struct[T]`
Struct tags generate JSON Schema directly for `ai.tool_def[T]`, `client.generate_struct[T]`, and `agent.run_struct[T]` (`validate` rules: `min`, `max`, `min_len`, `max_len`, `non_empty`, `oneof=a|b|c`):

```cfire
package main

import "ext:ai" as ai

type WeatherLookup struct {
    City: str `json:"city" desc:"City and state/country, e.g. Austin, TX"`
    Unit: str `json:"unit" desc:"Temperature unit: celsius or fahrenheit"`
}

type IncidentTicket struct {
    Service:  str `json:"service"  desc:"Affected microservice name"`
    Severity: i32 `json:"severity" desc:"Severity from 1 (critical) to 5 (minor)"`
}

fn main() -> void! {
    weather_tool := ai.tool_def[WeatherLookup]("get_weather", "Fetches current weather for a city")
    println("Tool '{}' schema has city: {}", weather_tool.name, weather_tool.parameters_schema.contains("\"city\""))

    client := ai.local()
    ticket := try client.generate_struct[IncidentTicket](
        "Service=auth-gateway experienced p99 latency spike (severity 2)"
    )
    println("Structured ticket: service={}, severity={}", ticket.Service, ticket.Severity)
    println("Lang(FR)={}, Lang(JA)={}", client.detect_language("Bonjour le monde, comment allez-vous"), client.detect_language("これは日本語のテストです"))
}
```
```text
# Output:
Tool 'get_weather' schema has city: true
Structured ticket: service=auth-gateway, severity=2
Lang(FR)=fr, Lang(JA)=ja
```

### Offline Document Parsing & Vector RAG
`ai.load_document(path)` / `ai.parse_document(bytes, name)` extract sections from `.pdf`, `.docx`, `.pptx`, `.xlsx`, `.odt`, `.odp`, `.ods`, `.epub`, `.html`, `.csv`, and `.md` with zero external deps. Pair with `ai.chunk_document`, `client.embed`, and `ext:db/sqlite`:

```cfire
package main

import "ext:ai" as ai
import "ext:db/sqlite" as sqlite

type RagHit struct {
    Page:  i32 `sql:"page_num"`
    Title: str `sql:"title"`
    Score: f64 `sql:"score"`
}

fn main() -> void! {
    raw_doc := "# Storage Engine\nWrite-Ahead Logging (WAL) enables concurrent readers.\n\n# Network Layer\nRFC 6455 WebSockets provide full-duplex framing."
    doc     := try ai.parse_document(raw_doc.bytes(), "architecture.md")
    chunks  := ai.chunk_document(doc, 256, 32)

    client := ai.local()
    mut db := try sqlite.open(":memory:")
    defer db.close()
    try db.exec("CREATE TABLE chunks (page_num INT, title TEXT, body TEXT, vec BLOB)")

    for ch in chunks {
        v := try client.embed(ch.text)
        try db.exec("INSERT INTO chunks VALUES (?1, ?2, ?3, ?4)", ch.index, ch.title, ch.text, v)
    }

    qvec := try client.embed("concurrent database WAL readers")
    hits := try db.query[RagHit](
        "SELECT page_num, title, vec_cosine_similarity(vec, ?1) AS score FROM chunks ORDER BY score DESC LIMIT 1",
        qvec
    )
    println("Top RAG hit: section #{} '{}' (score > 0.2: {})", hits[0].Page, hits[0].Title, hits[0].Score > 0.2)
}
```
```text
# Output:
Top RAG hit: section #1 'Storage Engine' (score > 0.2: true)
```

### MCP Servers (`ai.McpServer`)

```cfire
package main

import "ext:ai" as ai

type SearchArgs struct {
    query: str `json:"query" desc:"Search phrase"`
    limit: i64 `json:"limit" desc:"Maximum results to return"`
}

fn main() {
    mut mcp := make(ai.McpServer, "cfire-kb-server", "1.0.0")

    mcp.register_tool[SearchArgs]("search_kb", "Searches the internal knowledge base", |args: SearchArgs| -> str! {
        return "[\{\"query\":\"{args.query}\",\"limit\":{args.limit}\}]"
    })

    // Test JSON-RPC 2.0 dispatch in memory (call mcp.serve_stdio() in production)
    req  := "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"search_kb\",\"arguments\":{\"query\":\"SIMD\",\"limit\":3}}}"
    resp := mcp.handle_jsonrpc(req)
    println("MCP JSON-RPC response contains SIMD: {}", resp.contains("SIMD"))
}
```
```text
# Output:
MCP JSON-RPC response contains SIMD: true
```

### Agent Loops (`ai.Agent`)
Orchestrates multi-turn tool calls, shares MCP tools via `agent.use_mcp(mcp)`, and retries on `validate:"..."` or custom validator errors:

```cfire
package main

import "ext:ai" as ai

type MetricArgs struct {
    service: str `json:"service" validate:"non_empty"`
}

type HealthReport struct {
    service:  str `json:"service"  validate:"non_empty"`
    severity: i64 `json:"severity" validate:"min=1,max=5"`
    env:      str `json:"env"      validate:"oneof=dev|staging|prod"`
}

fn main() -> void! {
    // Deterministic offline mock sequence:
    // Turn 1: LLM calls tool `fetch_metrics`
    // Turn 2: LLM returns invalid severity=9 (triggers self-correction retry!)
    // Turn 3: LLM self-corrects to severity=2
    mut step := 0
    client := ai.mock(|msgs: []ai.Message, tools: []ai.Tool| -> ai.ChatResponse! {
        step += 1
        if step == 1 {
            mut res := ai.ChatResponse{}
            res.tool_calls.push(ai.ToolCall{id: "call_1", name: "fetch_metrics", arguments_json: "{\"service\":\"billing\"}"})
            return res
        }
        if step == 2 {
            return ai.ChatResponse{text: "{\"service\":\"billing\",\"severity\":9,\"env\":\"prod\"}"}
        }
        return ai.ChatResponse{text: "{\"service\":\"billing\",\"severity\":2,\"env\":\"prod\"}"}
    })

    mut agent := make(ai.Agent, client, "mock-model", "You are an SRE assistant.")
    agent.register_tool[MetricArgs]("fetch_metrics", "Fetches service telemetry", |args: MetricArgs| -> str! {
        return "p99=420ms for {args.service}"
    })

    report := try agent.run_struct[HealthReport]("Assess billing service health")
    println("Agent report: service={}, severity={}, env={}, steps={}", report.service, report.severity, report.env, step)
}
```
```text
# Output:
Agent report: service=billing, severity=2, env=prod, steps=3
```

---

## Chapter 18: Hybrid Desktop & Mobile Applications (`ext:webui`)

### Architecture & Zero-Port VFS (`app://localhost/`)
Native OS WebView (`WKWebView`, `WebKitGTK`, `WebView2`) bridged to `.cf` over in-process JSON-RPC 2.0 — no bundled Chromium, no TCP port:
- `app.set_html(html)`: inline single-file UI.
- `app.embed_asset(path, bytes, mime)`: in-memory virtual files (`mime = ""` auto-detects).
- `app.serve_dir("ui")`: disk/bundle directory with `..` traversal blocked (`403`).

```bash
cfire new my-studio --template webui
cfire run examples/17-webui-studio/main.cf
cfire run --ios examples/17-webui-studio/main.cf
```

### Typed RPC (`bind[T]`, `bind_action`, `bind_raw`) & `window.backend`
Structs auto-bridge via `` `json:"..."` `` tags. Bind handlers in `.cf` and `await window.backend.<name>(arg)` in JS:

| Method | Signature | When to Use It |
| :--- | :--- | :--- |
| `app.bind[Req](name) \|req\| { ... }` | `fn[Req, Resp](name: str, handler: fn(Req) -> Resp)` | **Typed Struct RPC (Recommended)**: Deserializes the JS argument object into `req: Req` via `` `json:"..."` `` tags and serializes the returned `Resp` struct (or `Resp!`) back to JS. |
| `app.bind_action(name) \|\| { ... }` | `fn[Resp](name: str, handler: fn() -> Resp)` | **Zero-Argument Action**: Binds a callback that takes no payload (`await window.backend.reset_peaks()`) and returns a struct, primitive, or JSON string. |
| `app.bind_raw(name) \|raw_json\| { ... }` | `fn(name: str, handler: fn(str) -> str)` | **Dynamic JSON Escape Hatch**: Receives the raw JSON argument string and returns a raw JSON string (`"{...}"`). |

On the frontend, `ext:webui` injects a preload script before any page scripts run. Every bound function is callable as an `async` method on the `window.backend` ES6 `Proxy` (or via `window.invoke(method, args)`):

```javascript
// Inside your frontend UI JavaScript:
const mix = await window.backend.update_track({
    channel: 1,
    name: "Poly Synth",
    gain_db: 3.5,
    muted: false,
});
console.log(mix.peak_pct, mix.status); // 83.75, "ACTIVE"
```

Let's wire up both `app.bind[T]` and `app.bind_action` on the `cfire` side:

```cfire
package main

import "ext:webui"

type TrackMix struct {
    channel: i64  `json:"channel"`
    name:    str  `json:"name"`
    gain_db:  f64  `json:"gain_db"`
    muted:   bool `json:"muted"`
}

type MixResult struct {
    channel: i64  `json:"channel"`
    peak_pct: f64  `json:"peak_pct"`
    clipped: bool `json:"clipped"`
    status:  str  `json:"status"`
}

fn main() -> void! {
    mut app := make(webui.App, "cfire Studio", 1024, 680)

    // 1. Typed struct-in -> struct-out RPC binding
    app.bind[TrackMix]("update_track") |req| {
        mut peak := 75.0 + req.gain_db * 2.5
        mut label := "ACTIVE"
        if req.muted {
            peak = 0.0
            label = "MUTED"
        }
        return MixResult{
            channel: req.channel,
            peak_pct: peak,
            clipped: peak >= 100.0,
            status:  label,
        }
    }

    // 2. Zero-argument action binding
    app.bind_action("ping_engine") || {
        return "{\"engine\":\"ready\"}"
    }

    res := try app.call_rpc("update_track", "{\"channel\":1,\"name\":\"Synth\",\"gain_db\":4.0,\"muted\":false}")
    println("RPC response: {}", res)
}
```
```text
# Output:
RPC response: {"channel":1,"peak_pct":85,"clipped":false,"status":"ACTIVE"}
```

### Event Bus & Reactive State (`on`, `emit`, `set_state`)

| Backend (`cfire`) Method | Frontend (`window.runtime`) Counterpart | Behavior |
| :--- | :--- | :--- |
| `app.on(topic) \|payload\| { ... }` | `window.runtime.EventsEmit(topic, data)` | Frontend publishes `topic`; all matching `cfire` `app.on` listeners receive the serialized JSON payload. |
| `app.emit(topic, payload)` | `const off = window.runtime.EventsOn(topic, fn)` | Backend broadcasts `topic` (struct or JSON string) to all subscribed JS listeners (`EventsOnce` auto-unsubscribes after 1 event; `EventsOff(topic)` clears a topic). |
| `app.set_state(key, value)` / `app.get_state(key)` | `window.runtime.EventsOn("state:change", fn)` | Updates the thread-safe reactive key-value store on the backend and automatically broadcasts `"state:change"` with `{"key": ..., "value": ...}` to the WebView. |

```cfire
package main

import "ext:webui"

type TransportEvent struct {
    playing: bool `json:"playing"`
    bpm:     i64  `json:"bpm"`
}

fn main() {
    mut app := make(webui.App, "Event Bus Demo", 800, 600)

    // Listen for events emitted from JavaScript via window.runtime.EventsEmit("transport:toggle", ...)
    app.on("transport:toggle") |payload| {
        app.set_state("transport", payload)
        app.emit("transport:ack", TransportEvent{ playing: true, bpm: 128 })
    }

    // Simulate an incoming frontend event in headless mode
    app.dispatch_event("transport:toggle", "{\"playing\":true}")
    println("state={} emitted_count={} last_topic={}",
        app.get_state("transport"), app.emitted_events_count(), app.last_emitted_topic())
}
```
```text
# Output:
state={"playing":true} emitted_count=2 last_topic=transport:ack
```

### Window Chrome, Drag Regions & Dialogs

| Window & Dialog API | Signature / Usage | Description |
| :--- | :--- | :--- |
| `app.set_title(title)` / `set_size(w, h)` | `fn(str)` / `fn(i32, i32)` | Sets window title and initial/live logical pixel dimensions. |
| `app.set_min_size(w, h)` / `set_max_size(w, h)` | `fn(i32, i32)` | Constrains user window resizing bounds. |
| `app.set_frameless(true)` / `set_transparent(true)` | `fn(bool)` | Hides the OS titlebar (`NSWindowStyleMaskFullSizeContentView` on macOS) or enables transparent WebView backgrounds. |
| `app.set_dark_mode(true)` / `set_always_on_top(true)` | `fn(bool)` | Forces `NSAppearanceNameDarkAqua` (macOS) / dark GTK theme or floats the window above other apps. |
| `app.center()` / `fullscreen()` / `set_fullscreen(on)` / `is_fullscreen()` / `minimize()` / `maximize()` | `fn()` / `fn(bool)` | Controls window placement and native fullscreen state (also callable from JS via `window.runtime.WindowCenter()`, `WindowMinimise()`, `WindowMaximise()`, `WindowFullscreen()`, `Quit()`). |
| `app.set_tray(icon, tip)` / `add_tray_item(title, ev)` / `tray_shown()` / `set_tray_item_title(ev, title)` | `fn(...)` | Configures a desktop tray item, checks whether it embedded/displayed cleanly (`tray_shown()`), and relabels items safely on the UI thread. |
| `webui.runtime_version()` | `fn() -> str?` | Returns the host WebView runtime version string (`WKWebView`, `WebKitGTK`, or `WebView2`), or `none` if unavailable. |
| **CSS / HTML Drag Regions** | `data-webui-drag-region` or `--wails-draggable: drag` | Add `data-webui-drag-region` (or CSS `-webkit-app-region: drag`) to your custom HTML header bar to initiate native OS window dragging (`performWindowDragWithEvent:` on macOS, `begin_move_drag` on GTK); interactive `<button>` and `<input>` children remain clickable automatically. |
| `app.open_file_dialog(title, dir, filter)` | `fn(str, str = "", str = "") -> str` | Opens a native `NSOpenPanel` (macOS) or `GtkFileChooser` / `GetOpenFileNameW` file picker and returns the selected path. |
| `app.save_file_dialog(title, default_name)` | `fn(str, str = "") -> str` | Opens a native `NSSavePanel` / OS save dialog and returns the target path. |
| `app.allow_navigation_origin(origin)` | `fn(str)` | Allows an extra exact `scheme://host[:port]` origin inside the WebView; other external HTTP(S) or custom-scheme links emit `"app:external_navigation"` and open safely in `SFSafariViewController` (iOS) or the OS default browser. |
| `app.initial_url()` | `fn() -> str?` | Returns the cold-start deep link or Universal Link URL that launched the app, or `none` on normal launch. |
| `app.is_clipboard_concealed()` | `fn() -> bool` | Reports whether the most recent `clipboard_set` / `clipboard_set_secret` call marked the item concealed/local-only (note: on iOS 16+, calling `app.clipboard_get()` triggers the OS paste-permission alert when reading another app's pasteboard). |

### Release Security Defaults & Desktop / Mobile Lifecycle Events

Release binaries (`cfire build`) follow secure-by-default WebView settings while development runs (`cfire run` / `cfire test`) keep debugging ergonomics enabled:

| API / Event | Signature / Payload | Behavior |
| :--- | :--- | :--- |
| `app.set_devtools(enabled)` / `devtools_enabled()` | `fn(bool)` / `fn() -> bool` | Toggles Web Inspector / DevTools across `WKWebView`, `WebKitGTK`, and `WebView2`. Defaults to `false` in `Release` (`cfire build`) and `true` in debug/test runs unless overridden. |
| `app.set_context_menu(enabled)` / `context_menu_enabled()` | `fn(bool)` / `fn() -> bool` | Toggles the browser's default right-click context menu. Defaults to `false` in `Release` (`cfire build`) and `true` in debug/test runs unless overridden. |
| `app.set_browser_keys(enabled)` / `browser_keys_enabled()` | `fn(bool)` / `fn() -> bool` | Toggles built-in browser accelerator keys (`F5`, `Ctrl+R`, `Ctrl+W`, zoom shortcuts on Windows WebView2). Defaults to `false` in `Release` (`cfire build`) and `true` in debug/test runs unless overridden. |
| `app.set_autofill(enabled)` / `autofill_enabled()` | `fn(bool)` / `fn() -> bool` | Opts windows and sensitive secret inputs out of password autosave and form autofill (`ICoreWebView2Settings4` on Windows plus preload `autocomplete="off"` enforcement on WebKit). |
| `app.on("app:active")` / `app.on("app:inactive")` | `{}` | Emitted on focus/activation transitions across all 4 OSes (iOS `UISceneDelegate`, macOS `NSApplicationDelegate`, Linux GTK `focus-in-event`/`focus-out-event`, Windows `WM_ACTIVATE`). |
| `app.on("app:foreground")` / `app.on("app:background")` | `{}` | Emitted on iOS foreground/background scene lifecycle transitions. |
| `app.on("app:open_url")` / `app.on("app:notification_opened")` | `{"url":"..."}` / `{"id":"...","payload":"..."}` | Emitted for Universal Links, custom URL schemes, and local/push notification opens across iOS and macOS (cold-start events are buffered until the WebView bridge reports DOM ready). |
| `app.on("app:external_navigation")` / `app.on("app:webview_reloaded")` | `{"url":"..."}` / `{}` | Emitted when an external link is routed out to `SFSafariViewController`/OS browser, or when WebKit recovers from a background WebContent process termination. |
| `app.on("keyboard:change")` | `{"visible":bool,"height":px}` | Emitted on iOS software keyboard show/hide transitions with end-frame pixel height. |
| `app.on("window:fullscreen")` | `{"fullscreen":true}` / `{"fullscreen":false}` | Emitted on native fullscreen entry and exit transitions across macOS, Linux GTK3, Windows, and headless tests. |
| `app.on("window:file_drop")` | `{"paths":["/path/to/file"]}` | Emitted when files are dropped onto the window, carrying native OS filesystem paths (macOS `NSDraggingDestination`, Linux GTK URI drops, Windows `WM_DROPFILES` & WebView2 `ICoreWebView2File`). |
| iOS Safe Areas & Native Escape Hatch | `viewport-fit=cover` / C++ interop | Include `<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">` and style against `env(safe-area-inset-top)` / `env(safe-area-inset-bottom)` on iOS; use `native_window_handle()`, `native_webview_handle()`, `native_controller_handle()`, and `native_view_controller_handle()` in C++/ObjC++ plugins for direct SDK customization. |
| Desktop OS Integrations | Automatic | Clicking the macOS Dock icon reopens a hidden or miniaturized window (`"window:reopen"`), and Windows enables Per-Monitor-V2 HiDPI scaling automatically (`SetProcessDpiAwarenessContext` + `WM_DPICHANGED`). |

### Headless & Offscreen `WKWebView` Testing
1. **Headless**: `app.call_rpc`, `app.dispatch_event`, `app.resolve_asset_content`, `app.resolve_asset_mime`.
2. **Live offscreen `WKWebView` (macOS)**: `app.run_webview_test(timeout_ms)` runs JS against live `app.bind[T]` handlers until `window.__TEST_PASSED = true` (or fails on `window.__TEST_ERROR`):

```cfire
package main

import "ext:webui"

type EchoReq struct {
    text: str `json:"text"`
}

fn main() -> void! {
    mut app := make(webui.App, "WebView Test Runner", 640, 480)
    app.bind[EchoReq]("upper_echo") |req| {
        return "{\"reply\":\"" + req.text + "!\"}"
    }
    app.set_html(`<!doctype html><html><body><script>
        (async () => {
            try {
                const res = await window.backend.upper_echo({ text: "cfire" });
                if (res.reply === "cfire!") {
                    window.__TEST_PASSED = true;
                } else {
                    window.__TEST_ERROR = "unexpected reply: " + JSON.stringify(res);
                }
            } catch (e) {
                window.__TEST_ERROR = String(e);
            }
        })();
    </script></body></html>`)

    // 1. Fast headless RPC & VFS check
    rpc_out := try app.call_rpc("upper_echo", "{\"text\":\"studio\"}")
    mime    := app.resolve_asset_mime("/index.html")

    // 2. Real offscreen WKWebView round-trip test (auto-skips on headless Linux without display)
    try app.run_webview_test(3000)
    println("rpc={} mime={} webview_test=PASSED", rpc_out, mime)
}
```
```text
# Output:
rpc="{\"reply\":\"studio!\"}" mime=text/html; charset=utf-8 webview_test=PASSED
```

---

## Chapter 19: Production Patterns, Cloud Services & Canonical Examples

### Blueprint: RAG + HTTP/JSON Microservice

```cfire
package main

import "ext:ai" as ai
import "ext:db/sqlite" as sqlite
import "core:json" as json
import "core:net/http" as http

type SearchRequest struct {
    query: str `json:"query"`
    top_k:  i64 `json:"top_k"`
}

type SearchResult struct {
    title: str `sql:"title" json:"title"`
    score: f64 `sql:"score" json:"score"`
}

fn main() -> void! {
    // 1. Initialize in-memory SQLite WAL database and ingest knowledge base
    mut db := try sqlite.open(":memory:")
    defer db.close()
    try db.exec("CREATE TABLE kb (title TEXT, body TEXT, vec BLOB)")

    docs := [
        "Lock-Free Audio: ext:audio mixes 64 stereo f32 voices in real time.",
        "Zero-Cost Safety: cfire lowers T! and T? to std::expected and std::optional.",
        "TLS 1.3 & WebSockets: core:net/http upgrades RFC 6455 connections natively."
    ]
    client := ai.local()
    for d in docs {
        parts := d.split(": ")
        vec   := try client.embed(d)
        try db.exec("INSERT INTO kb VALUES (?1, ?2, ?3)", parts[0], d, vec)
    }

    // 2. Attach an HTTP JSON endpoint querying SQLite SIMD vector similarity
    mut router := make(http.Router)
    router.post("/v1/search", |req: http.Request| -> http.Response {
        q := json.parse[SearchRequest](req.body) or { return http.Response.json(400, "{\"error\":\"invalid JSON\"}") }
        qvec := client.embed(q.query) or { return http.Response.json(500, "{\"error\":\"embed failed\"}") }
        hits := db.query[SearchResult](
            "SELECT title, vec_cosine_similarity(vec, ?1) AS score FROM kb ORDER BY score DESC LIMIT ?2",
            qvec, q.top_k
        ) or { return http.Response.json(500, "{\"error\":\"query failed\"}") }
        return http.Response.json(200, json.stringify(hits))
    })

    // 3. Verify end-to-end execution via router.dispatch
    res := router.dispatch(http.Request{
        method: "POST",
        path:   "/v1/search",
        body:   "{\"query\":\"64 stereo voices mixer\",\"top_k\":1}"
    })
    parsed := try json.parse[[]SearchResult](res.body)
    println("HTTP {} -> top hit: '{}'", res.status, parsed[0].title)
}
```
```text
# Output:
HTTP 200 -> top hit: 'Lock-Free Audio'
```

### Local Cloud Primitives (`ext:tako`)
In-memory IAM, S3, DynamoDB, SQS, Secrets Manager, and CloudWatch primitives (`cfire new my-cloud --template tako`):

```cfire
package main

import "ext:tako" as tk

fn main() -> void! {
    mut s3  := tk.NewS3Service()
    mut sqs := tk.NewSQSService()

    try s3.CreateBucket("artifacts")
    etag := try s3.PutObject("artifacts", "release/v1.tar.zst", "zstd-frame-bytes", "application/zstd")
    obj  := try s3.GetObject("artifacts", "release/v1.tar.zst")

    q_url  := try sqs.CreateQueue("build-jobs", true)
    msg_id := try sqs.SendMessage(q_url, "{\"target\":\"arm64\"}", "builds", "dedup-01")
    msgs   := try sqs.ReceiveMessages(q_url, 1)

    println("s3_etag_ok={} body={} sqs_msg={} received={}",
        !etag.is_empty(), obj.Body, !msg_id.is_empty(), msgs.length())
}
```
```text
# Output:
s3_etag_ok=true body=zstd-frame-bytes sqs_msg=true received=1
```

### Canonical Projects Index
All projects in [`examples/`](../examples) are verified by `make check`:

| Directory | Title | Core Technologies Demonstrated | Run / Build Command |
| :--- | :--- | :--- | :--- |
| [`examples/01-hello-core`](../examples/01-hello-core) | Hello Core & Defer | Mutability (`mut`), parameter intents (`mut`, `move`), `defer` scope guards, string interpolation | `cfire run examples/01-hello-core/main.cf` |
| [`examples/02-log-compressor`](../examples/02-log-compressor) | Log Compressor | Declarative CLI flag parsing (`core:cli`), RFC 8878 Zstandard compression (`ext:compress/zstd`), `core:fs` | `cfire run examples/02-log-compressor/main.cf` |
| [`examples/03-pkg-cache`](../examples/03-pkg-cache) | Package Cache | SQLite3 WAL transactions (`ext:db/sqlite`), compile-time JSON struct mapping (`core:json`), SHA-256 (`core:crypto/sha256`) | `cfire run examples/03-pkg-cache/main.cf` |
| [`examples/04-async-workers`](../examples/04-async-workers) | Async Workers | Scoped thread pool concurrency (`async.scope`), disjoint slice writes, MPMC `Channel[T]` (`core:sync`) | `cfire run examples/04-async-workers/main.cf` |
| [`examples/05-cmake-interop`](../examples/05-cmake-interop) | CMake Interop | Clang JSON AST ingestion (`import cpp "<zstd.h>"`), `build.CMake` native library orchestration | `cfire run examples/05-cmake-interop/main.cf` |
| [`examples/07-types-match-map`](../examples/07-types-match-map) | Types & Match | Algebraic `enum` sum types (`std::variant`), exhaustive `match`, `collections.Map[K, V]`, `interface` C++20 concepts | `cfire run examples/07-types-match-map/main.cf` |
| [`examples/08-multi-pkg-cc-build`](../examples/08-multi-pkg-cc-build) | Multi-Package Build | Multi-package `build.cf` orchestration, static archive compilation (`build.CC`) | `cfire run examples/08-multi-pkg-cc-build` |
| [`examples/09-stdlib-test-pointers`](../examples/09-stdlib-test-pointers) | Stdlib & Tests | Smart pointers (`own[T]`, `shared[T]`), `test "..."` blocks, built-in `assert` / `assert_eq` assertions | `cfire test examples/09-stdlib-test-pointers/main.cf` |
| [`examples/10-cmake-and-make-deps`](../examples/10-cmake-and-make-deps) | Multi-Build Deps | Simultaneous `build.CMake` and `build.Make` external dependency orchestration in a single `build.cf` | `cfire run examples/10-cmake-and-make-deps` |
| [`examples/11-http-server-router`](../examples/11-http-server-router) | HTTP Web Server | Multi-threaded HTTP/1.1 server (`core:net/http`), fluent request router, URL `:param` & query extraction | `cfire run examples/11-http-server-router/main.cf` |
| [`examples/14-ai-rag-sqlite`](../examples/14-ai-rag-sqlite) | AI Vector RAG | Local normalized embeddings (`ext:ai`), SQLite `vec_cosine_similarity` (`ext:db/sqlite`), compile-time `json.schema[T]()` | `cfire run examples/14-ai-rag-sqlite/main.cf` |
| [`examples/15-mcp-server`](../examples/15-mcp-server) | MCP Agent Server | Model Context Protocol server (`make(ai.McpServer, ...)`), schema-typed `register_tool[T]`, JSON-RPC 2.0 dispatch | `cfire run examples/15-mcp-server/main.cf` |
| [`examples/16-audio-synth`](../examples/16-audio-synth) | Audio Synthesis | Procedural SFX (`audio.gen_sfx`), ADSR tone synthesis (`audio.gen_tone`), polyphonic mixer, RIFF/WAV file codec (`ext:audio`) | `cfire run examples/16-audio-synth/main.cf` |
| [`examples/17-audio-studio`](../examples/17-audio-studio) | Audio Studio & Instruments | 40 editable acoustic presets, `.instrument()`, `SoundDesign` 3-layer SFX + `SoundBank`, beat `Sequence` with progressions/arpeggios/stems & seamless loop wrapping, JSON presets, and multitimbral real-time `PolySynth` (`ext:audio`, `ext:audio/synth`) | `cfire run examples/17-audio-studio/main.cf` |
| [`examples/17-webui-studio`](../examples/17-webui-studio) | Hybrid WebUI Studio | Wails/Tauri-style native WebView (`ext:webui`), typed `app.bind[T]` JSON-RPC 2.0, `window.backend` ES6 Proxy, `app://localhost/` VFS, offscreen `WKWebView` test (`--ios` & desktop) | `cfire run examples/17-webui-studio/main.cf` |

### Further Reference & Module Index
- **Standard Library API Reference**: Browse [`reference.html`](./reference.html) (or [`STDLIB_REFERENCE.md`](./STDLIB_REFERENCE.md)) for every function signature, C++23 lowering expression, and diagnostic code in the compiler catalog.
- **LLM Context Snapshot**: Feed [`LLMS.txt`](./LLMS.txt) or start `cfire mcp` to give coding agents full access to the compiler's type checker, formatter, and standard library catalog.
