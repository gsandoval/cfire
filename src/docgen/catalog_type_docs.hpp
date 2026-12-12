#pragma once
// src/docgen/catalog_type_docs.hpp — What each stdlib type is, in cfire terms: a summary, and the fields of
// value types or the variants of enums. Methods are not repeated here; hover and the reference list them from the
// module's `Type.method` catalog entries. `doc --check` fails when a type in a module's `types` list has no entry.

#include <string>
#include <string_view>
#include <vector>

namespace cfire::doc {

struct StdFieldDoc {
    std::string name;
    std::string type;
    std::string summary;
};

struct StdTypeDoc {
    std::string name;     // as written after the module qualifier, with type parameters: `Channel[T]`
    std::string kind;     // "struct" (a value with fields), "enum", "handle" (use it through its methods), "manifest"
    std::string summary;
    std::vector<StdFieldDoc> fields{};
    std::vector<std::string> variants{};
    std::string guarantees{};

    // The bare name (`Channel` for `Channel[T]`), which is what the `types` list and code use.
    [[nodiscard]] auto bare_name() const -> std::string_view {
        std::string_view n = name;
        return n.substr(0, n.find('['));
    }
};

namespace detail {

// clang-format off
[[nodiscard]] inline auto module_type_docs(std::string_view mod) -> std::vector<StdTypeDoc> {
    if (mod == "ext:audio") return {
        {"SessionMode", "enum", "Audio session behavior on mobile targets (`Ambient` mixes & obeys silent switch, `Playback` mixes & ignores silent switch, `Solo` pauses other background audio).", {}, {"Ambient", "Playback", "Solo"}},
        {"Waveform", "enum", "Oscillator shape for `audio.gen_tone` and `audio.gen_chirp`.", {}, {"Sine", "Square", "Saw", "Triangle", "Noise"}},
        {"SfxPreset", "enum", "A procedural sound effect for `audio.gen_sfx`.", {}, {"Tap", "Coin", "Laser", "Explosion", "PowerUp", "Jump", "Alert"}},
        {"Wave", "struct", "An in-memory waveform: interleaved `f32` samples in `-1.0`..`1.0`.", {
            {"samples", "[]f32", "Interleaved samples (`channels` values per frame)."},
            {"sample_rate", "i32", "Frames per second (default `48000`)."},
            {"channels", "i32", "Channels per frame (default `2`)."}}},
        {"Sound", "handle", "A wave registered with the mixer, playable many times at once (polyphonic)."},
        {"Stream", "handle", "A real-time output stream you push samples into, for custom synthesis."},
    };
    if (mod == "core:build") return {
        {"Package", "manifest", "In `build.cf`: declares package metadata and manifest-level `PkgConfig`, `Libraries`, `Frameworks`, `Includes`, and `Defines`."},
        {"Executable", "manifest", "In `build.cf`: declares an executable target (`build.Executable(name, { Entry: ... })`)."},
        {"App", "manifest", "In `build.cf`: alias for `build.Executable(...)`."},
        {"Library", "manifest", "In `build.cf`: declares a static or shared library target."},
        {"Test", "manifest", "In `build.cf`: declares a parameterized test/benchmark suite (`Entry`, `Args`, `Params`, `Env`, `Inputs`, `Filter`, `FuzzRuns`, `Seed`, `BenchTime`, `Release`, `Sanitize`)."},
        {"Step", "manifest", "In `build.cf`: a code-generation step run when its inputs are newer than its outputs."},
        {"CC", "manifest", "In `build.cf`: compiles C or C++ sources into the project (`build.CC({ Sources: [...] })`)."},
        {"CMake", "manifest", "In `build.cf`: an external CMake project built as a dependency."},
        {"Make", "manifest", "In `build.cf`: an external Make project built as a dependency."},
        {"Ninja", "manifest", "In `build.cf`: an external Ninja project built as a dependency."},
        {"Git", "manifest", "In `build.cf`: a dependency fetched from a Git repository at a pinned revision."},
        {"Archive", "manifest", "In `build.cf`: a dependency fetched as a checksummed archive."},
        {"Command", "manifest", "In `build.cf`: a command run as part of the build."},
        {"PkgConfig", "manifest", "In `build.cf`: links one or more libraries found through pkg-config."},
        {"Link", "manifest", "In `build.cf`: links a library by name."},
        {"Include", "manifest", "In `build.cf`: adds a header search directory."},
        {"Define", "manifest", "In `build.cf`: adds a C/C++ preprocessor macro definition (`-DKEY` or `-DKEY=VAL`)."},
        {"Defines", "manifest", "In `build.cf`: adds one or more C/C++ preprocessor macro definitions (`str`, `[]str`, or `{ KEY: VALUE }` map)."},
        {"Libraries", "manifest", "In `build.cf`: links one or more libraries by name."},
        {"Includes", "manifest", "In `build.cf`: adds one or more header search directories."},
        {"Frameworks", "manifest", "In `build.cf`: adds one or more Apple frameworks."},
        {"Target", "manifest", "In `build.cf`: what `build.Executable` and `build.Library` return."},
        {"TestTarget", "manifest", "In `build.cf`: what `build.Test` returns."},
        {"StepTarget", "manifest", "In `build.cf`: what `build.Step` and `build.Command` return."},
        {"DepTarget", "manifest", "In `build.cf`: what `build.CC`, `build.CMake`, `build.Make`, `build.Ninja`, `build.Git`, and `build.Archive` return."},
        {"PackageTarget", "manifest", "In `build.cf`: what `build.Package` returns."},
    };
    if (mod == "core:collections") return {
        {"Set[T]", "handle", "An unordered set of unique values (supports `unique_by:` or `eq:` + `hash:`).", {}, {},
            "Expected O(1) insert/contains/remove. Elements stay in unspecified hash order; `unique_by:` computes equivalence/hash once per item, or supply matching `eq:` + `hash:` hooks."},
        {"Map[K, V]", "handle", "An unordered hash map of key-value pairs (supports `unique_by:` or `eq:` + `hash:`).", {}, {},
            "Expected O(1) insert/get/contains/remove. Indexing an immutable map `m[k]` panics if `k` is absent; use `m.get(k) -> V?` for safe lookup or `collections.SortedMap[K, V]` for ordered iteration."},
        {"SortedSet[T]", "handle", "An ordered set of unique values (supports `less:` or `by:`, plus `unique_by:` or `eq:` + `hash:`).", {}, {},
            "Maintains unique elements sorted ascending (`<`, `less:`, or `by:`) via a balanced tree (`std::set`); O(log n) `insert`/`contains`/`remove` and O(log n) `.first()` / `.last()`. Equality defaults to comparator equivalence unless `unique_by:`/`eq:`/`hash:` is provided (dual mode: O(1) uniqueness check + O(log n) order maintenance)."},
        {"SortedMap[K, V]", "handle", "An ordered key-value map (supports `less:` or `by:`, plus `unique_by:` or `eq:` + `hash:`).", {}, {},
            "Maintains keys sorted ascending (`<`, `less:`, or `by:`) at all times; O(log n) `insert`/`get`/`contains`/`remove` and deterministic iteration order for `.keys()`, `.values()`, `.entries()`, `.first()`, `.last()`."},
        {"Deque[T]", "handle", "A double-ended queue: push and pop at both ends in constant time.", {}, {},
            "Amortized O(1) `push_front`/`push_back` and O(1) `pop_front`/`pop_back`/`front`/`back`/`get`. `pop_front()`, `pop_back()`, `front()`, `back()`, and `get(i)` return `T?` (`none` when empty or out of bounds) — never panicking."},
        {"PriorityQueue[T]", "handle", "A max-heap: `pop()` returns the largest value first, or `none` when empty.", {}, {},
            "O(log n) `push`/`pop`, O(1) `peek`/`top`. `.peek()` and `.pop()` return `T?` safely (`none` when empty); `.top()` panics if empty."},
        {"MinQueue[T]", "handle", "A min-heap: `pop()` returns the smallest value first, or `none` when empty.", {}, {},
            "O(log n) `push`/`pop`, O(1) `peek`/`top`. `.peek()` and `.pop()` return `T?` safely (`none` when empty); `.top()` panics if empty."},
    };
    if (mod == "core:crypto/aes") return {
        {"GcmResult", "struct", "The output of AES-256-GCM encryption.", {
            {"ciphertext", "[]byte", "The encrypted bytes."},
            {"tag", "[]byte", "The 16-byte authentication tag; decryption fails if it does not match."}}},
    };
    if (mod == "core:fs") return {
        {"OpenMode", "enum", "How `fs.open` opens a file.", {}, {"Read", "Write", "Append", "ReadWrite"}},
        {"SeekWhence", "enum", "The origin for `file.seek`.", {}, {"Start", "Current", "End"}},
        {"File", "handle", "An unbuffered OS file handle, closed automatically when it goes out of scope.", {}, {},
            "RAII wrapper around a POSIX/Win32 OS file handle; automatically closed on scope exit unless wrapping `stdin`/`stdout`/`stderr`. All multi-byte reads/writes handle partial transfers and `EINTR`."},
        {"FileInfo", "struct", "File, directory, or symbolic link metadata returned by `fs.stat`.", {
            {"size", "u64", "Size of the entry in bytes."},
            {"mtime_ms", "i64", "Last modification time in milliseconds since the Unix epoch."},
            {"mode", "u32", "POSIX permission bits (or synthesized attributes on Windows)."},
            {"is_dir", "bool", "`true` when the entry (or symlink target) is a directory."},
            {"is_symlink", "bool", "`true` when the path itself is a symbolic link or Windows junction."}}},
    };
    if (mod == "core:json") return {
        {"Value", "handle", "A parsed JSON value of any shape, from `json.parse_dynamic`; inspect it with its methods."},
    };
    if (mod == "core:log") return {
        {"Level", "enum", "Minimum severity for `log.set_level`.", {}, {"Debug", "Info", "Warn", "Error"}},
        {"Format", "enum", "Output format for `log.set_format`.", {}, {"Text", "Json"}},
    };
    if (mod == "core:net") return {
        {"TcpListener", "handle", "A listening TCP socket; `accept()` returns a `TcpConn` per client."},
        {"TcpConn", "handle", "A connected TCP stream, closed when it goes out of scope."},
    };
    if (mod == "core:net/http") return {
        {"Request", "struct", "An HTTP request, as a handler receives it or as you build one to send.", {
            {"remote_addr", "str", "The client's IP address (server side)."},
            {"method", "str", "`GET`, `POST`, ... (default `GET`)."},
            {"path", "str", "The path without the query string (default `/`)."},
            {"raw_query", "str", "The query string as received, without `?`."},
            {"query_params", "map[str]str", "Decoded query parameters; `req.query(key)` reads one."},
            {"headers", "map[str]str", "Headers with lower-case names; `req.header(name)` reads one."},
            {"params", "map[str]str", "Route parameters such as `:id`; `req.param(name)` reads one."},
            {"body", "str", "The request body."}}},
        {"Response", "struct", "An HTTP response; build one with `http.Response.text`, `.json`, `.html` or `.redirect`.", {
            {"status", "i32", "The status code (default `200`)."},
            {"status_code", "i32", "The same status code, under its older name."},
            {"status_text", "str", "The reason phrase (default `OK`)."},
            {"headers", "map[str]str", "Headers with lower-case names."},
            {"body", "str", "The response body."}}},
        {"Router", "handle", "Maps method and path patterns to handlers; registering a route returns the router, so calls chain.", {}, {},
            "Fluent builder registering HTTP routes and WebSocket upgrade endpoints; exact/parametric matching (`:id`, `*path`) without heap allocation per route dispatch."},
        {"HttpServer", "handle", "An HTTP server bound to a port (`make(http.Server, port)`); `serve_in_background` runs it and `stop` ends it.", {}, {},
            "Event-loop accept/keep-alive scheduler + bounded worker pool (`ServerLimits`); worker handlers execute concurrently across connections, so shared mutable state must use `core:sync`."},
        {"Server", "handle", "The name `make(http.Server, port)` constructs; the same type as `http.HttpServer`.", {}, {},
            "Event-loop accept/keep-alive scheduler + bounded worker pool (`ServerLimits`); call `stop()` before exit or let scope drop shut workers down cleanly."},
        {"SseEvent", "struct", "One server-sent event.", {
            {"event", "str", "The event name (empty for the default `message`)."},
            {"data", "str", "The payload."},
            {"id", "str", "The event id, for reconnecting clients."}}},
        {"ServerLimits", "struct", ""},  // fields and summary from kStdlibStructs
        {"TlsConfig", "struct", ""},
    };
    if (mod == "core:net/ipc") return {
        {"Listener", "handle", "A local IPC server bound to a Unix domain socket (`0600`) or Windows named pipe (same-user ACL); `accept()` returns a `Conn` per client."},
        {"Conn", "handle", "A connected full-duplex local IPC stream, closed automatically when it goes out of scope."},
        {"PeerCred", "struct", "Verified OS credentials of a local IPC peer from `conn.peer_credentials()`.", {
            {"pid", "i64", "Peer process ID (`-1` if unavailable on a legacy platform)."},
            {"same_user", "bool", "`true` when the peer runs under the same effective user/SID as this process."},
            {"uid", "i64", "Peer effective UID on POSIX (`-1` on Windows, where identity uses SIDs)."}}},
    };
    if (mod == "core:net/tls") return {
        {"ServerContext", "handle", "A TLS server configuration (certificate and key) that wraps accepted connections."},
        {"CertKeyPair", "struct", "A certificate and its private key, in PEM form.", {
            {"cert_pem", "str", "The certificate chain."},
            {"key_pem", "str", "The private key."}}},
    };
    if (mod == "core:net/url") return {
        {"Url", "struct", "A parsed URL, from `url.parse`.", {
            {"scheme", "str", "`http`, `https`, ... (default `http`)."},
            {"host", "str", "The host name or address."},
            {"port", "u16", "The port; the scheme's default when the URL has none."},
            {"path", "str", "The path (default `/`)."},
            {"query", "str", "The query string, without `?`."},
            {"fragment", "str", "The fragment, without `#`."},
            {"query_params", "map[str]str", "Decoded query parameters."}}},
    };
    if (mod == "core:net/websocket") return {
        {"Conn", "handle", "An open WebSocket connection; messages are `str` (`recv_text`) or `[]byte` (`recv_binary`)."},
        {"Server", "handle", "A WebSocket server bound to a port (`make(websocket.Server, port)`); each connection runs on its own session thread, so handlers run concurrently."},
        {"ServerLimits", "struct", ""},  // fields and summary from kStdlibStructs
        {"TlsConfig", "struct", ""},
    };
    if (mod == "core:os") return {
        {"ExecResult", "struct", "The outcome of a finished subprocess (`os.command`).", {
            {"exit_code", "i32", "The process exit status."},
            {"stdout", "str", "Everything it wrote to standard output."},
            {"stderr", "str", "Everything it wrote to standard error."}}},
        {"TermSize", "struct", "A terminal's size in character cells.", {
            {"cols", "i32", "Columns (default `80`)."},
            {"rows", "i32", "Rows (default `24`)."}}},
        {"RawTerminal", "handle", "The terminal in raw mode (no echo, no line buffering); restored when it goes out of scope."},
    };
    if (mod == "core:rand") return {
        {"Rng", "struct", "Deterministic SplitMix64 pseudo-random generator created by `rand.seeded(seed)`.", {
            {"state", "u64", "Internal 64-bit SplitMix64 state."}}, {},
            "Deterministic and reproducible across platforms; pass as `mut r: rand.Rng`."},
    };
    if (mod == "core:regex") return {
        {"Regex", "handle", "A compiled regular expression, from `regex.compile`.", {}, {},
            "Pre-compiled immutable ECMAScript regex value (`std::regex`); safe to reuse repeatedly without recompiling the pattern."},
    };
    if (mod == "core:sync") return {
        {"Mutex[T]", "handle", "A value of type `T` behind a lock; `lock()` returns a guard, or use `with_lock`.", {}, {},
            "Reference-shared handle (`std::shared_ptr`): copying passes a handle to the SAME mutex. Guards release automatically at scope exit (RAII), preventing leaked locks on early returns or `try`."},
        {"MutexGuard[T]", "handle", "Holds a `Mutex[T]` locked and gives access to its value; the lock is released when the guard goes out of scope.", {}, {},
            "Non-copyable RAII lock guard; unlocks deterministically when dropped."},
        {"Channel[T]", "handle", "A thread-safe queue between tasks: `send`, `recv`, `try_recv`; `close()` wakes every waiting receiver.", {}, {},
            "Thread-safe MPMC shared handle (`std::shared_ptr`). FIFO delivery; once `close()`d, buffered items drain first before `.recv()` returns `none`."},
        {"Atomic[T]", "handle", "A value shared between threads and read or changed atomically: `load`, `store`, `add`, `sub`.", {}, {},
            "Sequential-consistency (`std::memory_order_seq_cst`) lock-free atomic handle shared across copies."},
        {"Context", "handle", "Carries cancellation and a deadline across tasks; see `core:sync/context`.", {}, {},
            "Thread-safe cancellation token handle shared across child contexts; cancelling a parent propagates immediately to all descendants."},
    };
    if (mod == "core:sync/context") return {
        {"Context", "handle", "Carries cancellation and a deadline across tasks; cancelling a parent cancels its children.", {}, {},
            "Thread-safe immutable handle; cancellation is monotonic (idempotent, cannot be un-cancelled) and propagates down the context tree."},
    };
    if (mod == "core:time") return {
        {"Duration", "handle", "A span of time with nanosecond precision, made with `time.duration_millis(ms)` and friends and passed to `time.sleep`.", {}, {},
            "Signed 64-bit nanosecond span; cheap value type, never allocates."},
        {"Time", "handle", "A point in wall-clock time, from `time.now()`, `time.unix(sec)` or `time.from_unix_seconds(sec)`.", {}, {},
            "Wall-clock instant (nanosecond epoch timestamp + UTC/local formatting tag); use `time.now_ms()` for monotonic intervals."},
    };
    if (mod == "ext:ai") return {
        {"Provider", "enum", "Which model API a `Client` talks to.", {}, {"OpenAI", "Anthropic", "Gemini", "Ollama", "OpenAICompatible", "Local", "Apple", "Mock"}},
        {"Client", "handle", "A connection to a model provider; send it messages, optionally with tools."},
        {"Agent", "handle", "A client plus a tool registry that runs the tool-calling loop for you."},
        {"McpServer", "handle", "A Model Context Protocol server exposing your tools over stdio."},
        {"Message", "struct", "One chat message.", {
            {"role", "str", "`system`, `user`, `assistant` or `tool` (default `user`)."},
            {"content", "str", "The message text."},
            {"attachments", "[]Attachment", "Files attached to the message."},
            {"tool_calls", "[]ToolCall", "Tools the assistant asked to call."},
            {"tool_call_id", "str", "For a `tool` message: the call it answers."},
            {"tool_name", "str", "For a `tool` message: the tool that ran."},
            {"is_error", "bool", "For a `tool` message: whether the tool failed."}}},
        {"Tool", "struct", "A tool the model may call; usually built with `ai.tool_def[T]`.", {
            {"name", "str", "The tool's name."},
            {"description", "str", "What it does, for the model."},
            {"schema_json", "str", "The JSON Schema of its arguments."},
            {"parameters_schema", "str", "An alternative schema field some providers use."}}},
        {"ToolCall", "struct", "A model's request to run one tool.", {
            {"id", "str", "The call id, echoed back in the tool result."},
            {"name", "str", "The tool to run."},
            {"arguments_json", "str", "Its arguments, as JSON."}}},
        {"ChatResponse", "struct", "A model's reply.", {
            {"text", "str", "The reply text."},
            {"model", "str", "The model that answered."},
            {"tool_calls", "[]ToolCall", "Tools it asked to call."}}},
        {"Attachment", "struct", "A file attached to a message.", {
            {"filename", "str", "The file name."},
            {"mime_type", "str", "Its media type."},
            {"extracted_text", "str", "Its text content."}}},
        {"Document", "struct", "A parsed document (`ai.parse_document`).", {
            {"path", "str", "Where it came from."},
            {"mime_type", "str", "Its media type."},
            {"format", "str", "The detected format."},
            {"text", "str", "The full text."},
            {"sections", "[]DocumentSection", "The text split into sections."}}},
        {"DocumentSection", "struct", "One section of a document, as `ai.chunk_document` returns them.", {
            {"index", "i32", "Its position, from `1`."},
            {"title", "str", "Its heading, if any."},
            {"text", "str", "Its text."}}},
        {"ZipEntry", "struct", "One file from a zip archive.", {
            {"name", "str", "The path inside the archive."},
            {"content", "str", "The file's contents."}}},
    };
    if (mod == "ext:db/sqlite") return {
        {"Conn", "handle", "An open SQLite database; `exec` runs statements and `query[T]` maps rows to structs.", {}, {},
            "RAII connection with `WAL` mode enabled on `sqlite.open`; closed automatically when dropped and rolls back active `tx` closures on error."},
    };
    if (mod == "ext:gfx/raster") return {
        {"Color", "struct", "Straight-alpha normalized RGBA color (`0.0..1.0` per channel, EDR/Display-P3 safe).", {
            {"r", "f32", "Red channel component."},
            {"g", "f32", "Green channel component."},
            {"b", "f32", "Blue channel component."},
            {"a", "f32", "Alpha channel component (default `1.0`)."}}},
        {"TextMetrics", "struct", "Measured dimensions of a UTF-8 string at a given point size.", {
            {"width", "f32", "Total horizontal advance in logical points."},
            {"height", "f32", "Recommended line height in logical points."},
            {"ascent", "f32", "Distance from top of em-box to baseline."},
            {"descent", "f32", "Distance below baseline."}}},
        {"Align", "enum", "Horizontal text alignment anchor relative to `x`.", {}, {"Left", "Center", "Right"}},
        {"FontRole", "enum", "Semantic font role ID (`0=Sans`, `1=Mono`, `2=Bold`, `3=MonoBold`) with automatic OS defaults and override support.", {}, {"Sans", "Mono", "Bold", "MonoBold"}},
        {"Icon", "enum", "Built-in vector UI icons rendered consistently across CPU and GPU backends.", {}, {
            "ArrowRight", "ArrowLeft", "ArrowDown", "ArrowUp", "Check", "Lock", "Undo", "Close",
            "Star", "Grid", "Reset", "Hint", "Play", "Calendar", "Sliders", "ChevronRight",
            "ChevronLeft", "Book", "SoundOn", "SoundOff", "Layers", "Split", "Pinch",
            "ChevronUp", "ChevronDown"}},
        {"Image", "struct", "Offscreen RGBA8 pixel image buffer with CPU SDF drawing and PNG/JPEG encoding.", {
            {"width", "i32", "Image width in pixels."},
            {"height", "i32", "Image height in pixels."},
            {"pixels", "[]byte", "Tightly packed RGBA8 pixel data (`width * height * 4` bytes)."}}},
    };
    if (mod == "ext:gfx/surface") return {
        {"Color", "struct", "Straight-alpha normalized RGBA color (`0.0..1.0` per channel, EDR/Display-P3 safe).", {
            {"r", "f32", "Red channel component."},
            {"g", "f32", "Green channel component."},
            {"b", "f32", "Blue channel component."},
            {"a", "f32", "Alpha channel component (default `1.0`)."}}},
        {"Align", "enum", "Horizontal text alignment anchor relative to `x`.", {}, {"Left", "Center", "Right"}},
        {"FontRole", "enum", "Semantic font role ID (`0=Sans`, `1=Mono`, `2=Bold`, `3=MonoBold`) with automatic OS defaults and override support.", {}, {"Sans", "Mono", "Bold", "MonoBold"}},
        {"Icon", "enum", "Built-in vector UI icons rendered consistently across CPU and GPU backends.", {}, {
            "ArrowRight", "ArrowLeft", "ArrowDown", "ArrowUp", "Check", "Lock", "Undo", "Close",
            "Star", "Grid", "Reset", "Hint", "Play", "Calendar", "Sliders", "ChevronRight",
            "ChevronLeft", "Book", "SoundOn", "SoundOff", "Layers", "Split", "Pinch",
            "ChevronUp", "ChevronDown"}},
        {"CustomEvalCtx", "struct", "Per-pixel evaluation context passed to CPU fallback callbacks registered via `surface.set_custom_cpu_fallback`.", {
            {"local_x", "f32", "X coordinate inside the quad in logical points."},
            {"local_y", "f32", "Y coordinate inside the quad in logical points."},
            {"size_w", "f32", "Quad width in logical points."},
            {"size_h", "f32", "Quad height in logical points."},
            {"fill", "Color", "Primary straight-alpha color passed to `push_custom`."},
            {"border", "Color", "Secondary/border color passed to `push_custom`."},
            {"p0_x", "f32", "Custom parameter 0 X component."},
            {"p0_y", "f32", "Custom parameter 0 Y component."},
            {"p0_z", "f32", "Custom parameter 0 Z component."},
            {"p0_w", "f32", "Custom parameter 0 W component."},
            {"p1_x", "f32", "Custom parameter 1 X component."},
            {"p1_y", "f32", "Custom parameter 1 Y component."},
            {"time_sec", "f32", "Elapsed surface animation time in seconds."},
            {"aa", "f32", "Antialiasing pixel width in logical points."}}},
        {"TextMetrics", "struct", "Measured dimensions of a UTF-8 string at a given point size.", {
            {"width", "f32", "Total horizontal advance in logical points."},
            {"height", "f32", "Recommended line height in logical points."},
            {"ascent", "f32", "Distance from top of em-box to baseline."},
            {"descent", "f32", "Distance below baseline."}}},
        {"Rect", "struct", "Axis-aligned rectangle in logical points.", {
            {"x", "f32", "Left X coordinate."},
            {"y", "f32", "Top Y coordinate."},
            {"w", "f32", "Rectangle width."},
            {"h", "f32", "Rectangle height."}}},
        {"Spring", "struct", "Damped spring animator that integrates smoothly with adaptive frame pacing.", {
            {"val", "f32", "Current spring value."},
            {"vel", "f32", "Current spring velocity."},
            {"stiffness", "f32", "Spring stiffness constant."},
            {"damping", "f32", "Damping coefficient."}}},
        {"MomentumScroll", "struct", "Vertical inertial scroll controller with drag tracking and bounds clamping.", {
            {"offset_y", "f32", "Current vertical scroll offset in points."},
            {"vel_y", "f32", "Current inertial scroll velocity in points/sec."},
            {"max_scroll", "f32", "Maximum scroll offset in points."},
            {"dragging", "bool", "`true` while a drag gesture is active."}}},
        {"FrameMode", "enum", "Display refresh pacing mode.", {}, {"Adaptive", "OnDemand", "Continuous"}},
        {"TouchKind", "enum", "Pointer, touch, scroll, and keyboard input event kind.", {}, {
            "None", "Down", "Move", "Up", "Cancel", "KeyDown", "KeyUp", "Scroll"}},
        {"InputEvent", "struct", "Queued input event returned by `surface.pop_input()`.", {
            {"kind", "TouchKind", "Event kind (`TouchKind::None` if queue is empty)."},
            {"x", "f32", "Logical X coordinate."},
            {"y", "f32", "Logical Y coordinate."},
            {"dx", "f32", "Horizontal delta."},
            {"dy", "f32", "Vertical delta."},
            {"key_code", "i32", "UTF-16 key code on key events."},
            {"timestamp_us", "i64", "Monotonic event timestamp in microseconds."}}},
        {"Metrics", "struct", "Live viewport, DPI scale, safe-area, and power metrics.", {
            {"width_pt", "f32", "Viewport width in logical points."},
            {"height_pt", "f32", "Viewport height in logical points."},
            {"scale", "f32", "Display backing scale factor."},
            {"safe_top", "f32", "Top safe-area inset in points."},
            {"safe_bottom", "f32", "Bottom safe-area inset in points."},
            {"safe_left", "f32", "Left safe-area inset in points."},
            {"safe_right", "f32", "Right safe-area inset in points."},
            {"dark_mode", "bool", "`true` when dark appearance is active."},
            {"low_power_mode", "bool", "`true` when OS Low Power Mode is active."}}},
    };
    if (mod == "ext:net/ssh") return {
        {"Session", "handle", "An authenticated SSH connection; run commands or open channels on it."},
        {"Channel", "handle", "An SSH channel (a shell or a command) with its own input and output."},
        {"ExecResult", "struct", "The outcome of a remote command.", {
            {"exit_code", "i32", "The remote exit status."},
            {"stdout", "str", "Its standard output."},
            {"stderr", "str", "Its standard error."}}},
        {"SftpEntry", "struct", "One entry of a remote directory listing.", {
            {"name", "str", "The entry name."},
            {"is_dir", "bool", "Whether it is a directory."}}},
    };
    if (mod == "ext:tako") return {
        {"Empty", "struct", "Empty request or response payload."},
        {"User", "struct", "Authenticated user identity.", {
            {"id", "str", "User identifier."},
            {"email", "str", "Verified email address."},
            {"name", "str", "Display name."},
            {"provider", "str", "Identity provider name."},
            {"roles", "[]str", "Granted roles."}}},
        {"HttpReq", "struct", "Incoming HTTP request envelope.", {
            {"method", "str", "HTTP method."},
            {"path", "str", "Request path."},
            {"raw_query", "str", "Raw query string."},
            {"body", "str", "Request body."},
            {"ctx_id", "u64", "Opaque runtime context handle."}}},
        {"HttpRes", "struct", "Outgoing HTTP response envelope.", {
            {"status", "i32", "HTTP status code."},
            {"body", "str", "Response body."},
            {"content_type", "str", "Response MIME type."}}},
        {"Blob", "struct", "Binary or text blob response payload.", {
            {"data", "str", "Payload bytes."},
            {"content_type", "str", "MIME type."},
            {"filename", "str", "Optional download filename."}}},
        {"WebhookReq", "struct", "Raw inbound webhook request envelope.", {
            {"body", "str", "Unparsed raw request body."},
            {"raw_query", "str", "Raw query string."},
            {"ctx_id", "u64", "Opaque runtime context handle."}}},
        {"Ctx", "struct", "Request or background execution context.", {
            {"id", "u64", "Opaque runtime context handle."},
            {"request_host", "str", "Normalized inbound Host header."}}},
        {"ServiceOpts", "struct", "Options for `tako.service(...)`.", {
            {"profile", "str", "Service profile."},
            {"domain", "str", "Primary custom domain."},
            {"domains", "any", "Domain list (`[]str`)."}}},
        {"RouteOpts", "struct", "Options for `tako.api`, `tako.page`, and `tako.webhook`.", {
            {"sign_in", "bool", "Require signed-in session."},
            {"allow", "str", "Required role."},
            {"private_route", "bool", "Restrict to private access."},
            {"max_age", "i32", "Cache-Control max age in seconds."},
            {"idempotent", "bool", "Enable idempotency enforcement."},
            {"tool", "str", "Expose route as MCP tool."}}},
        {"AuthOpts", "struct", "Provider flags for `tako.auth(...)`.", {
            {"google", "bool", "Enable Google OAuth."},
            {"password", "bool", "Enable password auth."},
            {"oauth", "bool", "Enable OAuth 2.1 + PKCE server."}}},
        {"CronOpts", "struct", "Options for `tako.cron(...)`.", {
            {"timezone", "str", "IANA timezone name."},
            {"singleflight", "bool", "Prevent overlapping runs."}}},
        {"QueueOpts", "struct", "Options for `tako.queue(...)`.", {
            {"rate_limit", "i32", "Maximum dispatch rate per second."}}},
        {"SiteOpts", "struct", "Options for `tako.site(...)`.", {
            {"fallback", "str", "SPA fallback file."}}},
        {"DiskOpts", "struct", "Options for `tako.disk(...)`.", {
            {"mount_path", "str", "Mount path."}}},
        {"MountOpts", "struct", "Low-level runtime mount options.", {
            {"require_auth", "bool", "Require authentication."},
            {"policy", "str", "Required role policy."},
            {"cache_sec", "i32", "Cache TTL in seconds."}}},
        {"ServeOpts", "struct", "Low-level runtime serve options.", {
            {"has_auth", "bool", "Auth enabled flag."},
            {"auth_providers", "str", "Comma-separated providers."},
            {"has_bucket", "bool", "Bucket enabled flag."},
            {"has_cron", "bool", "Cron enabled flag."},
            {"site_dir", "str", "Static site directory."},
            {"site_opts_json", "str", "Serialized site options."}}},
        {"Site", "handle", "Declared static/template site handle."},
        {"Entity[T]", "handle", "Typed Datastore entity handle."},
        {"Tx[T]", "handle", "Entity transaction handle."},
        {"Query[T]", "handle", "Composable entity query builder."},
        {"Bucket", "handle", "Cloud Storage bucket handle."},
        {"Disk", "handle", "Mounted persistent disk handle."},
        {"Queue[T]", "handle", "Async task queue handle."},
        {"Topic[T]", "handle", "Pub/Sub topic handle."},
        {"Job[T]", "handle", "Batch job handle."},
        {"Cache[T]", "handle", "In-memory cache handle."},
        {"Lock", "handle", "Distributed lease lock handle."},
        {"Secret", "handle", "Secret Manager value handle."},
        {"Counter", "handle", "Monotonic metric counter handle."},
        {"Histogram", "handle", "Distribution metric histogram handle."},
        {"TestApp", "handle", "In-process Tako integration test harness."},
        {"S3Object", "struct", "Downloaded S3 object.", {
            {"key", "str", "Object key."},
            {"data", "str", "Object payload."},
            {"etag", "str", "Object ETag."}}},
        {"S3Service", "handle", "S3-compatible storage client."},
        {"SQSMessage", "struct", "Received SQS queue message.", {
            {"id", "str", "Message identifier."},
            {"body", "str", "Message body."},
            {"receipt_handle", "str", "Receipt handle."}}},
        {"SQSService", "handle", "SQS-compatible queue client."},
    };
    if (mod == "ext:webui") return {
        {"App", "handle", "A native desktop window running a web UI, with RPC between the page and cfire."},
    };
    return {};
}
// clang-format on

} // namespace detail
} // namespace cfire::doc
