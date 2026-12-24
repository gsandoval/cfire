<p align="center">
  <img src="docs/assets/cfire_logo_horizontal.svg" alt="cfire logo" width="280" />
</p>

<h1 align="center"><code>cfire</code> (<code>.cf</code>)</h1>

<p align="center">
  <strong>Clean systems programming. Native speed. Zero lock-in.</strong><br/>
  <em>Typed MIR &rarr; LLVM IR, Flat-C11, or ISO C++23 &bull; Direct C/C++ AST interop &bull; 40-module stdlib &bull; macOS, Linux, Windows, iOS &amp; wasm32.</em>
</p>

---

`cfire` (pronounced *sapphire*) is a high-productivity systems programming language and unified native build toolchain—**implemented in pure ISO C++23**—that lowers through verified typed MIR to direct **LLVM IR** (`--backend=llvm`), **Flat-C11** (`--backend=c`), or opt-in **ISO C++23** (`import cpp` / `--backend=cpp`), backed by a precompiled C-ABI + self-hosted `.cf` standard library and adaptive `cfire eject` to standalone C11 or C++23 + CMake.

### What's in the Name?
**`cfire`** (pronounced **"sapphire"**) captures the balance at the core of the language:
- **`C`**: Bedrock systems control—direct mechanical sympathy, native C/C++ ABI compatibility, and deterministic resource management with zero GC.
- **`fire`**: Fast developer velocity—clean Go/Odin-inspired syntax, a 40-module batteries-included stdlib, and quick incremental builds without forty years of ceremony.

The phonetic homophone to **sapphire**—and the **sea of fire** emblem—captures that duality: cool, crystalline rigor beneath a blazing, low-friction workflow.

## Core Pillars
1. **Typed MIR with Direct Native Backends (LLVM IR, Flat-C11 & C++23):** Programs lower through verified typed MIR (`hir` → `3a` → `3b` → monomorphized `mir`) to **LLVM IR** (`--backend=llvm`), **Flat-C11** (`--backend=c`), or opt-in **ISO C++23** (`import cpp`)—with deterministic drop glue, zero garbage collector, and adaptive `cfire eject` to standalone C11 or C++23 + CMake.
2. **Pure ISO C++23 Compiler & Precompiled C-ABI Runtime:** The compiler and toolchain subsystems (`src/`) are authored in clean, zero-dependency ISO C++23, backed by precompiled C-ABI runtime modules (`runtime/src/`) and a self-hosted `.cf` standard library (`runtime/std/`).
3. **Explicit `core:*` & `ext:*` Package Namespaces:** Import zero-setup foundational & baseline OS primitives (`core:unicode`, `core:fs`, `core:sync`, `core:cli`, `core:json`, `core:net/http`, `core:keychain`), opt-in native C library / platform / engine extensions (`ext:ai`, `ext:audio`, `ext:audio/synth`, `ext:compress/zstd`, `ext:crypto/sodium`, `ext:db/sqlite`, `ext:gfx/raster`, `ext:gfx/surface`, `ext:haptics`, `ext:net/ssh`, `ext:platform`, `ext:tako`, `ext:webui`), and `cfire` automatically links the underlying libraries (`libzstd`, `libsodium`, `sqlite3`, `libssh`). Any other C or C++ library comes in through `import c "<header.h>"` (fast C11 / LLVM IR path) or `import cpp "<header.hpp>"` (C++23 path) with native flags declared in `build.cf`.
4. **Clang AST C/C++ Interop + Unified `build.cf` Build System:** Import any C/C++ header (`import c "<header.h>"` or `import cpp "<header.hpp>"`) or build local/external `build.CC` and `build.CMake` dependencies into cached static archives (`.cfire/cache/lib/*.a`) with automatic `str` $\rightarrow$ `const char*` boundary coercion (`cfire::c_str`).
5. **Intent Over Ceremony:** Replace `const T&`, `T&&`, `std::move`, `std::string_view`, and pointer hazards with read-only view parameters (default), `mut`, `move` (with definite last-use move insertion), multi-return tuples `(T1, T2)`, unified `str`/`path`/`bytes`, `own[T]`/`shared[T]`, `T!`, `defer`, `match`, and `test "..." { ... }` blocks.

## 2-Namespace `core:*` & `ext:*` Standard Library Catalog (41 Modules)

To keep the core language surface clear while providing batteries-included productivity, the standard library is separated into two explicit package namespaces based on external link requirements:
- **`core:*` — Foundational & Platform Core (28 Modules, Zero External Setup):** Everything that compiles and runs out-of-the-box with built-in ISO C++23 or baseline OS APIs/fallbacks (`core:unicode`, `core:regex`, `core:collections`, `core:math`, `core:rand`, `core:json`, `core:encoding/*`, `core:fs`, `core:os`, `core:time`, `core:sync`, `core:sync/context`, `core:cli`, `core:log`, `core:keychain`, `core:build`, `core:net`, `core:net/url`, `core:net/tls`, `core:net/http`, `core:net/ipc`, `core:net/websocket`, `core:crypto/*`). String and sort operations live directly as built-in methods on `str`, `[]T`, `[N]T`, and `map[K]V`.
- **`ext:*` — Native C Libraries, Graphics, Audio, Haptics, Cloud, WebUI & AI Extensions (13 Opt-In Modules):** Specialized engines requiring external C libraries, hardware audio/graphics/haptics/GUI toolkits, cloud SDKs, or AI/OCR engines (`ext:ai`, `ext:audio`, `ext:audio/synth`, `ext:compress/zstd`, `ext:crypto/sodium`, `ext:db/sqlite`, `ext:gfx/raster`, `ext:gfx/surface`, `ext:haptics`, `ext:net/ssh`, `ext:platform`, `ext:tako`, `ext:webui`) that are only included and linked when explicitly imported.

| Import Path | Native Engine / Implementation | Auto-Linked Flags |
| :--- | :--- | :--- |
| `core:build` | Declarative `build.cf` build-graph API (`Package`, `Executable`, `App`, `Library`, `Step`, `CC`, `CMake`, `Make`, `Ninja`, `Git`, `Archive`, `PkgConfig`, `Libraries`, `Includes`, `Frameworks`) | *(header-only)* |
| `core:fs` | `<filesystem>` + OS descriptor I/O (`read_bytes`, `write_bytes`, `read_text`, `write_text`, `create_new`, `stat`, `realpath`, streaming `open`/`File` with `sync`, `dirname`, `basename`, `extension`, `exists`, `mkdir_all`, `remove`, `list_dir`) | *(header-only)* |
| `core:cli` | Compile-time `cli:"..."` struct-tag flag parser (`bool`, `i32`, `i64`, `usize`, `f64`, `str`, `path`) | *(header-only)* |
| `core:json` | `simdjson` (`<simdjson.h>`) `parse[T]` + `stringify(T)` + compile-time JSON Schema `schema[T]()` via `json:"..."` & `desc:"..."` struct tags, plus dynamic DOM (`parse_dynamic`) | *(vendored `simdjson` 5.0.5 amalgamation cached on demand; optional system override)* |
| `core:keychain` | Native OS credential store (`set`, `get`, `delete_password`) via macOS/iOS `Security.framework`, Windows Credential Manager, or Linux `secret-tool` CLI | *(Security.framework / Advapi32 / secret-tool)* |
| `core:crypto/sha256` | Standard FIPS 180-4 SHA-256 digest (`hash_hex`, `hash_bytes`) | *(header-only)* |
| `core:crypto/hmac` | RFC 2104 HMAC-SHA256 message authentication (`sha256_hex`, `sha256_bytes`, constant-time `equal`) | *(header-only)* |
| `core:crypto/aes` | NIST FIPS 197 AES-256-GCM AEAD & CTR symmetric encryption (`encrypt_gcm`, `decrypt_gcm`, `encrypt_ctr`, `decrypt_ctr`) | *(header-only)* |
| `core:crypto/blake3` | Fast cryptographic 256-bit digest (`hash_hex`) | *(CommonCrypto / std)* |
| `core:net` | Real POSIX BSD TCP sockets (`listen`, `connect`, `socketpair`, `accept`, `read_bytes`, `read_text`, `write_bytes`, `write_text`) | *(POSIX sockets)* |
| `core:net/tls` | TLS 1.2/1.3 encrypted client & server streams (`connect`, `wrap_client`, `wrap_server`) | *(OpenSSL `dlopen` / Apple Foundation)* |
| `core:net/url` | RFC 3986 URL parsing & percent encoding (`parse`, `encode`, `decode`) | *(header-only)* |
| `core:net/http` | HTTP/1.1 & HTTPS client (`get`, `post`, `request`, `post_sse` with `timeout_ms`), server (`make(http.Server, ..., host)`), & standalone `Router` (`make(http.Router)`, `:param`, `*wildcard`) | *(POSIX / TLS)* |
| `core:net/ipc` | Cross-platform local IPC (`endpoint`, `listen`, `connect`, `_bytes`/`_text` streams, OS-verified `peer_credentials`) | *(`0600` `AF_UNIX` / owner Named Pipes)* |
| `core:net/websocket` | RFC 6455 WebSockets client, server & loopback pair (`connect`, `upgrade`, `pair`, `send_text`, `recv_text`, `send_binary`, `recv_binary`, `ping`, `close`) | *(POSIX / std)* |
| `core:time` | Monotonic clocks, typed `Duration`, calendar breakdown & RFC 3339 timestamps (`now`, `since`, `sleep_ms`, `format_rfc3339`, `parse_rfc3339`) | *(header-only)* |
| `core:os` | Environment, process args, subprocess execution, signals, and filesystem navigation (`getenv`, `setenv`, `cwd`, `chdir`, `args`, `pid`, `exit`, `exec`) | *(POSIX / stdlib)* |
| `core:sync` | Thread-safe Go-style typed `Channel[T]` (`make_channel`, `send`, `recv`, `try_recv`, `close`) for `async.scope` workers | *(header-only)* |
| `core:sync/context` | Hierarchical cancellation tokens & deadlines (`background`, `with_cancel`, `with_timeout`, `recv_ctx`, `sleep_ctx`) | *(header-only)* |
| `core:unicode` | RFC 3629 UTF-8 validation, rune iteration & case mapping (`is_valid_utf8`, `rune_count`, `runes`, `encode_rune`, `to_upper`, `to_lower`) | *(header-only)* |
| `core:regex` | ECMAScript regular expressions (`compile`, `is_match`, `find`, `find_all`, `replace_all`) | *(header-only)* |
| `core:collections` | Generic high-performance containers: `Set[T]`, `PriorityQueue[T]`, `Deque[T]` | *(header-only)* |
| `core:log` | Structured leveled logging (`set_level`, `set_format`, `debug`, `info`, `warn`, `error`) in Text or JSON | *(header-only)* |
| `core:encoding/base64` | RFC 4648 Base64 encoding & decoding (`encode`, `encode_str`, `decode`, `decode_str`) | *(header-only)* |
| `core:encoding/hex` | Hexadecimal encoding & decoding (`encode`, `decode`, `decode_str`) | *(header-only)* |
| `core:encoding/csv` | RFC 4180 CSV parser & serializer (`parse`, `stringify`) | *(header-only)* |
| `core:math` | Numeric & trigonometric utilities (`abs_f64`, `sqrt`, `pow`, `sin`, `cos`, `floor`, `ceil`, `clamp_i64`, `clamp_f64`) | *(header-only)* |
| `core:rand` | Non-deterministic PRNG & CSPRNG (`u64`, `range_i64`, `f64_unit`, `bytes`) | *(header-only)* |
| `ext:ai` | Multi-provider LLMs (`openai`, `anthropic`, `gemini`, `ollama`, `openai_compatible`), compile-time `generate_struct[T]` & `generate_struct_from_file[T]`, multimodal attachments (`user_with_file`, `ask_with_file`), zero-dependency document & slide extraction (`load_document`, `chunk_document` for `.pdf`, `.pptx`, `.docx`, `.xlsx`, `.odt`, `.odp`, `.ods`, `.epub`, `.html`, `.csv`, `.md`), on-device & Linux OCR (`ocr`), local/cloud text & image embeddings (`embed`, `embed_image`), and `McpServer` | *(POSIX / TLS / SIMD / Apple Frameworks / Tesseract)* |
| `ext:audio` | Cross-target 64-voice polyphonic mixer, procedural SFX (`gen_sfx`), ADSR/PolyBLEP synth (`gen_tone`, `gen_chirp`), studio `Wave` DSP chain (`lowpass`, `filter_sweep`, `saturate`, `reverb`, `delay`, `chorus`, `normalize`, `wrap_loop`), music theory helpers (`note`, `chord_notes`, `scale_notes`), `SoundBank`, RIFF/WAV codec, and real-time `f32` `Stream` | *(AudioToolbox / WebAudio / ALSA fallback)* |
| `ext:audio/synth` | 40 editable, JSON-serializable acoustic instrument presets (Drums, Keys/Organ/Mallets, Plucked Strings, Formant Voices/Barks, Analog/FM Synths), guided 3-layer `SoundDesign`, beat-synced `Sequence` with progressions, arpeggios, stems & seamless loop wrapping, and multitimbral real-time `PolySynth` | *(built on `ext:audio` / `libcfire_audio.a`)* |
| `ext:compress/zstd` | Facebook `libzstd` (`<zstd.h>`) frame compressor & decompressor (`compress`, `decompress`) | `-lzstd` |
| `ext:crypto/sodium` | Modern `libsodium` cryptography (`aead_encrypt`, `sign_detached`, `box_seal`, `pwhash_str`) | `-lsodium` |
| `ext:db/sqlite` | `sqlite3` (`<sqlite3.h>`) WAL connection (`open`, `exec`, `query[T]`, `tx`) via `sql:"..."` struct tags + `AVX2`/`ARM NEON` SIMD vector SQL functions (`vec_cosine_similarity`, `vec_cosine_distance`, `vec_l2_distance`) | *(vendored `sqlite3` 3.54.1 amalgamation cached on demand; optional `sqlcipher` override)* |
| `ext:gfx/raster` | Portable RGBA8 CPU 2D SDF drawing, UTF-8 typography with `FontRole` OS defaults + embedded fallback font, and PNG/JPEG image codecs | *(vendored `stb_image` / `stb_truetype`)* |
| `ext:gfx/surface` | Immediate-mode native GPU 2D SDF surface with adaptive 0/30/120 Hz display loop and CPU parity fallback via `ext:gfx/raster` | *(Metal / WGL GL 3.3 / GLX GL 3.3 / WebGL2)* |
| `ext:haptics` | Cross-platform tactile haptics & detent engine | *(CoreHaptics / UIKit / graceful fallback)* |
| `ext:net/ssh` | First-class `libssh` client (`connect`, `exec`, `sftp_read`, `sftp_write`, `forward_local`) | `-lssh` |
| `ext:platform` | Native OS share sheets & file reveal integration (`UIActivityViewController`, `NSSharingServicePicker`) | *(c-abi + `.cf` stdlib)* |
| `ext:tako` | Local AWS-compatible cloud service primitives (IAM, S3, DynamoDB, SQS, Secrets Manager, CloudWatch) | *(header-only)* |
| `ext:webui` | Native desktop/mobile hybrid WebView (`WKWebView` / `WebKitGTK`) with `app://localhost/` VFS and typed RPC | *(WebKit / GTK3)* |

## Quick Start

```bash
# 1. Install pre-compiled binary with SHA-256 verification:
#    macOS (arm64 / x86_64) & Linux (x86_64 / arm64 static musl):
curl -fsSL https://cfire.memo.engineer/install.sh | sh
#    (or build from source: curl -fsSL https://cfire.memo.engineer/install.sh | sh -s -- --from-source)

#    Windows PowerShell (x86_64 / arm64):
#    irm https://cfire.memo.engineer/install.ps1 | iex

# 2. Check environment health or auto-install optional native libraries (zstd, sodium, openssl):
./cfire doctor
./cfire setup --yes

# 3. Build the cfire compiler from source and run the full C++23 conformance suite:
make test
sudo make install

# 4. Run inside Docker / OrbStack:
docker build -t cfire:latest .
docker run --rm cfire:latest doctor
docker run --rm cfire:latest run examples/01-hello-core/main.cf

# Run canonical examples directly:
./cfire run examples/01-hello-core/main.cf
./cfire run examples/02-log-compressor/main.cf -- --input README.md --level 3
./cfire run examples/03-pkg-cache/main.cf
./cfire run examples/04-async-workers/main.cf
./cfire run examples/05-cmake-interop/main.cf
./cfire run examples/07-types-match-map/main.cf
./cfire run examples/08-multi-pkg-cc-build/main.cf
./cfire run examples/09-stdlib-test-pointers/main.cf
./cfire run examples/10-cmake-and-make-deps/main.cf
./cfire run examples/11-http-server-router/main.cf
./cfire run examples/14-ai-rag-sqlite/main.cf
./cfire run examples/15-mcp-server/main.cf
./cfire run examples/16-audio-synth/main.cf
./cfire run examples/17-audio-studio/main.cf
./cfire run examples/17-webui-studio/main.cf

# Build optimized, portable, static, or macOS Universal binaries:
./cfire build examples/01-hello-core/main.cf -o hello
./cfire build --portable examples/14-ai-rag-sqlite/main.cf -o rag_app
./cfire build --static examples/01-hello-core/main.cf -o hello_static                      # Linux / Windows
./cfire build --universal --macos-min=13.3 examples/01-hello-core/main.cf -o hello_universal  # macOS
./cfire build --subsystem=gui examples/17-webui-studio/main.cf -o myapp  # Auto-creates signed .app bundle on macOS

# Cross-compile to WebAssembly (HTML5 + WebGL Canvas or CLI):
./cfire build --target=wasm examples/01-hello-core/main.cf -o web/app.html

# Run native iOS apps directly on simulator:
./cfire run --ios examples/17-webui-studio/main.cf

# Serve WebAssembly applications locally with zero dependencies (application/wasm MIME + COOP/COEP isolation):
./cfire serve web/app.html

# Evaluate one-shot expressions or statements:
./cfire eval -e "1 + 2 * 3"
./cfire eval "println(\"Hello from cfire eval!\")"

# Start the Model Context Protocol (MCP) server for AI coding agents:
./cfire mcp

# Semantic rename refactoring across workspace:
./cfire refactor rename examples/01-hello-core/main.cf:6:5 my_new_symbol --diff

# Configure IDE integrations (VS Code, Cursor, Zed, Neovim, CLion):
./cfire ide --all

# Inspect and type-check with diagnostics:
./cfire check examples/01-hello-core/main.cf

# Execute built-in `test "..." { ... }` blocks in any .cf file:
./cfire test examples/09-stdlib-test-pointers/main.cf

# Format .cf source files canonically (or verify with --check):
./cfire fmt examples/
./cfire fmt --check examples/

# Start the built-in Language Server Protocol (LSP) server over JSON-RPC 2.0 stdio:
./cfire lsp

# Generate / verify the always-up-to-date documentation site & guides, or extract package docs:
./cfire doc
./cfire doc --check
./cfire doc examples/09-stdlib-test-pointers/main.cf
```

## Documentation & Guides (Always Kept in Sync via `cfire doc --check`)

- **Interactive HTML Landing Page:** [`docs/index.html`](docs/index.html)
- **Complete Language & Systems Programming Guide:** [`docs/guide.html`](docs/guide.html) / [`docs/GUIDE.md`](docs/GUIDE.md)
- **`core:*` Standard Library & Diagnostics Reference:** [`docs/reference.html`](docs/reference.html) / [`docs/STDLIB_REFERENCE.md`](docs/STDLIB_REFERENCE.md)

