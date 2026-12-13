// src/docgen/stdlib_catalog_entries.hpp — Out-of-line stdlib & diagnostics catalogs
#if defined(__clang__)
#pragma clang optimize off
#endif
namespace cfire::doc {

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_CATALOG_IMPL_INLINE
#else
#define CFIRE_CATALOG_IMPL_INLINE inline
#endif

inline void apply_module_metadata(StdModuleDoc& m) {
    if (m.import_path == "core:build") {
        m.core_key = "buildsys";
        m.header_path.clear();
        m.defines.clear();
        m.types = {"Package", "Executable", "App", "Library", "Test", "Step", "CC", "CMake", "Make", "Ninja", "Git", "Archive", "Command", "PkgConfig", "Link", "Include", "Define", "Defines", "Libraries", "Includes", "Frameworks", "Target", "TestTarget", "StepTarget", "DepTarget", "PackageTarget"};
    } else if (m.import_path == "core:cli") {
        m.header_path = "core/cli.hpp";
        m.core_key = "cli";
    } else if (m.import_path == "core:collections") {
        m.header_path = "core/collections.hpp";
        m.core_key = "collections";
        m.types = {"Set", "Map", "SortedSet", "SortedMap", "Deque", "PriorityQueue", "MinQueue"};
    } else if (m.import_path == "core:crypto/aes") {
        m.header_path = "core/crypto.hpp";
        m.core_key = "crypto";
        m.types = {"GcmResult"};
    } else if (m.import_path == "core:crypto/blake3") {
        m.header_path = "core/crypto.hpp";
        m.core_key = "crypto";
    } else if (m.import_path == "core:crypto/hmac") {
        m.header_path = "core/crypto.hpp";
        m.core_key = "crypto";
    } else if (m.import_path == "core:crypto/sha256") {
        m.header_path = "core/crypto.hpp";
        m.core_key = "crypto";
    } else if (m.import_path == "core:encoding/base64") {
        m.header_path = "core/encoding.hpp";
        m.core_key = "encoding";
    } else if (m.import_path == "core:encoding/csv") {
        m.header_path = "core/encoding.hpp";
        m.core_key = "encoding";
    } else if (m.import_path == "core:encoding/hex") {
        m.header_path = "core/encoding.hpp";
        m.core_key = "encoding";
    } else if (m.import_path == "core:fs") {
        m.header_path = "core/fs.hpp";
        m.core_key = "fs";
        m.types = {"OpenMode", "SeekWhence", "File", "FileInfo"};
    } else if (m.import_path == "core:json") {
        m.header_path = "core/json.hpp";
        m.core_key = "json";
        m.types = {"Value"};
        m.defines = {"#define CFIRE_USE_SIMDJSON 1"};
        m.link_tags = {"-lsimdjson"};
    } else if (m.import_path == "core:keychain") {
        m.header_path = "core/keychain.hpp";
        m.core_key = "keychain";
    } else if (m.import_path == "core:log") {
        m.header_path = "core/log.hpp";
        m.core_key = "log";
        m.types = {"Level", "Format"};
    } else if (m.import_path == "core:math") {
        m.header_path = "core/math.hpp";
        m.core_key = "math";
    } else if (m.import_path == "core:net") {
        m.header_path = "core/net.hpp";
        m.core_key = "net";
        m.types = {"TcpListener", "TcpConn"};
    } else if (m.import_path == "core:net/http") {
        m.header_path = "core/net.hpp";
        m.core_key = "net";
        m.types = {"Request", "Response", "Router", "HttpServer", "Server", "SseEvent", "ServerLimits", "TlsConfig"};
    } else if (m.import_path == "core:net/ipc") {
        m.header_path = "core/net/ipc.hpp";
        m.core_key = "ipc";
        m.types = {"Listener", "Conn", "PeerCred"};
    } else if (m.import_path == "core:net/tls") {
        m.header_path = "core/net.hpp";
        m.core_key = "net";
        m.types = {"ServerContext", "CertKeyPair"};
    } else if (m.import_path == "core:net/url") {
        m.header_path = "core/net.hpp";
        m.core_key = "net";
        m.types = {"Url"};
    } else if (m.import_path == "core:net/websocket") {
        m.header_path = "core/net.hpp";
        m.core_key = "net";
        m.types = {"Conn", "Server", "ServerLimits", "TlsConfig"};
    } else if (m.import_path == "core:os") {
        m.header_path = "core/os.hpp";
        m.core_key = "os";
        m.extra_core_keys = {"fs"};
        m.types = {"ExecResult", "TermSize", "RawTerminal"};
    } else if (m.import_path == "core:rand") {
        m.header_path = "core/math.hpp";
        m.core_key = "math";
        m.types = {"Rng"};
    } else if (m.import_path == "core:regex") {
        m.header_path = "core/regex.hpp";
        m.core_key = "regex";
        m.types = {"Regex"};
    } else if (m.import_path == "core:sync") {
        m.header_path = "core/sync.hpp";
        m.core_key = "sync";
        m.types = {"Mutex", "Channel", "Context", "Atomic", "MutexGuard"};
    } else if (m.import_path == "core:sync/context") {
        m.header_path = "core/sync.hpp";
        m.core_key = "sync";
        m.types = {"Context"};
    } else if (m.import_path == "core:time") {
        m.header_path = "core/time.hpp";
        m.core_key = "time";
        m.types = {"Duration", "Time"};
    } else if (m.import_path == "core:unicode") {
        m.header_path = "core/unicode.hpp";
        m.core_key = "unicode";
    } else if (m.import_path == "ext:ai") {
        m.header_path = "core/ai.hpp";
        m.core_key = "ai";
        m.types = {"Provider", "Client", "Agent", "Document", "Message", "Tool", "McpServer", "ZipEntry", "Attachment", "ChatResponse", "DocumentSection", "ToolCall"};
        m.defines = {"#define CFIRE_USE_SIMDJSON 1"};
        m.link_tags = {"-lsimdjson"};
    } else if (m.import_path == "ext:audio") {
        m.header_path = "core/audio.hpp";
        m.core_key = "audio";
        m.types = {"SessionMode", "Waveform", "SfxPreset", "Wave", "Sound", "Stream"};
    } else if (m.import_path == "ext:haptics") {
        m.header_path = "core/haptics.hpp";
        m.core_key = "haptics";
    } else if (m.import_path == "ext:platform") {
        m.header_path = "core/platform.hpp";
        m.core_key = "platform";
    } else if (m.import_path == "ext:compress/zstd") {
        m.header_path = "core/compress.hpp";
        m.core_key = "compress";
        m.defines = {"#define CFIRE_USE_ZSTD 1"};
        m.link_tags = {"-lzstd"};
    } else if (m.import_path == "ext:crypto/sodium") {
        m.header_path = "core/sodium.hpp";
        m.core_key = "sodium";
        m.defines = {"#define CFIRE_USE_SODIUM 1"};
        m.link_tags = {"-lsodium"};
    } else if (m.import_path == "ext:db/sqlite") {
        m.header_path = "core/sqlite.hpp";
        m.core_key = "sqlite";
        m.types = {"Conn"};
        m.defines = {"#define CFIRE_USE_SQLITE 1"};
        m.link_tags = {"-lsqlite3"};
    } else if (m.import_path == "ext:gfx/raster") {
        m.header_path = "core/gfx/raster.hpp";
        m.core_key = "raster";
        m.types = {"Color", "TextMetrics", "Align", "FontRole", "Icon", "Image"};
    } else if (m.import_path == "ext:gfx/surface") {
        m.header_path = "core/gfx/surface.hpp";
        m.core_key = "surface";
        m.extra_core_keys = {"raster"};
        m.types = {"Color", "Align", "FontRole", "Icon", "CustomEvalCtx", "TextMetrics", "Rect", "Spring", "MomentumScroll", "FrameMode", "TouchKind", "InputEvent", "Metrics"};
    } else if (m.import_path == "ext:net/ssh") {
        m.header_path = "core/ssh.hpp";
        m.core_key = "ssh";
        m.types = {"Session", "Channel", "ExecResult", "SftpEntry"};
        m.defines = {"#define CFIRE_USE_SSH 1"};
        m.link_tags = {"-lssh"};
    } else if (m.import_path == "ext:tako") {
        m.header_path = "core/tako.hpp";
        m.core_key = "tako";
        m.extra_core_keys = {"json"};
        m.types = {
            "Empty", "User", "HttpReq", "HttpRes", "Blob", "WebhookReq", "Ctx",
            "ServiceOpts", "RouteOpts", "AuthOpts", "CronOpts", "QueueOpts",
            "SiteOpts", "DiskOpts", "MountOpts", "ServeOpts", "Site",
            "Entity", "Tx", "Query", "Bucket", "Disk", "Queue", "Topic",
            "Job", "Cache", "Lock", "Secret", "Counter", "Histogram", "TestApp",
            "S3Object", "S3Service", "SQSMessage", "SQSService"
        };
        m.defines = {"#define CFIRE_USE_SIMDJSON 1"};
        m.link_tags = {"-lsimdjson"};
    } else if (m.import_path == "ext:webui") {
        m.header_path = "core/webui.hpp";
        m.core_key = "webui";
        m.extra_core_keys = {"json"};
        m.types = {"App"};
        m.defines = {"#define CFIRE_USE_SIMDJSON 1"};
        m.link_tags = {"-lsimdjson"};
    }
}

[[nodiscard]] CFIRE_CATALOG_IMPL_INLINE auto stdlib_catalog() -> const std::vector<StdModuleDoc>& {
    static const std::vector<StdModuleDoc> catalog = []() {
        std::vector<StdModuleDoc> cat = {
        {
            "core:build", "build", "Declarative Project & Cross-Platform Build System (`build.cf`)", "(compiler-integrated)",
            "Declarative build manifest module (`build.cf`) for configuring packages (`build.Package`), native/GUI/WebAssembly/iOS executables (`build.Executable`, `build.App`), static/shared libraries (`build.Library`), pre-build codegen steps (`build.Step`, `build.Command`), C/C++ source targets (`build.CC`), external CMake/Make/Ninja/Git/Archive dependencies (`build.CMake`, `build.Make`, `build.Ninja`, `build.Git`, `build.Archive`), native pkg-config/library/include/define/framework settings (`build.PkgConfig`, `build.Link`, `build.Libraries`, `build.Include`, `build.Includes`, `build.Define`, `build.Defines`, `build.Frameworks`), and compile-time host/target queries (`build.os()`, `build.arch()`).",
            {
                {"Package", "fn Package(cfg: any, extra: any = {}) -> PackageTarget", "(buildsys manifest)", "Declares package metadata and manifest-level native defaults (`Name`, `PkgConfig`, `Libraries`, `Frameworks`, `Includes`, `Defines`, `Entry`, `OutDir`).", "build.Package({ Name: \"myapp\", PkgConfig: [\"libzstd\"] })"},
                {"Executable", "fn Executable(name_or_cfg: any, cfg: any = {}) -> Target", "(buildsys manifest)", "Declares an executable build target with `Entry`, `Subsystem` (`\"cli\"` or `\"gui\"`), `OutDir`, `Targets` (`[\"native\", \"wasm\", \"ios-sim\"]`), `WebProfile`, `BundleId`, `AppName`, `Version`, `BuildNumber`, `Icon` (`.png`/`.svg`/`.icns`/`.ico`), `Resources`, `SceneDelegate`, `Sources`, `Includes`, `Defines`, `Flags`, `PkgConfig`, `Libraries`, `Frameworks`, `Portable`, `Static`, `Universal`, `UrlSchemes`, and `SignIdentity`.", "app := build.Executable(\"Flint\", { Entry: \"src/main.cf\", Subsystem: \"gui\", BundleId: \"dev.flint.app\", Icon: \"assets/icon.png\" })"},
                {"App", "fn App(name_or_cfg: any, cfg: any = {}) -> Target", "(buildsys manifest)", "Alias for `build.Executable` declaring an application executable target.", "app := build.App(\"Flint\", { Entry: \"src/main.cf\", Subsystem: \"gui\" })"},
                {"Library", "fn Library(name_or_cfg: any, cfg: any = {}) -> Target", "(buildsys manifest)", "Declares a static or shared C/C++/cfire library target with `Sources`, `Includes`, `Defines`, `Flags`, `PkgConfig`, `Libraries`, and `Frameworks`.", "lib := build.Library(\"corelib\", { Sources: [\"native/bridge.cpp\"], Includes: [\"native\"] })"},
                {"Test", "fn Test(name_or_cfg: any, cfg: any = {}) -> TestTarget", "(buildsys manifest)", "Declares a parameterized test/benchmark configuration in `build.cf` with `Entry`, `Args`, `Params`, `Env`, `Inputs` (globs/paths tracked by `cfire test` result cache), `Filter`, `FuzzRuns`, `Seed`, `BenchTime`, `Timeout`, `MemLimit`, `Release`, `Sanitize`, and native flags.", "day5 := build.Test(\"day5\", { Entry: \"day5.cf\", Timeout: 10, MemLimit: 512, Params: { path: [\"day5_sample.txt\", \"day5_input.txt\"] }, Inputs: [\"day5_*.txt\"] })"},
                {"Step", "fn Step(name_or_cfg: any, cfg: any = {}) -> StepTarget", "(buildsys manifest)", "Declares a custom build step executing `Command` and `Args` in `WorkDir` whenever `Inputs` are newer than `Outputs`.", "gen := build.Step(\"assets\", { Command: \"python3\", Args: [\"scripts/bundle.py\"], Inputs: [\"ui/index.html\"], Outputs: [\"ui/bundle.js\"] })"},
                {"CC", "fn CC(name_or_cfg: any, cfg: any = {}) -> DepTarget", "(buildsys manifest)", "Compiles C or C++ `Sources` with `Includes`, `Defines`, and `Flags` directly into the native build.", "native_c := build.CC({ Sources: [\"csrc/helper.c\"], Includes: [\"csrc\"] })"},
                {"CMake", "fn CMake(name_or_cfg: any, cfg: any = {}) -> DepTarget", "(buildsys manifest)", "Declares an external CMake dependency (`Url`, `Commit`/`Branch`/`Tag`, `Sha256`, `Includes`, `Defines`, `Flags`, `Target`, `Static`, `Driver`).", "dep := build.CMake(\"zstd\", { Url: \"https://github.com/facebook/zstd.git\", Branch: \"v1.5.6\" })"},
                {"Make", "fn Make(name_or_cfg: any, cfg: any = {}) -> DepTarget", "(buildsys manifest)", "Declares an external GNU Make dependency (`Url`, `Branch`/`Tag`/`Commit`, `Target`, `Includes`, `Flags`).", "dep := build.Make(\"lua\", { Url: \"https://github.com/lua/lua.git\", Tag: \"v5.4.6\" })"},
                {"Ninja", "fn Ninja(name_or_cfg: any, cfg: any = {}) -> DepTarget", "(buildsys manifest)", "Declares an external Ninja dependency (`Url`, `Branch`/`Tag`/`Commit`, `Target`, `Includes`, `Flags`).", "dep := build.Ninja(\"mydep\", { Target: \"all\" })"},
                {"Git", "fn Git(name_or_cfg: any, cfg: any = {}) -> DepTarget", "(buildsys manifest)", "Fetches a pinned Git dependency (`Url`, `Commit`/`Branch`/`Tag`, `Driver`, `Target`, `Includes`, `Flags`).", "dep := build.Git(\"stb\", { Url: \"https://github.com/nothings/stb.git\", Commit: \"...\" })"},
                {"Archive", "fn Archive(name_or_cfg: any, cfg: any = {}) -> DepTarget", "(buildsys manifest)", "Fetches and verifies a source archive dependency (`Url`, `Sha256`, `Driver`, `Includes`, `Flags`).", "dep := build.Archive(\"zlib\", { Url: \"https://zlib.net/zlib-1.3.1.tar.gz\", Sha256: \"...\" })"},
                {"Command", "fn Command(name_or_cfg: any, cfg: any = {}) -> StepTarget", "(buildsys manifest)", "Alias for `build.Step` declaring a custom pre-build command step.", "gen := build.Command(\"codegen\", { Command: \"python3\", Args: [\"gen.py\"] })"},
                {"Link", "fn Link(lib: str)", "(buildsys manifest)", "Adds a system library (`\"sqlite3\"`) or Apple framework (`\"-framework Security\"`) to the linker flags.", "build.Link(\"sqlite3\")"},
                {"Include", "fn Include(dir: str)", "(buildsys manifest)", "Adds a relative or absolute header search directory (`-I<dir>`) for `import cpp` headers.", "build.Include(\"src/native/include\")"},
                {"Define", "fn Define(key: str, value: any = \"\")", "(buildsys manifest)", "Adds a C/C++ preprocessor macro definition (`-DKEY` or `-DKEY=VAL`) for `import cpp` headers and native C/C++ sources.", "build.Define(\"STB_IMAGE_IMPLEMENTATION\")"},
                {"Defines", "fn Defines(defs: any)", "(buildsys manifest)", "Adds one or more C/C++ preprocessor macro definitions (`str`, `[]str`, or `{ KEY: VALUE }` map) for `import cpp` headers and native targets.", "build.Defines({ STB_IMAGE_IMPLEMENTATION: true, BUFFER_SIZE: \"4096\" })"},
                {"PkgConfig", "fn PkgConfig(pkg: any)", "(buildsys manifest)", "Queries `pkg-config --cflags --libs` for a package name or list of package names (`str` or `[]str`) and links the resolved flags into the build.", "build.PkgConfig([\"libssh\", \"libzstd\"])"},
                {"Libraries", "fn Libraries(libs: any)", "(buildsys manifest)", "Adds one or more native libraries (`str` or `[]str`) to the linker flags.", "build.Libraries([\"sqlite3\", \"z\"])"},
                {"Includes", "fn Includes(dirs: any)", "(buildsys manifest)", "Adds one or more header search directories (`str` or `[]str`) for `import cpp` headers.", "build.Includes([\"include\", \"third_party/inc\"])"},
                {"Frameworks", "fn Frameworks(frameworks: any)", "(buildsys manifest)", "Adds one or more Apple frameworks (`str` or `[]str`) on macOS/iOS builds.", "build.Frameworks([\"Cocoa\", \"Metal\"])"},
                {"os", "fn os() -> str", "(compile-time constant)", "Returns the target operating system identifier (`\"macos\"`, `\"linux\"`, `\"windows\"`, `\"ios\"`, `\"wasm\"`).", "if build.os() == \"macos\" { ... }"},
                {"arch", "fn arch() -> str", "(compile-time constant)", "Returns the target CPU architecture identifier (`\"arm64\"`, `\"x86_64\"`, `\"wasm32\"`).", "if build.arch() == \"arm64\" { ... }"}
            }
        },
        {
            "core:cli", "cli", "Struct-Tag Command-Line Parser & Interactive Prompts", "(header-only)",
            "Generates zero-boilerplate command-line flag parsers from struct field tags (`cli:\"--flag,help\"`), subcommand/positional argument helpers, and interactive terminal prompts.",
            {
                {"parse", "fn parse[T](args: []str = []) -> T!", "cfire::cli::parse<T>(argc, argv)", "Parses and validates CLI flags (`str`, `i64`, `i32`, `u16`, `f64`, `bool`) into a tagged struct `T`, returning an `Error` if any numeric or boolean flag argument is invalid.", "args := try cli.parse[Args]()", {},
                    "Uses compile-time `cli:` / `help:` / `default:` struct tags; prints formatted usage on `--help` / `-h` and returns `Error` on unknown flags or invalid numeric/bool values."},
                {"args", "fn args() -> []str", "cfire::cli::args()", "Returns the raw command-line arguments passed to the process (excluding `argv[0]`).", "raw := cli.args()"},
                {"subcommand", "fn subcommand() -> str", "cfire::cli::subcommand()", "Returns the first non-flag positional argument (subcommand name) or `\"\"` if none.", "cmd := cli.subcommand()"},
                {"positional", "fn positional() -> []str", "cfire::cli::positional()", "Returns all non-flag positional arguments passed on the command line.", "files := cli.positional()"},
                {"prompt", "fn prompt(message: str = \"\") -> str?", "cfire::cli::prompt(message)", "Prints `message` to stderr and reads a line from stdin without trailing newline, or `none` on EOF.", "user := cli.prompt(\"Username: \") or { return }"},
                {"prompt_password", "fn prompt_password(message: str = \"\") -> str?", "cfire::cli::prompt_password(message)", "Prints `message` to stderr with terminal echo disabled (`termios` `~ECHO`) and reads a password line from stdin, or `none` on EOF.", "pw := cli.prompt_password(\"Password: \") or { return }"}
            }
        },
        {
            "core:collections", "collections", "Generic Containers (Set, Map, SortedSet, SortedMap, PriorityQueue, MinQueue, Deque)", "(header-only)",
            "Standard generic containers supporting custom ordering (`less:`, `by:`) and custom uniqueness (`unique_by:`, `eq:`, `hash:`), constructed uniformly via `make(...)`.",
            {
                {"Set", "type Set[T] struct", "cfire::collections::Set<T>", "Generic hash set container (`make(collections.Set[T], unique_by: ..., eq: ..., hash: ...)`).", "mut s := make(collections.Set[str])", {},
                    "Expected O(1) lookup and insertion; unordered iteration. Equivalent keys preserve the first inserted value (`upsert` replaces). Supports shared Set Algebra (`.union`, `.intersection`, `.difference`, `.symmetric_difference`, `.is_subset`, `.is_superset`, `.is_disjoint`, `.extend`)."},
                {"Set.make", "fn make[T](unique_by: fn(T) -> U = ..., eq: fn(T, T) -> bool = ..., hash: fn(T) -> u64 = ...) -> Set[T]", "cfire::collections::make_set<T>(...)", "Constructs an unordered hash `Set[T]` with optional `unique_by:` key extractor or `eq:` / `hash:` equality hooks.", "mut s := make(collections.Set[User], unique_by: |u| u.email)", {},
                    "Supply at most one uniqueness policy (`unique_by:` OR matching pair `eq:` + `hash:`).",
                    {
                        {"unique_by", "fn(T) -> U", "default equality + hash", "Projects each element to a hashable equality key used to determine set membership (mutually exclusive with `eq:`/`hash:`).", "uniqueness:key"},
                        {"eq", "fn(T, T) -> bool", "T == T", "Custom equality predicate defining equivalence; MUST be supplied alongside a consistent `hash:` function and MUST define an equivalence relation.", "uniqueness:pair"},
                        {"hash", "fn(T) -> u64", "cfire::hash(T)", "Custom hash function matching `eq:`; equivalent values (`eq(a, b) == true`) MUST return identical `u64` hashes.", "uniqueness:pair"},
                    }},
                {"Set.insert", "fn (mut s: Set[T]) insert(val: T) -> bool", "s.insert(val)", "Inserts `val` into the set; returns `true` if `val` was newly inserted (no-op if equivalent entry already exists).", "added := s.insert(\"alpha\")", {},
                    "Expected O(1). Leaves existing equivalent element untouched when returning `false`; use `upsert` to overwrite."},
                {"Set.upsert", "fn (mut s: Set[T]) upsert(val: T) -> bool", "s.upsert(val)", "Inserts `val` or replaces an existing equivalent element; returns `true` if newly inserted.", "created := s.upsert(item)", {},
                    "Expected O(1). Replaces any equivalent entry in place and returns `false` when updating."},
                {"Set.contains", "fn (s: Set[T]) contains(val: T) -> bool", "s.contains(val)", "Returns `true` if `val` is present in the set.", "if s.contains(\"alpha\") { ... }", {},
                    "Expected O(1) lookup using the set's configured equality/uniqueness predicate."},
                {"Set.remove", "fn (mut s: Set[T]) remove(val: T) -> bool", "s.remove(val)", "Removes `val` from the set; returns `true` if it was present.", "removed := s.remove(\"alpha\")", {},
                    "Expected O(1). Safe no-op returning `false` if absent."},
                {"Set.length", "fn (s: Set[T]) length() -> i64", "s.length()", "Returns the number of elements in the set.", "n := s.length()", {},
                    "O(1) element count."},
                {"Set.is_empty", "fn (s: Set[T]) is_empty() -> bool", "s.is_empty()", "Returns `true` when the set has no elements.", "if s.is_empty() { return }", {},
                    "O(1) constant-time check."},
                {"Set.clear", "fn (mut s: Set[T]) clear()", "s.clear()", "Removes every element from the set.", "s.clear()", {},
                    "O(n) element destruction."},
                {"Set.extend", "fn (mut s: Set[T]) extend(other: Self)", "s.extend(other)", "Inserts all elements from `other` into `s` in place (skipping elements already present under `s`'s equality policy).", "s.extend(more)", {},
                    "Expected O(|other|). Mutates `s` in place using `s`'s `unique_by:` / `eq:` / `hash:` policy.",
                    {{"other", "Self", "", "Another `Set[T]` whose elements are inserted into `s`."}}},
                {"Set.union", "fn (s: Set[T]) union(other: Self) -> Self", "s.union_cf_(other)", "Returns a new `Set[T]` containing elements present in either `s` or `other`, preserving `s`'s equality policy.", "both := a.union(b)", {},
                    "Expected O(|s| + |other|). Non-mutating; result inherits `s`'s `unique_by:` / `eq:` / `hash:` policy.",
                    {{"other", "Self", "", "Second set to combine with `s`."}}},
                {"Set.intersection", "fn (s: Set[T]) intersection(other: Self) -> Self", "s.intersection(other)", "Returns a new `Set[T]` containing elements present in both `s` and `other`, preserving `s`'s equality policy.", "common := a.intersection(b)", {},
                    "Expected O(|s|). Non-mutating; result inherits `s`'s `unique_by:` / `eq:` / `hash:` policy.",
                    {{"other", "Self", "", "Other set checked for shared elements."}}},
                {"Set.difference", "fn (s: Set[T]) difference(other: Self) -> Self", "s.difference(other)", "Returns a new `Set[T]` containing elements in `s` that are not in `other`, preserving `s`'s equality policy.", "only_a := a.difference(b)", {},
                    "Expected O(|s|). Non-mutating; result inherits `s`'s `unique_by:` / `eq:` / `hash:` policy.",
                    {{"other", "Self", "", "Elements to subtract from `s`."}}},
                {"Set.symmetric_difference", "fn (s: Set[T]) symmetric_difference(other: Self) -> Self", "s.symmetric_difference(other)", "Returns a new `Set[T]` containing elements present in exactly one of `s` or `other`, preserving `s`'s equality policy.", "xor := a.symmetric_difference(b)", {},
                    "Expected O(|s| + |other|). Non-mutating; result inherits `s`'s `unique_by:` / `eq:` / `hash:` policy.",
                    {{"other", "Self", "", "Second set for symmetric difference."}}},
                {"Set.is_subset", "fn (s: Set[T]) is_subset(other: Self) -> bool", "s.is_subset(other)", "Returns `true` if every element of `s` is contained in `other`.", "if a.is_subset(b) { ... }", {},
                    "Expected O(|s|) with early exit on first element absent from `other`.",
                    {{"other", "Self", "", "Candidate superset tested against all elements of `s`."}}},
                {"Set.is_superset", "fn (s: Set[T]) is_superset(other: Self) -> bool", "s.is_superset(other)", "Returns `true` if `s` contains every element of `other`.", "if a.is_superset(b) { ... }", {},
                    "Expected O(|other|) with early exit on first missing element.",
                    {{"other", "Self", "", "Candidate subset tested against `s`."}}},
                {"Set.is_disjoint", "fn (s: Set[T]) is_disjoint(other: Self) -> bool", "s.is_disjoint(other)", "Returns `true` if `s` and `other` share no elements.", "if a.is_disjoint(b) { ... }", {},
                    "Expected O(min(|s|, |other|)) with early exit on first shared element.",
                    {{"other", "Self", "", "Other set tested for overlap."}}},
                {"Set.to_slice", "fn (s: Set[T]) to_slice() -> []T", "s.to_slice()", "Returns a newly allocated slice containing a copy of every element in unspecified order.", "items := s.to_slice()", {},
                    "O(n) time and allocation; order is unspecified (chain `.sorted()` if determinism is required)."},
                {"Map", "type Map[K, V] struct", "cfire::collections::Map<K, V>", "Generic hash map container (`make(collections.Map[K, V], unique_by: ..., eq: ..., hash: ...)`).", "mut m := make(collections.Map[str, i64])", {},
                    "Expected O(1) lookup and insertion; unordered iteration. Const `m[k]` panics on missing key (`m.get(k)` returns `V?`)."},
                {"Map.make", "fn make[K, V](unique_by: fn(K) -> U = ..., eq: fn(K, K) -> bool = ..., hash: fn(K) -> u64 = ...) -> Map[K, V]", "cfire::collections::make_map<K, V>(...)", "Constructs a hash `Map[K, V]` with optional `unique_by:` key extractor or `eq:` / `hash:` equality hooks.", "mut m := make(collections.Map[str, i64], unique_by: |k| k.to_lower())", {},
                    "Supply at most one uniqueness policy (`unique_by:` OR matching pair `eq:` + `hash:`).",
                    {
                        {"unique_by", "fn(K) -> U", "default equality + hash", "Projects each key to a hashable normalized key for map lookup (mutually exclusive with `eq:`/`hash:`).", "uniqueness:key"},
                        {"eq", "fn(K, K) -> bool", "K == K", "Custom key equality predicate; MUST be paired with a consistent `hash:` function.", "uniqueness:pair"},
                        {"hash", "fn(K) -> u64", "cfire::hash(K)", "Custom key hash function matching `eq:`; equal keys (`eq(a, b) == true`) MUST produce identical hashes.", "uniqueness:pair"},
                    }},
                {"Map.contains", "fn (m: Map[K, V]) contains(k: K) -> bool", "m.contains(k)", "Returns `true` if `k` is present in the map.", "if m.contains(\"id\") { ... }", {},
                    "Expected O(1) lookup; never inserts missing keys."},
                {"Map.get", "fn (m: Map[K, V]) get(k: K) -> V?", "m.get(k)", "Returns a copy of the value for `k`, or `none` if absent.", "v := m.get(\"port\") or 8080", {},
                    "Expected O(1) safe lookup returning `none` when absent (unlike `m[k]` on an immutable map, which panics)."},
                {"Map.insert", "fn (mut m: Map[K, V]) insert(k: K, v: V) -> V?", "m.insert(k, v)", "Sets `k` to `v`; returns the previous value or `none`.", "old := m.insert(\"port\", 9090)", {},
                    "Expected amortized O(1). Replaces any existing value and returns the old one."},
                {"Map.remove", "fn (mut m: Map[K, V]) remove(k: K) -> V?", "m.remove(k)", "Removes `k`; returns its previous value or `none`.", "gone := m.remove(\"port\")", {},
                    "Expected O(1). Returns `none` if `k` was absent."},
                {"Map.keys", "fn (m: Map[K, V]) keys() -> []K", "m.keys()", "Returns a copy of all keys.", "for k in m.keys() { ... }", {},
                    "O(n) time and allocation; order is unspecified (chain `.sorted()` for sorted keys)."},
                {"Map.values", "fn (m: Map[K, V]) values() -> []V", "m.values()", "Returns a copy of all values.", "vs := m.values()", {},
                    "O(n) time and allocation in unspecified hash order matching `.keys()`."},
                {"Map.entries", "fn (m: Map[K, V]) entries() -> []MapEntry[K, V]", "m.entries()", "Returns a copy of `{ key, value }` entries.", "for e in m.entries() { ... }", {},
                    "O(n) time and allocation in unspecified hash order."},
                {"Map.length", "fn (m: Map[K, V]) length() -> i64", "m.length()", "Returns the number of entries in the map.", "n := m.length()", {},
                    "O(1) entry count."},
                {"Map.is_empty", "fn (m: Map[K, V]) is_empty() -> bool", "m.is_empty()", "Returns `true` when the map is empty.", "if m.is_empty() { return }", {},
                    "O(1) constant-time check."},
                {"Map.clear", "fn (mut m: Map[K, V]) clear()", "m.clear()", "Removes every entry from the map.", "m.clear()", {},
                    "O(n) entry destruction."},
                {"SortedSet", "type SortedSet[T] struct", "cfire::collections::SortedSet<T>", "Ordered set container (`make(collections.SortedSet[T], less: ..., by: ..., unique_by: ..., eq: ..., hash: ...)`).", "mut s := make(collections.SortedSet[i64])", {},
                    "Maintains elements sorted ascending at all times; O(log n) `insert`/`contains`/`remove`. Supports independent sort key vs uniqueness key (`unique_by:`) and shared Set Algebra."},
                {"SortedSet.make", "fn make[T](less: fn(T, T) -> bool = ..., by: fn(T) -> U = ..., unique_by: fn(T) -> V = ..., eq: fn(T, T) -> bool = ..., hash: fn(T) -> u64 = ...) -> SortedSet[T]", "cfire::collections::make_sorted_set<T>(...)", "Constructs an ordered `SortedSet[T]` sorted by natural `<`, `less:`, or `by:`, with optional independent uniqueness via `unique_by:` or `eq:` / `hash:`.", "mut board := make(collections.SortedSet[Player], less: |a, b| a.score > b.score, unique_by: |p| p.id)", {},
                    "`less:` MUST define a strict weak ordering (`less(x, x) == false`). If neither `unique_by:` nor `eq:` is given, elements with `!less(a,b) && !less(b,a)` are considered equal.",
                    {
                        {"less", "fn(T, T) -> bool", "natural <", "Strict weak ordering comparator returning `true` when the first element must appear before the second (mutually exclusive with `by:`).", "order:less"},
                        {"by", "fn(T) -> U", "identity", "Sort-key projection ordering elements by `by(a) < by(b)`; evaluated cleanly for each comparison (mutually exclusive with `less:`).", "order:by"},
                        {"unique_by", "fn(T) -> V", "comparator equivalence", "Independent uniqueness key enabling dual-index mode (O(1) membership deduplication separated from sort order; mutually exclusive with `eq:`/`hash:`).", "uniqueness:key"},
                        {"eq", "fn(T, T) -> bool", "comparator equivalence", "Custom uniqueness predicate paired with `hash:` for dual-index mode; separate from sort order.", "uniqueness:pair"},
                        {"hash", "fn(T) -> u64", "cfire::hash", "Hash predicate paired with `eq:` for dual-index mode; equal elements MUST produce identical hashes.", "uniqueness:pair"},
                    }},
                {"SortedSet.insert", "fn (mut s: SortedSet[T]) insert(val: T) -> bool", "s.insert(val)", "Inserts `val` in sorted position if no equivalent entry exists; returns `true` if inserted.", "added := s.insert(item)", {},
                    "O(log n). Preserves existing equivalent item without reordering on duplicate; use `upsert` to update sort position."},
                {"SortedSet.upsert", "fn (mut s: SortedSet[T]) upsert(val: T) -> bool", "s.upsert(val)", "Inserts `val` or updates an existing unique entry and repositions it in sorted order; returns `true` if newly inserted.", "created := s.upsert(item)", {},
                    "O(log n). Removes and re-indexes any existing equivalent element so sort position reflects updated fields."},
                {"SortedSet.contains", "fn (s: SortedSet[T]) contains(val: T) -> bool", "s.contains(val)", "Returns `true` if `val` is present in the sorted set.", "if s.contains(item) { ... }", {},
                    "O(log n) without `unique_by:`; O(1) expected when `unique_by:` / `eq:`+`hash:` is active."},
                {"SortedSet.remove", "fn (mut s: SortedSet[T]) remove(val: T) -> bool", "s.remove(val)", "Removes `val` from the sorted set; returns `true` if it was present.", "removed := s.remove(item)", {},
                    "O(log n). Safe no-op returning `false` when absent."},
                {"SortedSet.first", "fn (s: SortedSet[T]) first() -> T?", "s.first()", "Returns the first element in sorted order, or `none` when empty.", "head := s.first()", {},
                    "O(1) min/first element lookup; returns `none` cleanly when empty."},
                {"SortedSet.last", "fn (s: SortedSet[T]) last() -> T?", "s.last()", "Returns the last element in sorted order, or `none` when empty.", "tail := s.last()", {},
                    "O(1) max/last element lookup; returns `none` cleanly when empty."},
                {"SortedSet.length", "fn (s: SortedSet[T]) length() -> i64", "s.length()", "Returns the number of elements in the sorted set.", "n := s.length()", {},
                    "O(1) element count."},
                {"SortedSet.is_empty", "fn (s: SortedSet[T]) is_empty() -> bool", "s.is_empty()", "Returns `true` when the sorted set is empty.", "if s.is_empty() { return }", {},
                    "O(1) constant-time check."},
                {"SortedSet.clear", "fn (mut s: SortedSet[T]) clear()", "s.clear()", "Removes every element from the sorted set.", "s.clear()", {},
                    "O(n) element destruction."},
                {"SortedSet.extend", "fn (mut s: SortedSet[T]) extend(other: Self)", "s.extend(other)", "Inserts all elements from `other` into `s` in sorted order (skipping elements already equivalent under `s`'s policy).", "s.extend(more)", {},
                    "O(|other| log(|s| + |other|)). Mutates `s` in place preserving `s`'s sort and uniqueness policies.",
                    {{"other", "Self", "", "Another `SortedSet[T]` whose elements are inserted into `s`."}}},
                {"SortedSet.union", "fn (s: SortedSet[T]) union(other: Self) -> Self", "s.union_cf_(other)", "Returns a new `SortedSet[T]` containing elements in `s` or `other`, preserving `s`'s sort and uniqueness policies.", "both := a.union(b)", {},
                    "O((|s| + |other|) log(|s| + |other|)). Non-mutating; inherits `s`'s `less:`/`by:` and `unique_by:`/`eq:`/`hash:` policies.",
                    {{"other", "Self", "", "Second sorted set to combine with `s`."}}},
                {"SortedSet.intersection", "fn (s: SortedSet[T]) intersection(other: Self) -> Self", "s.intersection(other)", "Returns a new `SortedSet[T]` containing elements present in both `s` and `other`, preserving `s`'s policies.", "common := a.intersection(b)", {},
                    "O(|s| log |other| + |s| log |s|). Non-mutating; inherits `s`'s comparator and uniqueness policy.",
                    {{"other", "Self", "", "Other sorted set checked for shared elements."}}},
                {"SortedSet.difference", "fn (s: SortedSet[T]) difference(other: Self) -> Self", "s.difference(other)", "Returns a new `SortedSet[T]` containing elements in `s` that are not in `other`, preserving `s`'s policies.", "only_a := a.difference(b)", {},
                    "O(|s| log |other| + |s| log |s|). Non-mutating; inherits `s`'s comparator and uniqueness policy.",
                    {{"other", "Self", "", "Elements to subtract from `s`."}}},
                {"SortedSet.symmetric_difference", "fn (s: SortedSet[T]) symmetric_difference(other: Self) -> Self", "s.symmetric_difference(other)", "Returns a new `SortedSet[T]` containing elements in exactly one of `s` or `other`, preserving `s`'s policies.", "xor := a.symmetric_difference(b)", {},
                    "O((|s| + |other|) log(|s| + |other|)). Non-mutating; inherits `s`'s comparator and uniqueness policy.",
                    {{"other", "Self", "", "Second sorted set for symmetric difference."}}},
                {"SortedSet.is_subset", "fn (s: SortedSet[T]) is_subset(other: Self) -> bool", "s.is_subset(other)", "Returns `true` if every element of `s` is contained in `other`.", "if a.is_subset(b) { ... }", {},
                    "O(|s| log |other|) (O(|s|) expected in dual mode) with early exit.",
                    {{"other", "Self", "", "Candidate superset tested against `s`."}}},
                {"SortedSet.is_superset", "fn (s: SortedSet[T]) is_superset(other: Self) -> bool", "s.is_superset(other)", "Returns `true` if `s` contains every element of `other`.", "if a.is_superset(b) { ... }", {},
                    "O(|other| log |s|) (O(|other|) expected in dual mode) with early exit.",
                    {{"other", "Self", "", "Candidate subset tested against `s`."}}},
                {"SortedSet.is_disjoint", "fn (s: SortedSet[T]) is_disjoint(other: Self) -> bool", "s.is_disjoint(other)", "Returns `true` if `s` and `other` share no elements.", "if a.is_disjoint(b) { ... }", {},
                    "O(min(|s|, |other|) log max(|s|, |other|)) with early exit.",
                    {{"other", "Self", "", "Other sorted set tested for overlap."}}},
                {"SortedSet.to_slice", "fn (s: SortedSet[T]) to_slice() -> []T", "s.to_slice()", "Returns a newly allocated slice of elements in sorted order.", "items := s.to_slice()", {},
                    "O(n) time and allocation; elements are already ordered according to the set comparator."},
                {"SortedMap", "type SortedMap[K, V] struct", "cfire::collections::SortedMap<K, V>", "Ordered map container (`make(collections.SortedMap[K, V], less: ..., by: ..., unique_by: ..., eq: ..., hash: ...)`).", "mut m := make(collections.SortedMap[str, i64])", {},
                    "Maintains keys sorted ascending at all times; O(log n) `insert`/`get`/`contains`/`remove` and deterministic key order."},
                {"SortedMap.make", "fn make[K, V](less: fn(K, K) -> bool = ..., by: fn(K) -> U = ..., unique_by: fn(K) -> W = ..., eq: fn(K, K) -> bool = ..., hash: fn(K) -> u64 = ...) -> SortedMap[K, V]", "cfire::collections::make_sorted_map<K, V>(...)", "Constructs an ordered `SortedMap[K, V]` with keys sorted by natural `<`, `less:`, or `by:`, plus optional independent key uniqueness via `unique_by:` or `eq:` / `hash:`.", "mut m := make(collections.SortedMap[str, i64], less: |a, b| a.length() < b.length(), unique_by: |k| k.to_lower())", {},
                    "`less:` MUST define a strict weak ordering on keys. Dual mode allows independent tie-breaking/ordering (`less:`) vs key equality (`unique_by:`).",
                    {
                        {"less", "fn(K, K) -> bool", "natural <", "Strict weak ordering comparator ordering keys in the map (mutually exclusive with `by:`).", "order:less"},
                        {"by", "fn(K) -> U", "identity", "Sort-key projection ordering keys by `by(a) < by(b)` (mutually exclusive with `less:`).", "order:by"},
                        {"unique_by", "fn(K) -> W", "comparator equivalence", "Independent key uniqueness projection for dual-index lookup (O(1) lookup + O(log n) order; mutually exclusive with `eq:`/`hash:`).", "uniqueness:key"},
                        {"eq", "fn(K, K) -> bool", "comparator equivalence", "Custom key uniqueness predicate paired with `hash:` for dual-index mode.", "uniqueness:pair"},
                        {"hash", "fn(K) -> u64", "cfire::hash", "Key hash function matching `eq:` in dual-index mode; equal keys MUST produce identical hashes.", "uniqueness:pair"},
                    }},
                {"SortedMap.contains", "fn (m: SortedMap[K, V]) contains(k: K) -> bool", "m.contains(k)", "Returns `true` if `k` is present in the sorted map.", "if m.contains(\"id\") { ... }", {},
                    "O(log n) (expected O(1) when `unique_by:` / `eq:`+`hash:` is active)."},
                {"SortedMap.get", "fn (m: SortedMap[K, V]) get(k: K) -> V?", "m.get(k)", "Returns a copy of the value for `k`, or `none` if absent.", "v := m.get(\"port\")", {},
                    "O(log n) safe lookup returning `none` when absent."},
                {"SortedMap.insert", "fn (mut m: SortedMap[K, V]) insert(k: K, v: V) -> V?", "m.insert(k, v)", "Sets `k` to `v` preserving sorted order; returns previous value or `none`.", "old := m.insert(\"port\", 9090)", {},
                    "O(log n). Overwrites existing value for equivalent key and returns previous value."},
                {"SortedMap.remove", "fn (mut m: SortedMap[K, V]) remove(k: K) -> V?", "m.remove(k)", "Removes `k`; returns its previous value or `none`.", "gone := m.remove(\"port\")", {},
                    "O(log n). Returns `none` when key is absent."},
                {"SortedMap.first", "fn (m: SortedMap[K, V]) first() -> MapEntry[K, V]?", "m.first()", "Returns the first `{ key, value }` entry in sorted key order, or `none` when empty.", "head := m.first()", {},
                    "O(1) smallest-key entry lookup; returns `none` when empty."},
                {"SortedMap.last", "fn (m: SortedMap[K, V]) last() -> MapEntry[K, V]?", "m.last()", "Returns the last `{ key, value }` entry in sorted key order, or `none` when empty.", "tail := m.last()", {},
                    "O(1) largest-key entry lookup; returns `none` when empty."},
                {"SortedMap.keys", "fn (m: SortedMap[K, V]) keys() -> []K", "m.keys()", "Returns a copy of all keys in sorted order.", "for k in m.keys() { ... }", {},
                    "O(n) time and allocation; deterministic sorted key order."},
                {"SortedMap.values", "fn (m: SortedMap[K, V]) values() -> []V", "m.values()", "Returns a copy of all values in sorted key order.", "vs := m.values()", {},
                    "O(n) time and allocation; ordered by sorted key order."},
                {"SortedMap.entries", "fn (m: SortedMap[K, V]) entries() -> []MapEntry[K, V]", "m.entries()", "Returns a copy of `{ key, value }` entries in sorted key order.", "for e in m.entries() { ... }", {},
                    "O(n) time and allocation; deterministic sorted `{ key, value }` slice."},
                {"SortedMap.length", "fn (m: SortedMap[K, V]) length() -> i64", "m.length()", "Returns the number of entries in the sorted map.", "n := m.length()", {},
                    "O(1) entry count."},
                {"SortedMap.is_empty", "fn (m: SortedMap[K, V]) is_empty() -> bool", "m.is_empty()", "Returns `true` when the sorted map is empty.", "if m.is_empty() { return }", {},
                    "O(1) constant-time check."},
                {"SortedMap.clear", "fn (mut m: SortedMap[K, V]) clear()", "m.clear()", "Removes every entry from the sorted map.", "m.clear()", {},
                    "O(n) entry destruction."},
                {"PriorityQueue", "type PriorityQueue[T] struct", "cfire::collections::PriorityQueue<T>", "Max-first priority queue (`make(collections.PriorityQueue[T])`).", "mut pq := make(collections.PriorityQueue[i32])", {},
                    "Binary max-heap: O(log n) `push`/`pop`, O(1) `peek`/`top`. Duplicate equal priorities retain unspecified tie order."},
                {"PriorityQueue.make", "fn make[T](less: fn(T, T) -> bool = ..., by: fn(T) -> U = ...) -> PriorityQueue[T]", "cfire::collections::make_priority_queue<T>(...)", "Constructs a max-first `PriorityQueue[T]` ordered by natural `<`, `less:`, or `by:`.", "mut pq := make(collections.PriorityQueue[i32])", {},
                    "Supply at most one ordering policy (`less:` or `by:`). Struct elements require `less:` or `by:` explicitly.",
                    {
                        {"less", "fn(T, T) -> bool", "natural <", "Strict weak ordering predicate returning `true` when the first element has lower priority than the second (mutually exclusive with `by:`).", "order:less"},
                        {"by", "fn(T) -> U", "identity", "Sort-key projection ordering items by `by(a) < by(b)` (mutually exclusive with `less:`).", "order:by"},
                    }},
                {"PriorityQueue.push", "fn (mut pq: PriorityQueue[T]) push(val: T)", "pq.push(val)", "Pushes `val` into the max-first priority queue.", "pq.push(42)", {},
                    "O(log n) worst-case (amortized binary heap push)."},
                {"PriorityQueue.peek", "fn (pq: PriorityQueue[T]) peek() -> T?", "pq.peek()", "Returns a copy of the largest element without removing it, or `none` when empty.", "top := pq.peek() or 0", {},
                    "O(1). Never panics; returns `none` when empty."},
                {"PriorityQueue.top", "fn (pq: PriorityQueue[T]) top() -> T", "pq.top()", "Returns the largest element (panics when empty).", "best := pq.top()", {},
                    "O(1). Panics if queue is empty; prefer `.peek()` when emptiness is possible."},
                {"PriorityQueue.pop", "fn (mut pq: PriorityQueue[T]) pop() -> T?", "pq.pop()", "Removes and returns the largest element, or `none` when empty.", "next := pq.pop() or { break }", {},
                    "O(log n). Never panics; returns `none` when empty."},
                {"PriorityQueue.length", "fn (pq: PriorityQueue[T]) length() -> i64", "pq.length()", "Returns the number of queued elements.", "n := pq.length()", {},
                    "O(1) element count."},
                {"PriorityQueue.is_empty", "fn (pq: PriorityQueue[T]) is_empty() -> bool", "pq.is_empty()", "Returns `true` when the priority queue is empty.", "if pq.is_empty() { break }", {},
                    "O(1) constant-time check."},
                {"PriorityQueue.clear", "fn (mut pq: PriorityQueue[T]) clear()", "pq.clear()", "Removes every element from the priority queue.", "pq.clear()", {},
                    "O(n) element destruction."},
                {"MinQueue", "type MinQueue[T] struct", "cfire::collections::MinQueue<T>", "Min-first priority queue (`make(collections.MinQueue[T])`), smallest pops first.", "mut open := make(collections.MinQueue[i64])", {},
                    "Binary min-heap: O(log n) `push`/`pop`, O(1) `peek`/`top`."},
                {"MinQueue.make", "fn make[T](less: fn(T, T) -> bool = ..., by: fn(T) -> U = ...) -> MinQueue[T]", "cfire::collections::make_min_queue<T>(...)", "Constructs a min-first `MinQueue[T]` ordered by natural `<`, `less:`, or `by:`.", "mut open := make(collections.MinQueue[i64])", {},
                    "Supply at most one ordering policy (`less:` or `by:`). Struct elements require `less:` or `by:` explicitly.",
                    {
                        {"less", "fn(T, T) -> bool", "natural <", "Strict weak ordering comparator where `less(a, b) == true` pops `a` before `b` (mutually exclusive with `by:`).", "order:less"},
                        {"by", "fn(T) -> U", "identity", "Sort-key projection popping smaller `by(x)` values first (mutually exclusive with `less:`).", "order:by"},
                    }},
                {"MinQueue.push", "fn (mut q: MinQueue[T]) push(val: T)", "q.push(val)", "Pushes `val` into the min-first priority queue.", "q.push(10)", {},
                    "O(log n) worst-case (amortized binary min-heap push)."},
                {"MinQueue.peek", "fn (q: MinQueue[T]) peek() -> T?", "q.peek()", "Returns a copy of the smallest element without removing it, or `none` when empty.", "lo := q.peek() or 0", {},
                    "O(1). Never panics; returns `none` when empty."},
                {"MinQueue.top", "fn (q: MinQueue[T]) top() -> T", "q.top()", "Returns the smallest element (panics when empty).", "best := q.top()", {},
                    "O(1). Panics if queue is empty; prefer `.peek()` when emptiness is possible."},
                {"MinQueue.pop", "fn (mut q: MinQueue[T]) pop() -> T?", "q.pop()", "Removes and returns the smallest element, or `none` when empty.", "next := q.pop() or { break }", {},
                    "O(log n). Never panics; returns `none` when empty."},
                {"MinQueue.length", "fn (q: MinQueue[T]) length() -> i64", "q.length()", "Returns the number of queued elements.", "n := q.length()", {},
                    "O(1) element count."},
                {"MinQueue.is_empty", "fn (q: MinQueue[T]) is_empty() -> bool", "q.is_empty()", "Returns `true` when the min-queue is empty.", "if q.is_empty() { break }", {},
                    "O(1) constant-time check."},
                {"MinQueue.clear", "fn (mut q: MinQueue[T]) clear()", "q.clear()", "Removes every element from the min-queue.", "q.clear()", {},
                    "O(n) element destruction."},
                {"Deque", "type Deque[T] struct", "cfire::collections::Deque<T>", "Generic double-ended queue (`make(collections.Deque[T])`).", "mut dq := make(collections.Deque[i32])", {},
                    "O(1) amortized end insertion/removal; `.pop_front()`, `.pop_back()`, `.front()`, `.back()`, and `.get(i)` return `T?` safely (`none` when empty or out of range)."},
                {"Deque.make", "fn make[T]() -> Deque[T]", "cfire::collections::make_deque<T>()", "Constructs an empty `Deque[T]`.", "mut dq := make(collections.Deque[i32])", {},
                    "Empty O(1) initialization."},
                {"Deque.push_back", "fn (mut d: Deque[T]) push_back(val: T)", "d.push_back(val)", "Appends `val` to the back of the deque.", "dq.push_back(1)", {},
                    "Amortized O(1)."},
                {"Deque.push_front", "fn (mut d: Deque[T]) push_front(val: T)", "d.push_front(val)", "Prepends `val` to the front of the deque.", "dq.push_front(0)", {},
                    "Amortized O(1)."},
                {"Deque.pop_back", "fn (mut d: Deque[T]) pop_back() -> T?", "d.pop_back()", "Removes and returns the back element, or `none` when empty.", "back := dq.pop_back() or { break }", {},
                    "O(1). Never panics; returns `none` when empty."},
                {"Deque.pop_front", "fn (mut d: Deque[T]) pop_front() -> T?", "d.pop_front()", "Removes and returns the front element, or `none` when empty.", "front := dq.pop_front() or { break }", {},
                    "O(1). Never panics; returns `none` when empty."},
                {"Deque.front", "fn (d: Deque[T]) front() -> T?", "d.front()", "Returns a copy of the front element without removing it, or `none` when empty.", "head := dq.front() or 0", {},
                    "O(1). Never panics; returns `none` when empty."},
                {"Deque.back", "fn (d: Deque[T]) back() -> T?", "d.back()", "Returns a copy of the back element without removing it, or `none` when empty.", "tail := dq.back() or 0", {},
                    "O(1). Never panics; returns `none` when empty."},
                {"Deque.get", "fn (d: Deque[T]) get(idx: i64) -> T?", "d.get(idx)", "Returns a copy of the element at `idx`, or `none` when `idx < 0 || idx >= length()`.", "v := dq.get(0) or 0", {},
                    "O(1) bounds-checked lookup; never panics on negative or out-of-range index."},
                {"Deque.length", "fn (d: Deque[T]) length() -> i64", "d.length()", "Returns the number of elements in the deque.", "n := dq.length()", {},
                    "O(1) element count."},
                {"Deque.is_empty", "fn (d: Deque[T]) is_empty() -> bool", "d.is_empty()", "Returns `true` when the deque is empty.", "if dq.is_empty() { return }", {},
                    "O(1) constant-time check."},
                {"Deque.clear", "fn (mut d: Deque[T]) clear()", "d.clear()", "Removes every element from the deque.", "dq.clear()", {},
                    "O(n) element destruction."}
            }
        },
        {
            "core:crypto/aes", "aes", "NIST FIPS 197 AES-256 Symmetric Encryption & GCM AEAD", "(Header-only pure C++23)",
            "Constant-time AES-256 block cipher implementation with Counter Mode (CTR) and Galois/Counter Mode (GCM) Authenticated Encryption with Associated Data (AEAD).",
            {
                {"generate_key", "fn generate_key() -> []byte", "cfire::aes::generate_key()", "Generates a 32-byte (256-bit) cryptographically secure AES-256 key from OS entropy.", "key := aes.generate_key()"},
                {"encrypt", "fn encrypt(key: []byte, plaintext: []byte, aad: []byte = []) -> []byte!", "cfire::aes::encrypt(key, pt, aad)", "Encrypts `plaintext` with AES-256-GCM using a fresh 12-byte random nonce and returns `[12-byte nonce || ciphertext || 16-byte tag]`.", "blob := try aes.encrypt(key, secret, aad)"},
                {"decrypt", "fn decrypt(key: []byte, combined: []byte, aad: []byte = []) -> []byte!", "cfire::aes::decrypt(key, combined, aad)", "Authenticates and decrypts a combined `[12-byte nonce || ciphertext || 16-byte tag]` AES-256-GCM payload.", "pt := try aes.decrypt(key, blob, aad)"},
                {"encrypt_gcm", "fn encrypt_gcm(key: []byte, nonce: []byte, plaintext: []byte, aad: []byte = []) -> GcmResult!", "cfire::aes::encrypt_gcm(key, nonce, pt, aad)", "Encrypts plaintext with AES-256-GCM AEAD, producing ciphertext and a 16-byte authentication tag.", "res := try aes.encrypt_gcm(key, nonce, secret, aad)"},
                {"decrypt_gcm", "fn decrypt_gcm(key: []byte, nonce: []byte, ciphertext: []byte, tag: []byte, aad: []byte = []) -> []byte!", "cfire::aes::decrypt_gcm(key, nonce, ct, tag, aad)", "Authenticates and decrypts AES-256-GCM ciphertext, failing if tag verification fails or data was tampered.", "pt := try aes.decrypt_gcm(key, nonce, res.ciphertext, res.tag, aad)"},
                {"encrypt_ctr", "fn encrypt_ctr(key: []byte, iv: []byte, plaintext: []byte) -> []byte!", "cfire::aes::encrypt_ctr(key, iv, pt)", "Encrypts plaintext using AES-256-CTR mode.", "ct := try aes.encrypt_ctr(key, iv, pt)"},
                {"decrypt_ctr", "fn decrypt_ctr(key: []byte, iv: []byte, ciphertext: []byte) -> []byte!", "cfire::aes::decrypt_ctr(key, iv, ct)", "Decrypts ciphertext using AES-256-CTR mode.", "pt := try aes.decrypt_ctr(key, iv, ct)"},
                {"decrypt_gcm_str", "fn decrypt_gcm_str(key: []byte, nonce: []byte, ct: []byte, tag: []byte, aad: []byte = []) -> str!", "cfire::aes::decrypt_gcm_str(key, nonce, ct, tag, aad)", "Decrypts an authenticated AES-GCM ciphertext and validates the tag, returning a UTF-8 string.", "pt := try aes.decrypt_gcm_str(key, nonce, ct, tag)"}
            }
        },
        {
            "core:crypto/blake3", "blake3", "Cryptographic 256-Bit Digest (Alias)", "(CommonCrypto / built-in)",
            "Computes fast 256-bit cryptographic hex digests over byte slices (convenience alias for `core:crypto/sha256`).",
            {
                {"hash_hex", "fn hash_hex(data: []byte) -> str", "cfire::blake3::hash_hex(data)", "Returns a 64-character lowercase hex digest of `data`.", "digest := blake3.hash_hex(raw)"}
            }
        },
        {
            "core:crypto/hmac", "hmac", "RFC 2104 HMAC-SHA256, RFC 5869 HKDF & PBKDF2-SHA256", "(CommonCrypto / built-in)",
            "Computes RFC 2104 keyed HMAC-SHA256 authentication digests, RFC 5869 HKDF-SHA256 derived keys, and RFC 8018 PBKDF2-HMAC-SHA256 password-derived keys.",
            {
                {"sha256_hex", "fn sha256_hex(key: str, data: str) -> str", "cfire::hmac::sha256_hex(key, data)", "Returns a 64-character lowercase hex HMAC-SHA256 digest.", "sig := hmac.sha256_hex(secret, payload)"},
                {"sha256_bytes", "fn sha256_bytes(key: []byte, data: []byte) -> []byte", "cfire::crypto::hmac_sha256(key, data)", "Computes HMAC-SHA256 over raw byte slices.", "mac := hmac.sha256_bytes(key, data)"},
                {"verify", "fn verify(key: str, data: str, mac: str) -> bool", "cfire::hmac::verify(key, data, mac)", "Verifies in constant time whether `mac` matches the computed HMAC-SHA256 hex digest of `data` under `key`.", "valid := hmac.verify(secret, payload, mac)", {},
                    "Constant-time full-buffer comparison (`hmac.equal`); prevents timing side channels."},
                {"equal", "fn equal(a: str, b: str) -> bool", "cfire::hmac::equal(a, b)", "Performs a constant-time equality check on two MAC digests to prevent timing attacks.", "ok := hmac.equal(sig1, sig2)", {},
                    "Compares every byte without early return when lengths match; safe for secrets and authentication tags."},
                {"hkdf_sha256", "fn hkdf_sha256(ikm: []byte, salt: []byte = [], info: []byte = [], length: usize = 32) -> []byte", "cfire::hmac::hkdf_sha256(ikm, salt, info, length)", "Derives cryptographic key material of `length` bytes using RFC 5869 HKDF-SHA256 Extract-and-Expand.", "key := hmac.hkdf_sha256(ikm, salt, info, 32)"},
                {"hkdf_sha256_hex", "fn hkdf_sha256_hex(ikm: str, salt: str = \"\", info: str = \"\", length: usize = 32) -> str", "cfire::hmac::hkdf_sha256_hex(ikm, salt, info, length)", "Derives a hex-encoded key string using RFC 5869 HKDF-SHA256.", "khex := hmac.hkdf_sha256_hex(secret, \"salt\", \"ctx\", 32)"},
                {"pbkdf2_sha256", "fn pbkdf2_sha256(password: str, salt: []byte, iterations: u32 = 600000, length: usize = 32) -> []byte", "cfire::hmac::pbkdf2_sha256(password, salt, iterations, length)", "Derives a cryptographic key of `length` bytes from `password` and `salt` using RFC 8018 PBKDF2-HMAC-SHA256.", "key := hmac.pbkdf2_sha256(password, salt, 600000, 32)"}
            }
        },
        {
            "core:crypto/sha256", "sha256", "Standard FIPS 180-4 SHA-256 Digest & CSPRNG", "(CommonCrypto / built-in)",
            "Computes NIST FIPS 180-4 SHA-256 digests and generates OS-backed cryptographically secure random bytes (`arc4random_buf` / `/dev/urandom`).",
            {
                {"hash_hex", "fn hash_hex(data: []byte) -> str", "cfire::sha256::hash_hex(data)", "Returns a 64-character lowercase hex digest of `data`.", "digest := sha256.hash_hex(raw)"},
                {"hash_bytes", "fn hash_bytes(data: []byte) -> []byte", "cfire::sha256::hash_bytes(data)", "Returns 32-byte binary SHA-256 digest of `data`.", "b := sha256.hash_bytes(raw)"},
                {"random_bytes", "fn random_bytes(n: usize) -> []byte", "cfire::sha256::random_bytes(n)", "Generates `n` cryptographically secure random bytes from the OS CSPRNG.", "nonce := sha256.random_bytes(12)"},
                {"random_hex", "fn random_hex(n: usize = 32) -> str", "cfire::sha256::random_hex(n)", "Generates `n` cryptographically secure random bytes encoded as a `2*n`-character lowercase hex string.", "token := sha256.random_hex(16)"},
                {"hash_file_hex", "fn hash_file_hex(path: str) -> str!", "cfire::sha256::hash_file_hex(path)", "Computes the hex-encoded SHA-256 digest of a file on disk.", "h := try sha256.hash_file_hex(\"file.bin\")"}
            }
        },
        {
            "core:encoding/base64", "base64", "RFC 4648 Base64 & URL-Safe Encoding/Decoding", "(header-only)",
            "High-performance, zero-allocation Base64 and URL-safe Base64 encoder and decoder.",
            {
                {"encode", "fn encode(data: []byte, url_safe: bool = false) -> str", "cfire::base64::encode(data, url_safe)", "Encodes binary byte slice into standard or URL-safe Base64 string.", "s := base64.encode(raw)"},
                {"encode_str", "fn encode_str(s: str, url_safe: bool = false) -> str", "cfire::base64::encode_str(s, url_safe)", "Encodes a UTF-8 text string into standard or URL-safe Base64.", "token := base64.encode_str(\"user:pass\")"},
                {"decode", "fn decode(s: str) -> []byte!", "cfire::base64::decode(s)", "Decodes a Base64 string into binary bytes.", "bytes := try base64.decode(token)"},
                {"decode_str", "fn decode_str(s: str) -> str!", "cfire::base64::decode_str(s)", "Decodes a Base64 string into a UTF-8 text string.", "plain := try base64.decode_str(token)"}
            }
        },
        {
            "core:encoding/csv", "csv", "RFC 4180 CSV Parsing & Stringification", "(header-only)",
            "RFC 4180 compliant CSV parser and serializer supporting multi-line quoted fields and comma escaping.",
            {
                {"parse", "fn parse(s: str) -> [][]str!", "cfire::csv::parse(s)", "Parses an RFC 4180 CSV string into a 2D table of rows and columns, returning an `Error` on malformed or unclosed quotes.", "rows := try csv.parse(content)"},
                {"stringify", "fn stringify(rows: [][]str) -> str", "cfire::csv::stringify(rows)", "Serializes a 2D table of strings into an RFC 4180 formatted CSV string.", "out := csv.stringify(rows)"},
                {"read_all", "fn read_all(path: str) -> [][]str!", "cfire::csv::read_all(path)", "Reads an entire CSV file from disk and parses it into rows.", "table := try csv.read_all(\"data.csv\")"},
                {"write_all", "fn write_all(path: str, rows: [][]str) -> void!", "cfire::csv::write_all(path, rows)", "Serializes rows to CSV and writes to disk.", "try csv.write_all(\"report.csv\", table)"}
            }
        },
        {
            "core:encoding/hex", "hex", "Hexadecimal Encoding & Decoding", "(header-only)",
            "Encodes binary bytes to lowercase hexadecimal strings and decodes hex strings to byte buffers.",
            {
                {"encode", "fn encode(data: []byte) -> str", "cfire::hex::encode(data)", "Encodes binary bytes to lowercase hexadecimal string.", "h := hex.encode(digest)"},
                {"encode_str", "fn encode_str(s: str) -> str", "cfire::hex::encode_str(s)", "Encodes text characters to hexadecimal string.", "h := hex.encode_str(\"abc\")"},
                {"decode", "fn decode(s: str) -> []byte!", "cfire::hex::decode(s)", "Decodes a hexadecimal string to binary bytes.", "buf := try hex.decode(h)"},
                {"decode_str", "fn decode_str(s: str) -> str!", "cfire::hex::decode_str(s)", "Decodes a hexadecimal string to a UTF-8 string.", "txt := try hex.decode_str(h)"}
            }
        },
        {
            "core:fs", "fs", "Filesystem & Zero-Copy Byte I/O", "(header-only)",
            "Provides RAII file and directory utilities backed by `std::filesystem` and `std::vector<std::uint8_t>` with strict `_bytes` / `_text` symmetry.",
            {
                {"read_bytes", "fn read_bytes(path: str) -> []byte!", "cfire::fs::read_bytes(path)", "Reads an entire binary file into a byte buffer.", "raw := try fs.read_bytes(\"input.bin\")", {},
                    "Opens and reads the entire file without newline or UTF-8 translation; returns `Error` (`ERR_NOT_FOUND`, `ERR_PERMISSION`) if unreadable."},
                {"write_bytes", "fn write_bytes(path: str, data: []byte) -> void!", "cfire::fs::write_bytes(path, data)", "Writes a byte slice to disk (truncating any existing file).", "try fs.write_bytes(\"out.bin\", raw)", {},
                    "Loops across partial OS writes and `EINTR` until all bytes are written or an OS error occurs."},
                {"write_atomic", "fn write_atomic(path: str, data: []byte) -> void!", "cfire::fs::write_atomic(path, data)", "Atomically writes a byte slice via a sibling temp file, durable `sync()`, and `rename()`.", "try fs.write_atomic(\"state.bin\", raw)"},
                {"write_text_atomic", "fn write_text_atomic(path: str, text: str) -> void!", "cfire::fs::write_text_atomic(path, text)", "Atomically writes a UTF-8 string via a sibling temp file, durable `sync()`, and `rename()`.", "try fs.write_text_atomic(\"state.json\", body)"},
                {"append_bytes", "fn append_bytes(path: str, data: []byte) -> void!", "cfire::fs::append_bytes(path, data)", "Appends a byte slice to a file on disk (creating the file if it does not exist).", "try fs.append_bytes(\"out.bin\", raw)", {},
                    "Creates file if missing and appends atomically per write call, handling partial writes and `EINTR`."},
                {"read_text", "fn read_text(path: str) -> str!", "cfire::fs::read_text(path)", "Reads an entire UTF-8 text file into a `str`.", "txt := try fs.read_text(\"config.json\")", {},
                    "Reads full file contents into memory (`Error` on missing/permission failure)."},
                {"write_text", "fn write_text(path: str, text: str) -> void!", "cfire::fs::write_text(path, text)", "Writes a UTF-8 string to disk.", "try fs.write_text(\"hello.txt\", \"sapphire\")", {},
                    "Creates or truncates target file and writes all bytes, looping on `EINTR` / partial writes."},
                {"append_text", "fn append_text(path: str, text: str) -> void!", "cfire::fs::append_text(path, text)", "Appends a UTF-8 string to a file on disk.", "try fs.append_text(\"app.log\", \"started\\n\")", {},
                    "Creates file if absent and appends all bytes across partial writes/`EINTR`."},
                {"rename", "fn rename(from: str, to: str) -> void!", "cfire::fs::rename(from, to)", "Renames or moves a file or directory (uses `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH` on Windows).", "try fs.rename(\"tmp.bin\", \"final.bin\")", {},
                    "Same-filesystem atomic rename/replace (uses `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH` on Windows)."},
                {"mkdtemp", "fn mkdtemp(prefix: str = \"cfire-\") -> str!", "cfire::fs::mkdtemp(prefix)", "Creates a unique temporary directory with the given filename `prefix` under the OS temp directory and returns its path.", "tmp := try fs.mkdtemp(\"work-\")"},
                {"copy_file", "fn copy_file(from: str, to: str) -> void!", "cfire::fs::copy_file(from, to)", "Copies a file from `from` to `to` (overwriting `to` if it exists).", "try fs.copy_file(\"a.bin\", \"b.bin\")"},
                {"file_size", "fn file_size(path: str) -> u64!", "cfire::fs::file_size(path)", "Returns the size of a file in bytes.", "sz := try fs.file_size(\"input.bin\")"},
                {"open", "fn open(path: str, mode: OpenMode = OpenMode::Read) -> File!", "cfire::fs::open(path, mode)", "Opens a regular file (never directories) with specified mode (Read, Write, Append, ReadWrite) returning an unbuffered OS descriptor `File` handle.", "mut f := try fs.open(\"log.txt\", OpenMode::Append)", {},
                    "Rejects directories cleanly; returned `File` closes automatically on scope exit.",
                    {
                        {"path", "str", "", "Filesystem path of the regular file to open."},
                        {"mode", "OpenMode", "OpenMode::Read", "Access mode (`Read`, `Write`, `Append`, or `ReadWrite`)."},
                    }},
                {"create_new", "fn create_new(path: str, mode: u32 = 0o600) -> File!", "cfire::fs::create_new(path, mode)", "Atomically creates a new file with `O_CREAT | O_EXCL` (`CREATE_NEW`), failing with `ERR_EXISTS` if it already exists.", "mut lock := try fs.create_new(\"vault.lock\", 0o600)"},
                {"stat", "fn stat(path: str) -> FileInfo!", "cfire::fs::stat(path)", "Inspects metadata (`size`, `mtime_ms`, `mode`, `is_dir`, `is_symlink`) for a file, directory, or symlink.", "info := try fs.stat(\"config.json\")"},
                {"realpath", "fn realpath(path: str) -> str!", "cfire::fs::realpath(path)", "Resolves `.` / `..` segments and symbolic links to an existing canonical path.", "abs := try fs.realpath(\"./keys/../keys/id\")"},
                {"ERR_EXISTS", "const ERR_EXISTS: i32", "cfire::fs::ERR_EXISTS", "`Error.code()` value when a path already exists (`EEXIST`).", "if err.code() == fs.ERR_EXISTS { return error(\"already exists\") }"},
                {"ERR_NOT_FOUND", "const ERR_NOT_FOUND: i32", "cfire::fs::ERR_NOT_FOUND", "`Error.code()` value when a file or directory does not exist (`ENOENT`).", "if err.code() == fs.ERR_NOT_FOUND { return }"},
                {"ERR_PERMISSION", "const ERR_PERMISSION: i32", "cfire::fs::ERR_PERMISSION", "`Error.code()` value on permission denial (`EACCES` / `EPERM`).", "if err.code() == fs.ERR_PERMISSION { return error(\"permission denied\") }"},
                {"File.fd", "fn (f: File) fd() -> i32", "f.fd()", "Returns the underlying OS file descriptor (`-1` if closed).", "fd := f.fd()"},
                {"File.is_open", "fn (f: File) is_open() -> bool", "f.is_open()", "Returns `true` if the file handle holds a valid open file descriptor.", "if f.is_open() { ... }"},
                {"File.is_tty", "fn (f: File) is_tty() -> bool", "f.is_tty()", "Returns `true` if the file stream refers to an interactive terminal.", "if os.stdout().is_tty() { ... }"},
                {"File.poll", "fn (f: File) poll(timeout_ms: i64 = 0) -> bool", "f.poll(timeout_ms)", "Polls the file stream for readability up to `timeout_ms` milliseconds (`EINTR`-safe).", "if r.poll(50) { ... }"},
                {"File.read_into", "fn (mut f: File) read_into(mut buf: []byte) -> usize!", "f.read_into(buf)", "Reads up to `buf.length()` bytes from the file stream into `buf`.", "n := try f.read_into(mut buf)"},
                {"File.read_exact", "fn (mut f: File) read_exact(exact_bytes: usize) -> []byte!", "f.read_exact(exact_bytes)", "Reads exactly `exact_bytes` from the file stream or returns an error on premature EOF.", "hdr := try f.read_exact(8)"},
                {"File.read_bytes", "fn (mut f: File) read_bytes(max_bytes: usize = 67108864) -> []byte!", "f.read_bytes(max_bytes)", "Reads up to `max_bytes` from the file stream into a new byte slice.", "chunk := try f.read_bytes(4096)"},
                {"File.read_text", "fn (mut f: File) read_text(max_bytes: usize = 67108864) -> str!", "f.read_text(max_bytes)", "Reads up to `max_bytes` from the file stream as a UTF-8 string.", "body := try f.read_text()"},
                {"File.read_bytes_until", "fn (mut f: File) read_bytes_until(delim: byte, max_bytes: usize = 65536) -> []byte!", "f.read_bytes_until(delim, max_bytes)", "Reads bytes from the file stream up to and including `delim` (or `max_bytes`).", "frame := try f.read_bytes_until(byte(0))"},
                {"File.read_text_until", "fn (mut f: File) read_text_until(delim: str, max_bytes: usize = 65536) -> str!", "f.read_text_until(delim, max_bytes)", "Reads text from the file stream up to and including the first byte of `delim` (or `max_bytes`).", "line := try f.read_text_until(\"\\n\")"},
                {"File.read_line", "fn (mut f: File) read_line(max_bytes: usize = 65536) -> str?", "f.read_line(max_bytes)", "Reads the next line from the file stream (stripping `\\r\\n` / `\\n`), or `none` on EOF.", "line := f.read_line() or { return }"},
                {"File.read_lines", "fn (mut f: File) read_lines() -> []str!", "f.read_lines()", "Reads all remaining lines from the file stream into a string slice.", "lines := try f.read_lines()"},
                {"File.write_bytes", "fn (mut f: File) write_bytes(data: []byte) -> usize!", "f.write_bytes(data)", "Writes all bytes in `data` to the file stream, looping across partial writes and `EINTR`.", "n := try f.write_bytes(raw)"},
                {"File.write_text", "fn (mut f: File) write_text(text: str) -> usize!", "f.write_text(text)", "Writes a UTF-8 string to the file stream, looping across partial writes and `EINTR`.", "n := try f.write_text(\"header\\n\")"},
                {"File.seek", "fn (mut f: File) seek(offset: i64, whence: SeekWhence = SeekWhence::Start) -> i64!", "f.seek(offset, whence)", "Seeks within file to offset from Start, Current, or End.", "pos := try f.seek(0, SeekWhence::Start)"},
                {"File.tell", "fn (mut f: File) tell() -> i64!", "f.tell()", "Returns current byte offset within file stream.", "pos := try f.tell()"},
                {"File.flush", "fn (mut f: File) flush() -> void!", "f.flush()", "Flushes C stdio buffers (`stdout`/`stderr`) when wrapping standard descriptors (`fs.File` is otherwise an unbuffered OS descriptor; use `sync()` to flush OS buffers to storage).", "try os.stdout().flush()"},
                {"File.sync", "fn (mut f: File) sync() -> void!", "f.sync()", "Flushes OS buffers for this file to durable storage (`F_FULLFSYNC`/`fsync`/`FlushFileBuffers`).", "try f.sync()"},
                {"File.close", "fn (mut f: File) close() -> void", "f.close()", "Closes open file handle.", "f.close()"},
                {"dirname", "fn dirname(path: str) -> str", "cfire::fs::dirname(path)", "Returns directory portion of a filesystem path.", "dir := fs.dirname(\"/a/b/c.txt\")"},
                {"basename", "fn basename(path: str) -> str", "cfire::fs::basename(path)", "Returns file name portion of a filesystem path.", "name := fs.basename(\"/a/b/c.txt\")"},
                {"extension", "fn extension(path: str) -> str", "cfire::fs::extension(path)", "Returns file extension including leading dot.", "ext := fs.extension(\"main.cf\")"},
                {"with_ext", "fn with_ext(path: str, ext: str) -> str", "cfire::fs::with_ext(path, ext)", "Returns path with its filename extension replaced.", "out := fs.with_ext(\"main.cf\", \".o\")"},
                {"exists", "fn exists(path: str) -> bool", "cfire::fs::exists(path)", "Returns `true` if the path exists on disk.", "if fs.exists(\"build.cf\") { ... }"},
                {"is_dir", "fn is_dir(path: str) -> bool", "cfire::fs::is_dir(path)", "Returns `true` if `path` exists and is a directory.", "if fs.is_dir(\"src\") { ... }"},
                {"is_file", "fn is_file(path: str) -> bool", "cfire::fs::is_file(path)", "Returns `true` if `path` exists and is a regular file.", "if fs.is_file(\"build.cf\") { ... }"},
                {"mkdir_all", "fn mkdir_all(path: str) -> void!", "cfire::fs::mkdir_all(path)", "Recursively creates a directory and all parent directories.", "try fs.mkdir_all(\".cfire/cache\")"},
                {"remove", "fn remove(path: str) -> void!", "cfire::fs::remove(path)", "Removes a file or directory tree recursively.", "try fs.remove(\"tmp_dir\")"},
                {"remove_all", "fn remove_all(path: str) -> void!", "cfire::fs::remove_all(path)", "Recursively removes a file or directory tree (alias of `fs.remove`).", "try fs.remove_all(\"tmp_dir\")"},
                {"list_dir", "fn list_dir(path: str) -> []str!", "cfire::fs::list_dir(path)", "Lists sorted filenames inside a directory.", "entries := try fs.list_dir(\"examples\")"}
            }
        },
        {
            "core:json", "json", "Compile-Time SIMD JSON Reflection & Dynamic DOM", "-lsimdjson (or header-only)",
            "Uses `json:\"...\"` struct tags (with automatic field-name fallback and `T?` optional field support) to emit specialized `simdjson::ondemand` parsers and fast `std::format` serializers with zero runtime reflection overhead, along with a zero-dependency dynamic DOM `json.Value`.",
            {
                {"parse", "fn parse[T](payload: []byte | str) -> T!", "cfire::json::parse<T>(payload)", "Parses UTF-8 JSON into a struct `T` using `simdjson::ondemand`.", "cfg := try json.parse[Config](raw)", {},
                    "Uses compile-time field reflection + `simdjson::ondemand`; validates `T?` vs required fields and `validate:\"...\"` constraints, returning `Error` on malformed JSON or constraint failure."},
                {"stringify", "fn stringify[T](val: T) -> str", "cfire::json::stringify<T>(val)", "Serializes a struct `T` (`str`, `u64`, `i64`, `i32`, `f64`, `bool`, `T?`, slices, nested structs) into a JSON string.", "payload := json.stringify(metric)", {},
                    "Compile-time serializer; rejects unsupported field types (maps, closures, smart pointers) unless tagged `` `json:\"-\"` `` (`cfire/JSON-UNSUPPORTED-TYPE`)."},
                {"schema", "fn schema[T]() -> str", "cfire::json::schema<T>()", "Generates a Draft 2020-12 / OpenAI Strict Mode / MCP JSON Schema string for struct `T` using `json:\"...\"` and `desc:\"...\"` tags.", "s := json.schema[SearchTool]()", {},
                    "Deterministic JSON Schema string generated directly from compile-time struct reflection and field tags; never fails."},
                {"escape_string", "fn escape_string(s: str) -> str", "cfire::json::escape_string(s)", "Escapes quotes, backslashes, and control characters for JSON strings.", "esc := json.escape_string(raw_txt)"},
                {"parse_dynamic", "fn parse_dynamic(payload: str) -> Value!", "cfire::json::parse_dynamic(payload)", "Parses arbitrary JSON into a recursive dynamic DOM `Value`.", "v := try json.parse_dynamic(raw)"},
                {"stringify_dynamic", "fn stringify_dynamic(val: Value, indent: i32 = 0) -> str", "cfire::json::stringify_dynamic(val, indent)", "Serializes a dynamic DOM `Value` into compact or indented JSON.", "s := json.stringify_dynamic(v, 2)"}
            }
        },
        {
            "core:keychain", "keychain", "Native OS Credential Keychain & Apple Biometric Auth", "-framework Security -lobjc (macOS/iOS) / libsecret (Linux) / Advapi32 (Windows)",
            "Cross-platform OS credential storage backed by `Security.framework` (`SecItemAdd` / `SecItemCopyMatching` / `SecItemDelete`) on macOS & iOS, `libsecret` (`secret-tool`) on Linux, and Windows Credential Manager (`CredWriteW` / `CredReadW`) on Windows, plus Face ID / Touch ID and device passcode user-presence verification via Apple `LocalAuthentication`.",
            {
                {"set", "fn set(service: str, account: str, secret: str) -> void!", "cfire::keychain::set(service, account, secret)", "Stores or updates a generic password for `(service, account)` in the OS keychain.", "try keychain.set(\"dev.flint.vault\", \"master\", token)"},
                {"get", "fn get(service: str, account: str) -> str!", "cfire::keychain::get(service, account)", "Retrieves the secret stored for `(service, account)` from the OS keychain.", "sec := try keychain.get(\"dev.flint.vault\", \"master\")"},
                {"delete_password", "fn delete_password(service: str, account: str) -> void!", "cfire::keychain::delete_password(service, account)", "Removes the credential entry for `(service, account)` from the OS keychain.", "try keychain.delete_password(\"dev.flint.vault\", \"master\")"},
                {"authenticate_biometric", "fn authenticate_biometric(reason: str, allow_passcode: bool = true) -> bool!", "cfire::keychain::authenticate_biometric(reason, allow_passcode)", "Prompts for Face ID / Touch ID (with optional device passcode fallback when `allow_passcode` is `true`) via Apple `LocalAuthentication`; returns `Err` on unsupported platforms or when invoked on a GUI main thread.", "ok := try keychain.authenticate_biometric(\"Unlock vault\", allow_passcode: true)"}
            }
        },
        {
            "core:log", "log", "Structured Leveled Logging", "(header-only)",
            "Leveled logging (`debug`, `info`, `warn`, `error`) with `Level` (`Debug`, `Info`, `Warn`, `Error`), `Format` (`Text`, `Json`), and structured key-value attributes.",
            {
                {"set_level", "fn set_level(l: Level)", "cfire::log::set_level(l)", "Sets the minimum logging severity threshold (`log.Level::Debug`, `Info`, `Warn`, `Error`).", "log.set_level(log.Level::Debug)"},
                {"get_level", "fn get_level() -> Level", "cfire::log::get_level()", "Returns the current minimum logging severity threshold.", "lvl := log.get_level()"},
                {"set_format", "fn set_format(f: Format)", "cfire::log::set_format(f)", "Sets the log output format (`log.Format::Text` or `log.Format::Json`).", "log.set_format(log.Format::Json)"},
                {"get_format", "fn get_format() -> Format", "cfire::log::get_format()", "Returns the current log output format.", "fmt := log.get_format()"},
                {"debug", "fn debug(msg: str, ...attrs: any)", "cfire::log::debug(msg, ...)", "Logs a debug message with optional key-value attribute pairs.", "log.debug(\"cache miss\", \"key\", \"user:1\")"},
                {"info", "fn info(msg: str, ...attrs: any)", "cfire::log::info(msg, ...)", "Logs an informational message with optional key-value attribute pairs.", "log.info(\"server listening\", \"port\", 8080)"},
                {"warn", "fn warn(msg: str, ...attrs: any)", "cfire::log::warn(msg, ...)", "Logs a warning message with optional key-value attribute pairs.", "log.warn(\"rate limit reached\", \"client\", ip)"},
                {"error", "fn error(msg: str, ...attrs: any)", "cfire::log::error(msg, ...)", "Logs an error message with optional key-value attribute pairs.", "log.error(\"database connection failed\", \"db\", name)"}
            }
        },
        {
            "core:math", "math", "Math Constants & Multi-Input Functions", "(header-only)",
            "Mathematical constants (`math.PI`, `math.E`, `math.TAU`, `math.SQRT_2`, `math.LN_2`, `math.LN_10`) and functions with no natural receiver (`atan2`, `hypot`, `gcd`, `lcm`). Single-value operations are methods on the number itself (`x.abs()`, `f.sqrt()`, `x.clamp(lo, hi)`, `a.checked_add(b)`); type limits and parsing are associated with the type (`i32.MAX`, `f64.NAN`, `i32.parse(s)`). See the builtin method reference.",
            {
                {"PI", "const PI: f64", "cfire::math::PI", "Ratio of a circle's circumference to its diameter (π).", "area := math.PI * r * r"},
                {"E", "const E: f64", "cfire::math::E", "Euler's number (e).", "y := math.E.powi(2)"},
                {"TAU", "const TAU: f64", "cfire::math::TAU", "Full turn in radians (2π).", "step := math.TAU / f64(n)"},
                {"SQRT_2", "const SQRT_2: f64", "cfire::math::SQRT_2", "Square root of 2.", "d := side * math.SQRT_2"},
                {"LN_2", "const LN_2: f64", "cfire::math::LN_2", "Natural logarithm of 2.", "bits := x.ln() / math.LN_2"},
                {"LN_10", "const LN_10: f64", "cfire::math::LN_10", "Natural logarithm of 10.", "d := x.ln() / math.LN_10"},
                {"atan2", "fn atan2(y: f64, x: f64) -> f64", "cfire::math::atan2(y, x)", "Angle of the point `(x, y)` from the positive x-axis, in radians (`-π..=π`).", "heading := math.atan2(dy, dx)"},
                {"hypot", "fn hypot(x: f64, y: f64) -> f64", "cfire::math::hypot(x, y)", "`sqrt(x*x + y*y)` without intermediate overflow or underflow.", "dist := math.hypot(dx, dy)"},
                {"gcd", "fn gcd(a: i64, b: i64) -> i64", "cfire::math::gcd(a, b)", "Greatest common divisor (non-negative); `gcd(0, 0) == 0`. Panics for the minimum `i64`.", "g := math.gcd(12, 18)", {},
                    "O(log min(|a|, |b|)). Result is always `>= 0`; panics if `a == i64.MIN` or `b == i64.MIN` (`|MIN|` unrepresentable)."},
                {"lcm", "fn lcm(a: i64, b: i64) -> i64", "cfire::math::lcm(a, b)", "Least common multiple (non-negative); panics on overflow.", "l := math.lcm(4, 6)", {},
                    "O(log min(|a|, |b|)). Result is always `>= 0` (`0` if either input is `0`); panics on `i64` overflow."},
                {"lerp", "fn lerp(a: f64, b: f64, t: f64) -> f64", "cfire::math::lerp(a, b, t)", "Linearly interpolates `a + (b - a) * t` (`f32` or `f64`).", "v := math.lerp(0.0, 10.0, 0.25)"},
                {"inv_lerp", "fn inv_lerp(a: f64, b: f64, v: f64) -> f64", "cfire::math::inv_lerp(a, b, v)", "Inverse linear interpolation `(v - a) / (b - a)` (returns `0` when `a == b`).", "t := math.inv_lerp(0.0, 10.0, 2.5)"},
                {"smoothstep", "fn smoothstep(edge0: f64, edge1: f64, x: f64) -> f64", "cfire::math::smoothstep(edge0, edge1, x)", "Hermite smoothstep interpolation in `[0, 1]` between `edge0` and `edge1`.", "s := math.smoothstep(0.0, 1.0, 0.5)"},
                {"remap", "fn remap(v: f64, in_lo: f64, in_hi: f64, out_lo: f64, out_hi: f64) -> f64", "cfire::math::remap(v, in_lo, in_hi, out_lo, out_hi)", "Maps `v` linearly from `[in_lo, in_hi]` to `[out_lo, out_hi]`.", "y := math.remap(0.5, 0.0, 1.0, 10.0, 20.0)"}
            }
        },
        {
            "core:net", "net", "POSIX BSD TCP Sockets & Loopback Networking", "(POSIX sockets)",
            "RAII TCP client, listener, and connected socketpair handles backed by BSD `AF_INET` / `AF_UNIX` sockets with non-blocking `poll` timeouts and strict `_bytes` / `_text` I/O symmetry.",
            {
                {"listen", "fn listen(port: u16 = 0, host: str = \"0.0.0.0\") -> TcpListener!", "cfire::net::listen(port, host)", "Binds a TCP listener on `host:port` (`0` picks an ephemeral port; the default host is every interface).", "mut ln := try net.listen(0)"},
                {"TcpListener.port", "fn (ln: TcpListener) port() -> u16", "ln.port()", "Returns the bound TCP port.", "p := ln.port()"},
                {"TcpListener.accept", "fn (mut ln: TcpListener) accept() -> TcpConn!", "ln.accept()", "Accepts an incoming TCP connection with a safe poll timeout.", "mut conn := try ln.accept()"},
                {"connect", "fn connect(host: str, port: u16) -> TcpConn!", "cfire::net::connect(host, port)", "Connects a `TcpConn` to `host:port`.", "mut c := try net.connect(\"127.0.0.1\", p)"},
                {"socketpair", "fn socketpair() -> (TcpConn, TcpConn)!", "cfire::net::socketpair()", "Creates a connected pair of full-duplex `TcpConn` stream sockets.", "(mut a, mut b) := try net.socketpair()"},
                {"TcpConn.remote_addr", "fn (c: TcpConn) remote_addr() -> str", "c.remote_addr()", "The peer address of an accepted connection (`203.0.113.7`, `2001:db8::1`; IPv4-mapped IPv6 peers are reported as IPv4), or the host a client connection dialed.", "println(\"client {}\", conn.remote_addr())"},
                {"TcpConn.fd", "fn (c: TcpConn) fd() -> i32", "c.fd()", "Returns the underlying socket file descriptor (`-1` if closed).", "fd := conn.fd()"},
                {"TcpConn.is_open", "fn (c: TcpConn) is_open() -> bool", "c.is_open()", "Returns `true` if the socket connection is open.", "if conn.is_open() { ... }"},
                {"TcpConn.poll", "fn (c: TcpConn) poll(timeout_ms: i64 = 0) -> bool", "c.poll(timeout_ms)", "Polls the socket for readability up to `timeout_ms` milliseconds (`EINTR`-safe).", "if conn.poll(50) { ... }"},
                {"TcpConn.write_bytes", "fn (mut c: TcpConn) write_bytes(payload: []byte) -> usize!", "c.write_bytes(payload)", "Writes all bytes in `payload` to the TCP/TLS connection, looping across partial sends and `EINTR`.", "_ = try c.write_bytes(raw)"},
                {"TcpConn.write_text", "fn (mut c: TcpConn) write_text(text: str) -> usize!", "c.write_text(text)", "Writes a UTF-8 string to the TCP/TLS connection, looping across partial sends and `EINTR`.", "_ = try c.write_text(\"PING\\n\")"},
                {"TcpConn.read_into", "fn (mut c: TcpConn) read_into(mut buf: []byte) -> usize!", "c.read_into(buf)", "Reads up to `buf.length()` bytes from the socket into `buf` (`EINTR`-safe).", "n := try conn.read_into(mut buf)"},
                {"TcpConn.read_bytes", "fn (mut c: TcpConn) read_bytes(max_bytes: usize = 4096) -> []byte!", "c.read_bytes(max_bytes)", "Reads up to `max_bytes` from the socket into a new byte slice.", "pkt := try conn.read_bytes(256)"},
                {"TcpConn.read_exact", "fn (mut c: TcpConn) read_exact(exact_bytes: usize) -> []byte!", "c.read_exact(exact_bytes)", "Reads exactly `exact_bytes` from the socket or returns an error on premature EOF.", "hdr := try conn.read_exact(8)"},
                {"TcpConn.read_text", "fn (mut c: TcpConn) read_text(max_bytes: usize = 4096) -> str!", "c.read_text(max_bytes)", "Reads up to `max_bytes` from the socket as a UTF-8 string.", "msg := try conn.read_text(64)"},
                {"TcpConn.read_bytes_until", "fn (mut c: TcpConn) read_bytes_until(delim: byte, max_bytes: usize = 65536) -> []byte!", "c.read_bytes_until(delim, max_bytes)", "Reads bytes from the socket up to and including `delim` (or `max_bytes`).", "frame := try conn.read_bytes_until(byte(0))"},
                {"TcpConn.read_text_until", "fn (mut c: TcpConn) read_text_until(delim: str, max_bytes: usize = 65536) -> str!", "c.read_text_until(delim, max_bytes)", "Reads text from the socket up to and including the first byte of `delim` (or `max_bytes`).", "line := try conn.read_text_until(\"\\n\")"},
                {"TcpConn.read_line", "fn (mut c: TcpConn) read_line(max_bytes: usize = 65536) -> str?", "c.read_line(max_bytes)", "Reads a newline-delimited line up to `max_bytes` from the socket, or `none` on EOF.", "line := conn.read_line() or { return }"},
                {"TcpConn.set_timeout_ms", "fn (mut c: TcpConn) set_timeout_ms(ms: i32) -> void", "c.set_timeout_ms(ms)", "Sets socket read/write timeout in milliseconds (`0` for blocking).", "conn.set_timeout_ms(5000)"},
                {"TcpConn.close", "fn (mut c: TcpConn) close() -> void", "c.close()", "Closes the TCP socket connection.", "conn.close()"}
            }
        },
        {
            "core:net/http", "http", "HTTP/1.1 & HTTPS Client, Server & Router", "(POSIX sockets + TLS)",
            "RFC 9112 HTTP/1.1 & HTTPS client (`get`, `post`, `request`), wire parser (`parse_request`), response serializer (`Response`), HTTP/HTTPS server (`make(http.Server, port)`, `make(http.Server, port, tls: http.TlsConfig{...})`, per-connection `http.ServerLimits`), and request router (`make_router`) with integrated WebSocket route upgrade (`Router.ws`).",
            {
                {"get", "fn get(url: str, headers: map[str]str = {}, verify_peer: bool = true, timeout_ms: i64 = 30000, max_response_bytes: usize = 0) -> Response!", "cfire::http::get(url, headers, verify_peer, timeout_ms, max_response_bytes)", "Executes an HTTP or HTTPS GET request against a target URL within the end-to-end `timeout_ms` deadline (`0` disables) and optional `max_response_bytes` cap (`0` disables).", "resp := try http.get(\"https://127.0.0.1:8443/health\", {}, false, timeout_ms: 5000)", {},
                    "Uses OpenSSL on `https://`; validates certificates by default.",
                    {
                        {"url", "str", "", "Target `http://` or `https://` URL (redirects resolved when supported by transport)."},
                        {"headers", "map[str]str", "{}", "Optional extra HTTP request headers."},
                        {"verify_peer", "bool", "true", "Enforces TLS X.509 certificate + hostname validation on `https://` requests; disable only for local self-signed tests."},
                        {"timeout_ms", "i64", "30000", "End-to-end request deadline in milliseconds (`0` disables timeout)."},
                        {"max_response_bytes", "usize", "0", "Maximum permitted response body size in bytes (`0` disables cap)."},
                    }},
                {"post", "fn post(url: str, body: str, content_type: str = \"application/json\", headers: map[str]str = {}, verify_peer: bool = true, timeout_ms: i64 = 30000, max_response_bytes: usize = 0) -> Response!", "cfire::http::post(url, body, content_type, headers, verify_peer, timeout_ms, max_response_bytes)", "Executes an HTTP or HTTPS POST request with payload body within `timeout_ms` (`0` disables) and optional `max_response_bytes` cap (`0` disables).", "resp := try http.post(\"http://127.0.0.1:8080/items\", \"{\\\"id\\\": 1}\")", {},
                    "Sends `Content-Type: <content_type>` along with `headers` within `timeout_ms`.",
                    {
                        {"url", "str", "", "Target `http://` or `https://` endpoint URL."},
                        {"body", "str", "", "Request payload bytes sent as the POST body."},
                        {"content_type", "str", "\"application/json\"", "Value of the `Content-Type` header."},
                        {"headers", "map[str]str", "{}", "Optional additional HTTP request headers."},
                        {"verify_peer", "bool", "true", "Enforces TLS certificate validation on `https://` connections."},
                        {"timeout_ms", "i64", "30000", "End-to-end request deadline in milliseconds (`0` disables timeout)."},
                        {"max_response_bytes", "usize", "0", "Maximum response body size in bytes (`0` disables cap)."},
                    }},
                {"request", "fn request(method: str, url: str, body: str = \"\", content_type: str = \"\", headers: map[str]str = {}, verify_peer: bool = true, ca_file: str = \"\", timeout_ms: i64 = 30000, max_response_bytes: usize = 0) -> Response!", "cfire::http::request(method, url, body, content_type, headers, verify_peer, ca_file, timeout_ms, max_response_bytes)", "Executes an arbitrary HTTP or HTTPS request (PUT, DELETE, PATCH, etc.) within `timeout_ms` (`0` disables) and optional `max_response_bytes` cap (`0` disables).", "resp := try http.request(\"DELETE\", \"http://127.0.0.1:8080/items/1\")"},
                {"post_sse", "fn post_sse(url: str, body: str, headers: map[str]str = {}, on_event: fn(SseEvent) -> bool, verify_peer: bool = true, ca_file: str = \"\", timeout_ms: i64 = 30000) -> Response!", "cfire::http::post_sse(url, body, headers, on_event, verify_peer, ca_file, timeout_ms)", "Streams an HTTP/HTTPS POST response using Server-Sent Events (`text/event-stream`) and chunked transfer encoding, invoking `on_event` for each event.", "try http.post_sse(url, payload, headers, |ev| { print(\"{}\", ev.data); return true })", {},
                    "Stops early and returns cleanly when `on_event` returns `false`.",
                    {
                        {"url", "str", "", "Target SSE endpoint URL."},
                        {"body", "str", "", "POST payload sent when opening the stream."},
                        {"headers", "map[str]str", "{}", "Optional HTTP request headers."},
                        {"on_event", "fn(SseEvent) -> bool", "", "Callback invoked for each decoded `SseEvent`; return `false` to abort streaming early."},
                        {"verify_peer", "bool", "true", "Enforces TLS certificate validation on `https://` connections."},
                        {"ca_file", "str", "\"\"", "Optional PEM CA bundle file used to verify the server certificate."},
                        {"timeout_ms", "i64", "30000", "Idle/request timeout in milliseconds (`0` disables timeout)."},
                    }},
                {"serve_in_background", "fn serve_in_background(port: u16, handler: fn(Request) -> Response | Router, tls: TlsConfig = {}, host: str = \"0.0.0.0\") -> HttpServer!", "cfire::http::serve_in_background(port, handler, tls, host)", "Binds a server on `host:port`, starts its background event loop, and returns the live `HttpServer` handle.", "mut srv := try http.serve_in_background(0, router, host: \"127.0.0.1\")"},
                {"Server.make", "fn make(port: u16 = 0, tls: TlsConfig = {}, host: str = \"0.0.0.0\") -> HttpServer!", "cfire::http::make_server(port, tls, host)", "`make(http.Server, port)` creates an HTTP server listening on `host:port` (`0` picks an ephemeral port); `make(http.Server, port, tls: http.TlsConfig{cert_file: c, key_file: k})` serves HTTPS, and `host: \"127.0.0.1\"` restricts binding to loopback.", "mut srv := try make(http.Server, 8443, tls: http.TlsConfig{cert_file: \"cert.pem\", key_file: \"key.pem\"}, host: \"127.0.0.1\")", {},
                    "Port `0` picks an OS-assigned ephemeral port queryable via `.port()`.",
                    {
                        {"port", "u16", "0", "TCP port to bind (`0` lets the OS choose an available ephemeral port)."},
                        {"tls", "TlsConfig", "{}", "Optional `http.TlsConfig` enabling HTTPS with disk files or in-memory PEM certs."},
                        {"host", "str", "\"0.0.0.0\"", "Local interface IP to bind (`\"127.0.0.1\"` restricts to loopback)."},
                    }},
                {"Router.make", "fn make() -> Router", "cfire::http::make_router()", "`make(http.Router)` creates an independent HTTP & WebSocket request router supporting path parameters (`:id`) and wildcards (`*path`).", "mut router := make(http.Router)"},
                {"parse_request", "fn parse_request(raw: str) -> Request!", "cfire::http::parse_request(raw)", "Parses raw HTTP/1.1 wire text into a structured Request model.", "req := try http.parse_request(raw_text)"},
                {"Response.text", "fn Response.text(code: i32, payload: str) -> Response", "cfire::http::Response::text(code, payload)", "Creates an HTTP Response with text/plain content-type and standard status reason.", "return http.Response.text(200, \"OK\")"},
                {"Response.json", "fn Response.json(code: i32, json_str: str) -> Response", "cfire::http::Response::json(code, json_str)", "Creates an HTTP Response with application/json content-type.", "return http.Response.json(200, \"{\\\"status\\\":\\\"ok\\\"}\")"},
                {"Response.html", "fn Response.html(code: i32, html: str) -> Response", "cfire::http::Response::html(code, html)", "Creates an HTTP Response with text/html content-type.", "return http.Response.html(200, \"<h1>Hello</h1>\")"},
                {"Response.redirect", "fn Response.redirect(location: str, code: i32 = 302) -> Response", "cfire::http::Response::redirect(location, code)", "Creates an HTTP redirect Response setting Location header.", "return http.Response.redirect(\"/login\", 302)"},
                {"Response.set_header", "fn (mut r: Response) set_header(key: str, val: str) -> void", "r.set_header(key, val)", "Sets or replaces an HTTP response header.", "res.set_header(\"Content-Type\", \"text/event-stream\")"},
                {"Router.get", "fn (mut r: Router) get(pattern: str, handler: fn(Request) -> Response) -> Router", "r.get(pattern, handler)", "Registers an HTTP GET route with optional path parameters (`:id`) or wildcards (`*path`).", "r.get(\"/users/:id\", |req| http.Response.text(200, req.param(\"id\")))"},
                {"Router.post", "fn (mut r: Router) post(pattern: str, handler: fn(Request) -> Response) -> Router", "r.post(pattern, handler)", "Registers an HTTP POST route handler.", "r.post(\"/items\", |req| http.Response.json(201, \"{}\"))"},
                {"Router.put", "fn (mut r: Router) put(pattern: str, handler: fn(Request) -> Response) -> Router", "r.put(pattern, handler)", "Registers an HTTP PUT route handler.", "r.put(\"/items/:id\", |req| http.Response.json(200, req.body))"},
                {"Router.delete_", "fn (mut r: Router) delete_(pattern: str, handler: fn(Request) -> Response) -> Router", "r.delete_(pattern, handler)", "Registers an HTTP DELETE route handler.", "r.delete_(\"/items/:id\", |req| http.Response.text(204, \"\"))"},
                {"Router.ws", "fn (mut r: Router) ws(pattern: str, handler: fn(Request, mut websocket.Conn) -> void) -> Router", "r.ws(pattern, handler)", "Registers a WebSocket route that automatically upgrades matching HTTP requests and invokes `handler(req, mut ws)`.", "r.ws(\"/chat/:room\", |req, mut ws| { ... })"},
                {"Router.dispatch", "fn (r: Router) dispatch(req: Request) -> Response", "r.dispatch(req)", "Dispatches an HTTP request through the router in-memory without open network sockets.", "res := router.dispatch(test_req)"},
                {"Router.use", "fn (mut r: Router) use(mw: fn(mut Request) -> Response?) -> Router", "r.use(mw)", "Registers pre-routing middleware that can short-circuit or validate HTTP and WebSocket upgrade requests.", "r.use(|req| { return None })"},
                {"ServerLimits", "type ServerLimits struct { header_timeout_ms: i32 = 10000, body_timeout_ms: i32 = 30000, max_body_bytes: usize = 10485760, workers: usize = 0, max_pending: usize = 128, keepalive_timeout_ms: i32 = 5000, max_requests_per_conn: usize = 1000, max_websockets: usize = 1024, max_connections: usize = 10000 }", "cfire::http::ServerLimits", "Per-connection server limits. Idle and slow connections wait in the server's event loop, so `workers` is how many handlers run at once. Omitted fields keep their defaults; `workers = 0` keeps the default (twice the core count, at least 4). `keepalive_timeout_ms = 0` turns keep-alive off.", "srv.set_limits(http.ServerLimits{max_body_bytes: 1048576, header_timeout_ms: 5000, keepalive_timeout_ms: 2000})"},
                {"TlsConfig", "type TlsConfig struct { cert_file: str, key_file: str, cert_pem: str, key_pem: str }", "cfire::http::TlsConfig", "Server certificate for `make(http.Server, port, tls: ...)`: set `cert_file` / `key_file`, or `cert_pem` / `key_pem` for in-memory PEM.", "tls: http.TlsConfig{cert_pem: pair.cert_pem, key_pem: pair.key_pem}"},
                {"HttpServer.set_limits", "fn (mut s: HttpServer) set_limits(limits: ServerLimits)", "s.set_limits(limits)", "Replaces the per-connection limits: `http.ServerLimits{header_timeout_ms, body_timeout_ms, max_body_bytes, workers, max_pending, keepalive_timeout_ms, max_requests_per_conn, max_websockets, max_connections}`; omitted fields keep their defaults.", "srv.set_limits(http.ServerLimits{max_body_bytes: 1048576})"},
                {"HttpServer.enable_tls_files", "fn (mut s: HttpServer) enable_tls_files(cert_file: str, key_file: str) -> void!", "s.enable_tls_files(cert_file, key_file)", "Enables TLS on the server using certificate and private key PEM files.", "try srv.enable_tls_files(\"cert.pem\", \"key.pem\")"},
                {"HttpServer.enable_tls_pem", "fn (mut s: HttpServer) enable_tls_pem(cert_pem: str, key_pem: str) -> void!", "s.enable_tls_pem(cert_pem, key_pem)", "Enables TLS on the server using in-memory certificate and private key PEM strings.", "try srv.enable_tls_pem(pair.cert_pem, pair.key_pem)"},
                {"HttpServer.serve_in_background", "fn (mut s: HttpServer) serve_in_background(handler: fn(Request) -> Response | Router) -> void", "s.serve_in_background(handler)", "Starts a non-blocking background accept loop serving HTTP and WebSocket upgrade requests.", "server.serve_in_background(router)"},
                {"HttpServer.port", "fn (s: HttpServer) port() -> u16", "s.port()", "Returns the port the server is listening on (useful after binding port 0).", "port := srv.port()"},
                {"HttpServer.stop", "fn (mut s: HttpServer) stop() -> void", "s.stop()", "Gracefully closes the listening socket and stops worker threads.", "server.stop()"},
                {"Request.param", "fn (req: Request) param(key: str, fallback: str = \"\") -> str", "req.param(key, fallback)", "Retrieves a named route path parameter extracted by the router.", "id := req.param(\"id\")"},
                {"Request.query", "fn (req: Request) query(key: str, fallback: str = \"\") -> str", "req.query(key, fallback)", "Retrieves a decoded URL query parameter.", "page := req.query(\"page\", \"1\")"},
                {"Request.header", "fn (req: Request) header(key: str, fallback: str = \"\") -> str", "req.header(key, fallback)", "Performs a case-insensitive header lookup.", "auth := req.header(\"Authorization\")"}
            }
        },
        {
            "core:net/ipc", "ipc", "Cross-Platform Local IPC & Peer Credentials", "(AF_UNIX on POSIX / Named Pipes on Windows)",
            "Same-machine local IPC backed by `0600` Unix domain sockets (`AF_UNIX`) on macOS & Linux and owner-restricted Named Pipes (`PIPE_REJECT_REMOTE_CLIENTS`) on Windows, with OS-verified peer process and user credentials (`peer_credentials`) and full `_bytes`/`_text` streaming.",
            {
                {"endpoint", "fn endpoint(name: str) -> str", "cfire::ipc::endpoint(name)", "Resolves a logical service name into a private per-user OS IPC endpoint (`AF_UNIX` path on POSIX, owner-scoped Named Pipe on Windows).", "ep := ipc.endpoint(\"app-agent\")"},
                {"listen", "fn listen(endpoint: str) -> Listener!", "cfire::ipc::listen(endpoint)", "Creates a private local IPC server (`0600` socket on POSIX after stale-socket check; owner-only Named Pipe on Windows).", "mut ln := try ipc.listen(ep)"},
                {"connect", "fn connect(endpoint: str, timeout_ms: i32 = 5000) -> Conn!", "cfire::ipc::connect(endpoint, timeout_ms)", "Connects to a local IPC listener endpoint within `timeout_ms`.", "mut c := try ipc.connect(ep)"},
                {"Listener.accept", "fn (mut l: Listener) accept() -> Conn!", "l.accept()", "Waits for and accepts an incoming local IPC client connection.", "mut conn := try ln.accept()"},
                {"Listener.endpoint", "fn (l: Listener) endpoint() -> str", "l.endpoint()", "Returns the bound endpoint path or pipe name.", "ep := ln.endpoint()"},
                {"Listener.is_open", "fn (l: Listener) is_open() -> bool", "l.is_open()", "Returns `true` if the IPC listener is still open.", "if ln.is_open() { ... }"},
                {"Listener.close", "fn (mut l: Listener) close() -> void", "l.close()", "Closes the listener and removes its POSIX socket path (existing accepted `Conn` handles remain usable).", "ln.close()"},
                {"Conn.is_open", "fn (c: Conn) is_open() -> bool", "c.is_open()", "Returns `true` if the IPC connection handle is open.", "if conn.is_open() { ... }"},
                {"Conn.poll", "fn (c: Conn) poll(timeout_ms: i64 = 0) -> bool", "c.poll(timeout_ms)", "Polls the IPC stream for readability up to `timeout_ms` milliseconds.", "ready := conn.poll(50)"},
                {"Conn.set_timeout_ms", "fn (mut c: Conn) set_timeout_ms(ms: i32) -> void", "c.set_timeout_ms(ms)", "Sets read/write I/O timeout in milliseconds (`0` for blocking).", "conn.set_timeout_ms(2000)"},
                {"Conn.write_bytes", "fn (mut c: Conn) write_bytes(payload: []byte) -> usize!", "c.write_bytes(payload)", "Writes all bytes in `payload` to the IPC stream.", "_ = try conn.write_bytes(raw)"},
                {"Conn.write_text", "fn (mut c: Conn) write_text(text: str) -> usize!", "c.write_text(text)", "Writes a UTF-8 string to the IPC stream.", "_ = try conn.write_text(\"PING\\n\")"},
                {"Conn.read_into", "fn (mut c: Conn) read_into(mut buf: []byte) -> usize!", "c.read_into(buf)", "Reads up to `buf.length()` bytes from the IPC stream into `buf`.", "n := try conn.read_into(mut buf)"},
                {"Conn.read_bytes", "fn (mut c: Conn) read_bytes(max_bytes: usize = 4096) -> []byte!", "c.read_bytes(max_bytes)", "Reads up to `max_bytes` bytes from the IPC stream.", "pkt := try conn.read_bytes(256)"},
                {"Conn.read_exact", "fn (mut c: Conn) read_exact(exact_bytes: usize) -> []byte!", "c.read_exact(exact_bytes)", "Reads exactly `exact_bytes` from the IPC stream or fails on premature EOF.", "hdr := try conn.read_exact(8)"},
                {"Conn.read_text", "fn (mut c: Conn) read_text(max_bytes: usize = 4096) -> str!", "c.read_text(max_bytes)", "Reads up to `max_bytes` from the IPC stream as a UTF-8 string.", "msg := try conn.read_text(64)"},
                {"Conn.read_bytes_until", "fn (mut c: Conn) read_bytes_until(delim: byte, max_bytes: usize = 65536) -> []byte!", "c.read_bytes_until(delim, max_bytes)", "Reads bytes up to and including `delim` (or `max_bytes`).", "frame := try conn.read_bytes_until(byte(0))"},
                {"Conn.read_text_until", "fn (mut c: Conn) read_text_until(delim: str, max_bytes: usize = 65536) -> str!", "c.read_text_until(delim, max_bytes)", "Reads text up to and including `delim` (or `max_bytes`).", "msg := try conn.read_text_until(\"\\n\")"},
                {"Conn.read_line", "fn (mut c: Conn) read_line(max_bytes: usize = 65536) -> str?", "c.read_line(max_bytes)", "Reads the next line from the IPC stream (stripping `\\r\\n` / `\\n`), or `none` on EOF.", "line := conn.read_line() or { return }"},
                {"Conn.peer_credentials", "fn (c: Conn) peer_credentials() -> PeerCred!", "c.peer_credentials()", "Queries OS-authenticated peer credentials (`pid`, `same_user`, `uid`).", "cred := try conn.peer_credentials()"},
                {"Conn.close", "fn (mut c: Conn) close() -> void", "c.close()", "Closes the IPC stream connection.", "conn.close()"}
            }
        },
        {
            "core:net/tls", "tls", "TLS 1.2 / 1.3 & X.509 Certificate Engine", "(OpenSSL dynamic bridge)",
            "Zero-build-flag TLS 1.2/1.3 client/server encryption, SNI hostname negotiation, X.509 peer certificate verification, PEM certificate loading, and in-memory self-signed certificate generation.",
            {
                {"available", "fn available() -> bool", "cfire::tls::available()", "Returns `true` if the OpenSSL (`libssl` / `libcrypto`) runtime bridge is available.", "if tls.available() { ... }"},
                {"generate_self_signed_pem", "fn generate_self_signed_pem(common_name: str = \"localhost\", days: i32 = 365) -> CertKeyPair!", "cfire::tls::generate_self_signed_pem(common_name, days)", "Generates an in-memory RSA-2048 X.509v3 self-signed certificate and private key in PEM format.", "pair := try tls.generate_self_signed_pem(\"localhost\")"},
                {"wrap_client", "fn wrap_client(mut conn: TcpConn, server_name: str = \"\", verify_peer: bool = true, ca_file: str = \"\") -> void!", "cfire::tls::wrap_client(conn, server_name, verify_peer, ca_file)", "Upgrades an open `TcpConn` to a client TLS session with SNI and optional X.509 certificate verification.", "try tls.wrap_client(mut conn, \"example.com\", true)"},
                {"connect", "fn connect(host: str, port: u16 = 443, verify_peer: bool = true, ca_file: str = \"\") -> TcpConn!", "cfire::tls::connect(host, port, verify_peer, ca_file)", "Connects a TCP socket to `host:port` and completes a TLS client handshake.", "mut c := try tls.connect(\"example.com\", 443)", {},
                    "Uses SNI matching `host`; validates certificate chain and SAN/CN unless `verify_peer: false`.",
                    {
                        {"host", "str", "", "Remote hostname (used for TCP resolution, SNI, and hostname verification)."},
                        {"port", "u16", "443", "Destination TLS TCP port."},
                        {"verify_peer", "bool", "true", "Enforces peer X.509 trust chain + hostname verification."},
                        {"ca_file", "str", "\"\"", "Optional path to a PEM CA bundle overriding the OS trust store."},
                    }},
                {"ServerContext.from_files", "fn ServerContext.from_files(cert_file: str, key_file: str) -> ServerContext!", "cfire::tls::ServerContext::from_files(cert_file, key_file)", "Creates a TLS server context from X.509 certificate chain and private key PEM files on disk.", "ctx := try tls.ServerContext.from_files(\"cert.pem\", \"key.pem\")"},
                {"ServerContext.from_pem", "fn ServerContext.from_pem(cert_pem: str, key_pem: str) -> ServerContext!", "cfire::tls::ServerContext::from_pem(cert_pem, key_pem)", "Creates a TLS server context directly from in-memory certificate and private key PEM strings.", "ctx := try tls.ServerContext.from_pem(pair.cert_pem, pair.key_pem)"},
                {"ServerContext.wrap_server", "fn (ctx: ServerContext) wrap_server(mut conn: TcpConn) -> void!", "ctx.wrap_server(conn)", "Performs a server-side TLS handshake (`SSL_accept`) on an accepted `TcpConn`.", "try ctx.wrap_server(mut conn)"}
            }
        },
        {
            "core:net/url", "url", "RFC 3986 URL Parsing & URL Encoding", "(header-only)",
            "RFC 3986 URL parsing with component extraction (scheme, host, port, path, query, fragment), form-urlencoded query parameter maps, and percent encoding/decoding.",
            {
                {"parse", "fn parse(raw: str) -> Url!", "cfire::url::parse(raw)", "Parses an RFC 3986 URL string into component fields and query parameters (`https` and `wss` default to port 443).", "u := try url.parse(\"wss://stream.example.com/ws?q=1\")"},
                {"encode", "fn encode(s: str) -> str", "cfire::url::encode(s)", "Percent-encodes a string for safe use in URL path or query strings.", "enc := url.encode(\"hello world!\")"},
                {"decode", "fn decode(s: str) -> str", "cfire::url::decode(s)", "Decodes a percent-encoded URL string.", "dec := url.decode(enc)"}
            }
        },
        {
            "core:net/websocket", "websocket", "RFC 6455 High-Level WebSockets & WSS Client & Server", "(POSIX sockets + TLS)",
            "RFC 6455 full-duplex `ws://` and `wss://` WebSocket client (`connect`, with `verify_peer: false` for self-signed certificates), standalone server (`make(websocket.Server, port)`, `tls: websocket.TlsConfig{...}` for `wss://`), and connection upgrade handler (`upgrade`) with automated framing, client masking, and Ping/Pong management.",
            {
                {"connect", "fn connect(url: str, verify_peer: bool = true) -> Conn!", "cfire::websocket::connect(url, verify_peer)", "Establishes a `ws://` or `wss://` WebSocket connection and completes the RFC 6455 handshake.", "mut ws := try websocket.connect(\"ws://127.0.0.1:8080/ws\")"},
                {"TlsConfig", "type TlsConfig struct { cert_file: str, key_file: str, cert_pem: str, key_pem: str }", "cfire::http::TlsConfig", "Server certificate for `make(websocket.Server, port, tls: ...)`; the same type as `http.TlsConfig`.", "tls: websocket.TlsConfig{cert_file: \"cert.pem\", key_file: \"key.pem\"}"},
                {"Server.make", "fn make(port: u16 = 0, tls: TlsConfig = {}, host: str = \"0.0.0.0\") -> Server!", "cfire::websocket::make_server(port, tls, host)", "`make(websocket.Server, port)` creates a standalone WebSocket server listening on `host:port` (`0` picks an ephemeral port); add `tls: websocket.TlsConfig{...}` for `wss://`, and `host: \"127.0.0.1\"` for loopback-only.", "mut srv := try make(websocket.Server, 9001, host: \"127.0.0.1\")"},
                {"upgrade", "fn upgrade(req: Request, mut conn: TcpConn) -> Conn!", "cfire::websocket::upgrade(req, conn)", "Upgrades an incoming HTTP or HTTPS connection to a WebSocket connection.", "mut ws := try websocket.upgrade(req, mut conn)"},
                {"pair", "fn pair() -> (Conn, Conn)!", "cfire::websocket::pair()", "Creates an in-process full-duplex WebSocket client/server loopback pair.", "mut (client, server) := try websocket.pair()"},
                {"Conn.send_text", "fn (mut ws: Conn) send_text(msg: str) -> void!", "ws.send_text(msg)", "Sends a UTF-8 text frame to the peer (masked if client).", "try ws.send_text(\"hello world\")"},
                {"Conn.send_binary", "fn (mut ws: Conn) send_binary(data: []byte) -> void!", "ws.send_binary(data)", "Sends a binary data frame to the peer (masked if client).", "try ws.send_binary(payload)"},
                {"Conn.recv_text", "fn (mut ws: Conn) recv_text() -> str!", "ws.recv_text()", "Receives the next text frame from the peer, automatically responding to Ping frames with Pong.", "msg := try ws.recv_text()"},
                {"Conn.recv_binary", "fn (mut ws: Conn) recv_binary() -> []byte!", "ws.recv_binary()", "Receives the next binary frame from the peer.", "bytes := try ws.recv_binary()"},
                {"Conn.ping", "fn (mut ws: Conn) ping(payload: str = \"\") -> void!", "ws.ping(payload)", "Sends a Ping control frame to check peer liveness.", "try ws.ping(\"heartbeat\")"},
                {"Conn.set_timeout_ms", "fn (mut ws: Conn) set_timeout_ms(ms: i32) -> void", "ws.set_timeout_ms(ms)", "Sets read/write socket timeout in milliseconds (`0` for blocking).", "ws.set_timeout_ms(10000)"},
                {"Conn.close", "fn (mut ws: Conn) close(code: u16 = 1000, reason: str = \"\")", "ws.close(code, reason)", "Initiates a clean RFC 6455 closure handshake and closes the socket.", "ws.close()"},
                {"Conn.is_open", "fn (ws: Conn) is_open() -> bool", "ws.is_open()", "Returns true if the WebSocket connection is open.", "if ws.is_open() { ... }"},
                {"Server.accept", "fn (mut s: Server) accept() -> Conn!", "s.accept()", "Accepts one incoming connection, completes the TLS and RFC 6455 upgrade handshake, and returns a `Conn`.", "mut ws := try srv.accept()"},
                {"ServerLimits", "type ServerLimits struct { max_websockets: usize = 1024, header_timeout_ms: i32 = 10000, max_frame_size: usize = 16777216 }", "cfire::websocket::ServerLimits", "Limits for `websocket.Server`: open sessions (over `max_websockets` a client gets 503), the deadline for the TLS handshake and upgrade request, and the largest accepted frame. Omitted or 0 fields keep their defaults.", "srv.set_limits(websocket.ServerLimits{max_websockets: 64})"},
                {"Server.set_limits", "fn (mut s: Server) set_limits(limits: ServerLimits)", "s.set_limits(limits)", "Replaces the server's limits: `websocket.ServerLimits{max_websockets, header_timeout_ms, max_frame_size}`; call it before serving.", "srv.set_limits(websocket.ServerLimits{max_websockets: 64})"},
                {"Server.port", "fn (s: Server) port() -> u16", "s.port()", "Returns the bound TCP port (useful when binding ephemeral port `0`).", "port := srv.port()"},
                {"Server.is_tls", "fn (s: Server) is_tls() -> bool", "s.is_tls()", "Returns `true` if TLS is active on the WebSocket server.", "if srv.is_tls() { ... }"},
                {"Server.enable_tls_files", "fn (mut s: Server) enable_tls_files(cert_file: str, key_file: str) -> void!", "s.enable_tls_files(cert_file, key_file)", "Configures TLS on the server from PEM certificate and private key files.", "try srv.enable_tls_files(\"cert.pem\", \"key.pem\")"},
                {"Server.enable_tls_pem", "fn (mut s: Server) enable_tls_pem(cert_pem: str, key_pem: str) -> void!", "s.enable_tls_pem(cert_pem, key_pem)", "Configures TLS on the server from in-memory PEM strings.", "try srv.enable_tls_pem(pair.cert_pem, pair.key_pem)"},
                {"Server.sessions", "fn (s: Server) sessions() -> usize", "s.sessions()", "Returns the count of currently open WebSocket sessions.", "n := srv.sessions()"},
                {"Server.serve_once", "fn (mut s: Server) serve_once(handler: fn(mut Conn) -> void) -> void", "s.serve_once(handler)", "Accepts and serves a single WebSocket connection with `handler`, on the calling thread.", "srv.serve_once(|mut ws| { ... })"},
                {"Server.listen_and_serve", "fn (mut s: Server) listen_and_serve(handler: fn(mut Conn) -> void) -> void", "s.listen_and_serve(handler)", "Runs a blocking accept loop; each connection is upgraded and served on its own session thread, so `handler` runs concurrently for several clients and state it shares must be synchronized. Over `max_websockets` open sessions a client gets 503.", "srv.listen_and_serve(|mut ws| { ... })"},
                {"Server.serve_in_background", "fn (mut s: Server) serve_in_background(handler: fn(mut Conn) -> void) -> void", "s.serve_in_background(handler)", "Starts the accept loop on a background thread; like `listen_and_serve`, each connection gets its own session thread and `handler` runs concurrently.", "srv.serve_in_background(|mut ws| { ... })"},
                {"Server.stop", "fn (mut s: Server) stop() -> void", "s.stop()", "Stops the accept loop, shuts the open sessions down and waits for their handlers to return.", "srv.stop()"}
            }
        },
        {
            "core:os", "os", "Environment, App Directories, Terminal, Pipes, URLs & Subprocesses", "(header-only; -lshell32 -lole32 on Windows, -lobjc UIKit on iOS)",
            "Process environment inspection, working directory and persistent OS app directory queries (`data_dir`, `cache_dir`, `documents_dir`), safe external URL launching (`open_url`), standard stream handles (`os.stdin()`, `os.stdout()`, `os.stderr()`), RAII pipes (`os.pipe()`), raw terminal control (`is_tty`, `term_size`, `make(os.RawTerminal)`, `on_signal`), and subprocess execution (`command`, `exec_output`).",
            {
                {"args", "fn args() -> []str", "cfire::os::args()", "Returns the command-line arguments passed to the current process.", "argv := os.args()"},
                {"exit", "fn exit(code: i32)", "cfire::os::exit(code)", "Terminates the current process immediately with status `code`.", "os.exit(1)"},
                {"getenv", "fn getenv(key: str) -> str?", "cfire::os::getenv(key)", "Reads environment variable `key`, returning `none` if unset.", "mode := os.getenv(\"ENV\") or \"dev\""},
                {"setenv", "fn setenv(key: str, value: str)", "cfire::os::setenv(key, value)", "Sets environment variable `key` to `value` in the current process.", "os.setenv(\"MODE\", \"prod\")"},
                {"cwd", "fn cwd() -> str", "cfire::os::cwd()", "Returns the current working directory path.", "dir := os.cwd()"},
                {"chdir", "fn chdir(path: str) -> void!", "cfire::os::chdir(path)", "Changes the process current working directory to `path`.", "try os.chdir(\"/tmp\")"},
                {"name", "fn name() -> str", "cfire::os::name()", "Returns the host operating system name (`\"macos\"`, `\"linux\"`, `\"windows\"`, `\"ios\"`, `\"wasm\"`).", "sys := os.name()"},
                {"arch", "fn arch() -> str", "cfire::os::arch()", "Returns the host CPU architecture (`\"arm64\"`, `\"x86_64\"`, `\"wasm32\"`, etc.).", "cpu := os.arch()"},
                {"preferred_languages", "fn preferred_languages() -> []str", "cfire::os::preferred_languages()", "Returns the user's ordered OS preferred UI locale/language tags (`\"en-US\"`, etc.).", "langs := os.preferred_languages()"},
                {"data_dir", "fn data_dir(app: str = \"\") -> str!", "cfire::os::data_dir(app)", "Returns (and creates with `0700` permissions if missing) the OS-standard persistent application data directory (`Application Support` on Apple, `XDG_DATA_HOME` on Linux, `FOLDERID_RoamingAppData` on Windows).", "dir := try os.data_dir(\"myapp\")"},
                {"cache_dir", "fn cache_dir(app: str = \"\") -> str!", "cfire::os::cache_dir(app)", "Returns (and creates with `0700` permissions if missing) the OS-standard cache directory (`Library/Caches` on Apple, `XDG_CACHE_HOME` on Linux, `FOLDERID_LocalAppData\\\\Cache` on Windows).", "dir := try os.cache_dir(\"myapp\")"},
                {"documents_dir", "fn documents_dir() -> str!", "cfire::os::documents_dir()", "Returns (and creates with `0700` permissions if missing) the user's OS-standard Documents directory (`~/Documents` on Apple, `XDG_DOCUMENTS_DIR` on Linux, `FOLDERID_Documents` on Windows).", "docs := try os.documents_dir()"},
                {"resource_dir", "fn resource_dir() -> str!", "cfire::os::resource_dir()", "Returns the directory containing bundled read-only resources (iOS `.app/`, macOS `Contents/Resources`, exe dir on Linux/Windows, `/` on WASM, fallback `os.cwd()`).", "res := try os.resource_dir()"},
                {"app_version", "fn app_version() -> str", "cfire::os::app_version()", "Returns the `Version` declared in `build.cf` (or `\"0.0.0\"` if unset).", "ver := os.app_version()"},
                {"app_build", "fn app_build() -> str", "cfire::os::app_build()", "Returns the `BuildNumber` declared in `build.cf` (or `\"0\"` if unset).", "bld := os.app_build()"},
                {"open_url", "fn open_url(url: str) -> void!", "cfire::os::open_url(url)", "Opens a validated external URL (`http://`, `https://`, `mailto:`, `tel:`, or custom schemes; rejects `file:` / `javascript:` schemes and control characters) via the OS handler without shell interpretation.", "try os.open_url(\"https://cfire.memo.engineer\")"},
                {"getpid", "fn getpid() -> i64", "cfire::os::getpid()", "Returns the process ID (PID) of the current process.", "pid := os.getpid()"},
                {"stdin", "fn stdin() -> File", "cfire::os::stdin_file()", "Returns a non-owning `fs.File` stream handle wrapping standard input (FD 0).", "line := os.stdin().read_line() or { return }"},
                {"stdout", "fn stdout() -> File", "cfire::os::stdout_file()", "Returns a non-owning `fs.File` stream handle wrapping standard output (FD 1).", "_ = try os.stdout().write_text(\"ok\\n\")"},
                {"stderr", "fn stderr() -> File", "cfire::os::stderr_file()", "Returns a non-owning `fs.File` stream handle wrapping standard error (FD 2).", "_ = try os.stderr().write_text(\"warn\\n\")"},
                {"pipe", "fn pipe() -> (File, File)!", "cfire::os::pipe()", "Creates an OS pipe returning an owning `(reader, writer)` tuple of `fs.File` handles with `FD_CLOEXEC` enabled.", "(mut r, mut w) := try os.pipe()"},
                {"is_tty", "fn is_tty() -> bool", "cfire::os::is_tty()", "Returns `true` if standard input refers to an interactive terminal (or call `.is_tty()` on any `fs.File`).", "if os.is_tty() { ... }"},
                {"term_size", "fn term_size() -> TermSize", "cfire::os::term_size()", "Queries terminal dimensions (`cols`, `rows`) via `TIOCGWINSZ`, defaulting to 80x24 if not a TTY.", "sz := os.term_size()"},
                {"RawTerminal.make", "fn make() -> RawTerminal!", "cfire::os::make_raw()", "`make(os.RawTerminal)` puts standard input into raw terminal mode (`cfmakeraw`) and returns an RAII guard that restores `termios` when it goes out of scope.", "raw := try make(os.RawTerminal)"},
                {"on_signal", "fn on_signal(sig: i32, handler: fn(i32))", "cfire::os::on_signal(sig, handler)", "Registers a callback handler for signal `sig` (dispatched outside signal-handler context via an async-signal-safe pipe/event wakeup).", "os.on_signal(28, |sig| { println(\"resized: {}\", sig) })"},
                {"exec_output", "fn exec_output(cmd: str) -> str!", "cfire::os::exec_output(cmd)", "Executes a shell command via `popen` and returns its captured stdout.", "out := try os.exec_output(\"uname -s\")"},
                {"exec", "fn exec(cmd: str) -> str!", "cfire::os::exec_output(cmd)", "Executes a shell command via `popen` and returns its captured stdout.", "out := try os.exec(\"uname -s\")"},
                {"command", "fn command(binary: str, args: []str = [], cwd: str = \"\", timeout_ms: i64 = 0) -> ExecResult!", "cfire::os::command(binary, args, cwd, timeout_ms)", "Spawns a subprocess with explicit argument list, optional working directory `cwd`, and optional `timeout_ms` deadline (`0` disables) with zero shell injection risk, capturing stdout/stderr.", "res := try os.command(\"git\", [\"status\"], timeout_ms: 5000)", {},
                    "Spawns `binary` directly without `/bin/sh` (`posix_spawnp`/`CreateProcessW`); kills child cleanly on `timeout_ms` expiry.",
                    {
                        {"binary", "str", "", "Executable name (resolved via `PATH`) or path to spawn directly without a shell."},
                        {"args", "[]str", "[]", "Argument list passed verbatim as `argv[1..]`."},
                        {"cwd", "str", "\"\"", "Optional working directory for the child process (`\"\"` inherits parent cwd)."},
                        {"timeout_ms", "i64", "0", "Deadline in milliseconds before terminating the child (`0` disables timeout)."},
                    }}
            }
        },
        {
            "core:rand", "rand", "Thread-Local MT19937_64 & CSPRNG Generator", "(header-only)",
            "Fast, thread-safe pseudo-random and OS-entropy CSPRNG random generation.",
            {
                {"u64", "fn u64() -> u64", "cfire::rand::u64()", "Generates a random 64-bit unsigned integer.", "id := rand.u64()", {},
                    "Thread-local PRNG (`mt19937_64`); fast and lock-free, NOT cryptographically secure (use `rand.bytes` or `sha256.random_bytes` for keys/tokens)."},
                {"range_i64", "fn range_i64(min_incl: i64, max_incl: i64) -> i64", "cfire::rand::range_i64(min_incl, max_incl)", "Generates a uniform integer in `[min_incl, max_incl]`.", "n := rand.range_i64(1, 10)", {},
                    "Thread-local unbiased uniform distribution (`[min_incl, max_incl]` inclusive)."},
                {"f64_unit", "fn f64_unit() -> f64", "cfire::rand::f64_unit()", "Generates a uniform `f64` in `[0.0, 1.0)`.", "p := rand.f64_unit()", {},
                    "Thread-local PRNG; result always satisfies `0.0 <= p && p < 1.0`."},
                {"bytes", "fn bytes(n: usize) -> []byte", "cfire::rand::bytes(n)", "Generates `n` cryptographically secure random bytes from OS entropy.", "buf := rand.bytes(32)", {},
                    "Backed by OS CSPRNG (`arc4random_buf` / `getrandom` / `BCryptGenRandom`); safe for nonces, salts, and session keys."},
                {"seeded", "fn seeded(seed: u64) -> Rng", "cfire::rand::seeded(seed)", "Creates a deterministic SplitMix64 `Rng` seeded with `seed`.", "mut rng := rand.seeded(42)"},
                {"Rng.u64", "fn (mut r: Rng) u64() -> u64", "r.u64()", "Advances the SplitMix64 generator and returns the next 64-bit unsigned integer.", "x := rng.u64()"},
                {"Rng.range_i64", "fn (mut r: Rng) range_i64(min_incl: i64, max_incl: i64) -> i64", "r.range_i64(min_incl, max_incl)", "Returns an unbiased deterministic integer in `[min_incl, max_incl]`.", "n := rng.range_i64(0, 9)"},
                {"Rng.f64_unit", "fn (mut r: Rng) f64_unit() -> f64", "r.f64_unit()", "Returns a deterministic uniform `f64` in `[0.0, 1.0)`.", "p := rng.f64_unit()"},
                {"Rng.f32_unit", "fn (mut r: Rng) f32_unit() -> f32", "r.f32_unit()", "Returns a deterministic uniform `f32` in `[0.0, 1.0)`.", "p := rng.f32_unit()"},
                {"Rng.bool_with", "fn (mut r: Rng) bool_with(p: f64) -> bool", "r.bool_with(p)", "Returns `true` with probability `p` using the deterministic `Rng`.", "if rng.bool_with(0.5) { ... }"}
            }
        },
        {
            "core:regex", "regex", "ECMAScript Regular Expressions", "(header-only)",
            "Pattern matching, group extraction, and text substitution backed by C++23 `<regex>`.",
            {
                {"compile", "fn compile(pattern: str) -> Regex!", "cfire::regex::compile(pattern)", "Compiles an ECMAScript regex pattern into a reusable Regex object.", "re := try regex.compile(\"\\\\d+\")"},
                {"is_match", "fn is_match(pattern: str, text: str) -> bool!", "cfire::regex::is_match(pattern, text)", "Tests whether a regex pattern matches text.", "ok := try regex.is_match(\"^[a-z]+$\", s)"},
{"find", "fn find(pattern: str, text: str) -> str?!", "cfire::regex::find(pattern, text)", "Returns the first match of `pattern` in `text`, or `none`; an invalid pattern is an error.", "word := try regex.find(\"[a-z]+\", s) or { return }"},
                {"find_all", "fn find_all(pattern: str, text: str) -> []str!", "cfire::regex::find_all(pattern, text)", "Returns every non-overlapping match of `pattern` in `text`.", "nums := try regex.find_all(\"[0-9]+\", line)"},
                                {"replace_all", "fn replace_all(pattern: str, text: str, repl: str) -> str!", "cfire::regex::replace_all(pattern, text, repl)", "Replaces all occurrences matching pattern with repl.", "res := try regex.replace_all(\"\\s+\", s, \" \")"},
                {"Regex.is_match", "fn (r: Regex) is_match(text: str) -> bool", "r.is_match(text)", "Tests whether the compiled pattern matches anywhere in `text`.", "if re.is_match(line) { ... }"},
                {"Regex.find", "fn (r: Regex) find(text: str) -> str?", "r.find(text)", "Returns the first match in `text`, or `none`.", "m := re.find(line) or { continue }"},
                {"Regex.find_all", "fn (r: Regex) find_all(text: str) -> []str", "r.find_all(text)", "Returns every non-overlapping match in `text`.", "nums := re.find_all(line)"},
                {"Regex.replace_all", "fn (r: Regex) replace_all(text: str, repl: str) -> str", "r.replace_all(text, repl)", "Replaces every match in `text` with `repl` (`$1` refers to a group).", "clean := re.replace_all(s, \" \")"},
                {"Regex.pattern", "fn (r: Regex) pattern() -> str", "r.pattern()", "Returns the source pattern.", "println(re.pattern())"}
            }
        },
        {
            "core:sync", "sync", "Thread-Safe Typed Channels & Mutexes", "(header-only)",
            "Go-style typed MPSC/MPMC channels (`Channel[T]`) with non-blocking and timeout receives, plus movable mutual exclusion locks (`Mutex`).",
            {
                {"Channel.make", "fn make[T](capacity: usize = 0) -> Channel[T]", "cfire::sync::make_channel<T>(capacity)", "`make(sync.Channel[T], capacity)` creates a shared, thread-safe channel of element type `T` (`0` = unbuffered).", "ch := make(sync.Channel[i32], 8)", {},
                    "Reference-counted shared handle safe across threads and async tasks.",
                    {{"capacity", "usize", "0", "Bounded ring buffer size (`0` = unbuffered/unbounded MPMC rendezvous channel capacity semantics)."}}},
                {"Mutex.make", "fn make[T](initial: T) -> Mutex[T]", "cfire::sync::make_mutex<T>(initial)", "`make(sync.Mutex[T], initial)` creates a mutex protecting a value of type `T`; `make(sync.Mutex[void])` is a pure lock.", "mu := make(sync.Mutex[i64], 0)"},
                {"Atomic.make", "fn make[T](initial: T) -> Atomic[T]", "cfire::sync::make_atomic<T>(initial)", "`make(sync.Atomic[T], initial)` creates an atomic variable holding `initial`.", "hits := make(sync.Atomic[i64], 0)"},
                {"Channel.send", "fn (ch: Channel[T]) send(val: T)", "ch.send(val)", "Sends a value into the channel and wakes one waiting receiver.", "ch.send(42)", {},
                    "Thread-safe FIFO send; blocks on unbuffered/full bounded channels until space opens or channel closes."},
                {"Channel.recv", "fn (ch: Channel[T]) recv() -> T?", "ch.recv()", "Blocks until a value is available or returns `none` if the channel is closed and empty.", "v := ch.recv() or 0", {},
                    "Thread-safe FIFO receive; drains all buffered items before returning `none` after `close()`."},
                {"Channel.try_recv", "fn (ch: Channel[T]) try_recv() -> T?", "ch.try_recv()", "Attempts a non-blocking receive from the channel, returning `none` immediately if the queue is empty.", "v := ch.try_recv() or { return }", {},
                    "O(1) non-blocking lock acquisition; never suspends calling task."},
                {"Channel.recv_timeout", "fn (ch: Channel[T]) recv_timeout(timeout_ms: i64) -> T?", "ch.recv_timeout(timeout_ms)", "Waits up to `timeout_ms` milliseconds for a value from the channel, returning `none` on timeout or closed empty channel.", "v := ch.recv_timeout(50) or { return }", {},
                    "Bounded wait using condition variable; returns `none` immediately on closed empty channel."},
                {"Channel.recv_ctx", "fn (ch: Channel[T]) recv_ctx(ctx: context.Context) -> T!", "ch.recv_ctx(ctx)", "Receives from the channel or aborts immediately with an error if `ctx` is cancelled.", "v := try ch.recv_ctx(ctx)", {},
                    "Wakes on either incoming message or context cancellation/deadline; returns `Error` when `ctx` cancels or channel closes empty."},
                {"Channel.length", "fn (ch: Channel[T]) length() -> i64", "ch.length()", "Returns the number of buffered items currently queued in the channel.", "n := ch.length()", {},
                    "Synchronized O(1) snapshot count of queued items."},
                {"Channel.close", "fn (mut ch: Channel[T]) close()", "ch.close()", "Closes the channel and wakes all waiting receivers.", "ch.close()", {},
                    "Idempotent; wakes all blocked receivers and causes subsequent empty reads to yield `none`."},
                {"Mutex", "type Mutex[T] struct", "cfire::sync::MutexT<T>", "Mutual exclusion: `Mutex[T]` protects a value of type `T`; `Mutex[void]` is a pure lock. Copies share the same lock.", "mu := make(sync.Mutex[i64], 0)"},
                {"Mutex.lock", "fn (m: Mutex[T]) lock() -> MutexGuard[T]", "m.lock()", "`Mutex[T]`: blocks, then returns a guard that gives access to the value and unlocks when it goes out of scope. `Mutex[void]`: acquires the lock; pair it with `unlock()`.", "mut g := mu.lock()"},
                {"Mutex.unlock", "fn (m: Mutex[void]) unlock()", "m.unlock()", "Releases a `Mutex[void]` acquired with `lock()`.", "lk.unlock()"},
                {"Mutex.try_lock", "fn (m: Mutex[T]) try_lock() -> MutexGuard[T]?", "m.try_lock()", "Non-blocking `lock()`: `none` (`false` for `Mutex[void]`) when another task holds the lock.", "if g := mu.try_lock() { ... }"},
                {"Mutex.with_lock", "fn (m: Mutex[T]) with_lock(f: fn(mut T) -> R) -> R", "m.with_lock(f)", "Runs `f` with the protected value while holding the lock (`fn() -> R` for `Mutex[void]`) and unlocks when it returns.", "n := mu.with_lock(|mut v| { v += 1; return v })"},
                {"Mutex.get", "fn (m: Mutex[T]) get() -> T", "m.get()", "Copy of the protected value, read under the lock.", "total := mu.get()"},
                {"Mutex.set", "fn (m: Mutex[T]) set(v: T)", "m.set(v)", "Replaces the protected value under the lock.", "mu.set(0)"},
                {"Atomic", "type Atomic[T] struct", "cfire::sync::Atomic<T>", "Atomic variable.", "hits := make(sync.Atomic[i64], 0)"},
                {"Atomic.load", "fn (a: Atomic[T]) load() -> T", "a.load()", "Loads the atomic value.", "v := a.load()"},
                {"Atomic.store", "fn (a: Atomic[T]) store(val: T)", "a.store(val)", "Stores a value into the atomic.", "a.store(10)"},
                {"Atomic.add", "fn (a: Atomic[T]) add(delta: T) -> T", "a.add(delta)", "Adds delta to atomic value.", "a.add(1)"},
                {"Atomic.sub", "fn (a: Atomic[T]) sub(delta: T) -> T", "a.sub(delta)", "Subtracts delta from atomic value.", "a.sub(1)"}
            }
        },
        {
            "core:sync/context", "context", "Cancellation Tokens & Deadline Contexts", "(header-only)",
            "Structured concurrency cancellation token and deadline propagation hierarchy (`core:sync/context`).",
            {
                {"background", "fn background() -> Context", "cfire::context::background()", "Returns an empty, root non-cancellable Context.", "ctx := context.background()"},
                {"with_cancel", "fn with_cancel(parent: Context) -> (Context, fn(reason: str = \"\"))", "cfire::context::with_cancel(parent)", "Derives a child Context and a cancellation handle function from a parent Context.", "(ctx, cancel) := context.with_cancel(parent)"},
                {"with_timeout", "fn with_timeout(parent: Context, ms: i64) -> (Context, fn(reason: str = \"\"))", "cfire::context::with_timeout(parent, ms)", "Derives a child Context with an automatic millisecond deadline.", "(ctx, cancel) := context.with_timeout(parent, 250)"},
                {"Context.is_cancelled", "fn (ctx: Context) is_cancelled() -> bool", "ctx.is_cancelled()", "Returns true if the Context has been cancelled or timed out.", "if ctx.is_cancelled() { return }"},
                {"Context.done", "fn (ctx: Context) done() -> bool", "ctx.done()", "Synonym for `is_cancelled()`.", "if ctx.done() { return }"},
                {"Context.reason", "fn (ctx: Context) reason() -> str", "ctx.reason()", "Returns the cancellation reason string.", "msg := ctx.reason()"},
                {"Context.wait", "fn (ctx: Context) wait()", "ctx.wait()", "Blocks until the Context is cancelled or its deadline expires.", "ctx.wait()"},
                {"Context.wait_for", "fn (ctx: Context) wait_for(ms: i64) -> bool", "ctx.wait_for(ms)", "Blocks up to `ms` milliseconds or until the Context is cancelled; returns true if cancelled.", "cancelled := ctx.wait_for(100)"}
            }
        },
        {
            "core:time", "time", "Time, Calendar Dates, Durations & RFC 3339 Formatting", "(header-only)",
            "High-resolution monotonic timing, duration arithmetic, and RFC 3339 / ISO 8601 formatting backed by `std::chrono`.",
            {
                {"now_ms", "fn now_ms() -> i64", "cfire::time::now_ms()", "Returns monotonic milliseconds from `std::chrono::steady_clock`.", "t0 := time.now_ms()", {},
                    "Monotonic (never jumps backwards on NTP/wall-clock changes); suitable for timeouts and elapsed measurements."},
                {"now_us", "fn now_us() -> i64", "cfire::time::now_us()", "Returns monotonic microseconds from `std::chrono::steady_clock`.", "us0 := time.now_us()"},
                {"from_ymd", "fn from_ymd(year: i32, month: i32, day: i32) -> Time!", "cfire::time::from_ymd(year, month, day)", "Constructs a UTC midnight `Time` from a validated calendar date `(year, month, day)`.", "d := try time.from_ymd(2026, 12, 12)"},
                {"unix_seconds", "fn unix_seconds() -> i64", "cfire::time::unix_seconds()", "Returns current UTC Unix timestamp in seconds.", "ts := time.unix_seconds()"},
                {"sleep_ms", "fn sleep_ms(ms: i64)", "cfire::time::sleep_ms(ms)", "Sleeps the current thread for `ms` milliseconds.", "time.sleep_ms(10)"},
                {"sleep_ctx", "fn sleep_ctx(ctx: context.Context, ms: i64) -> bool", "cfire::time::sleep_ctx(ctx, ms)", "Sleeps the current thread for `ms` or until `ctx` is cancelled; returns true if completed without cancellation.", "ok := time.sleep_ctx(ctx, 50)"},
                {"now", "fn now() -> Time", "cfire::time::now()", "Returns current wall clock `Time` instant.", "t := time.now()"},
                {"unix", "fn unix(sec: i64, nsec: i64 = 0) -> Time", "cfire::time::unix(sec, nsec)", "Constructs a `Time` instant from Unix seconds and nanoseconds.", "t := time.unix(1700000000)"},
                {"parse_rfc3339", "fn parse_rfc3339(s: str) -> Time!", "cfire::time::parse_rfc3339(s)", "Parses an RFC 3339 / ISO 8601 timestamp string into a `Time` instant.", "t := try time.parse_rfc3339(\"2026-10-18T12:00:00Z\")"},
                {"duration_seconds", "fn duration_seconds(s: i64) -> Duration", "cfire::time::duration_seconds(s)", "Constructs a typed `Duration` representing `s` seconds.", "d := time.duration_seconds(5)"},
                {"duration_millis", "fn duration_millis(ms: i64) -> Duration", "cfire::time::duration_millis(ms)", "Constructs a typed `Duration` representing `ms` milliseconds.", "d := time.duration_millis(250)"},
                {"duration_nanos", "fn duration_nanos(n: i64) -> Duration", "cfire::time::duration_nanos(n)", "Constructs a Duration from nanoseconds.", "d := time.duration_nanos(1000)"},
                {"duration_micros", "fn duration_micros(us: i64) -> Duration", "cfire::time::duration_micros(us)", "Constructs a Duration from microseconds.", "d := time.duration_micros(500)"},
                {"duration_minutes", "fn duration_minutes(m: i64) -> Duration", "cfire::time::duration_minutes(m)", "Constructs a Duration from minutes.", "d := time.duration_minutes(5)"},
                {"duration_hours", "fn duration_hours(h: i64) -> Duration", "cfire::time::duration_hours(h)", "Constructs a Duration from hours.", "d := time.duration_hours(2)"},
                {"from_unix_seconds", "fn from_unix_seconds(sec: i64) -> Time", "cfire::time::from_unix_seconds(sec)", "Constructs a Time instant from Unix epoch seconds.", "t := time.from_unix_seconds(1700000000)"},
                {"sleep", "fn sleep(d: Duration)", "cfire::time::sleep(d)", "Sleeps the current thread for duration `d`.", "time.sleep(time.duration_millis(50))"},
                {"Time.utc", "fn (t: Time) utc() -> Time", "t.utc()", "Returns the same instant formatted with UTC (`+00:00` / `Z`).", "u := t.utc()"},
                {"Time.local", "fn (t: Time) local() -> Time", "t.local()", "Returns the same instant tagged with the host's local timezone offset for display.", "loc := t.local()"},
                {"Time.format_rfc3339", "fn (t: Time) format_rfc3339() -> str", "t.format_rfc3339()", "Formats `t` as RFC 3339 (`...Z` for UTC, `...+HH:MM`/`-HH:MM` when localized).", "s := t.local().format_rfc3339()"},
                {"Time.format", "fn (t: Time) format(pattern: str) -> str", "t.format(pattern)", "Formats `t` using `%Y`, `%m`, `%d`, `%H`, `%M`, `%S`, `%z`, `%:z`, `%Z`, `%a`/`%A`, `%b`/`%B`, `%%` (CRT-safe).", "s := t.local().format(\"%Y-%m-%d %H:%M:%S\")"},
                {"Time.unix_seconds", "fn (t: Time) unix_seconds() -> i64", "t.unix_seconds()", "Returns Unix seconds since epoch.", "sec := t.unix_seconds()"},
                {"Time.unix_millis", "fn (t: Time) unix_millis() -> i64", "t.unix_millis()", "Returns Unix milliseconds since epoch.", "ms := t.unix_millis()"},
                {"Time.unix_nanos", "fn (t: Time) unix_nanos() -> i64", "t.unix_nanos()", "Returns Unix nanoseconds since epoch.", "ns := t.unix_nanos()"},
                {"Time.year", "fn (t: Time) year() -> i32", "t.year()", "Returns calendar year in `t`'s offset (UTC or local).", "y := t.year()"},
                {"Time.month", "fn (t: Time) month() -> i32", "t.month()", "Returns calendar month (`1..=12`) in `t`'s offset.", "m := t.month()"},
                {"Time.day", "fn (t: Time) day() -> i32", "t.day()", "Returns day of month (`1..=31`) in `t`'s offset.", "d := t.day()"},
                {"Time.weekday", "fn (t: Time) weekday() -> i32", "t.weekday()", "Returns day of week (`0 = Sunday .. 6 = Saturday`) in `t`'s offset.", "wd := t.weekday()"},
                {"Time.day_of_year", "fn (t: Time) day_of_year() -> i32", "t.day_of_year()", "Returns 1-based day of year (`1..=366`) in `t`'s offset.", "doy := t.day_of_year()"},
                {"Time.hour", "fn (t: Time) hour() -> i32", "t.hour()", "Returns hour (`0..=23`) in `t`'s offset.", "h := t.hour()"},
                {"Time.minute", "fn (t: Time) minute() -> i32", "t.minute()", "Returns minute (`0..=59`) in `t`'s offset.", "min := t.minute()"},
                {"Time.second", "fn (t: Time) second() -> i32", "t.second()", "Returns second (`0..=59`) in `t`'s offset.", "sec := t.second()"},
                {"Time.add", "fn (t: Time) add(d: Duration) -> Time", "t.add(d)", "Advances `t` by duration `d`, preserving its timezone offset.", "t2 := t.add(time.duration_seconds(5))"},
                {"Time.sub", "fn (t: Time) sub(other: Time) -> Duration", "t.sub(other)", "Returns elapsed `Duration` between `t` and `other`.", "diff := t2.sub(t1)"},
                {"Duration.as_nanos", "fn (d: Duration) as_nanos() -> i64", "d.as_nanos()", "Returns total nanoseconds.", "ns := d.as_nanos()"},
                {"Duration.as_micros", "fn (d: Duration) as_micros() -> i64", "d.as_micros()", "Returns whole microseconds.", "us := d.as_micros()"},
                {"Duration.as_millis", "fn (d: Duration) as_millis() -> i64", "d.as_millis()", "Returns whole milliseconds.", "ms := d.as_millis()"},
                {"Duration.as_seconds", "fn (d: Duration) as_seconds() -> f64", "d.as_seconds()", "Returns duration in seconds as `f64`.", "sec := d.as_seconds()"}
            }
        },
        {
            "core:unicode", "unicode", "UTF-8 Decoding, Rune Counting & Unicode Manipulation", "(header-only)",
            "RFC 3629 UTF-8 validation and Unicode case folding (`unicode.to_lower`/`to_upper`). For everyday code-point counts and iteration, prefer built-in `s.length()` and `for ch in s` / `s.chars()`.",
            {
                {"rune_count", "fn rune_count(s: str) -> usize", "cfire::unicode::rune_count(s)", "Counts Unicode scalar values in `s` (prefer built-in `s.length()` returning `i64`).", "count := unicode.rune_count(\"Hello, 世界! 🚀\")"},
                {"runes", "fn runes(s: str) -> []u32", "cfire::unicode::runes(s)", "Decodes UTF-8 codepoints in `s` into `[]u32` (prefer built-in `s.chars()` returning `[]char`).", "cps := unicode.runes(\"cfire 🔥\")"},
                {"is_valid_utf8", "fn is_valid_utf8(s: str) -> bool", "cfire::unicode::is_valid_utf8(s)", "Validates whether a string consists of strictly valid RFC 3629 UTF-8 byte sequences.", "ok := unicode.is_valid_utf8(payload)"},
                {"encode_rune", "fn encode_rune(r: u32) -> str", "cfire::unicode::encode_rune(r)", "Encodes a 32-bit Unicode codepoint into its UTF-8 string representation.", "encoded := unicode.encode_rune(0x1F525)"},
                {"to_lower", "fn to_lower(s: str) -> str", "cfire::unicode::to_lower(s)", "Converts Latin, Greek, and Cyrillic Unicode characters to lowercase.", "lower := unicode.to_lower(\"HELLO, СВЕТ!\")"},
                {"to_upper", "fn to_upper(s: str) -> str", "cfire::unicode::to_upper(s)", "Converts Latin, Greek, and Cyrillic Unicode characters to uppercase.", "upper := unicode.to_upper(\"hello, свет!\")"}
            }
        },
        {
            "ext:ai", "ai", "On-Device & Cloud AI, Agent Orchestration, Document Ingestion & MCP", "(POSIX sockets + TLS + AVX2/NEON SIMD + NaturalLanguage / PDFKit / Vision / Tesseract)",
            "Unified AI SDK built around stateful `Client` and `Agent` objects supporting Cross-Platform On-Device Intelligence (`ai.local()` / `ai.apple()`: `NaturalLanguage`/`PDFKit`/`Vision` on Apple; dynamic `libtesseract`/`pdftotext` + pure C++23 decoders and AVX2/NEON SIMD on Linux/Windows/WASM), OpenAI (`ai.openai()`), Anthropic Claude (`ai.anthropic()`), Google Gemini (`ai.gemini()`), Ollama (`ai.ollama()`), vLLM/llama.cpp (`ai.openai_compatible()`), and deterministic offline mocks (`ai.mock()`, `ai.mock_sequence()`), with multi-turn tool-calling agents (`make(ai.Agent, client, model)`), self-correcting structured outputs (`Client.generate_struct[T]`, `Agent.run_struct[T]`, `Agent.run_struct_validated[T]`) backed by compile-time `validate:\"...\"` struct tags, stateful client embeddings/OCR/language recognition (`Client.embed`, `Client.embed_image`, `Client.ocr`, `Client.detect_language`), pure stateless document parsers (`load_document`, `chunk_document`), SIMD vector math (`cosine_similarity`, `l2_distance`, `dot_product`, `normalize`), and a Model Context Protocol server (`McpServer`) that shares tool definitions with `Agent` (`use_mcp`).",
            {
                {"local", "fn local() -> Client", "cfire::ai::local()", "Creates a cross-platform on-device `Client` (`default_model: \"local\"`) backed by Apple `NaturalLanguage`/`Vision`/`PDFKit` on macOS/iOS and `libtesseract`/`pdftotext` + pure C++23 SIMD embeddings on Linux/Windows/WASM.", "client := ai.local()"},
                {"apple", "fn apple() -> Client", "cfire::ai::apple()", "Creates a native Apple Intelligence `Client` (`Provider::Apple`) backed by Apple `FoundationModels` on macOS/iOS 26+ (returns an explicit unavailable `Error` when unsupported).", "client := ai.apple()"},
                {"apple_available", "fn apple_available() -> bool", "cfire::ai::apple_available()", "Returns `true` when Apple Intelligence `FoundationModels` is available on the current macOS/iOS device.", "if ai.apple_available() { ... }"},
                {"apple_prewarm", "fn apple_prewarm(instructions: str = \"\")", "cfire::ai::apple_prewarm(instructions)", "Prewarms an Apple Intelligence `FoundationModels` session asynchronously in the background with optional system instructions.", "ai.apple_prewarm(sys_prompt)"},
                {"openai", "fn openai(api_key: str = \"\", model: str = \"gpt-4o-mini\") -> Client", "cfire::ai::openai(api_key, model)", "Creates an OpenAI client (reads `OPENAI_API_KEY` if `api_key` is empty).", "client := ai.openai()"},
                {"anthropic", "fn anthropic(api_key: str = \"\", model: str = \"claude-3-5-sonnet-latest\") -> Client", "cfire::ai::anthropic(api_key, model)", "Creates an Anthropic Claude client (reads `ANTHROPIC_API_KEY` if `api_key` is empty).", "client := ai.anthropic()"},
                {"gemini", "fn gemini(api_key: str = \"\", model: str = \"gemini-2.5-flash\") -> Client", "cfire::ai::gemini(api_key, model)", "Creates a Google Gemini client (reads `GEMINI_API_KEY` or `GOOGLE_API_KEY` if `api_key` is empty).", "client := ai.gemini()"},
                {"ollama", "fn ollama(host: str = \"http://127.0.0.1:11434\", model: str = \"llama3.2\") -> Client", "cfire::ai::ollama(host, model)", "Creates a local Ollama client (uses `OLLAMA_HOST` if set).", "client := ai.ollama()"},
                {"openai_compatible", "fn openai_compatible(base_url: str, api_key: str = \"\", model: str = \"default\") -> Client", "cfire::ai::openai_compatible(base_url, api_key, model)", "Creates a client for any OpenAI-compatible server (`vLLM`, `llama-server`, `LM Studio`, `Groq`, `Together`, `DeepSeek`).", "client := ai.openai_compatible(\"http://127.0.0.1:8080/v1\")"},
                {"mock", "fn mock(handler: fn([]Message, []Tool) -> ChatResponse!) -> Client", "cfire::ai::mock(handler)", "Creates a deterministic offline mock `Client` for unit-testing multi-turn `Agent` tool loops and structured output validation retries without network access.", "client := ai.mock(|msgs, tools| -> ai.ChatResponse! { ... })"},
                {"mock_sequence", "fn mock_sequence(responses: []ChatResponse) -> Client", "cfire::ai::mock_sequence(responses)", "Creates a deterministic offline `Client` that replays a scripted sequence of `ChatResponse` turns in order.", "client := ai.mock_sequence(turns)"},
                {"user", "fn user(content: str) -> Message", "cfire::ai::user(content)", "Constructs a user role `Message`.", "m := ai.user(\"Summarize this file.\")"},
                {"user_with_file", "fn user_with_file(content: str, file_path: str) -> Message!", "cfire::ai::user_with_file(content, file_path)", "Constructs a multimodal user `Message` with an attached file (`.png`, `.jpg`, `.webp`, `.bmp`, `.pdf`, `.docx`, `.pptx`, `.xlsx`, `.odt`, `.odp`, `.ods`, `.epub`, `.html`, `.csv`, `.wav`).", "m := try ai.user_with_file(\"Describe this diagram\", \"arch.png\")"},
                {"load_attachment", "fn load_attachment(path: str) -> Attachment!", "cfire::ai::load_attachment(path)", "Loads a file from disk into a MIME-typed multimodal `Attachment` (populating extracted Markdown automatically for Office/OpenDocument/EPUB/text formats).", "att := try ai.load_attachment(\"slides.pptx\")"},
                {"detect_mime_type", "fn detect_mime_type(path_or_name: str, data: []byte = []) -> str", "cfire::ai::detect_mime_type(path_or_name, data)", "Detects the MIME type of a file from magic bytes (`%PDF-`, `PNG`, `BMP`, `JPEG`, `WEBP`, `ZIP`/OOXML/ODF/EPUB) and filename extension.", "mime := ai.detect_mime_type(\"report.pdf\")"},
                {"load_document", "fn load_document(path: str) -> Document!", "cfire::ai::load_document(path)", "Extracts structured Markdown and per-page/per-slide `sections` (`[]DocumentSection`) from `.pdf` (Apple `PDFKit`, Linux `pdftotext`, or portable C++23 `/FlateDecode` + `/ToUnicode` CMap), `.docx`, `.pptx`, `.xlsx`, `.odt`, `.odp`, `.ods`, `.epub`, `.html`, `.md`, `.csv`, or image files.", "doc := try ai.load_document(\"deck.pptx\")"},
                {"parse_document", "fn parse_document(data: []byte, filename: str = \"document.txt\") -> Document!", "cfire::ai::parse_document(data, filename)", "Parses an in-memory byte slice or string into a structured `Document` with page/slide `sections`.", "doc := try ai.parse_document(raw_bytes, \"spec.docx\")"},
                {"chunk_document", "fn chunk_document(doc: Document, max_chars: i32 = 512, overlap: i32 = 64) -> []DocumentSection", "cfire::ai::chunk_document(doc, max_chars, overlap)", "Splits a `Document` into RAG-ready chunks while preserving each chunk's 1-based page/slide `index` and section `title`.", "chunks := ai.chunk_document(doc, 512, 64)"},
                {"system", "fn system(content: str) -> Message", "cfire::ai::system(content)", "Constructs a system instruction `Message`.", "m := ai.system(\"You are a concise coding assistant.\")"},
                {"assistant", "fn assistant(content: str) -> Message", "cfire::ai::assistant(content)", "Constructs an assistant role `Message`.", "m := ai.assistant(\"Here is the summary:\")"},
                {"tool_result", "fn tool_result(tool_call_id: str, tool_name: str, content: str, is_error: bool = false) -> Message", "cfire::ai::tool_result(tool_call_id, tool_name, content, is_error)", "Constructs a tool-result `Message` correlated with a model `ToolCall` (`id` and `name`).", "m := ai.tool_result(tc.id, tc.name, output)"},
                {"tool_def", "fn tool_def[T](name: str, description: str) -> Tool", "cfire::ai::tool_def<T>(name, description)", "Constructs a typed LLM `Tool` definition whose JSON Schema is derived at compile time from struct `T`.", "t := ai.tool_def[WeatherArgs](\"get_weather\", \"Look up current weather\")"},
                {"Client.set_model", "fn (mut c: Client) set_model(model: str)", "c.set_model(model)", "Sets the client's stateful `default_model` used by 1-argument `ask`, `embed`, `embed_image`, and `generate_struct[T]` calls.", "client.set_model(\"gpt-4o\")"},
                {"Client.model", "fn (c: Client) model() -> str", "c.model()", "Returns the client's active `default_model`.", "m := client.model()"},
                {"Client.ask", "fn (c: Client) ask(prompt: str) -> str!", "c.ask(prompt)", "Executes a single-turn prompt using `c.model()` (or pass `(model, prompt, system_prompt)` to override) and returns the assistant text response.", "reply := try client.ask(\"Hello!\")"},
                {"Client.ask_with_file", "fn (c: Client) ask_with_file(prompt: str, file_path: str) -> str!", "c.ask_with_file(prompt, file_path)", "Executes a multimodal prompt with an attached image, PDF, slide deck, or document.", "ans := try client.ask_with_file(\"Summarize this PDF\", \"paper.pdf\")"},
                {"Client.chat", "fn (c: Client) chat(messages: []Message) -> ChatResponse!", "c.chat(messages)", "Executes a multi-turn chat completion returning text, tool calls, and token usage.", "res := try client.chat(msgs)"},
                {"Client.chat_with_tools", "fn (c: Client) chat_with_tools(messages: []Message, tools: []Tool) -> ChatResponse!", "c.chat_with_tools(messages, tools)", "Executes a chat completion with compile-time schema-typed `tools` and returns any requested `ToolCall` invocations.", "res := try client.chat_with_tools(msgs, [weather_tool])"},
                {"Client.stream", "fn (c: Client) stream(messages: []Message, on_delta: fn(str)) -> str!", "c.stream(messages, on_delta)", "Streams tokens in real time via SSE across OpenAI, Anthropic, Gemini, or Ollama, invoking `on_delta` for each token chunk.", "full := try client.stream(msgs, |tok| { print(\"{}\", tok) })"},
                {"Client.generate_struct", "fn (c: Client) generate_struct[T](prompt: str) -> T!", "c.generate_struct<T>(prompt)", "Enforces `json.schema[T]()` on the model response, parses and validates `T` (including `validate:\"...\"` constraints), and automatically feeds validation errors back to the model to self-correct.", "inv := try client.generate_struct[Invoice](raw_text)"},
                {"Client.generate_struct_once", "fn (c: Client) generate_struct_once[T](prompt: str, system_prompt: str = \"\") -> T!", "c.generate_struct_once<T>(prompt, system_prompt)", "Enforces `json.schema[T]()` with an optional `system_prompt` in a single pass (`max_retries = 0`) for low-latency on-device inference.", "inv := try client.generate_struct_once[Tune](prompt, sys_prompt)"},
                {"Client.generate_struct_from_file", "fn (c: Client) generate_struct_from_file[T](prompt: str, file_path: str) -> T!", "c.generate_struct_from_file<T>(prompt, file_path)", "Extracts a strongly-typed `cfire` struct `T` directly from an image, PDF, slide deck, or document using compile-time `json.schema[T]()` with self-correcting validation retries.", "inv := try client.generate_struct_from_file[Invoice](\"Extract fields\", \"receipt.png\")"},
                {"Client.embed", "fn (c: Client) embed(text: str) -> []f32!", "c.embed(text)", "Generates a normalized `[]f32` embedding vector using `c`'s provider and `default_model` (or pass `(model, text)` to override).", "vec := try client.embed(\"compile-time memory safety\")"},
                {"Client.embed_image", "fn (c: Client) embed_image(path: str) -> []f32!", "c.embed_image(path)", "Computes a normalized `[]f32` visual/multimodal embedding vector for an image file using `c`'s provider (`ai.local()` decodes PNG/BMP/PPM pixels in pure C++23 with 4x4 RGB/Luma moments, Sobel HOG edge histograms, 8x8 dHash, and fused OCR semantics).", "ivec := try client.embed_image(\"chart.png\")"},
                {"Client.ocr", "fn (c: Client) ocr(path: str) -> str!", "c.ocr(path)", "Extracts text from an image file using `c`'s provider (`Vision.framework` on macOS/iOS, `libtesseract.so.5` / `tesseract` CLI on Linux, PNG/JPEG metadata, or cloud multimodal vision).", "text := try client.ocr(\"receipt.png\")"},
                {"Client.detect_language", "fn (c: Client) detect_language(text: str) -> str", "c.detect_language(text)", "Detects the dominant BCP-47 language code (e.g. `\"en\"`, `\"es\"`, `\"ja\"`) using Apple `NLLanguageRecognizer` on macOS/iOS or portable UTF-8 script/stopword classification.", "lang := client.detect_language(\"Bonjour tout le monde\")"},
                {"cosine_similarity", "fn cosine_similarity(a: []f32, b: []f32) -> f32", "cfire::ai::cosine_similarity(a, b)", "Computes the cosine similarity in `[-1.0, 1.0]` between two `[]f32` embedding vectors.", "sim := ai.cosine_similarity(v1, v2)"},
                {"l2_distance", "fn l2_distance(a: []f32, b: []f32) -> f32", "cfire::ai::l2_distance(a, b)", "Computes the Euclidean (L2) distance between two `[]f32` vectors.", "dist := ai.l2_distance(v1, v2)"},
                {"dot_product", "fn dot_product(a: []f32, b: []f32) -> f32", "cfire::ai::dot_product(a, b)", "Computes the inner product of two `[]f32` vectors.", "dot := ai.dot_product(v1, v2)"},
                {"normalize", "fn normalize(v: []f32) -> []f32", "cfire::ai::normalize(v)", "Returns an L2-normalized unit vector copy of `v`.", "unit := ai.normalize(raw_vec)"},
                {"chunk_text", "fn chunk_text(text: str, max_chars: i32 = 512, overlap: i32 = 64) -> []str", "cfire::ai::chunk_text(text, max_chars, overlap)", "Splits a document into overlapping paragraph/sentence-aware chunks for RAG indexing.", "chunks := ai.chunk_text(markdown, 512, 64)"},
                {"Agent.make", "fn make(client: Client, model: str = \"\", system_prompt: str = \"\") -> Agent", "cfire::ai::make_agent(client, model, system_prompt)", "`make(ai.Agent, client, model, system_prompt)` creates a stateful multi-turn `Agent` that runs tool calls through `client`.", "mut agent := make(ai.Agent, client, \"gpt-4o\")", {},
                    "Shares `client` configuration; runs bounded tool-calling turns up to `.set_max_steps()`.",
                    {
                        {"client", "Client", "", "Configured `ai.Client` handle backing completions."},
                        {"model", "str", "\"\"", "Optional model override (`\"\"` uses `client`'s active model)."},
                        {"system_prompt", "str", "\"\"", "System instruction prepended to every agent turn."},
                    }},
                {"Agent.register_tool", "fn (mut a: Agent) register_tool[Args](name: str, description: str, handler: fn(Args) -> R!)", "a.register_tool<Args>(name, description, handler)", "Registers a schema-typed tool on the `Agent` (`handler` may return `str`, `str!`, or any JSON-serializable struct `R` / `R!`; errors are returned to the LLM to self-correct).", "agent.register_tool[LookupArgs](\"lookup\", \"Lookup item\", |args| { return item })"},
                {"Agent.register_tool_action", "fn (mut a: Agent) register_tool_action(name: str, description: str, handler: fn() -> R!)", "a.register_tool_action(name, description, handler)", "Registers a parameterless tool on the `Agent`.", "agent.register_tool_action(\"ping\", \"Health check\", || { return \"pong\" })"},
                {"Agent.use_mcp", "fn (mut a: Agent) use_mcp(mcp: McpServer)", "a.use_mcp(mcp)", "Mounts all tools registered on `mcp` directly into the `Agent`.", "agent.use_mcp(mcp)"},
                {"Agent.set_max_steps", "fn (mut a: Agent) set_max_steps(steps: i32)", "a.set_max_steps(steps)", "Configures the maximum number of tool-calling turns per `run` (default `8`).", "agent.set_max_steps(10)"},
                {"Agent.set_max_retries", "fn (mut a: Agent) set_max_retries(retries: i32)", "a.set_max_retries(retries)", "Configures the maximum number of self-correction retries for tool or output validation failures (default `2`).", "agent.set_max_retries(3)"},
                {"Agent.run", "fn (mut a: Agent) run(prompt: str) -> str!", "a.run(prompt)", "Runs the multi-turn agent loop until the model produces a final text response.", "reply := try agent.run(\"Check the deployment status\")"},
                {"Agent.run_messages", "fn (mut a: Agent) run_messages(messages: []Message) -> ChatResponse!", "a.run_messages(messages)", "Appends `messages` to the agent history and runs the multi-turn tool loop, returning the final `ChatResponse`.", "res := try agent.run_messages([ai.user(\"Hello\")])"},
                {"Agent.run_struct", "fn (mut a: Agent) run_struct[Out](prompt: str) -> Out!", "a.run_struct<Out>(prompt)", "Runs the multi-turn agent loop and extracts a validated struct `Out` (automatically retrying on schema or `validate:\"...\"` failures).", "report := try agent.run_struct[Report](\"Generate the status report\")"},
                {"Agent.run_struct_validated", "fn (mut a: Agent) run_struct_validated[Out](prompt: str, validator: fn(Out) -> void!) -> Out!", "a.run_struct_validated<Out>(prompt, validator)", "Runs the multi-turn agent loop, parses `Out`, and executes custom cross-field `validator` logic (feeding any `error(...)` back to the model to self-correct).", "report := try agent.run_struct_validated[Report](\"Summarize\", |r: Report| -> void! { ... })"},
                {"Agent.history", "fn (a: Agent) history() -> []Message", "a.history()", "Returns the accumulated multi-turn conversation and tool-call `[]Message` history.", "msgs := agent.history()"},
                {"Agent.clear_history", "fn (mut a: Agent) clear_history()", "a.clear_history()", "Clears the agent's conversation history.", "agent.clear_history()"},
                {"McpServer.make", "fn make(name: str, version: str = \"1.0.0\") -> McpServer", "cfire::ai::make_mcp_server(name, version)", "`make(ai.McpServer, name, version)` creates a Model Context Protocol (MCP) server that serves registered tools over stdio.", "mut mcp := make(ai.McpServer, \"docs\", \"1.0.0\")"},
                {"McpServer.register_tool", "fn (mut s: McpServer) register_tool[T](name: str, description: str, handler: fn(T) -> R!)", "s.register_tool<T>(name, description, handler)", "Registers an MCP tool whose input schema is derived from `T` (`json.schema[T]()`) and whose handler may return `str`, `str!`, or any JSON-serializable struct `R` / `R!`.", "mcp.register_tool[Query](\"search\", \"Search docs\", |q| { return \"ok\" })"},
                {"McpServer.register_tool_action", "fn (mut s: McpServer) register_tool_action(name: str, description: str, handler: fn() -> R!)", "s.register_tool_action(name, description, handler)", "Registers a parameterless MCP tool.", "mcp.register_tool_action(\"status\", \"Server status\", || { return \"ready\" })"},
                {"McpServer.handle_jsonrpc", "fn (mut s: McpServer) handle_jsonrpc(req_json: str) -> str", "s.handle_jsonrpc(req_json)", "Processes a single MCP JSON-RPC 2.0 request (`initialize`, `tools/list`, `tools/call`, `ping`) and returns the JSON-RPC response string.", "resp := mcp.handle_jsonrpc(line)"},
                {"McpServer.serve_stdio", "fn (mut s: McpServer) serve_stdio() -> i32", "s.serve_stdio()", "Runs the MCP JSON-RPC 2.0 server loop over `stdin`/`stdout`.", "mcp.serve_stdio()"},
                {"create_zip", "fn create_zip(entries: []ZipEntry) -> []byte", "cfire::ai::create_zip(entries)", "Constructs an in-memory zip archive from `ZipEntry{name, content}` entries.", "z := ai.create_zip([ai.ZipEntry{name: \"a.txt\", content: \"hello\"}])"}
            }
        },
        {
            "ext:audio", "audio", "Audio Engine, Polyphonic Mixer, Synth & WAV", "(AudioToolbox / WinMM / WebAudio / ALSA)",
            "Multi-target audio synthesis, RIFF/WAV encoding and decoding, polyphonic `Sound` playback with pitch/pan/looping, and real-time float32 `Stream` DSP across macOS, iOS, Windows, WebAssembly, and Linux.",
            {
                {"init", "fn init(sample_rate: i32 = 48000, channels: i32 = 2) -> void!", "cfire::audio::init(sample_rate, channels)", "Initializes the hardware audio output queue (or headless software mixer in CI).", "try audio.init(48000, 2)"},
                {"close", "fn close()", "cfire::audio::close()", "Stops all active sounds and streams and releases audio hardware resources.", "defer audio.close()"},
                {"is_ready", "fn is_ready() -> bool", "cfire::audio::is_ready()", "Returns `true` if the audio subsystem is initialized.", "if audio.is_ready() { ... }"},
                {"has_hardware_output", "fn has_hardware_output() -> bool", "cfire::audio::has_hardware_output()", "Returns `true` when audio is backed by a live OS hardware output device rather than the headless software mixer.", "if audio.has_hardware_output() { ... }"},
                {"set_session_mode", "fn set_session_mode(mode: SessionMode)", "cfire::audio::set_session_mode(mode)", "Configures the OS audio session category (`Ambient`, `Playback`, `Solo`) for mixing and silent-switch behavior on mobile platforms.", "audio.set_session_mode(audio.SessionMode::Ambient)"},
                {"set_idle_suspend_ms", "fn set_idle_suspend_ms(ms: i64)", "cfire::audio::set_idle_suspend_ms(ms)", "Opts into automatic engine pause after `ms` milliseconds of silence (`0` disables idle suspend, default).", "audio.set_idle_suspend_ms(15000)"},
                {"set_master_volume", "fn set_master_volume(vol: f32)", "cfire::audio::set_master_volume(vol)", "Sets the master output volume multiplier (`0.0` to `1.0`).", "audio.set_master_volume(0.8)"},
                {"master_volume", "fn master_volume() -> f32", "cfire::audio::master_volume()", "Returns the current master output volume multiplier.", "v := audio.master_volume()"},
                {"rms_level", "fn rms_level() -> f32", "cfire::audio::rms_level()", "Returns the live master RMS amplitude (`0.0` to `1.0`) for UI audio meters.", "rms := audio.rms_level()"},
                {"peak_level", "fn peak_level() -> f32", "cfire::audio::peak_level()", "Returns the live master peak amplitude (`0.0` to `1.0`) for UI visualizers.", "pk := audio.peak_level()"},
                {"create_wave", "fn create_wave(duration_sec: f32, sample_rate: i32 = 48000, channels: i32 = 2) -> Wave", "cfire::audio::create_wave(duration_sec, sample_rate, channels)", "Creates a zero-initialized in-memory `Wave` buffer for layering procedural tone and noise bursts.", "mut w := audio.create_wave(0.25, 48000, 2)"},
                {"gen_tone", "fn gen_tone(kind: Waveform, freq_hz: f32, duration_sec: f32, volume: f32 = 0.5) -> Wave", "cfire::audio::gen_tone(kind, freq_hz, duration_sec, volume)", "Synthesizes a stereo waveform (`Sine`, `Square`, `Saw`, `Triangle`, `Noise`) with smooth ADSR envelope.", "w := audio.gen_tone(audio.Waveform::Sine, 440.0, 0.25, 0.5)"},
                {"gen_chirp", "fn gen_chirp(start_hz: f32, end_hz: f32, duration_sec: f32, kind: Waveform = Waveform::Sine, volume: f32 = 0.5) -> Wave", "cfire::audio::gen_chirp(start_hz, end_hz, duration_sec, kind, volume)", "Synthesizes a frequency-swept tone from `start_hz` to `end_hz`.", "sweep := audio.gen_chirp(220.0, 880.0, 0.2, audio.Waveform::Saw, 0.4)"},
                {"gen_sfx", "fn gen_sfx(preset: SfxPreset) -> Wave", "cfire::audio::gen_sfx(preset)", "Generates a zero-asset procedural sound effect (`Tap`, `Coin`, `Laser`, `Explosion`, `PowerUp`, `Jump`, `Alert`).", "coin := audio.gen_sfx(audio.SfxPreset::Coin)"},
                {"Wave.frame_count", "fn (w: Wave) frame_count() -> i32", "w.frame_count()", "Returns the total number of audio frames in the waveform.", "frames := w.frame_count()"},
                {"Wave.duration_sec", "fn (w: Wave) duration_sec() -> f32", "w.duration_sec()", "Returns the duration of the waveform in seconds.", "secs := w.duration_sec()"},
                {"Wave.mix_tone_burst", "fn (mut w: Wave) mix_tone_burst(start_sec: f32, duration_sec: f32, start_hz: f32, end_hz: f32, amp: f32, decay_rate: f32 = 8.0, kind: Waveform = Waveform::Sine)", "w.mix_tone_burst(start_sec, duration_sec, start_hz, end_hz, amp, decay_rate, kind)", "Mixes an exponentially decaying swept oscillator burst into an existing `Wave` buffer.", "w.mix_tone_burst(0.0, 0.12, 880.0, 440.0, 0.4, 12.0, audio.Waveform::Sine)"},
                {"Wave.mix_noise_burst", "fn (mut w: Wave) mix_noise_burst(start_sec: f32, duration_sec: f32, amp: f32, decay_rate: f32 = 12.0, seed: u32 = 0x51A7F00D)", "w.mix_noise_burst(start_sec, duration_sec, amp, decay_rate, seed)", "Mixes an exponentially decaying deterministic noise transient into an existing `Wave` buffer.", "w.mix_noise_burst(0.0, 0.08, 0.35, 18.0)"},
                {"Wave.clamp_samples", "fn (mut w: Wave) clamp_samples(limit: f32 = 0.98)", "w.clamp_samples(limit)", "Clamps all samples in the `Wave` buffer to `[-limit, limit]`.", "w.clamp_samples(0.95)"},
                {"encode_wav", "fn encode_wav(wave: Wave) -> []byte", "cfire::audio::encode_wav(wave)", "Encodes an in-memory `Wave` into a 16-bit PCM RIFF/WAV byte slice.", "wav_bytes := audio.encode_wav(w)"},
                {"decode_wav", "fn decode_wav(data: []byte) -> Wave!", "cfire::audio::decode_wav(data)", "Decodes a RIFF/WAV byte slice (8/16/24-bit PCM or 32-bit float) into a `Wave`.", "w := try audio.decode_wav(wav_bytes)"},
                {"save_wav", "fn save_wav(wave: Wave, path: str) -> void!", "cfire::audio::save_wav(wave, path)", "Writes a `Wave` to disk as a standard `.wav` file.", "try audio.save_wav(w, \"tone.wav\")"},
                {"load_wav", "fn load_wav(path: str) -> Wave!", "cfire::audio::load_wav(path)", "Loads and decodes a `.wav` file from disk or app bundle.", "w := try audio.load_wav(\"tone.wav\")"},
                {"load_sound_from_wave", "fn load_sound_from_wave(wave: Wave) -> Sound", "cfire::audio::load_sound_from_wave(wave)", "Registers an in-memory `Wave` with the polyphonic mixer and returns a playable `Sound` handle.", "sfx := audio.load_sound_from_wave(coin)"},
                {"load_sound", "fn load_sound(path: str) -> Sound!", "cfire::audio::load_sound(path)", "Loads a `.wav` file from disk into a playable polyphonic `Sound` handle.", "sfx := try audio.load_sound(\"click.wav\")"},
                {"Sound.play", "fn (s: Sound) play()", "s.play()", "Triggers polyphonic playback of the sound.", "sfx.play()"},
                {"Sound.stop", "fn (s: Sound) stop()", "s.stop()", "Stops active voices playing this sound.", "sfx.stop()"},
                {"Sound.pause", "fn (s: Sound) pause()", "s.pause()", "Pauses active voices for this sound.", "sfx.pause()"},
                {"Sound.resume", "fn (s: Sound) resume()", "s.resume()", "Resumes paused voices for this sound.", "sfx.resume()"},
                {"Sound.is_playing", "fn (s: Sound) is_playing() -> bool", "s.is_playing()", "Returns `true` while any voice for this sound is playing.", "if sfx.is_playing() { ... }"},
                {"Sound.set_volume", "fn (s: Sound) set_volume(vol: f32)", "s.set_volume(vol)", "Sets playback gain (`0.0` to `2.0`) for this sound.", "sfx.set_volume(0.75)"},
                {"Sound.set_pitch", "fn (s: Sound) set_pitch(pitch: f32)", "s.set_pitch(pitch)", "Sets playback pitch/rate multiplier (`1.0` = original pitch).", "sfx.set_pitch(1.25)"},
                {"Sound.set_pan", "fn (s: Sound) set_pan(pan: f32)", "s.set_pan(pan)", "Sets constant-power stereo pan (`-1.0` left, `0.0` center, `+1.0` right).", "sfx.set_pan(-0.5)"},
                {"Sound.set_looping", "fn (s: Sound) set_looping(loop: bool)", "s.set_looping(loop)", "Enables or disables seamless loop playback.", "sfx.set_looping(true)"},
                {"open_stream", "fn open_stream(sample_rate: i32 = 48000, channels: i32 = 2) -> Stream!", "cfire::audio::open_stream(sample_rate, channels)", "Opens a real-time push `Stream` for custom DSP synthesis.", "stream := try audio.open_stream(48000, 2)"},
                {"Stream.push_samples", "fn (st: Stream) push_samples(samples: []f32)", "st.push_samples(samples)", "Pushes interleaved `f32` PCM samples into the stream's lock-free ring buffer.", "stream.push_samples(pcm_chunk)"},
                {"Stream.needs_data", "fn (st: Stream) needs_data(target_frames: i32 = 2048) -> bool", "st.needs_data(target_frames)", "Returns `true` when buffered frames fall below `target_frames`.", "if stream.needs_data(1024) { ... }"},
                {"Stream.queued_frames", "fn (st: Stream) queued_frames() -> i32", "st.queued_frames()", "Returns the number of frames currently buffered in the stream.", "n := stream.queued_frames()"},
                {"Stream.rms_level", "fn (st: Stream) rms_level() -> f32", "st.rms_level()", "Returns the stream's live RMS output amplitude (`0.0` to `1.0`).", "rms := stream.rms_level()"},
                {"Stream.peak_level", "fn (st: Stream) peak_level() -> f32", "st.peak_level()", "Returns the stream's live peak output amplitude (`0.0` to `1.0`).", "pk := stream.peak_level()"},
                {"Stream.set_volume", "fn (st: Stream) set_volume(vol: f32)", "st.set_volume(vol)", "Sets stream playback gain (`0.0` to `2.0`).", "stream.set_volume(0.8)"},
                {"Stream.play", "fn (st: Stream) play()", "st.play()", "Starts or resumes stream playback.", "stream.play()"},
                {"Stream.pause", "fn (st: Stream) pause()", "st.pause()", "Pauses stream playback.", "stream.pause()"},
                {"Stream.stop", "fn (st: Stream) stop()", "st.stop()", "Stops and flushes the audio stream.", "stream.stop()"},
                {"Stream.close", "fn (st: Stream) close()", "st.close()", "Closes the audio stream and releases mixer resources.", "stream.close()"}
            }
        },
        {
            "ext:compress/zstd", "zstd", "Native Zstandard Frame Compression", "-lzstd",
            "Hardware-accelerated Zstandard frame compression and decompression backed by native `libzstd`.",
            {
                {"compress", "fn compress(input: []byte, level: i32 = 3) -> []byte!", "cfire::zstd::compress(input, level)", "Compresses a byte slice into a Zstandard frame.", "blob := try zstd.compress(raw, level: 3)"},
                {"compress_str", "fn compress_str(input: str, level: i32 = 3) -> []byte!", "cfire::zstd::compress_str(input, level)", "Compresses a string into a Zstandard frame.", "blob := try zstd.compress_str(s, 3)"},
                {"decompress", "fn decompress(frame: []byte) -> []byte!", "cfire::zstd::decompress(frame)", "Decompresses a Zstandard frame using the embedded frame content size.", "orig := try zstd.decompress(blob)"},
                {"decompress_str", "fn decompress_str(frame: []byte) -> str!", "cfire::zstd::decompress_str(frame)", "Decompresses a Zstandard frame into a UTF-8 string.", "orig := try zstd.decompress_str(blob)"}
            }
        },
        {
            "ext:crypto/sodium", "sodium", "Memory-Hard Argon2id KDF, BLAKE2b, Subkey Derivation & XChaCha20-Poly1305 AEAD", "-lsodium",
            "Modern cryptographic primitives backed by `libsodium` (`crypto_pwhash` Argon2id password hashing, `crypto_generichash` keyed/unkeyed BLAKE2b, `crypto_kdf_derive_from_key` subkey derivation, and `crypto_aead_xchacha20poly1305_ietf` 192-bit nonce AEAD).",
            {
                {"argon2id", "fn argon2id(password: str, salt: []byte, out_len: usize = 32, opslimit: u64 = 2, memlimit: usize = 67108864) -> []byte!", "cfire::sodium::argon2id(password, salt, out_len, opslimit, memlimit)", "Derives a cryptographic key of `out_len` bytes from `password` and a 16-byte `salt` using Argon2id.", "key := try sodium.argon2id(master_pw, salt, 32)"},
                {"argon2id_str", "fn argon2id_str(password: str, opslimit: u64 = 2, memlimit: usize = 67108864) -> str!", "cfire::sodium::argon2id_str(password, opslimit, memlimit)", "Hashes a password into a PHC-formatted `$argon2id$...` verification string.", "encoded := try sodium.argon2id_str(password)"},
                {"argon2id_verify", "fn argon2id_verify(encoded: str, password: str) -> bool", "cfire::sodium::argon2id_verify(encoded, password)", "Verifies a password against an encoded Argon2id hash string in constant time.", "ok := sodium.argon2id_verify(encoded, password)"},
                {"blake2b", "fn blake2b(input: []byte | str, out_len: usize = 32, key: []byte = []) -> []byte!", "cfire::sodium::blake2b(input, out_len, key)", "Computes a keyed or unkeyed BLAKE2b hash (`crypto_generichash`) of `out_len` bytes (16..64).", "mac := try sodium.blake2b(payload, 32, key)"},
                {"derive_subkey", "fn derive_subkey(master_key: []byte, subkey_id: u64, context: str, out_len: usize = 32) -> []byte!", "cfire::sodium::derive_subkey(master_key, subkey_id, context, out_len)", "Derives a domain-separated subkey of `out_len` bytes (16..64) from a 32-byte `master_key`, `subkey_id`, and 8-byte `context` (`crypto_kdf_derive_from_key`).", "sub := try sodium.derive_subkey(master_key, 1, \"flintkdf\", 32)"},
                {"xchacha20poly1305_encrypt", "fn xchacha20poly1305_encrypt(key: []byte, plaintext: []byte, aad: []byte = []) -> []byte!", "cfire::sodium::xchacha20poly1305_encrypt(key, pt, aad)", "Encrypts `plaintext` with a 32-byte key using XChaCha20-Poly1305, returning `[24-byte random nonce || ciphertext || 16-byte Poly1305 tag]`.", "sealed := try sodium.xchacha20poly1305_encrypt(key, secret)"},
                {"xchacha20poly1305_decrypt", "fn xchacha20poly1305_decrypt(key: []byte, combined: []byte, aad: []byte = []) -> []byte!", "cfire::sodium::xchacha20poly1305_decrypt(key, combined, aad)", "Authenticates and decrypts a `[24-byte nonce || ciphertext || 16-byte tag]` XChaCha20-Poly1305 payload.", "pt := try sodium.xchacha20poly1305_decrypt(key, sealed)"},
                {"random_bytes", "fn random_bytes(n: usize) -> []byte", "cfire::sodium::random_bytes(n)", "Generates `n` cryptographically secure random bytes (`randombytes_buf`).", "salt := sodium.random_bytes(16)"},
                {"memzero", "fn memzero(mut buf: []byte)", "cfire::sodium::memzero(buf)", "Securely zeroes sensitive key material in memory (`sodium_memzero`).", "sodium.memzero(mut key)"}
            }
        },
        {
            "ext:db/sqlite", "sqlite", "Embedded SQLite3 & SQLCipher with WAL, Vector Search & Row Mapping", "-lsqlite3 / -lsqlcipher",
            "RAII SQLite3 & SQLCipher wrapper enabling `PRAGMA journal_mode=WAL`, `open_encrypted` full-database encryption, parameterized queries, `[]f32` embedding BLOB binding, built-in SQL vector similarity functions (`vec_cosine_similarity`, `vec_l2_distance`, `vec_dot`), dynamic extension loading (`sqlite-vec`), atomic transactions, and compile-time `sql:\"...\"` struct row mapping.",
            {
                {"open", "fn open(path: str) -> Conn!", "cfire::sqlite::open(path)", "Opens an SQLite3 database connection, enables WAL mode, and registers vector SQL functions (`vec_cosine_similarity`, `vec_cosine_distance`, `vec_l2_distance`, `vec_dot`, `vec_dims`).", "mut db := try sqlite.open(\"app.db\")", {},
                    "Creates database file if missing; enables `PRAGMA journal_mode=WAL` automatically.",
                    {{"path", "str", "", "SQLite database path on disk, or `\":memory:\"` for an isolated in-memory database."}}},
                {"open_encrypted", "fn open_encrypted(path: str, key: str) -> Conn!", "cfire::sqlite::open_encrypted(path, key)", "Opens an SQLite3 / SQLCipher database and applies `PRAGMA key` encryption immediately before schema access.", "mut db := try sqlite.open_encrypted(\"vault.db\", master_key)"},
                {"Conn.apply_key", "fn (mut db: Conn) apply_key(key: str) -> void!", "db.apply_key(key)", "Applies an encryption key (`sqlite3_key` / `PRAGMA key`) to an open database connection.", "try db.apply_key(master_key)"},
                {"Conn.rekey", "fn (mut db: Conn) rekey(new_key: str) -> void!", "db.rekey(new_key)", "Rotates the database encryption key (`sqlite3_rekey` / `PRAGMA rekey`).", "try db.rekey(next_key)"},
                {"Conn.exec", "fn (mut db: Conn) exec(sql: str, ...args) -> void!", "db.exec(sql, args...)", "Executes a parameterized SQL statement (`?1`, `?2`, ...), including `[]f32` vector and `[]byte` BLOB parameters.", "try db.exec(\"INSERT INTO docs VALUES (?1, ?2)\", id, vec)"},
                {"Conn.query", "fn (mut db: Conn) query[T](sql: str, ...args) -> []T!", "db.query<T>(sql, args...)", "Executes a `SELECT` query and maps rows directly into struct `T` via `sql:\"...\"` tags (supporting `str`, `i64`, `f64`, `[]f32`, `[]byte`).", "rows := try db.query[Doc](\"SELECT id, text FROM docs ORDER BY vec_cosine_similarity(vec, ?1) DESC\", qvec)"},
                {"Conn.query_scalar_i64", "fn (mut db: Conn) query_scalar_i64(sql: str, ...args) -> i64?!", "db.query_scalar_i64(sql, args...)", "Executes a parameterized query returning at most one integer column value (`none` if 0 rows or SQL `NULL`).", "n := (try db.query_scalar_i64(\"SELECT count(*) FROM items WHERE active = ?1\", 1)) or 0"},
                {"Conn.query_scalar_f64", "fn (mut db: Conn) query_scalar_f64(sql: str, ...args) -> f64?!", "db.query_scalar_f64(sql, args...)", "Executes a parameterized query returning at most one float column value (`none` if 0 rows or SQL `NULL`).", "avg := try db.query_scalar_f64(\"SELECT avg(score) FROM runs\")"},
                {"Conn.query_scalar_str", "fn (mut db: Conn) query_scalar_str(sql: str, ...args) -> str?!", "db.query_scalar_str(sql, args...)", "Executes a parameterized query returning at most one string column value (`none` if 0 rows or SQL `NULL`).", "val := try db.query_scalar_str(\"SELECT val FROM kv WHERE key = ?1\", k)"},
                {"Conn.user_version", "fn (mut db: Conn) user_version() -> i64!", "db.user_version()", "Reads SQLite `PRAGMA user_version` for database schema migration tracking.", "ver := try db.user_version()"},
                {"Conn.set_user_version", "fn (mut db: Conn) set_user_version(version: i64) -> void!", "db.set_user_version(version)", "Updates SQLite `PRAGMA user_version` after applying a schema migration.", "try db.set_user_version(1)"},
                {"Conn.load_extension", "fn (mut db: Conn) load_extension(path: str, entry_point: str = \"\") -> void!", "db.load_extension(path, entry_point)", "Dynamically loads a native SQLite extension shared library (e.g. `sqlite-vec` `vec0` or `sqlite-vss`).", "try db.load_extension(\"./vec0\")", {},
                    "Temporarily enables extension loading for this `load_extension` call and checks SQLite error status.",
                    {
                        {"path", "str", "", "Shared library path to load into this connection."},
                        {"entry_point", "str", "\"\"", "Optional custom C init symbol (`\"\"` lets SQLite derive the default entry point)."},
                    }},
                {"Conn.tx", "fn (mut db: Conn) tx(block: fn(mut tx: Conn) -> void!) -> void!", "db.tx([&](Conn& tx) { ... })", "Runs a closure inside an atomic `BEGIN IMMEDIATE ... COMMIT` transaction with automatic rollback on error.", "try db.tx |mut tx| { ... }", {},
                    "Commits if `block` succeeds and rolls back automatically (`ROLLBACK`) if `block` returns an `Error`."},
                {"Conn.has_cipher_support", "fn (db: Conn) has_cipher_support() -> bool", "db.has_cipher_support()", "Returns `true` when linked against SQLCipher encryption support.", "if db.has_cipher_support() { ... }"},
                {"Conn.close", "fn (mut db: Conn) close()", "db.close()", "Closes the database handle early (also closed automatically on scope exit).", "db.close()"}
            }
        },
        {
            "ext:gfx/raster", "raster", "CPU 2D SDF Drawing, Typography & PNG/JPEG Image Codecs", "(vendored stb_image / stb_truetype, zero external DLLs)",
            "Portable RGBA8 offscreen raster images with cached `stb_image`/`stb_image_write` PNG/JPEG codecs, `stb_truetype` UTF-8 typography with semantic `FontRole` OS defaults + embedded fallback font, 25 crisp vector icons, CPU SDF shape primitives matching the GPU surface renderer, and automated pixel/luma QA helpers.",
            {
                {"create", "fn create(width: i32, height: i32, fill: Color = Color{r: 0.0, g: 0.0, b: 0.0, a: 0.0}) -> Image", "cfire::raster::create(width, height, fill)", "Allocates an in-memory `width x height` RGBA8 image filled with `fill`.", "mut img := raster.create(320, 240, raster.from_hex(0x0B162B))"},
                {"rgba", "fn rgba(r: f32, g: f32, b: f32, a: f32 = 1.0) -> Color", "cfire::raster::rgba(r, g, b, a)", "Constructs a straight-alpha normalized `Color` (`0.0..1.0` per channel).", "c := raster.rgba(1.0, 0.5, 0.1, 0.9)"},
                {"rgb", "fn rgb(r: f32, g: f32, b: f32) -> Color", "cfire::raster::rgb(r, g, b)", "Constructs an opaque straight-alpha `Color` (`a = 1.0`).", "c := raster.rgb(0.2, 0.6, 1.0)"},
                {"from_hex", "fn from_hex(hex: u32, a: f32 = 1.0) -> Color", "cfire::raster::from_hex(hex, a)", "Converts a 24-bit `0xRRGGBB` hex literal and optional alpha into a `Color`.", "c := raster.from_hex(0xFFB000, 1.0)"},
                {"encode_png", "fn encode_png(img: Image) -> []byte!", "cfire::raster::encode_png(img)", "Encodes an `Image` into compressed PNG bytes in memory.", "png := try raster.encode_png(img)"},
                {"encode_jpeg", "fn encode_jpeg(img: Image, quality: i32 = 90) -> []byte!", "cfire::raster::encode_jpeg(img, quality)", "Encodes an `Image` into baseline JPEG bytes at `quality` (`1..100`).", "jpg := try raster.encode_jpeg(img, 88)"},
                {"decode_image", "fn decode_image(data: []byte) -> Image!", "cfire::raster::decode_image(data)", "Decodes PNG, JPEG, BMP, GIF, or TGA bytes into an RGBA8 `Image`.", "decoded := try raster.decode_image(png)"},
                {"save_png", "fn save_png(img: Image, path: str) -> void!", "cfire::raster::save_png(img, path)", "Encodes an `Image` as PNG and writes it to disk.", "try raster.save_png(img, \"card.png\")"},
                {"save_jpeg", "fn save_jpeg(img: Image, path: str, quality: i32 = 90) -> void!", "cfire::raster::save_jpeg(img, path, quality)", "Encodes an `Image` as JPEG and writes it to disk.", "try raster.save_jpeg(img, \"preview.jpg\", 85)"},
                {"load_image", "fn load_image(path: str) -> Image!", "cfire::raster::load_image(path)", "Loads and decodes an image file from disk or app bundle into RGBA8.", "loaded := try raster.load_image(\"card.png\")"},
                {"font_id", "fn font_id(role: FontRole) -> i32", "cfire::raster::font_id(role)", "Returns the reserved `font_id` (`0..3`) corresponding to a semantic `FontRole`.", "fid := raster.font_id(raster.FontRole::Mono)"},
                {"load_font", "fn load_font(path: str) -> i32!", "cfire::raster::load_font(path)", "Loads a `.ttf`/`.ttc`/`.otf` font file into a new slot (`>= 4`) and returns its `font_id` for `draw_text`/`measure_text`.", "fid := try raster.load_font(\"assets/font.ttf\")"},
                {"load_font_bytes", "fn load_font_bytes(data: []byte) -> i32!", "cfire::raster::load_font_bytes(data)", "Loads TrueType/OpenType font bytes into a new slot (`>= 4`) and returns its `font_id`.", "fid := try raster.load_font_bytes(ttf_bytes)"},
                {"set_font", "fn set_font(role: FontRole, path: str) -> void!", "cfire::raster::set_font(role, path)", "Overrides a semantic `FontRole` (`Sans`, `Mono`, `Bold`, `MonoBold`) with a `.ttf`/`.ttc`/`.otf` file.", "try raster.set_font(raster.FontRole::Mono, \"assets/fonts/JetBrainsMono-Regular.ttf\")"},
                {"set_font_bytes", "fn set_font_bytes(role: FontRole, data: []byte) -> void!", "cfire::raster::set_font_bytes(role, data)", "Overrides a semantic `FontRole` with in-memory TrueType/OpenType bytes and resets cached glyphs.", "try raster.set_font_bytes(raster.FontRole::Bold, bold_ttf)"},
                {"measure_text", "fn measure_text(text: str, size_pt: f32, font_id: i32 = 0) -> TextMetrics", "cfire::raster::measure_text(text, size_pt, font_id)", "Measures UTF-8 string width, line height, ascent, and descent in points.", "tm := raster.measure_text(\"KEYR — 4×4\", 18.0, 0)"},
                {"wrap_text", "fn wrap_text(text: str, max_width: f32, size_pt: f32, font_id: i32 = 0) -> []str", "cfire::raster::wrap_text(text, max_width, size_pt, font_id)", "Word-wraps UTF-8 text into lines fitting within `max_width` points.", "lines := raster.wrap_text(\"Clean cross-platform cards\", 160.0, 14.0, 0)"},
                {"Image.clear", "fn (mut img: Image) clear(col: Color)", "img.clear(col)", "Fills the entire image with `col`.", "img.clear(raster.from_hex(0x0B162B))"},
                {"Image.set_pixel", "fn (mut img: Image) set_pixel(x: i32, y: i32, col: Color)", "img.set_pixel(x, y, col)", "Sets the RGBA8 pixel at `(x, y)` (out-of-bounds writes are safely ignored).", "img.set_pixel(10, 10, raster.rgb(1.0, 1.0, 1.0))"},
                {"Image.get_pixel", "fn (img: Image) get_pixel(x: i32, y: i32) -> Color", "img.get_pixel(x, y)", "Reads the normalized straight-alpha `Color` at `(x, y)`.", "px := img.get_pixel(10, 10)"},
                {"Image.blit", "fn (mut img: Image) blit(src: Image, dst_x: i32, dst_y: i32)", "img.blit(src, dst_x, dst_y)", "Alpha-composites `src` onto `img` at `(dst_x, dst_y)`.", "img.blit(badge, 16, 16)"},
                {"Image.draw_rect", "fn (mut img: Image) draw_rect(x: f32, y: f32, w: f32, h: f32, fill: Color)", "img.draw_rect(x, y, w, h, fill)", "Draws a filled axis-aligned rectangle using straight-alpha compositing.", "img.draw_rect(12.0, 12.0, 80.0, 32.0, raster.from_hex(0x1E293B))"},
                {"Image.draw_rounded_rect", "fn (mut img: Image) draw_rounded_rect(x: f32, y: f32, w: f32, h: f32, radius: f32, border_w: f32, fill: Color, border: Color)", "img.draw_rounded_rect(x, y, w, h, radius, border_w, fill, border)", "Draws an antialiased rounded rectangle with optional border stroke.", "img.draw_rounded_rect(16.0, 16.0, 120.0, 48.0, 10.0, 1.5, fill, border)"},
                {"Image.draw_dashed_rect", "fn (mut img: Image) draw_dashed_rect(x: f32, y: f32, w: f32, h: f32, radius: f32, border_w: f32, dash_len: f32, fill: Color, border: Color)", "img.draw_dashed_rect(x, y, w, h, radius, border_w, dash_len, fill, border)", "Draws an antialiased rounded rectangle with a dashed border.", "img.draw_dashed_rect(20.0, 20.0, 100.0, 40.0, 8.0, 1.5, 8.0, fill, border)"},
                {"Image.draw_circle", "fn (mut img: Image) draw_circle(cx: f32, cy: f32, radius: f32, border_w: f32, fill: Color, border: Color)", "img.draw_circle(cx, cy, radius, border_w, fill, border)", "Draws an antialiased filled/stroked circle centered at `(cx, cy)`.", "img.draw_circle(80.0, 80.0, 24.0, 2.0, fill, border)"},
                {"Image.draw_line", "fn (mut img: Image) draw_line(x1: f32, y1: f32, x2: f32, y2: f32, thickness: f32, col: Color, dashed: bool = false)", "img.draw_line(x1, y1, x2, y2, thickness, col, dashed)", "Draws an antialiased solid or dashed capsule line segment.", "img.draw_line(10.0, 10.0, 90.0, 50.0, 2.5, accent, false)"},
                {"Image.draw_tri", "fn (mut img: Image) draw_tri(x0: f32, y0: f32, x1: f32, y1: f32, x2: f32, y2: f32, col: Color)", "img.draw_tri(x0, y0, x1, y1, x2, y2, col)", "Draws an antialiased filled triangle.", "img.draw_tri(40.0, 10.0, 70.0, 60.0, 10.0, 60.0, accent)"},
                {"Image.draw_arc", "fn (mut img: Image) draw_arc(x0: f32, y0: f32, cx: f32, cy: f32, x1: f32, y1: f32, thickness: f32, col: Color, dashed: bool = false, arrowhead: bool = false)", "img.draw_arc(x0, y0, cx, cy, x1, y1, thickness, col, dashed, arrowhead)", "Draws a quadratic Bezier curve with optional dashing and terminal arrowhead.", "img.draw_arc(20.0, 80.0, 60.0, 20.0, 100.0, 80.0, 2.0, accent, true, true)"},
                {"Image.draw_icon", "fn (mut img: Image) draw_icon(cx: f32, cy: f32, size_pt: f32, icon: Icon, thickness: f32, col: Color)", "img.draw_icon(cx, cy, size_pt, icon, thickness, col)", "Renders one of the 25 built-in vector UI icons using CPU SDF geometry.", "img.draw_icon(48.0, 48.0, 22.0, raster.Icon::Star, 2.0, accent)"},
                {"Image.draw_text", "fn (mut img: Image) draw_text(x: f32, y: f32, size_pt: f32, align: Align, font_id: i32, col: Color, text: str)", "img.draw_text(x, y, size_pt, align, font_id, col, text)", "Renders antialiased UTF-8 text from the dynamic glyph atlas onto the image.", "img.draw_text(160.0, 24.0, 18.0, raster.Align::Center, 0, fg, \"SCORE · 100\")"},
                {"Image.count_pixels_in_rgb_range", "fn (img: Image) count_pixels_in_rgb_range(min_r: i32, max_r: i32, min_g: i32, max_g: i32, min_b: i32, max_b: i32) -> i64", "img.count_pixels_in_rgb_range(min_r, max_r, min_g, max_g, min_b, max_b)", "Counts pixels whose RGB channels fall within the inclusive byte bounds (useful for automated visual QA).", "gold := img.count_pixels_in_rgb_range(200, 255, 140, 220, 0, 60)"},
                {"Image.luma_spread", "fn (img: Image) luma_spread() -> f32", "img.luma_spread()", "Returns `max_luma - min_luma` (`0.0..1.0`) across the image to detect blank/flat renders.", "assert(img.luma_spread() > 0.1)"},
                {"Image.mean_abs_diff", "fn (img: Image) mean_abs_diff(other: Image) -> f32", "img.mean_abs_diff(other)", "Computes average normalized RGBA channel difference against another same-sized image (GPU-vs-CPU parity gate).", "assert(img.mean_abs_diff(ref_img) < 0.01)"}
            }
        },
        {
            "ext:gfx/surface", "surface", "Immediate-Mode Native GPU 2D SDF Surface & Adaptive Display Loop", "(Metal / Win32 WGL GL 3.3 / X11 GLX GL 3.3 / WebGL2 / CPU Parity Fallback)",
            "Battery-efficient 0/30/120 Hz adaptive GPU 2D SDF canvas backed by Metal on macOS and iOS (with embedded `.metallib` / `MTLBinaryArchive` cache, `CfireSurfaceSceneDelegate`, dirty sub-rect `stb_truetype` UTF-8 atlas uploads, 2-PSO Fast/Rich batching, isolated custom shader effects, and offscreen GPU-vs-CPU parity rendering via `ext:gfx/raster`).",
            {
                {"is_windowed_supported", "fn is_windowed_supported() -> bool", "cfire::surface::is_windowed_supported()", "Returns `true` if a live native GPU window can be opened in the current environment (`false` when `CFIRE_HEADLESS_TEST=1` or headless).", "if surface.is_windowed_supported() { ... }"},
                {"is_low_power_mode", "fn is_low_power_mode() -> bool", "cfire::surface::is_low_power_mode()", "Returns `true` when OS Low Power Mode is active so apps can simplify non-essential ambient motion.", "if surface.is_low_power_mode() { ... }"},
                {"set_frame_mode", "fn set_frame_mode(mode: FrameMode)", "cfire::surface::set_frame_mode(mode)", "Selects frame pacing policy (`Adaptive` 0/30/120 Hz default, `OnDemand`, or `Continuous`).", "surface.set_frame_mode(surface.FrameMode::Adaptive)"},
                {"request_redraw", "fn request_redraw()", "cfire::surface::request_redraw()", "Wakes an idle/on-demand surface to render the next frame immediately.", "surface.request_redraw()"},
                {"request_active_frames", "fn request_active_frames(frames: i32 = 2)", "cfire::surface::request_active_frames(frames)", "Requests `frames` consecutive active full-rate frames during UI transitions before returning to idle 0 Hz.", "surface.request_active_frames(10)"},
                {"request_ambient_fps", "fn request_ambient_fps(fps: i32 = 30)", "cfire::surface::request_ambient_fps(fps)", "Sets background/ambient animation cadence (`0..120`, clamped by Low Power and Thermal state).", "surface.request_ambient_fps(30)"},
                {"metrics", "fn metrics() -> Metrics", "cfire::surface::metrics()", "Returns current logical viewport size, DPI scale, safe-area insets, dark mode, and low-power state.", "m := surface.metrics()"},
                {"pop_input", "fn pop_input() -> InputEvent", "cfire::surface::pop_input()", "Pops the next queued pointer, touch, scroll, or key event (`TouchKind::None` when empty).", "ev := surface.pop_input()"},
                {"inject_touch", "fn inject_touch(kind: TouchKind, x: f32, y: f32, dx: f32 = 0.0, dy: f32 = 0.0, key_code: i32 = 0)", "cfire::surface::inject_touch(kind, x, y, dx, dy, key_code)", "Injects a synthetic input event into the surface queue for deterministic automated playtesting.", "surface.inject_touch(surface.TouchKind::Down, 120.0, 240.0)"},
                {"rect", "fn rect(x: f32, y: f32, w: f32, h: f32) -> Rect", "cfire::surface::rect(x, y, w, h)", "Constructs a `Rect` from origin `(x, y)` and size `(w, h)`.", "btn := surface.rect(16.0, 24.0, 120.0, 44.0)"},
                {"hit_test", "fn hit_test(rc: Rect, px: f32, py: f32) -> bool", "cfire::surface::hit_test(rc, px, py)", "Returns `true` if point `(px, py)` lies inside `rc`.", "if surface.hit_test(btn, ev.x, ev.y) { ... }"},
                {"inset", "fn inset(rc: Rect, dx: f32, dy: f32) -> Rect", "cfire::surface::inset(rc, dx, dy)", "Returns `rc` shrunk inward symmetrically by `(dx, dy)`.", "inner := surface.inset(card, 12.0, 12.0)"},
                {"rgba", "fn rgba(r: f32, g: f32, b: f32, a: f32 = 1.0) -> Color", "cfire::surface::rgba(r, g, b, a)", "Constructs a straight-alpha normalized `Color` (`0.0..1.0` per channel).", "c := surface.rgba(1.0, 0.5, 0.0, 0.8)"},
                {"rgb", "fn rgb(r: f32, g: f32, b: f32) -> Color", "cfire::surface::rgb(r, g, b)", "Constructs an opaque straight-alpha `Color`.", "c := surface.rgb(0.2, 0.6, 1.0)"},
                {"from_hex", "fn from_hex(hex: u32, a: f32 = 1.0) -> Color", "cfire::surface::from_hex(hex, a)", "Converts a 24-bit `0xRRGGBB` hex literal and optional alpha into a `Color`.", "c := surface.from_hex(0x0B162B, 1.0)"},
                {"make_spring", "fn make_spring(initial: f32, stiffness: f32 = 240.0, damping: f32 = 22.0) -> Spring", "cfire::surface::make_spring(initial, stiffness, damping)", "Creates a damped spring animator that automatically wakes adaptive frame pacing while moving.", "mut sp := surface.make_spring(0.0, 240.0, 22.0)"},
                {"Spring.step", "fn (mut s: Spring) step(dt: f32, target: f32) -> f32", "s.step(dt, target)", "Advances the damped spring toward `target` by `dt` seconds and wakes adaptive pacing while unsettled.", "y := sp.step(dt, 100.0)"},
                {"Spring.is_settled", "fn (s: Spring) is_settled(target: f32, eps: f32 = 0.01) -> bool", "s.is_settled(target, eps)", "Returns `true` once position and velocity have settled within `eps` of `target`.", "done := sp.is_settled(100.0, 0.01)"},
                {"make_scroll", "fn make_scroll(max_scroll: f32) -> MomentumScroll", "cfire::surface::make_scroll(max_scroll)", "Creates a vertical inertial scroll state bounded to `[0, max_scroll]`.", "mut sc := surface.make_scroll(400.0)"},
                {"MomentumScroll.begin_drag", "fn (mut m: MomentumScroll) begin_drag()", "m.begin_drag()", "Starts a touch/mouse drag gesture on the scroll container.", "sc.begin_drag()"},
                {"MomentumScroll.drag", "fn (mut m: MomentumScroll) drag(dy: f32, dt: f32)", "m.drag(dy, dt)", "Applies pointer delta `dy` over `dt` seconds and estimates release velocity.", "sc.drag(ev.dy, 0.016)"},
                {"MomentumScroll.end_drag", "fn (mut m: MomentumScroll) end_drag()", "m.end_drag()", "Releases the drag gesture and transitions into inertial glide.", "sc.end_drag()"},
                {"MomentumScroll.step", "fn (mut m: MomentumScroll) step(dt: f32) -> f32", "m.step(dt)", "Integrates inertial deceleration and wakes adaptive pacing while moving.", "off := sc.step(dt)"},
                {"MomentumScroll.is_moving", "fn (m: MomentumScroll) is_moving() -> bool", "m.is_moving()", "Returns `true` while dragging or coasting with non-zero velocity.", "if sc.is_moving() { ... }"},
                {"begin_frame", "fn begin_frame(clear_color: Color = Color{r: 0.0, g: 0.0, b: 0.0, a: 1.0})", "cfire::surface::begin_frame(clear_color)", "Clears the frame command list and clip stack, and sets the clear color.", "surface.begin_frame(surface.from_hex(0x0B162B))"},
                {"push_clip", "fn push_clip(rc: Rect)", "cfire::surface::push_clip(rc)", "Pushes a clip rectangle intersected with the active clip onto the stack.", "surface.push_clip(viewport)"},
                {"pop_clip", "fn pop_clip()", "cfire::surface::pop_clip()", "Pops the top clip rectangle from the clip stack.", "surface.pop_clip()"},
                {"push_rect", "fn push_rect(rc: Rect, radius: f32, border_w: f32, fill: Color, border: Color)", "cfire::surface::push_rect(rc, radius, border_w, fill, border)", "Queues an antialiased rounded rectangle with optional border stroke.", "surface.push_rect(card, 12.0, 1.5, fill, border)"},
                {"push_rounded_rect", "fn push_rounded_rect(rc: Rect, r_tl: f32, r_tr: f32, r_br: f32, r_bl: f32, border_w: f32, fill: Color, border: Color)", "cfire::surface::push_rounded_rect(rc, r_tl, r_tr, r_br, r_bl, border_w, fill, border)", "Queues a rectangle with independent per-corner radii.", "surface.push_rounded_rect(tab, 8.0, 8.0, 0.0, 0.0, 1.0, fill, border)"},
                {"push_dashed_rect", "fn push_dashed_rect(rc: Rect, radius: f32, border_w: f32, dash_len: f32, fill: Color, border: Color)", "cfire::surface::push_dashed_rect(rc, radius, border_w, dash_len, fill, border)", "Queues a rounded rectangle with a dashed perimeter border.", "surface.push_dashed_rect(slot, 6.0, 1.5, 8.0, bg, accent)"},
                {"push_glow_rect", "fn push_glow_rect(rc: Rect, radius: f32, spread: f32, col: Color)", "cfire::surface::push_glow_rect(rc, radius, spread, col)", "Queues a soft optical bloom glow surrounding `rc`.", "surface.push_glow_rect(btn, 10.0, 6.0, accent)"},
                {"push_circle", "fn push_circle(cx: f32, cy: f32, radius: f32, border_w: f32, fill: Color, border: Color)", "cfire::surface::push_circle(cx, cy, radius, border_w, fill, border)", "Queues an antialiased filled/stroked circle centered at `(cx, cy)`.", "surface.push_circle(120.0, 120.0, 24.0, 2.0, fill, border)"},
                {"push_dashed_circle", "fn push_dashed_circle(cx: f32, cy: f32, radius: f32, border_w: f32, dash_count: f32, rot_rad: f32, fill: Color, border: Color)", "cfire::surface::push_dashed_circle(cx, cy, radius, border_w, dash_count, rot_rad, fill, border)", "Queues a dashed ring with configurable dash count and rotation angle.", "surface.push_dashed_circle(120.0, 120.0, 26.0, 2.0, 8.0, 0.0, clear, accent)"},
                {"push_line", "fn push_line(x1: f32, y1: f32, x2: f32, y2: f32, thickness: f32, col: Color, dashed: bool = false)", "cfire::surface::push_line(x1, y1, x2, y2, thickness, col, dashed)", "Queues an antialiased solid or dashed capsule segment.", "surface.push_line(10.0, 20.0, 110.0, 20.0, 2.0, accent, false)"},
                {"push_glow_line", "fn push_glow_line(x1: f32, y1: f32, x2: f32, y2: f32, core_w: f32, bloom_r: f32, cadence: i32, casing: bool, col: Color)", "cfire::surface::push_glow_line(x1, y1, x2, y2, core_w, bloom_r, cadence, casing, col)", "Queues a glowing beam with 5 line cadences and optional crossing bridge casing.", "surface.push_glow_line(20.0, 80.0, 220.0, 80.0, 2.5, 8.0, 0, true, accent)"},
                {"push_tri", "fn push_tri(x0: f32, y0: f32, x1: f32, y1: f32, x2: f32, y2: f32, col: Color)", "cfire::surface::push_tri(x0, y0, x1, y1, x2, y2, col)", "Queues an antialiased filled triangle.", "surface.push_tri(20.0, 20.0, 60.0, 20.0, 40.0, 60.0, accent)"},
                {"push_arc", "fn push_arc(x0: f32, y0: f32, cx: f32, cy: f32, x1: f32, y1: f32, thickness: f32, col: Color, dashed: bool = false, arrowhead: bool = false)", "cfire::surface::push_arc(x0, y0, cx, cy, x1, y1, thickness, col, dashed, arrowhead)", "Queues a quadratic Bezier arc with optional dashing and terminal arrowhead.", "surface.push_arc(10.0, 80.0, 60.0, 20.0, 110.0, 80.0, 2.0, accent, true, true)"},
                {"push_icon", "fn push_icon(cx: f32, cy: f32, size_pt: f32, icon: Icon, thickness: f32, col: Color)", "cfire::surface::push_icon(cx, cy, size_pt, icon, thickness, col)", "Queues one of the 25 built-in vector UI icons.", "surface.push_icon(48.0, 48.0, 22.0, surface.Icon::Star, 2.0, accent)"},
                {"push_grid", "fn push_grid(rc: Rect, step_pt: f32, thickness: f32, col: Color)", "cfire::surface::push_grid(rc, step_pt, thickness, col)", "Queues uniform blueprint grid lines spaced by `step_pt` inside `rc`.", "surface.push_grid(board_rc, 32.0, 1.0, grid_col)"},
                {"push_hatch_rect", "fn push_hatch_rect(rc: Rect, radius: f32, border_w: f32, spacing_pt: f32, fill: Color, hatch: Color, border: Color)", "cfire::surface::push_hatch_rect(rc, radius, border_w, spacing_pt, fill, hatch, border)", "Queues a filled rectangle overlaid with clipped 45-degree diagonal hatching and border.", "surface.push_hatch_rect(wall, 4.0, 1.5, 8.0, fill, hatch, border)"},
                {"push_scanlines", "fn push_scanlines(rc: Rect, spacing_pt: f32, col: Color)", "cfire::surface::push_scanlines(rc, spacing_pt, col)", "Queues subtle horizontal CRT/instrument scanline strips over `rc`.", "surface.push_scanlines(screen_rc, 4.0, scan_col)"},
                {"push_text", "fn push_text(x: f32, y: f32, size_pt: f32, align: Align, font_id: i32, col: Color, text: str)", "cfire::surface::push_text(x, y, size_pt, align, font_id, col, text)", "Queues antialiased UTF-8 text from the dynamic dirty-tracked glyph atlas.", "surface.push_text(215.0, 24.0, 20.0, surface.Align::Center, 0, fg, \"KEYR — 4×4\")"},
                {"font_id", "fn font_id(role: FontRole) -> i32", "cfire::surface::font_id(role)", "Returns the reserved `font_id` (`0..3`) corresponding to a semantic `FontRole`.", "fid := surface.font_id(surface.FontRole::Bold)"},
                {"load_font", "fn load_font(path: str) -> i32!", "cfire::surface::load_font(path)", "Loads a `.ttf`/`.ttc`/`.otf` font file into a new slot (`>= 4`) and returns its `font_id`.", "fid := try surface.load_font(\"assets/mono.ttf\")"},
                {"load_font_bytes", "fn load_font_bytes(data: []byte) -> i32!", "cfire::surface::load_font_bytes(data)", "Loads TrueType/OpenType font bytes into a new slot (`>= 4`) and returns its `font_id`.", "fid := try surface.load_font_bytes(ttf_bytes)"},
                {"set_font", "fn set_font(role: FontRole, path: str) -> void!", "cfire::surface::set_font(role, path)", "Overrides a semantic `FontRole` (`Sans`, `Mono`, `Bold`, `MonoBold`) with a `.ttf`/`.ttc`/`.otf` file.", "try surface.set_font(surface.FontRole::Bold, \"assets/fonts/Inter-Bold.ttf\")"},
                {"set_font_bytes", "fn set_font_bytes(role: FontRole, data: []byte) -> void!", "cfire::surface::set_font_bytes(role, data)", "Overrides a semantic `FontRole` with in-memory TrueType/OpenType bytes and invalidates cached atlas glyphs.", "try surface.set_font_bytes(surface.FontRole::MonoBold, mono_bold_ttf)"},
                {"measure_text", "fn measure_text(text: str, size_pt: f32, font_id: i32 = 0) -> TextMetrics", "cfire::surface::measure_text(text, size_pt, font_id)", "Measures UTF-8 string width, height, ascent, and descent in logical points.", "tm := surface.measure_text(\"SCORE\", 16.0, 0)"},
                {"wrap_text", "fn wrap_text(text: str, max_width: f32, size_pt: f32, font_id: i32 = 0) -> []str", "cfire::surface::wrap_text(text, max_width, size_pt, font_id)", "Word-wraps UTF-8 text into lines fitting within `max_width` points.", "lines := surface.wrap_text(\"Adaptive 120 Hz Metal\", 140.0, 14.0, 0)"},
                {"upload_texture", "fn upload_texture(img: raster.Image) -> i32!", "cfire::surface::upload_texture(img)", "Uploads an `ext:gfx/raster` `Image` to a texture slot (`> 0`) for GPU/CPU sampling.", "slot := try surface.upload_texture(sprite_img)"},
                {"free_texture", "fn free_texture(slot: i32)", "cfire::surface::free_texture(slot)", "Releases a previously uploaded texture slot.", "surface.free_texture(slot)"},
                {"push_texture", "fn push_texture(slot: i32, dst: Rect, tint: Color = Color{r: 1.0, g: 1.0, b: 1.0, a: 1.0}, corner_radius: f32 = 0.0)", "cfire::surface::push_texture(slot, dst, tint, corner_radius)", "Draws an uploaded texture slot into `dst` with optional tint and rounded corners.", "surface.push_texture(slot, surface.rect(20.0, 20.0, 64.0, 64.0))"},
                {"register_custom_effect", "fn register_custom_effect(name: str, metal_fn_src: str, glsl_fn_src: str = \"\") -> i32!", "cfire::surface::register_custom_effect(name, metal_fn_src, glsl_fn_src)", "Compiles an isolated custom fragment shader effect (`cfire_custom_effect`) cached via `MTLBinaryArchive` and returns its `effect_id`.", "eff := try surface.register_custom_effect(\"tint\", msl_code)"},
                {"set_custom_cpu_fallback", "fn set_custom_cpu_fallback(effect_id: i32, cb: fn(CustomEvalCtx) -> Color)", "cfire::surface::set_custom_cpu_fallback(effect_id, cb)", "Registers a CPU fallback evaluator used by `render_offscreen(false)` or targets without GPU offscreen shader execution.", "surface.set_custom_cpu_fallback(eff, eval_grad_cpu)"},
                {"has_gpu_offscreen", "fn has_gpu_offscreen() -> bool", "cfire::surface::has_gpu_offscreen()", "Returns `true` when GPU-accelerated offscreen custom shader execution is supported in the current environment.", "if surface.has_gpu_offscreen() { ... }"},
                {"push_custom", "fn push_custom(effect_id: i32, rc: Rect, col: Color, border_col: Color, p0_x: f32 = 0.0, p0_y: f32 = 0.0, p0_z: f32 = 0.0, p0_w: f32 = 0.0, p1_x: f32 = 0.0, p1_y: f32 = 0.0)", "cfire::surface::push_custom(effect_id, rc, col, border_col, p0_x, p0_y, p0_z, p0_w, p1_x, p1_y)", "Invokes a registered custom shader effect inside `rc` without polluting core UI shaders.", "surface.push_custom(eff, card, fill, border, 1.0, 0.0, 0.0, 0.0)"},
                {"init_headless", "fn init_headless(width_pt: f32 = 430.0, height_pt: f32 = 932.0, scale: f32 = 2.0)", "cfire::surface::init_headless(width_pt, height_pt, scale)", "Initializes an offscreen/headless surface session with synthetic viewport metrics for CI QA.", "surface.init_headless(320.0, 240.0, 2.0)"},
                {"set_headless_metrics", "fn set_headless_metrics(width_pt: f32, height_pt: f32, scale: f32 = 2.0)", "cfire::surface::set_headless_metrics(width_pt, height_pt, scale)", "Updates logical viewport dimensions and DPI scale during headless QA.", "surface.set_headless_metrics(390.0, 844.0, 3.0)"},
                {"advance_headless_time", "fn advance_headless_time(dt_sec: f32)", "cfire::surface::advance_headless_time(dt_sec)", "Advances shader `time_sec` deterministically during headless QA tests.", "surface.advance_headless_time(0.016)"},
                {"headless_cmd_count", "fn headless_cmd_count() -> i32", "cfire::surface::headless_cmd_count()", "Returns the number of queued draw commands in the current frame after clip-culling.", "n := surface.headless_cmd_count()"},
                {"render_offscreen", "fn render_offscreen(prefer_gpu: bool = true) -> raster.Image!", "cfire::surface::render_offscreen(prefer_gpu)", "Renders the current frame offscreen (Metal GPU when `prefer_gpu` is true, or CPU reference renderer when false) into a `raster.Image`.", "img := try surface.render_offscreen(true)"},
                {"shutdown_headless", "fn shutdown_headless()", "cfire::surface::shutdown_headless()", "Clears queued commands and resets headless surface state.", "surface.shutdown_headless()"},
                {"run", "fn run(title: str, width: i32, height: i32, on_frame: fn(f32) -> void, on_lifecycle: fn(bool) -> void) -> void!", "cfire::surface::run(title, width, height, on_frame, on_lifecycle)", "Opens the native GPU window/scene loop and invokes `on_frame(dt)` and `on_lifecycle(active)` callbacks.", "try surface.run(\"MyApp\", 430, 932, render_frame, on_lifecycle)"}
            }
        },
        {
            "ext:haptics", "haptics", "Cross-Platform Tactile Haptics & Detent Engine", "(CoreHaptics / NSHapticFeedbackManager / safe no-op)",
            "Cross-platform tactile feedback API backed by `CoreHaptics` and UIKit feedback generators on iOS, `NSHapticFeedbackManager` on macOS trackpads, and honest capability reporting (`is_supported() == false`, documented safe no-op) on Linux, Windows, and WebAssembly.",
            {
                {"is_supported", "fn is_supported() -> bool", "cfire::haptics::is_supported()", "Returns `true` when tactile haptic actuators are supported on the active OS target (iOS and macOS).", "if haptics.is_supported() { haptics.selection() }"},
                {"init", "fn init()", "cfire::haptics::init()", "Pre-warms the native haptic engine if supported by the current OS.", "haptics.init()"},
                {"on_lifecycle", "fn on_lifecycle(active: bool)", "cfire::haptics::on_lifecycle(active)", "Notifies the haptic engine of app foreground/background transitions so iOS `CHHapticEngine` stops cleanly when backgrounded.", "haptics.on_lifecycle(true)"},
                {"impact", "fn impact(style: i32 = 1)", "cfire::haptics::impact(style)", "Triggers a tactile impact pulse (`0=light`, `1=medium`, `2=heavy`, `3=rigid`, `4=soft`).", "haptics.impact(1)"},
                {"selection", "fn selection()", "cfire::haptics::selection()", "Triggers a crisp UI detent/picker selection click.", "haptics.selection()"},
                {"notify", "fn notify(kind: i32 = 0)", "cfire::haptics::notify(kind)", "Triggers a semantic feedback pattern (`0=success`, `1=warning`, `2=error`).", "haptics.notify(0)"},
                {"transient", "fn transient(intensity: f32 = 0.7, sharpness: f32 = 0.5)", "cfire::haptics::transient(intensity, sharpness)", "Fires a parameterized transient impulse (`0.0..1.0` intensity and sharpness).", "haptics.transient(0.85, 0.75)"},
                {"set_continuous", "fn set_continuous(active: bool, intensity: f32 = 0.4, sharpness: f32 = 0.4)", "cfire::haptics::set_continuous(active, intensity, sharpness)", "Starts, updates, or stops continuous tactile modulation during dial scrubbing.", "haptics.set_continuous(true, 0.35, 0.5)"}
            }
        },
        {
            "ext:net/ssh", "ssh", "First-Class SSH Client, PTY, SFTP & Port Forwarding", "-lssh (libssh)",
            "SSHv2 client, interactive PTY terminal sessions, one-shot command execution, SFTP file transfers, and TCP port forwarding backed by `libssh` (`CFIRE_HAS_LIBSSH=1`) with deterministic loopback/mock support (`ssh.enable_mock_server()`) for headless testing.",
            {
                {"connect", "fn connect(host: str, port: u16 = 22, user: str = \"\", timeout_ms: i64 = 10000) -> Session!", "cfire::ssh::connect(host, port, user, timeout_ms)", "Connects an SSH session to `host:port` as `user` (default: the local login name, like ssh(1)).", "mut sess := try ssh.connect(\"build-box\", 22, \"deploy\")"},
                {"enable_mock_server", "fn enable_mock_server(enabled: bool = true)", "cfire::ssh::enable_mock_server(enabled)", "Enables or disables the deterministic in-memory loopback SSH/PTY/SFTP mock server for unit tests.", "ssh.enable_mock_server(true)"},
                {"Session.host_key_fingerprint", "fn (sess: Session) host_key_fingerprint() -> str", "sess.host_key_fingerprint()", "Returns the connected server's public key fingerprint in `SHA256:<base64>` format.", "fp := sess.host_key_fingerprint()"},
                {"Session.is_known_host", "fn (sess: Session) is_known_host() -> bool", "sess.is_known_host()", "Checks whether the server's public key matches `~/.ssh/known_hosts`.", "if !sess.is_known_host() { ... }"},
                {"Session.write_known_host", "fn (mut sess: Session) write_known_host() -> void!", "sess.write_known_host()", "Appends the server's public key to `~/.ssh/known_hosts` (TOFU).", "try sess.write_known_host()"},
                {"Session.auth_publickey_mem", "fn (mut sess: Session) auth_publickey_mem(private_key_pem: str, passphrase: str = \"\") -> void!", "sess.auth_publickey_mem(private_key_pem, passphrase)", "Authenticates using an in-memory private key (PEM/OpenSSH) without writing temporary files to disk.", "try sess.auth_publickey_mem(pem_key, \"\")"},
                {"Session.auth_publickey_file", "fn (mut sess: Session) auth_publickey_file(private_key_path: str, passphrase: str = \"\") -> void!", "sess.auth_publickey_file(private_key_path, passphrase)", "Authenticates using a private key file on disk.", "try sess.auth_publickey_file(\"/Users/me/.ssh/id_ed25519\", \"\")"},
                {"Session.auth_password", "fn (mut sess: Session) auth_password(password: str) -> void!", "sess.auth_password(password)", "Authenticates using password authentication.", "try sess.auth_password(secret_pw)"},
                {"Session.auth_agent", "fn (mut sess: Session) auth_agent() -> void!", "sess.auth_agent()", "Authenticates via the local `ssh-agent` (`SSH_AUTH_SOCK`).", "try sess.auth_agent()"},
                {"Session.exec", "fn (mut sess: Session) exec(command: str) -> ExecResult!", "sess.exec(command)", "Executes a one-shot remote command and returns `ExecResult{exit_code, stdout, stderr}`.", "res := try sess.exec(\"uname -a\")"},
                {"Session.open_pty", "fn (mut sess: Session) open_pty(term: str = \"xterm-256color\", cols: i32 = 80, rows: i32 = 24) -> Channel!", "sess.open_pty(term, cols, rows)", "Opens an interactive PTY shell channel with initial terminal type and dimensions.", "mut ch := try sess.open_pty(\"xterm-256color\", 120, 36)"},
                {"Session.open_forward", "fn (mut sess: Session) open_forward(remote_host: str, remote_port: u16, source_host: str = \"127.0.0.1\", local_port: u16 = 0) -> Channel!", "sess.open_forward(remote_host, remote_port, source_host, local_port)", "Opens a direct TCP/IP port-forwarding channel (`ssh_channel_open_forward`).", "mut fwd := try sess.open_forward(\"127.0.0.1\", 5432)"},
                {"Session.sftp_write_text", "fn (mut sess: Session) sftp_write_text(remote_path: str, text: str, mode: u32 = 0644) -> void!", "sess.sftp_write_text(remote_path, text, mode)", "Uploads UTF-8 `text` to `remote_path` over SFTP.", "try sess.sftp_write_text(\"/remote/app.conf\", cfg_text)"},
                {"Session.sftp_write_bytes", "fn (mut sess: Session) sftp_write_bytes(remote_path: str, data: []byte, mode: u32 = 0644) -> void!", "sess.sftp_write_bytes(remote_path, data, mode)", "Uploads binary `data` to `remote_path` over SFTP.", "try sess.sftp_write_bytes(\"/remote/app.bin\", raw_bytes)"},
                {"Session.sftp_read_text", "fn (mut sess: Session) sftp_read_text(remote_path: str) -> str!", "sess.sftp_read_text(remote_path)", "Downloads the UTF-8 text contents of `remote_path` over SFTP.", "body := try sess.sftp_read_text(\"/remote/app.conf\")"},
                {"Session.sftp_read_bytes", "fn (mut sess: Session) sftp_read_bytes(remote_path: str) -> []byte!", "sess.sftp_read_bytes(remote_path)", "Downloads the raw binary bytes of `remote_path` over SFTP.", "raw := try sess.sftp_read_bytes(\"/remote/app.bin\")"},
                {"Session.sftp_list_dir", "fn (mut sess: Session) sftp_list_dir(remote_path: str) -> []SftpEntry!", "sess.sftp_list_dir(remote_path)", "Lists directory entries in `remote_path` over SFTP.", "entries := try sess.sftp_list_dir(\"/remote\")"},
                {"Session.sftp_mkdir", "fn (mut sess: Session) sftp_mkdir(remote_path: str, mode: u32 = 0755) -> void!", "sess.sftp_mkdir(remote_path, mode)", "Creates a remote directory over SFTP.", "try sess.sftp_mkdir(\"/remote/releases\")"},
                {"Session.sftp_remove", "fn (mut sess: Session) sftp_remove(remote_path: str) -> void!", "sess.sftp_remove(remote_path)", "Removes a remote file over SFTP.", "try sess.sftp_remove(\"/remote/old.tmp\")"},
                {"Session.close", "fn (mut sess: Session) close()", "sess.close()", "Disconnects and frees the SSH session.", "defer sess.close()"},
                {"Channel.read_text", "fn (mut ch: Channel) read_text(max_bytes: usize = 4096) -> str!", "ch.read_text(max_bytes)", "Non-blockingly reads up to `max_bytes` of UTF-8 text from the SSH channel (`\"\"` when no data is currently ready).", "chunk := try ch.read_text(4096)"},
                {"Channel.read_bytes", "fn (mut ch: Channel) read_bytes(max_bytes: usize = 4096) -> []byte!", "ch.read_bytes(max_bytes)", "Non-blockingly reads up to `max_bytes` of raw bytes from the SSH channel.", "raw := try ch.read_bytes(4096)"},
                {"Channel.write_text", "fn (mut ch: Channel) write_text(text: str) -> usize!", "ch.write_text(text)", "Writes UTF-8 `text` into the SSH channel (e.g. PTY stdin).", "_ = try ch.write_text(\"ls -la\\n\")"},
                {"Channel.write_bytes", "fn (mut ch: Channel) write_bytes(data: []byte) -> usize!", "ch.write_bytes(data)", "Writes binary `data` into the SSH channel.", "_ = try ch.write_bytes(raw)"},
                {"Channel.resize_pty", "fn (mut ch: Channel) resize_pty(cols: i32, rows: i32) -> void!", "ch.resize_pty(cols, rows)", "Dynamically resizes an open interactive PTY (`ssh_channel_change_pty_size`).", "try ch.resize_pty(140, 42)"},
                {"Channel.is_eof", "fn (ch: Channel) is_eof() -> bool", "ch.is_eof()", "Returns `true` if the remote channel has reached EOF.", "if ch.is_eof() { break }"},
                {"Channel.close", "fn (mut ch: Channel) close()", "ch.close()", "Sends EOF and closes the SSH channel.", "defer ch.close()"}
            }
        },
        {
            "ext:platform", "platform", "OS Share Sheets & File Reveal Integration", "(UIKit / AppKit / Win32 / XDG / WebShare)",
            "Thin, graceful cross-platform bridge for native OS share sheets (`UIActivityViewController` on iOS, `NSSharingServicePicker` on macOS, Web Share/Download on WebAssembly) and file explorer reveal (`Finder`, `Explorer`, `xdg-open`), returning clean typed errors on headless or unsupported targets.",
            {
                {"is_share_supported", "fn is_share_supported() -> bool", "cfire::platform::is_share_supported()", "Returns `true` if native share sheet UI is supported in the current environment (`false` when headless or on Linux/Windows desktop).", "if platform.is_share_supported() { ... }"},
                {"share_file", "fn share_file(path: str, title: str = \"\") -> void!", "cfire::platform::share_file(path, title)", "Opens the OS share sheet (or triggers browser file download on WebAssembly) for the file at `path`.", "try platform.share_file(card_png, \"Daily Result\")"},
                {"share_text", "fn share_text(text: str, title: str = \"\") -> void!", "cfire::platform::share_text(text, title)", "Opens the OS share sheet (or Web Share / clipboard on WebAssembly) for plain text.", "try platform.share_text(summary, \"Score\")"},
                {"reveal_file", "fn reveal_file(path: str) -> void!", "cfire::platform::reveal_file(path)", "Reveals a file in Finder (macOS), Windows Explorer (`explorer /select`), or the desktop file manager (`xdg-open`).", "try platform.reveal_file(export_path)"}
            }
        },
        {
            "ext:tako", "tako", "Tako Cloud SDK Primitives (S3, SQS, Runtime Bridge)", "(header-only / libtako)",
            "Tako Cloud runtime primitives, multi-domain/SSR/webhook/OAuth bridge, and S3/SQS storage services (`ext:tako`).",
            {
                {"NewS3Service", "fn NewS3Service() -> S3Service", "cfire::tako::NewS3Service()", "Creates an S3 compatible storage service client.", "s3 := tako.NewS3Service()"},
                {"NewSQSService", "fn NewSQSService() -> SQSService", "cfire::tako::NewSQSService()", "Creates an SQS compatible message queue service client.", "sqs := tako.NewSQSService()"},
                {"S3Service.CreateBucket", "fn (mut s: S3Service) CreateBucket(name: str) -> void!", "s.CreateBucket(name)", "Creates a storage bucket.", "try s3.CreateBucket(\"b\")"},
                {"S3Service.PutObject", "fn (mut s: S3Service) PutObject(bucket: str, key: str, data: str, content_type: str) -> str!", "s.PutObject(bucket, key, data, content_type)", "Uploads an object and returns its ETag.", "etag := try s3.PutObject(\"b\", \"k\", \"d\", \"text/plain\")"},
                {"S3Service.GetObject", "fn (mut s: S3Service) GetObject(bucket: str, key: str) -> S3Object!", "s.GetObject(bucket, key)", "Downloads an object from storage.", "obj := try s3.GetObject(\"b\", \"k\")"},
                {"SQSService.CreateQueue", "fn (mut s: SQSService) CreateQueue(name: str, fifo: bool = false) -> str!", "s.CreateQueue(name, fifo)", "Creates a message queue and returns its URL.", "q := try sqs.CreateQueue(\"q\", true)"},
                {"SQSService.SendMessage", "fn (mut s: SQSService) SendMessage(queue_url: str, body: str, group: str = \"\", dedup: str = \"\") -> str!", "s.SendMessage(queue_url, body, group, dedup)", "Publishes a message to the queue.", "id := try sqs.SendMessage(q, \"body\")"},
                {"SQSService.ReceiveMessages", "fn (mut s: SQSService) ReceiveMessages(queue_url: str, max_messages: i32 = 1) -> []SQSMessage!", "s.ReceiveMessages(queue_url, max_messages)", "Receives available messages from the queue.", "msgs := try sqs.ReceiveMessages(q, 1)"},
                {"entity", "fn entity[T](name: str) -> Entity[T]", "cfire::tako::entity<T>(name)", "Declares a Datastore entity kind.", "users := tako.entity[User](\"User\")"},
                {"bucket", "fn bucket(name: str) -> Bucket", "cfire::tako::bucket(name)", "Declares a GCS bucket.", "uploads := tako.bucket(\"uploads\")"},
                {"disk", "fn disk(name: str, opts: DiskOpts = DiskOpts{}) -> Disk", "cfire::tako::disk(name, opts)", "Declares a disk.", "d := tako.disk(\"scratch\")"},
                {"queue", "fn queue[T](name: str, opts: QueueOpts = QueueOpts{}) -> Queue[T]", "cfire::tako::queue<T>(name, opts)", "Declares a queue.", "q := tako.queue[Job](\"jobs\")"},
                {"topic", "fn topic[T](name: str) -> Topic[T]", "cfire::tako::topic<T>(name)", "Declares a topic.", "t := tako.topic[Event](\"events\")"},
                {"job", "fn job[T](name: str) -> Job[T]", "cfire::tako::job<T>(name)", "Declares a job.", "j := tako.job[Task](\"batch\")"},
                {"cache", "fn cache[T](name: str, ttl_sec: i32 = 300) -> Cache[T]", "cfire::tako::cache<T>(name, ttl_sec)", "Declares a cache.", "c := tako.cache[str](\"c\", 60)"},
                {"lock", "fn lock(name: str) -> Lock", "cfire::tako::lock(name)", "Declares a lease lock.", "lk := tako.lock(\"sync\")"},
                {"secret", "fn secret(name: str) -> Secret", "cfire::tako::secret(name)", "Declares a secret.", "s := tako.secret(\"API_KEY\")"},
                {"counter", "fn counter(name: str) -> Counter", "cfire::tako::counter(name)", "Declares a counter.", "c := tako.counter(\"reqs\")"},
                {"histogram", "fn histogram(name: str) -> Histogram", "cfire::tako::histogram(name)", "Declares a histogram.", "h := tako.histogram(\"dur\")"},
                {"site", "fn site(dir: str, opts: SiteOpts = SiteOpts{}) -> Site", "cfire::tako::site(dir, opts)", "Declares a static/SSR site.", "s := tako.site(\"./web\")"},
                {"service", "fn service(name_or_opts: any, opts: ServiceOpts = ServiceOpts{}) -> ServiceOpts", "cfire::tako::service(name_or_opts, opts)", "Declares service configuration.", "_ = tako.service(\"app\", tako.ServiceOpts{})"},
                {"auth", "fn auth(...providers: any) -> str", "cfire::tako::auth(providers)", "Declares authentication.", "_ = tako.auth(tako.AuthOpts{oauth: true})"},
                {"role", "fn role(name: str) -> str", "cfire::tako::role(name)", "Declares a role.", "_ = tako.role(\"admin\")"},
                {"require_role", "fn require_role(name: str) -> str", "cfire::tako::require_role(name)", "Requires a role.", "r := tako.require_role(\"admin\")"},
                {"alert_email", "fn alert_email(addr: str) -> str", "cfire::tako::alert_email(addr)", "Declares an email alert channel.", "ch := tako.alert_email(\"ops@example.com\")"},
                {"alert_webhook", "fn alert_webhook(url: str) -> str", "cfire::tako::alert_webhook(url)", "Declares a webhook alert channel.", "ch := tako.alert_webhook(\"https://hooks.example.com\")"},
                {"alert_topic", "fn alert_topic(topic: any) -> str", "cfire::tako::alert_topic(topic)", "Declares a topic alert channel.", "ch := tako.alert_topic(alerts)"},
                {"alert", "fn alert(cond: any, ...channels: any) -> str", "cfire::tako::alert(cond, channels)", "Declares a Cloud Monitoring alert.", "_ = tako.alert(\"5xx_rate > 0.01\", ch)"},
                {"api", "fn api(route: str, handler: any, opts: RouteOpts = RouteOpts{}) -> any", "cfire::tako::api(route, handler, opts)", "Declares an API endpoint.", "_ = tako.api(\"GET /health\", handler)"},
                {"page", "fn page(route: str, handler: any, opts: RouteOpts = RouteOpts{}) -> any", "cfire::tako::page(route, handler, opts)", "Declares a Page endpoint.", "_ = tako.page(\"GET /\", home_page)"},
                {"webhook", "fn webhook(route: str, handler: any, opts: RouteOpts = RouteOpts{}) -> any", "cfire::tako::webhook(route, handler, opts)", "Declares a signed webhook endpoint.", "_ = tako.webhook(\"POST /hooks\", hook_fn)"},
                {"worker", "fn worker(q: any, handler: any) -> any", "cfire::tako::worker(q, handler)", "Declares a queue worker.", "_ = tako.worker(jobs, run_job)"},
                {"subscribe", "fn subscribe(t: any, handler: any) -> any", "cfire::tako::subscribe(t, handler)", "Declares a topic subscriber.", "_ = tako.subscribe(events, on_ev)"},
                {"subscribe_bucket", "fn subscribe_bucket(b: Bucket, handler: any) -> any", "cfire::tako::subscribe_bucket(b, handler)", "Declares a bucket event subscriber.", "_ = tako.subscribe_bucket(uploads, on_put)"},
                {"cron", "fn cron(schedule: str, handler: any, opts: CronOpts = CronOpts{}) -> any", "cfire::tako::cron(schedule, handler, opts)", "Declares a scheduled cron handler.", "_ = tako.cron(\"every 1h\", cleanup)"},
                {"runner", "fn runner(j: any, handler: any) -> any", "cfire::tako::runner(j, handler)", "Declares a job runner.", "_ = tako.runner(batch, run_batch)"},
                {"singleton", "fn singleton(handler: any) -> any", "cfire::tako::singleton(handler)", "Declares a singleton loop.", "_ = tako.singleton(loop_fn)"},
                {"new_test_app", "fn new_test_app() -> TestApp", "cfire::tako::new_test_app()", "Creates a TestApp.", "mut app := tako.new_test_app()"},
                {"ctx_from_req", "fn ctx_from_req(req: HttpReq) -> Ctx", "cfire::tako::ctx_from_req(req)", "Extracts Ctx from HttpReq.", "ctx := tako.ctx_from_req(req)"},
                {"json_res", "fn json_res(status: i32, body: str) -> HttpRes", "cfire::tako::json_res(status, body)", "Constructs a JSON HTTP response.", "res := tako.json_res(200, \"{}\")"},
                {"page_res", "fn page_res(status: i32, val: any) -> HttpRes", "cfire::tako::page_res(status, val)", "Constructs an HTML/redirect HTTP response.", "res := tako.page_res(200, \"<h1>Hi</h1>\")"},
                {"blob_res", "fn blob_res(b: Blob) -> HttpRes", "cfire::tako::blob_res(b)", "Constructs a Blob HTTP response.", "res := tako.blob_res(blob)"},
                {"redirect", "fn redirect(status: i32, location: str) -> str", "cfire::tako::redirect(status, location)", "Constructs a redirect payload.", "loc := tako.redirect(302, \"/\")"},
                {"bad_request", "fn bad_request(msg: str) -> str", "cfire::tako::bad_request(msg)", "400 error helper.", "return error(tako.bad_request(\"invalid\"))"},
                {"unauthorized", "fn unauthorized(msg: str) -> str", "cfire::tako::unauthorized(msg)", "401 error helper.", "return error(tako.unauthorized(\"denied\"))"},
                {"forbidden", "fn forbidden(msg: str) -> str", "cfire::tako::forbidden(msg)", "403 error helper.", "return error(tako.forbidden(\"forbidden\"))"},
                {"not_found", "fn not_found(msg: str) -> str", "cfire::tako::not_found(msg)", "404 error helper.", "return error(tako.not_found(\"missing\"))"},
                {"conflict", "fn conflict(msg: str) -> str", "cfire::tako::conflict(msg)", "409 error helper.", "return error(tako.conflict(\"exists\"))"},
                {"boot", "fn boot()", "cfire::tako::boot()", "Boots libtako runtime.", "tako.boot()"},
                {"register_entity", "fn register_entity(name: str, id_field: str, indexes: str, composites: str)", "cfire::tako::register_entity(name, id_field, indexes, composites)", "Registers an entity schema.", "tako.register_entity(\"User\", \"id\", \"\", \"[]\")"},
                {"register_roles", "fn register_roles(roles_csv: str)", "cfire::tako::register_roles(roles_csv)", "Registers roles.", "tako.register_roles(\"admin\")"},
                {"mount_json", "fn mount_json(pattern: str, handler: any, opts: MountOpts = MountOpts{})", "cfire::tako::mount_json(pattern, handler, opts)", "Mounts JSON route.", "tako.mount_json(\"GET /hi\", handler)"},
                {"mount_json_opts", "fn mount_json_opts(pattern: str, handler: any, opts_json: str)", "cfire::tako::mount_json_opts(pattern, handler, opts_json)", "Mounts JSON route with JSON opts.", "tako.mount_json_opts(\"GET /hi\", handler, \"{}\")"},
                {"mount_webhook", "fn mount_webhook(pattern: str, handler: any, opts_json: str)", "cfire::tako::mount_webhook(pattern, handler, opts_json)", "Mounts webhook route.", "tako.mount_webhook(\"POST /wh\", handler, \"{}\")"},
                {"mount_page", "fn mount_page(pattern: str, handler: any, opts_json: str)", "cfire::tako::mount_page(pattern, handler, opts_json)", "Mounts page route.", "tako.mount_page(\"GET /\", handler, \"{}\")"},
                {"mount_blob", "fn mount_blob(pattern: str, handler: any, opts_json: str)", "cfire::tako::mount_blob(pattern, handler, opts_json)", "Mounts blob route.", "tako.mount_blob(\"GET /file\", handler, \"{}\")"},
                {"mount_site", "fn mount_site(dir: str, opts_json: str = \"{}\")", "cfire::tako::mount_site(dir, opts_json)", "Mounts static/SSR site.", "tako.mount_site(\"./web\")"},
                {"mount_oauth", "fn mount_oauth(providers_csv: str)", "cfire::tako::mount_oauth(providers_csv)", "Mounts OAuth 2.1 endpoints.", "tako.mount_oauth(\"google\")"},
                {"register_worker", "fn register_worker(var_name: str, queue_name: str, handler: any)", "cfire::tako::register_worker(var_name, queue_name, handler)", "Registers worker.", "tako.register_worker(\"w\", \"jobs\", fn_w)"},
                {"register_cron", "fn register_cron(var_name: str, schedule: str, singleflight: bool, handler: any)", "cfire::tako::register_cron(var_name, schedule, singleflight, handler)", "Registers cron.", "tako.register_cron(\"c\", \"every 1h\", true, fn_c)"},
                {"serve", "fn serve(opts: ServeOpts = ServeOpts{}) -> i32", "cfire::tako::serve(opts)", "Starts server.", "_ = tako.serve()"},
                {"prepare_site_set", "fn prepare_site_set(set_key: str, base_dir: str, overlay_json: str) -> void!", "cfire::tako::prepare_site_set(set_key, base_dir, overlay_json)", "Prepares immutable template set.", "try tako.prepare_site_set(\"s1\", \"./web\", \"{}\")"},
                {"render_site_set", "fn render_site_set(ctx: Ctx, set_key: str, tmpl_name: str, with_layout: bool, view_model_json: str) -> str!", "cfire::tako::render_site_set(ctx, set_key, tmpl_name, with_layout, view_model_json)", "Renders template set with CSRF.", "html := try tako.render_site_set(ctx, \"s1\", \"home.html\", true, \"{}\")"},
                {"Ctx.host", "fn (c: Ctx) host() -> str", "c.host()", "Returns normalized request hostname.", "h := ctx.host()"},
                {"Ctx.header", "fn (c: Ctx) header(name: str) -> str", "c.header(name)", "Returns request header.", "v := ctx.header(\"X-Custom\")"},
                {"Ctx.req_header", "fn (c: Ctx) req_header(name: str) -> str", "c.req_header(name)", "Returns request header.", "v := ctx.req_header(\"X-Custom\")"},
                {"Ctx.user", "fn (c: Ctx) user() -> User?", "c.user()", "Returns authenticated user if present.", "u := ctx.user()"},
                {"Ctx.now_unix", "fn (c: Ctx) now_unix() -> i64", "c.now_unix()", "Current unix timestamp.", "ts := ctx.now_unix()"},
                {"Ctx.log_info", "fn (c: Ctx) log_info(msg: str, ...kvs: any)", "c.log_info(msg)", "Logs structured info.", "ctx.log_info(\"started\")"},
                {"HttpReq.path_string", "fn (r: HttpReq) path_string(name: str) -> str", "r.path_string(name)", "Path parameter.", "id := req.path_string(\"id\")"},
                {"HttpReq.query_string", "fn (r: HttpReq) query_string(name: str) -> str", "r.query_string(name)", "Query parameter.", "q := req.query_string(\"q\")"},
                {"HttpReq.query_bool", "fn (r: HttpReq) query_bool(name: str) -> bool", "r.query_bool(name)", "Query bool.", "b := req.query_bool(\"ok\")"},
                {"HttpReq.query_i64", "fn (r: HttpReq) query_i64(name: str) -> i64", "r.query_i64(name)", "Query i64.", "n := req.query_i64(\"page\")"},
                {"HttpReq.query_f64", "fn (r: HttpReq) query_f64(name: str) -> f64", "r.query_f64(name)", "Query f64.", "x := req.query_f64(\"min\")"},
                {"HttpReq.form_string", "fn (r: HttpReq) form_string(name: str) -> str", "r.form_string(name)", "Form string.", "v := req.form_string(\"name\")"},
                {"HttpReq.header_string", "fn (r: HttpReq) header_string(name: str) -> str", "r.header_string(name)", "Header string.", "v := req.header_string(\"Accept\")"},
                {"WebhookReq.header_string", "fn (r: WebhookReq) header_string(name: str) -> str", "r.header_string(name)", "Webhook header string.", "sig := req.header_string(\"X-Sig\")"},
                {"WebhookReq.path_string", "fn (r: WebhookReq) path_string(name: str) -> str", "r.path_string(name)", "Webhook path param.", "id := req.path_string(\"id\")"},
                {"WebhookReq.query_string", "fn (r: WebhookReq) query_string(name: str) -> str", "r.query_string(name)", "Webhook query param.", "q := req.query_string(\"v\")"},
                {"Entity.get", "fn (e: Entity[T]) get(ctx: Ctx, id: str) -> T!", "e.get(ctx, id)", "Gets entity by id.", "u := try users.get(ctx, \"1\")"},
                {"Entity.put", "fn (e: Entity[T]) put(ctx: Ctx, val: T) -> void!", "e.put(ctx, val)", "Puts entity.", "try users.put(ctx, u)"},
                {"Entity.remove", "fn (e: Entity[T]) remove(ctx: Ctx, id: str) -> void!", "e.remove(ctx, id)", "Deletes entity by id.", "try users.remove(ctx, \"1\")"},
                {"Entity.query", "fn (e: Entity[T]) query() -> Query[T]", "e.query()", "Starts query.", "q := users.query()"},
                {"Entity.tx", "fn (e: Entity[T]) tx(ctx: Ctx, cb: any) -> void!", "e.tx(ctx, cb)", "Runs transaction.", "try users.tx(ctx) |tx| { _ = tx }"},
                {"Tx.get", "fn (tx: Tx[T]) get(id: str) -> T!", "tx.get(id)", "Tx get.", "u := try tx.get(\"1\")"},
                {"Tx.put", "fn (tx: Tx[T]) put(val: T) -> void!", "tx.put(val)", "Tx put.", "try tx.put(u)"},
                {"Tx.remove", "fn (tx: Tx[T]) remove(id: str) -> void!", "tx.remove(id)", "Tx remove.", "try tx.remove(\"1\")"},
                {"Query.where", "fn (mut q: Query[T]) where(field: str, op: str, val: any) -> Query[T]", "q.where(field, op, val)", "Adds filter.", "q2 := q.where(\"active\", \"=\", true)"},
                {"Query.order_by", "fn (mut q: Query[T]) order_by(field: str) -> Query[T]", "q.order_by(field)", "Adds order_by.", "q2 := q.order_by(\"created_at\")"},
                {"Query.limit", "fn (mut q: Query[T]) limit(n: i32) -> Query[T]", "q.limit(n)", "Adds limit.", "q2 := q.limit(20)"},
                {"Query.all", "fn (q: Query[T]) all(ctx: Ctx) -> []T!", "q.all(ctx)", "Executes query.", "rows := try q.all(ctx)"},
                {"Bucket.put", "fn (b: Bucket) put(ctx: Ctx, key: str, data: str, content_type: str = \"application/octet-stream\") -> void!", "b.put(ctx, key, data, content_type)", "Writes object.", "try uploads.put(ctx, \"a.txt\", \"hi\", \"text/plain\")"},
                {"Bucket.get", "fn (b: Bucket) get(ctx: Ctx, key: str) -> Blob!", "b.get(ctx, key)", "Reads object.", "obj := try uploads.get(ctx, \"a.txt\")"},
                {"Bucket.remove", "fn (b: Bucket) remove(ctx: Ctx, key: str) -> void!", "b.remove(ctx, key)", "Deletes object.", "try uploads.remove(ctx, \"a.txt\")"},
                {"Bucket.signed_url", "fn (b: Bucket) signed_url(ctx: Ctx, key: str, method: str, ttl_sec: i32 = 900, content_type: str = \"\") -> str!", "b.signed_url(ctx, key, method, ttl_sec, content_type)", "Generates signed URL.", "url := try uploads.signed_url(ctx, \"a.txt\", \"GET\", 600)"},
                {"Disk.path", "fn (d: Disk) path(ctx: Ctx, rel: str) -> str", "d.path(ctx, rel)", "Resolves path.", "p := scratch.path(ctx, \"out.bin\")"},
                {"Disk.read_file", "fn (d: Disk) read_file(ctx: Ctx, rel: str) -> str!", "d.read_file(ctx, rel)", "Reads file.", "s := try scratch.read_file(ctx, \"a.txt\")"},
                {"Disk.write_file", "fn (d: Disk) write_file(ctx: Ctx, rel: str, data: str) -> void!", "d.write_file(ctx, rel, data)", "Writes file.", "try scratch.write_file(ctx, \"a.txt\", \"hi\")"},
                {"Disk.remove", "fn (d: Disk) remove(ctx: Ctx, rel: str) -> void!", "d.remove(ctx, rel)", "Removes file.", "try scratch.remove(ctx, \"a.txt\")"},
                {"Queue.publish", "fn (q: Queue[T]) publish(ctx: Ctx, msg: T, delay_sec: i32 = 0) -> void!", "q.publish(ctx, msg, delay_sec)", "Publishes message.", "try jobs.publish(ctx, j, 0)"},
                {"Topic.publish", "fn (t: Topic[T]) publish(ctx: Ctx, msg: T) -> void!", "t.publish(ctx, msg)", "Publishes event.", "try events.publish(ctx, ev)"},
                {"Cache.get", "fn (c: Cache[T]) get(ctx: Ctx, key: str) -> T?", "c.get(ctx, key)", "Reads cache.", "v := cache.get(ctx, \"k\")"},
                {"Cache.set", "fn (c: Cache[T]) set(ctx: Ctx, key: str, val: T, ttl_sec: i32 = 300) -> void!", "c.set(ctx, key, val, ttl_sec)", "Writes cache.", "try cache.set(ctx, \"k\", \"v\", 60)"},
                {"Cache.remove", "fn (c: Cache[T]) remove(ctx: Ctx, key: str) -> void!", "c.remove(ctx, key)", "Deletes cache key.", "try cache.remove(ctx, \"k\")"},
                {"Lock.with_lease", "fn (l: Lock) with_lease(ctx: Ctx, ttl_sec: i32, cb: any) -> void!", "l.with_lease(ctx, ttl_sec, cb)", "Runs with lease.", "try lk.with_lease(ctx, 10) || {}"},
                {"Secret.get", "fn (s: Secret) get(ctx: Ctx) -> str!", "s.get(ctx)", "Reads secret.", "k := try sec.get(ctx)"},
                {"Secret.value", "fn (s: Secret) value() -> str!", "s.value()", "Reads secret without ctx.", "k := sec.value()"},
                {"Counter.inc", "fn (c: Counter) inc(ctx: Ctx, delta: i64 = 1)", "c.inc(ctx, delta)", "Increments counter.", "hits.inc(ctx, 1)"},
                {"Histogram.observe", "fn (h: Histogram) observe(ctx: Ctx, val: f64)", "h.observe(ctx, val)", "Records histogram observation.", "lat.observe(ctx, 12.5)"},
                {"TestApp.ctx", "fn (a: TestApp) ctx() -> Ctx", "a.ctx()", "Test context.", "ctx := app.ctx()"},
                {"TestApp.sign_in", "fn (a: TestApp) sign_in(name: str) -> User", "a.sign_in(name)", "Synthetic test user.", "u := app.sign_in(\"alice\")"},
                {"TestApp.set_secret", "fn (a: TestApp) set_secret(name: str, val: str)", "a.set_secret(name, val)", "Sets test secret.", "app.set_secret(\"KEY\", \"val\")"},
                {"TestApp.drain", "fn (a: TestApp) drain() -> void!", "a.drain()", "Drains queues.", "try app.drain()"},
                {"TestApp.drain_queues", "fn (a: TestApp) drain_queues() -> void!", "a.drain_queues()", "Drains queues.", "try app.drain_queues()"},
                {"TestApp.set_host", "fn (a: TestApp) set_host(host: str)", "a.set_host(host)", "Sets request host.", "app.set_host(\"shop.test\")"},
                {"TestApp.advance", "fn (a: TestApp) advance(ms: i64)", "a.advance(ms)", "Advances virtual clock.", "app.advance(1000)"},
                {"TestApp.advance_cron", "fn (a: TestApp) advance_cron(name: str) -> void!", "a.advance_cron(name)", "Advances named cron.", "try app.advance_cron(\"tick\")"},
                {"TestApp.fail_next", "fn (a: TestApp) fail_next(backend: str, n: i32 = 1)", "a.fail_next(backend, n)", "Injects backend faults.", "app.fail_next(\"datastore\", 1)"},
                {"TestApp.clear_faults", "fn (a: TestApp) clear_faults()", "a.clear_faults()", "Clears injected faults.", "app.clear_faults()"},
                {"TestApp.close", "fn (mut a: TestApp) close()", "a.close()", "Closes TestApp.", "defer app.close()"}
            }
        },
        {
            "ext:webui", "webui", "Hybrid Native WebView & Two-Way Typed RPC Application Framework", "(WKWebView / WebKitGTK / WebView2 + JSON-RPC 2.0)",
            "Wails/Tauri-style hybrid desktop and mobile application runtime hosting an OS-native WebView (`WKWebView` on macOS & iOS, `WebKitGTK` on Linux, `WebView2` on Windows) over a custom `app://localhost/` URI scheme with two-way typed struct RPC (`app.bind[T]`), live event streaming (`app.on`, `app.emit`), reactive key-value state (`app.set_state`), and an injected `window.backend.*` ES6 Proxy + `window.invoke` + `window.runtime.*` JavaScript bridge.",
            {
                {"App.make", "fn make(title: str = \"cfire WebUI\", width: i32 = 960, height: i32 = 640) -> App", "cfire::webui::new_app(title, width, height)", "`make(webui.App, title, width, height)` creates a native WebView application window.", "mut app := make(webui.App, \"Studio\", 1280, 800)", {},
                    "Creates the native window controller (`WKWebView`/`WebKitGTK`/`WebView2`); call `app.run()` on the main thread.",
                    {
                        {"title", "str", "\"cfire WebUI\"", "Initial OS window title."},
                        {"width", "i32", "960", "Initial window width in logical pixels."},
                        {"height", "i32", "640", "Initial window height in logical pixels."},
                    }},
                {"App.bind", "fn (mut app: App) bind[T](name: str, handler: fn(T) -> any!)", "app.bind<T>(name, handler)", "Binds a typed `cfire` closure to `window.backend.<name>(params)` and `window.invoke(name, params)`, automatically deserializing incoming JSON into struct `T` and serializing the return value.", "app.bind[TrackMix](\"set_track\") |req| { return compute_mix(req) }"},
                {"App.bind_async", "fn (mut app: App) bind_async[T](name: str, handler: fn(T) -> any!)", "app.bind_async<T>(name, handler)", "Binds a typed RPC handler that executes asynchronously on a background worker thread without blocking the main UI/WebView thread.", "app.bind_async[ConnectReq](\"connect_ssh\") |req| { return dial(req) }"},
                {"App.bind_action", "fn (mut app: App) bind_action(name: str, handler: fn() -> any!)", "app.bind_action(name, handler)", "Binds a zero-argument action closure to `window.backend.<name>()`.", "app.bind_action(\"reset_desk\") || { return \"ok\" }"},
                {"App.bind_action_async", "fn (mut app: App) bind_action_async(name: str, handler: fn() -> any!)", "app.bind_action_async(name, handler)", "Binds a zero-argument RPC action that executes asynchronously on a background worker thread.", "app.bind_action_async(\"sync_now\") || { return run_sync() }"},
                {"App.bind_raw", "fn (mut app: App) bind_raw(name: str, handler: fn(str) -> str!)", "app.bind_raw(name, handler)", "Binds a raw JSON string RPC handler to `window.backend.<name>(params)`.", "app.bind_raw(\"raw_op\") |raw_json| { return raw_json }"},
                {"App.on", "fn (mut app: App) on(event: str, handler: fn(str))", "app.on(event, handler)", "Subscribes a backend callback to frontend events (`window.runtime.EventsEmit`) and native desktop/mobile lifecycle events (`\"app:active\"`, `\"app:inactive\"`, `\"app:foreground\"`, `\"app:background\"`, `\"app:open_url\"`, `\"app:notification_opened\"`, `\"app:external_navigation\"`, `\"app:webview_reloaded\"`, `\"keyboard:change\"`, `\"window:close_requested\"`, `\"window:fullscreen\"`, `\"window:file_drop\"`, and `\"window:reopen\"`).", "app.on(\"app:open_url\") |payload| { println(\"{}\", payload) }"},
                {"App.emit", "fn (mut app: App) emit(event: str, payload: any)", "app.emit(event, payload)", "Serializes `payload` as JSON and dispatches it to all frontend `window.runtime.EventsOn(event, fn)` listeners.", "app.emit(\"meter:peak\", status)"},
                {"App.emit_bytes", "fn (mut app: App) emit_bytes(event: str, data: []byte)", "app.emit_bytes(event, data)", "Emits a binary `[]byte` payload to frontend `window.runtime.EventsOn(event, fn)` listeners as a Base64-decoded `Uint8Array`.", "app.emit_bytes(\"pty:data\", chunk)"},
                {"App.clear_history", "fn (mut app: App) clear_history()", "app.clear_history()", "Clears the bounded in-memory ring buffer of recorded emitted events.", "app.clear_history()"},
                {"App.set_max_history", "fn (mut app: App) set_max_history(max_events: usize)", "app.set_max_history(max_events)", "Sets the maximum number of emitted events retained per event name for testing inspection (`0` disables history retention).", "app.set_max_history(128)"},
                {"App.clipboard_set", "fn (app: App) clipboard_set(text: str, concealed: bool = false, clear_after_ms: i64 = 0)", "app.clipboard_set(text, concealed, clear_after_ms)", "Copies `text` to the native OS system clipboard (`NSPasteboard` on macOS, `GtkClipboard` on Linux, `Win32` on Windows), optionally marking it concealed (`org.nspasteboard.ConcealedType` / `ExcludeClipboardContentFromMonitorProcessing`) and auto-clearing after `clear_after_ms` if unchanged.", "app.clipboard_set(token, true, 15000)"},
                {"App.clipboard_set_secret", "fn (app: App) clipboard_set_secret(text: str, clear_after_ms: i64 = 30000)", "app.clipboard_set_secret(text, clear_after_ms)", "Copies a sensitive secret to the OS clipboard marked as concealed/transient and automatically clears it after `clear_after_ms` if the clipboard has not been overwritten.", "app.clipboard_set_secret(password, 30000)"},
                {"App.is_clipboard_concealed", "fn (app: App) is_clipboard_concealed() -> bool", "app.is_clipboard_concealed()", "Returns `true` if the most recent clipboard write was marked as concealed/secret.", "concealed := app.is_clipboard_concealed()"},
                {"App.clipboard_get", "fn (app: App) clipboard_get() -> str", "app.clipboard_get()", "Reads current plain text from the native OS system clipboard (triggers iOS 16+ OS paste permission prompt when reading external apps' pasteboard contents).", "clip := app.clipboard_get()"},
                {"App.monospace_fonts", "fn (app: App) monospace_fonts() -> []str", "app.monospace_fonts()", "Enumerates installed system monospace font families (`NSFontManager` on macOS, `fc-list :spacing=mono` on Linux, `EnumFontFamiliesExW` on Windows); returns an empty slice when none can be enumerated.", "fonts := app.monospace_fonts()"},
                {"App.set_icon", "fn (mut app: App) set_icon(icon_path: str)", "app.set_icon(icon_path)", "Sets the application window and dock/taskbar icon from a `.png`, `.icns`, or `.ico` file.", "app.set_icon(\"assets/icon.png\")"},
                {"App.set_tray", "fn (mut app: App) set_tray(icon_path: str, tooltip: str = \"\")", "app.set_tray(icon_path, tooltip)", "Configures a system tray / menu-bar status item (`NSStatusItem` on macOS, `GtkStatusIcon` on Linux, `Shell_NotifyIconW` on Windows).", "app.set_tray(\"assets/tray.png\", \"Flint\")"},
                {"App.add_tray_item", "fn (mut app: App) add_tray_item(title: str, event: str)", "app.add_tray_item(title, event)", "Appends a menu item to the system tray context menu that emits `event` to `app.on(event)` when clicked (or `\"-\"` for a separator).", "app.add_tray_item(\"Quick Connect\", \"tray:connect\")"},
                {"App.tray_shown", "fn (app: App) tray_shown() -> bool", "app.tray_shown()", "Returns `true` when the OS system tray / status item was successfully displayed/embedded.", "shown := app.tray_shown()"},
                {"App.set_tray_item_title", "fn (mut app: App) set_tray_item_title(event: str, title: str)", "app.set_tray_item_title(event, title)", "Updates the displayed label of the tray menu item registered for `event` cleanly on the UI thread.", "app.set_tray_item_title(\"tray:connect\", \"Connected\")"},
                {"App.hide_window", "fn (mut app: App) hide_window()", "app.hide_window()", "Hides the native application window without terminating the process or system tray.", "app.hide_window()"},
                {"App.show_window", "fn (mut app: App) show_window()", "app.show_window()", "Restores and focuses a hidden or minimized native application window.", "app.show_window()"},
                {"App.set_hide_on_close", "fn (mut app: App) set_hide_on_close(enabled: bool)", "app.set_hide_on_close(enabled)", "Intercepts the window close button (`windowShouldClose:` / `delete-event` / `WM_CLOSE`) to hide the window to the system tray instead of exiting.", "app.set_hide_on_close(true)"},
                {"App.add_menu_item", "fn (mut app: App) add_menu_item(menu: str, title: str, shortcut: str, event: str)", "app.add_menu_item(menu, title, shortcut, event)", "Adds a custom menu item with keyboard shortcut to the application menu bar that emits `event` to `app.on(event)` when triggered.", "app.add_menu_item(\"Shell\", \"New Tab\", \"t\", \"menu:new_tab\")"},
                {"App.set_state", "fn (mut app: App) set_state(key: str, val: str)", "app.set_state(key, val)", "Updates a reactive key-value state entry and broadcasts a `state:change` event (`{key, value}`) to the frontend.", "app.set_state(\"preset\", \"Warm Tape\")"},
                {"App.get_state", "fn (app: App) get_state(key: str) -> str", "app.get_state(key)", "Reads the current string value for `key` from the application's state store.", "p := app.get_state(\"preset\")"},
                {"App.set_html", "fn (mut app: App) set_html(html: str)", "app.set_html(html)", "Registers inline HTML content as `/index.html` on the `app://localhost/` virtual filesystem.", "app.set_html(\"<!doctype html><html><body><h1>Hello</h1></body></html>\")"},
                {"App.embed_asset", "fn (mut app: App) embed_asset(path: str, content: str, mime: str = \"\")", "app.embed_asset(path, content, mime)", "Embeds an in-memory asset (`.html`, `.css`, `.js`, `.svg`, etc.) into the `app://localhost/` virtual filesystem.", "app.embed_asset(\"/app.css\", \"body { background: #111; }\", \"text/css\")"},
                {"App.serve_dir", "fn (mut app: App) serve_dir(dir_path: str)", "app.serve_dir(dir_path)", "Mounts a local or bundled asset directory (e.g. `\"./ui\"`) under `app://localhost/`.", "app.serve_dir(\"./ui\")"},
                {"App.eval", "fn (mut app: App) eval(js: str)", "app.eval(js)", "Asynchronously evaluates arbitrary JavaScript inside the active WebView on the main UI thread.", "app.eval(\"document.body.classList.add('ready')\")"},
                {"App.set_title", "fn (mut app: App) set_title(title: str)", "app.set_title(title)", "Updates the native window title.", "app.set_title(\"Mastering Studio — Active\")"},
                {"App.set_size", "fn (mut app: App) set_size(width: i32, height: i32)", "app.set_size(width, height)", "Resizes the native application window.", "app.set_size(1280, 800)"},
                {"App.set_min_size", "fn (mut app: App) set_min_size(min_w: i32, min_h: i32)", "app.set_min_size(min_w, min_h)", "Sets the minimum resizable dimensions for the native window.", "app.set_min_size(640, 420)"},
                {"App.set_max_size", "fn (mut app: App) set_max_size(max_w: i32, max_h: i32)", "app.set_max_size(max_w, max_h)", "Sets the maximum resizable dimensions for the native window.", "app.set_max_size(1920, 1080)"},
                {"App.set_frameless", "fn (mut app: App) set_frameless(frameless: bool)", "app.set_frameless(frameless)", "Configures a frameless full-size content view window with CSS `--wails-draggable: drag` support.", "app.set_frameless(true)"},
                {"App.set_transparent", "fn (mut app: App) set_transparent(transparent: bool)", "app.set_transparent(transparent)", "Enables or disables transparent window and WebView background rendering.", "app.set_transparent(true)"},
                {"App.set_dark_mode", "fn (mut app: App) set_dark_mode(dark: bool)", "app.set_dark_mode(dark)", "Configures dark or light native window appearance.", "app.set_dark_mode(true)"},
                {"App.set_always_on_top", "fn (mut app: App) set_always_on_top(on_top: bool)", "app.set_always_on_top(on_top)", "Floats the application window above standard desktop windows.", "app.set_always_on_top(true)"},
                {"App.set_devtools", "fn (mut app: App) set_devtools(enabled: bool)", "app.set_devtools(enabled)", "Explicitly enables or disables the native Web Inspector / DevTools (`WKWebView`, `WebKitGTK`, `WebView2`). Defaults to `true` in debug builds (`cfire run`/`cfire test`) and `false` in release builds (`cfire build`).", "app.set_devtools(false)"},
                {"App.devtools_enabled", "fn (app: App) devtools_enabled() -> bool", "app.devtools_enabled()", "Returns whether native Web Inspector / DevTools are currently enabled for this application.", "dev := app.devtools_enabled()"},
                {"App.set_context_menu", "fn (mut app: App) set_context_menu(enabled: bool)", "app.set_context_menu(enabled)", "Explicitly enables or disables the default browser right-click context menu (`WKWebView`, `WebKitGTK`, `WebView2`). Defaults to `true` in debug builds (`cfire run`/`cfire test`) and `false` in release builds (`cfire build`).", "app.set_context_menu(false)"},
                {"App.context_menu_enabled", "fn (app: App) context_menu_enabled() -> bool", "app.context_menu_enabled()", "Returns whether the default browser context menu is currently enabled for this application.", "ctx := app.context_menu_enabled()"},
                {"App.set_browser_keys", "fn (mut app: App) set_browser_keys(enabled: bool)", "app.set_browser_keys(enabled)", "Explicitly enables or disables built-in browser accelerator keys (`F5`, `Ctrl+R`, `Ctrl+W`, zoom shortcuts on Windows WebView2). Defaults to `true` in debug builds (`cfire run`/`cfire test`) and `false` in release builds (`cfire build`).", "app.set_browser_keys(false)"},
                {"App.browser_keys_enabled", "fn (app: App) browser_keys_enabled() -> bool", "app.browser_keys_enabled()", "Returns whether browser accelerator keys are currently enabled for this application.", "bk := app.browser_keys_enabled()"},
                {"App.set_autofill", "fn (mut app: App) set_autofill(enabled: bool)", "app.set_autofill(enabled)", "Enables or disables browser form autofill and password autosave (WebView2 `ICoreWebView2Settings4` plus WebKit DOM `autocomplete=\"off\"` enforcement for secret fields).", "app.set_autofill(false)"},
                {"App.autofill_enabled", "fn (app: App) autofill_enabled() -> bool", "app.autofill_enabled()", "Returns whether browser form autofill / password autosave is currently enabled.", "af := app.autofill_enabled()"},
                {"App.fullscreen", "fn (mut app: App) fullscreen()", "app.fullscreen()", "Toggles native fullscreen window mode.", "app.fullscreen()"},
                {"App.set_fullscreen", "fn (mut app: App) set_fullscreen(on: bool)", "app.set_fullscreen(on)", "Sets native fullscreen window mode explicitly to `on`.", "app.set_fullscreen(true)"},
                {"App.is_fullscreen", "fn (app: App) is_fullscreen() -> bool", "app.is_fullscreen()", "Returns `true` if the application window is currently in fullscreen mode.", "fs := app.is_fullscreen()"},
                {"App.minimize", "fn (mut app: App) minimize()", "app.minimize()", "Minimizes the native window to the dock or taskbar.", "app.minimize()"},
                {"App.maximize", "fn (mut app: App) maximize()", "app.maximize()", "Zooms or maximizes the native window.", "app.maximize()"},
                {"App.center", "fn (mut app: App) center()", "app.center()", "Centers the native window on the active screen.", "app.center()"},
                {"App.open_file_dialog", "fn (app: App) open_file_dialog(title: str = \"Open File\") -> str", "app.open_file_dialog(title)", "Opens a native OS file picker dialog and returns the selected path (or `\"\"` if cancelled).", "path := app.open_file_dialog(\"Select Audio Track\")"},
                {"App.save_file_dialog", "fn (app: App) save_file_dialog(title: str = \"Save File\", default_name: str = \"\") -> str", "app.save_file_dialog(title, default_name)", "Opens a native OS save-file dialog and returns the chosen destination path.", "dest := app.save_file_dialog(\"Export Preset\", \"studio.json\")"},
                {"App.allow_navigation_origin", "fn (mut app: App) allow_navigation_origin(origin: str)", "app.allow_navigation_origin(origin)", "Permits in-WebView navigation to an additional exact `scheme://host[:port]` origin (for embedded OAuth/dev flows). All other external links open safely in the OS browser (`SFSafariViewController` on iOS, default browser on desktop) and emit `\"app:external_navigation\"`.", "app.allow_navigation_origin(\"https://auth.example.com\")"},
                {"App.initial_url", "fn (app: App) initial_url() -> str?", "app.initial_url()", "Returns the cold-start Universal Link or deep-link URL that launched the app, if any (`none` on normal launch).", "if u := app.initial_url() { route(u) }"},
                {"App.call_rpc", "fn (mut app: App) call_rpc(method: str, params_json: str = \"{}\") -> str!", "app.call_rpc(method, params_json)", "Directly invokes a bound RPC handler in-memory without opening a window (ideal for `cfire test` and `fuzz` blocks).", "res := try app.call_rpc(\"set_track\", \"{\\\"channel\\\":1}\")"},
                {"App.dispatch_event", "fn (mut app: App) dispatch_event(event: str, data_json: str = \"{}\")", "app.dispatch_event(event, data_json)", "Dispatches a synthetic frontend event to `app.on(event)` listeners during headless testing.", "app.dispatch_event(\"fader:input\", \"{\\\"channel\\\":1}\")"},
                {"App.resolve_asset_mime", "fn (app: App) resolve_asset_mime(path: str) -> str", "app.resolve_asset_mime(path)", "Returns the MIME type the embedded asset server reports for `path` (useful in headless contract tests).", "mime := app.resolve_asset_mime(\"/index.html\")"},
                {"App.emitted_events_count", "fn (app: App) emitted_events_count(event: str = \"\") -> i64", "app.emitted_events_count(event)", "Returns the number of times `app.emit(event, ...)` has been triggered.", "n := app.emitted_events_count(\"meter:peak\")"},
                {"App.last_emitted_payload", "fn (app: App) last_emitted_payload(event: str) -> str", "app.last_emitted_payload(event)", "Returns the most recent JSON payload emitted for `event`.", "last := app.last_emitted_payload(\"meter:peak\")"},
                {"App.last_emitted_topic", "fn (app: App) last_emitted_topic() -> str", "app.last_emitted_topic()", "Returns the topic name of the most recently emitted event (or `\"\"` if none).", "topic := app.last_emitted_topic()"},
                {"App.run_webview_test", "fn (mut app: App) run_webview_test(timeout_ms: i32 = 3000) -> bool!", "app.run_webview_test(timeout_ms)", "Boots an offscreen native `WKWebView`, executes the loaded page's JavaScript and RPC calls until `window.runtime.Quit()` or `timeout_ms`, and returns `true` if `Quit()` was reached.", "ok := try app.run_webview_test(3000)"},
                {"App.run", "fn (mut app: App) run()", "app.run()", "Launches the native OS window and WebView event loop (`NSWindow`+`WKWebView` with Dock reopen and file drop on macOS, `UIWindow`+`WKWebView` on iOS, `GtkWindow`+`WebKitGTK` on Linux, and PerMonitorV2 DPI `HWND`+`WebView2` on Windows).", "app.run()"},
                {"App.quit", "fn (mut app: App) quit()", "app.quit()", "Requests termination of the native WebView event loop.", "app.quit()"},
                {"App.close", "fn (mut app: App) close()", "app.close()", "Deterministic RAII cleanup handle for `defer app.close()`.", "defer app.close()"},
                {"clipboard_get", "fn clipboard_get() -> str", "cfire::webui::clipboard_get()", "Reads plaintext from the system clipboard.", "t := webui.clipboard_get()"},
                {"clipboard_set", "fn clipboard_set(text: str, concealed: bool = false, clear_after_ms: i64 = 0)", "cfire::webui::clipboard_set(text, concealed, clear_after_ms)", "Writes plaintext to the system clipboard with optional auto-clear timeout.", "webui.clipboard_set(\"secret\", true, 10000)"},
                {"clipboard_set_secret", "fn clipboard_set_secret(text: str, clear_after_ms: i64 = 30000)", "cfire::webui::clipboard_set_secret(text, clear_after_ms)", "Writes sensitive secret to the clipboard and schedules automatic clearing.", "webui.clipboard_set_secret(\"pass\")"},
                {"monospace_fonts", "fn monospace_fonts() -> []str", "cfire::webui::monospace_fonts()", "Returns a list of platform-installed monospaced font family names (or empty slice when none can be enumerated).", "fonts := webui.monospace_fonts()"},
                {"runtime_version", "fn runtime_version() -> str?", "cfire::webui::runtime_version()", "Returns the version of the host WebView runtime (`WKWebView`, `WebKitGTK`, or `WebView2`), or `none` when unavailable.", "ver := webui.runtime_version() or \"unknown\""}
            }
        }
    };
        for (auto& m : cat) {
            apply_module_metadata(m);
            m.type_docs = detail::module_type_docs(m.import_path);
            // Structs that `.cf` code constructs document their fields once, in the sema table.
            for (auto& td : m.type_docs) {
                const auto* st = cfire::frontend::find_stdlib_struct(m.ns_alias, td.bare_name());
                if (st == nullptr || !td.summary.empty()) continue;
                td.summary = std::string(st->summary);
                for (const auto& f : cfire::frontend::stdlib_struct_fields(*st)) {
                    td.fields.push_back({std::string(f.name), std::string(f.type), f.def.empty() ? std::string() : std::format("Default `{}`.", f.def)});
                }
            }
        }
        return cat;
    }();
    return catalog;
}

[[nodiscard]] CFIRE_CATALOG_IMPL_INLINE auto diagnostic_code_registry() -> const std::vector<DiagnosticCodeDoc>& {
    static const std::vector<DiagnosticCodeDoc> all = [] {
        std::vector<DiagnosticCodeDoc> v = {
            {"cfire/AMBIGUOUS-INTERPOLATION", "Syntax", "An interpolation `{...}` that starts with a number literal must be parenthesized."},
            {"cfire/ARITY-MISMATCH", "Types", "A call passes the wrong number of arguments."},
            {"cfire/ASSIGN-IMMUTABLE", "Mutability", "Assignment to a binding declared without `mut`."},
            {"cfire/DANGLING-TEMPORARY", "Memory safety", "A view or pointer borrows from a temporary that is destroyed at the end of the statement."},
            {"cfire/DEPRECATED-API", "Migration", "A stdlib function that was renamed or replaced before 0.16 (`fs.read_all`, `os.read_stdin`, ...)."},
            {"cfire/DEPRECATED-DISCARD", "Migration", "`_ := expr` is not a discard form; write `_ = expr`."},
            {"cfire/DEPRECATED-IN-PARAM", "Migration", "Explicit `in` intent; parameters are read-only by default."},
            {"cfire/DEPRECATED-INTENT-POS", "Migration", "`x: mut T` intent placement; write `mut x: T`."},
            {"cfire/DEPRECATED-MAP-TYPE", "Migration", "Raw `map[K]V` type syntax is rejected outside `cpp { ... }` blocks; use `make(collections.Map[K, V])` (`cfire fix` migrates automatically)."},
            {"cfire/DEPRECATED-SEPARATOR", "Syntax", "`::` used where `.` is required (only enum variants use `::`)."},
            {"cfire/DUPLICATE-DECLARATION", "Declarations", "Two declarations of the same type, function, method, parameter, or local variable in the same scope."},
            {"cfire/DYNAMIC-INTERFACE-UNSUPPORTED", "Types", "A slice or array of interface values; interfaces lower to C++ concepts."},
            {"cfire/ERROR", "Tooling", "An internal error with no more specific code."},
            {"cfire/ESCAPING-CAPTURE-MUT", "Concurrency", "An escaping closure mutates a captured outer variable."},
            {"cfire/FILE-NOT-FOUND", "Tooling", "A file named on the command line or imported does not exist."},
            {"cfire/INTERNAL-BACKEND-ERROR", "Tooling", "Internal compiler error: the C++ backend rejected generated code for a pure .cf program that Sema accepted (please report)."},
            {"cfire/INVALID-ASSIGN-TARGET", "Types", "An assignment or destructuring assignment target is not an assignable variable, field, or index expression."},
            {"cfire/INVALID-ATTRIBUTE", "Attributes", "An attribute on a declaration is unknown, misplaced, or has invalid arguments."},
            {"cfire/INVALID-BUILD-VALUE", "Build manifest", "A field or argument in `build.cf` cannot be evaluated as a compile-time constant manifest value."},
            {"cfire/INVALID-DEFER", "Control flow", "A `defer` statement must defer a function/method call or a `{ ... }` block."},
            {"cfire/INVALID-EXPR", "Types", "A non-value identifier (builtin callable, type name, or module namespace) was used where a value expression is required."},
            {"cfire/INVALID-IMPORT", "Imports", "A module imported under a non-canonical path or wrong tier prefix (`core:` vs `ext:`)."},
            {"cfire/INVALID-INDEX", "Types", "Indexing a value that is not a string, slice, array or map."},
            {"cfire/INVALID-INTERPOLATION", "Syntax", "An interpolation `{...}` that is not a valid expression."},
            {"cfire/INVALID-MEMBER", "Types", "A field access on a non-struct value (primitive, slice, array, str, container, tuple, enum, interface, or function) that has no fields."},
            {"cfire/INVALID-SMART-PTR-CTOR", "Construction", "`own(v)` / `shared(v)` called as functions; write `make(own[T], v)`."},
            {"cfire/IR-VERIFIER-ERROR", "Compiler", "Internal compiler error: the lowered Typed HIR failed a structural or semantic invariant before C++ emission."},
            {"cfire/LITERAL-OUT-OF-RANGE", "Numbers", "An integer literal that does not fit its target type."},
            {"cfire/MIXED-SIGN-ARITH", "Numbers", "Binary or compound arithmetic mixing signed and unsigned integers that do not safely widen."},
            {"cfire/MISSING-IMPORT", "Imports", "A stdlib module is used without being imported."},
            {"cfire/MISSING-RETURN", "Control flow", "A function with a return type can fall off its end."},
            {"cfire/MOVE-REQUIRED", "Ownership", "Copying a move-only `own[T]` value or struct containing `own[T]` without `move`."},
            {"cfire/NON-BOOL-CONDITION", "Types", "A condition (`if`, `for`, `&&`, `||`, `!`) that is not `bool`."},
            {"cfire/NOT-FORMATTABLE", "Formatting", "Passing a non-formattable value (closure, raw pointer, function, or opaque handle) to `println`, `print`, `format`, or `{...}` string interpolation."},
            {"cfire/OUT-CALLSITE", "Migration", "A call-site `out` marker (retired with the `out` intent)."},
            {"cfire/PREFER-ENUM", "Style", "A cluster of related integer constants that should be an enum (warning)."},
            {"cfire/PREFER-MAKE", "Migration", "Empty-brace construction of a stdlib container (`collections.Set[T]{}`); write `make(collections.Set[T])` (warning; fixed by `cfire fix`)."},
            {"cfire/PRIVATE-SYMBOL", "Visibility", "Cross-package reference to a non-`pub` symbol; mark the declaration `pub` in its owning package."},
            {"cfire/RAW-POINTER", "Ownership", "Raw pointer syntax (`*T`, `&x`, `*p`, `.data()`) outside C++ interop."},
            {"cfire/RECURSIVE-TYPE", "Types", "A struct contains itself directly or through an optional without heap indirection."},
            {"cfire/REFERENCE-TYPE", "Ownership", "A `&T` / `&mut T` type; parameters are views by default and `mut` by intent."},
            {"cfire/REDUNDANT-DEREF", "Style", "`(*p).field` on a smart pointer; write `p.field`."},
            {"cfire/REDUNDANT-PUB", "Visibility", "`pub` on a declaration in `package main`, which cannot be imported (warning)."},
            {"cfire/SEMA-ERROR", "Tooling", "A semantic error with no more specific code."},
            {"cfire/SCOPE-RESULT", "Concurrency", "A value-producing `async.scope` whose spawned tasks return no value or different types."},
            {"cfire/SHIFT-OUT-OF-RANGE", "Numbers", "A constant shift count outside the operand's bit width."},
            {"cfire/SLOT-CAPTURE", "Concurrency", "A slot capture `|mut xs[i]|` used outside `scope.spawn`, or a task that uses its slice other than `xs[i]`, or a slice resized while tasks write it."},
            {"cfire/SPAWN-SHARED-MUT", "Concurrency", "A spawned task writes through a pointer other tasks can reach."},
            {"cfire/SYNTAX", "Syntax", "The source does not parse."},
            {"cfire/TYPE-CAPABILITY", "Types", "A type lacks an equality, ordering, hashing, or formatting capability required by an operator, sequence method (`sort`, `contains`, `sum`, `min`, `max`), `str.join`, or collection constructor (`SortedSet`, `SortedMap`, `PriorityQueue`, `MinQueue`, `Set`, `Map`)."},
            {"cfire/TYPE-ERROR", "Tooling", "The C++ backend rejected generated code; Sema should have caught it (please report)."},
            {"cfire/TYPE-MISMATCH", "Types", "A value of one type is used where another is required."},
            {"cfire/UNDECLARED-IDENT", "Names", "A name that is not declared, or a module used under the wrong alias."},
            {"cfire/UNHANDLED-RESULT", "Errors", "A fallible `T!` value used without `try` or `or`."},
            {"cfire/UNKNOWN-ENUM-VARIANT", "Names", "A variant that the enum does not declare."},
            {"cfire/UNKNOWN-FIELD", "Names", "A field or associated item that the type does not have."},
            {"cfire/UNKNOWN-METHOD", "Names", "A method that the receiver type does not have (closed builtin surface)."},
            {"cfire/UNKNOWN-MODULE", "Imports", "An import path that names no known module."},
            {"cfire/UNKNOWN-STDLIB-FN", "Names", "A function that the stdlib module does not export."},
            {"cfire/UNDECLARED-TYPE", "Names", "A type name that is not a builtin, a type declared in the package, or a type parameter in scope."},
            {"cfire/UNKNOWN-STDLIB-TYPE", "Names", "A type that the stdlib module does not export, or a `build.*` type outside `build.cf`."},
            {"cfire/UNKNOWN-TYPE", "Types", "An expression whose type cannot be inferred (error in pure .cf, warning in C++ interop)."},
            {"cfire/UNSIGNED-COMPARE", "Numbers", "A relational comparison against an unsigned value that is always true or always false (such as `u < 0` or `u >= 0`)."},
            {"cfire/UNRESOLVED-PACKAGE", "Imports", "A local package import that cannot be found."},
            {"cfire/UNSATISFIED-CONSTRAINT", "Generics", "A type argument that does not satisfy the interface constraint."},
            {"cfire/UNUSED-IMPORT", "Hygiene", "An import that is never referenced in its file (warning; removable with `cfire fix`)."},
            {"cfire/UNUSED-PARAM", "Hygiene", "A parameter that is never read in its function or closure body; prefix with `_` to silence (warning)."},
            {"cfire/UNUSED-SYMBOL", "Hygiene", "A private top-level type, function, global, or method that is never referenced; prefix with `_` or remove (warning)."},
            {"cfire/UNUSED-VAR", "Hygiene", "A local variable binding that is never read; prefix with `_` or remove (warning)."},
            {"cfire/UNWRAPPED-OPTIONAL", "Errors", "An optional `T?` value used where its non-optional `T` value is required without unwrapping (`or` / `if x := ...`)."},
            {"cfire/WRONG-ARG-COUNT", "Types", "A builtin called with the wrong number of arguments."},
        };
        for (const auto& d : diagnostics_catalog()) {
            if (std::none_of(v.begin(), v.end(), [&](const DiagnosticCodeDoc& r) { return r.code == d.code; })) {
                v.push_back({d.code, "Detailed rule", d.title});
            }
        }
        std::sort(v.begin(), v.end(), [](const DiagnosticCodeDoc& a, const DiagnosticCodeDoc& b) { return a.code < b.code; });
        return v;
    }();
    return all;
}

[[nodiscard]] CFIRE_CATALOG_IMPL_INLINE auto diagnostics_catalog() -> const std::vector<DiagnosticDoc>& {
    static const std::vector<DiagnosticDoc> diags = {
        {
            "cfire/RETIRED-API",
            "API Retired in Uniform-API Migrations",
            "The unified builtin surface replaced free functions, sentinels and duplicate spellings with one form each: methods on values (`s.trim()`, `xs.sort()`, `x.abs()`), type-associated items (`i32.parse(s)`, `i32.MAX`, `math.PI`), `.length()`, `.is_empty()`, `make(T, ...)` construction, `connect` / `listen` verbs and `verify_peer: false`. Every retired form is a hard error with a fix-it; `cfire fix --only cfire/RETIRED-API` applies exactly these rewrites.",
            "import \"core:str\" // ERROR [cfire/RETIRED-API]\nfn main() {\n    t := str.trim(\" x \") // ERROR [cfire/RETIRED-API]\n    n := t.len // ERROR [cfire/RETIRED-API]\n}",
            "fn main() {\n    t := \" x \".trim() // OK\n    n := t.length() // OK\n}"
        },
        {
            "cfire/INVALID-MAKE",
            "Invalid `make(T, ...)` Arguments",
            "`make` takes the type first. Slices take `len` and optional `cap` integers, maps and arrays take nothing, and a struct takes either nothing (default fields) or the arguments of its declared constructor `fn (T) make(...) -> T`.",
            "type Q struct { a: i32 }\nfn main() {\n    v := make([]i32, 1, 2, 3) // ERROR [cfire/INVALID-MAKE]\n    q := make(Q, 1) // ERROR [cfire/INVALID-MAKE]\n}",
            "type Q struct { a: i32 }\nfn (Q) make(a: i32) -> Q { return Q{a: a} }\nfn main() {\n    v := make([]i32, 1, 2) // OK\n    q := make(Q, 1) // OK\n}"
        },
        {
            "cfire/INVALID-CONSTRUCTOR",
            "Associated Function Other Than `make`",
            "A receiver type with no binding (`fn (T) ...`) declares the type's constructor, and the only name it may have is `make`. Methods need a receiver binding.",
            "type P struct { x: i32 }\nfn (P) origin() -> P { return P{x: 0} } // ERROR [cfire/INVALID-CONSTRUCTOR]",
            "type P struct { x: i32 }\nfn (P) make(x: i32) -> P { return P{x: x} } // OK\nfn (p: P) shifted() -> P { return P{x: p.x + 1} } // OK"
        },
        {
            "cfire/INVALID-RELEASE",
            "`release` on a Shared Pointer",
            "`o.release() -> *mut T` hands ownership to C and exists only on `own[T]`: a `shared[T]` may have other owners.",
            "type B struct { v: i32 }\nfn main() {\n    s := make(shared[B], B{v: 1})\n    p := s.release() // ERROR [cfire/INVALID-RELEASE]\n}",
            "type B struct { v: i32 }\nfn main() {\n    o := make(own[B], B{v: 1})\n    p := o.release() // OK; adopt it back with own[B].from_raw(p)\n}"
        },
        {
            "cfire/UNKNOWN-ARG-LABEL",
            "Unknown Labeled Argument",
            "A labeled argument (`verify_peer: false`) must name a parameter of the called function; labels place arguments by name and skipped parameters keep their defaults.",
            "import \"core:net/http\"\nfn main() -> void! {\n    r := try http.get(\"https://x\", verify: false) // ERROR [cfire/UNKNOWN-ARG-LABEL]\n}",
            "import \"core:net/http\"\nfn main() -> void! {\n    r := try http.get(\"https://x\", verify_peer: false) // OK\n}"
        },
        {
            "cfire/FIELD-NAME-CASE",
            "Struct Field Is Not snake_case",
            "Struct fields are snake_case like functions and locals; capitalization carries no meaning. This is a warning; `cfire fix` renames the field and every use across the workspace. Untagged JSON/CLI keys follow the field name, so add a `json:\"...\"` tag to keep an existing wire name.",
            "type Doc struct {\n    TopK: i32 // WARNING [cfire/FIELD-NAME-CASE]\n}",
            "type Doc struct {\n    top_k: i32 `json:\"TopK\"` // OK\n}"
        },
        {
            "cfire/MUT-CALLSITE",
            "Missing Call-Site `mut` Marker",
            "Functions declaring `mut param: T` mutate the caller's variable in-place (`T&`). Callers must write `mut arg` at the call site so mutation is visible when reading code.",
            "fn bump(mut x: i32) { x += 1 }\nfn main() {\n    mut a := 10\n    bump(a) // ERROR [cfire/MUT-CALLSITE]\n}",
            "fn bump(mut x: i32) { x += 1 }\nfn main() {\n    mut a := 10\n    bump(mut a) // OK\n}"
        },
        {
            "cfire/IMMUTABLE-MUT-ARG",
            "Passing Immutable Binding as `mut` Argument",
            "Bindings declared with `:=` or `x: T = ...` without `mut` are `const` by default and cannot be passed to `mut` parameters.",
            "fn reset(mut v: i32) { v = 0 }\nfn main() {\n    val := 5\n    reset(mut val) // ERROR [cfire/IMMUTABLE-MUT-ARG]\n}",
            "fn reset(mut v: i32) { v = 0 }\nfn main() {\n    mut val := 5\n    reset(mut val) // OK\n}"
        },
        {
            "cfire/MUT-RECEIVER",
            "Calling `mut` Method on Immutable Receiver",
            "Methods with a mutable receiver `fn (mut self: Counter) inc()` cannot be invoked on an immutable binding.",
            "c := Counter{Value: 0}\nc.inc() // ERROR [cfire/MUT-RECEIVER]",
            "mut c := Counter{Value: 0}\nc.inc() // OK"
        },
        {
            "cfire/MUT-ALIAS",
            "Mutable Aliasing Across Call-Site Arguments (Law of Exclusivity)",
            "A variable passed as a `mut` argument (or used as a `mut` method receiver) cannot also be passed as another argument in the same call.",
            "fn transfer(mut from: i32, mut to: i32) { ... }\nfn main() {\n    mut acc := 100\n    transfer(mut acc, mut acc) // ERROR [cfire/MUT-ALIAS]\n}",
            "fn transfer(mut from: i32, mut to: i32) { ... }\nfn main() {\n    mut a := 100\n    mut b := 50\n    transfer(mut a, mut b) // OK: distinct bindings\n}"
        },
        {
            "cfire/USE-AFTER-MOVE",
            "Use of Value After Explicit `move`",
            "Once a variable is passed with `move x` (which lowers to `std::move(x)`), reading or passing `x` again in the same scope is rejected at compile time.",
            "consume(move buf)\nprintln(\"{}\", buf.length()) // ERROR [cfire/USE-AFTER-MOVE]",
            "println(\"{}\", buf.length())\nconsume(move buf) // OK: moved on last use"
        },
        {
            "cfire/NON-EXHAUSTIVE-MATCH",
            "Non-Exhaustive `match` Statement Over Algebraic `enum`",
            "Every `match` over a `type ... enum` must either cover all declared variants or include a wildcard `_ => { ... }` arm.",
            "match shape {\n    Circle(r) => { ... }\n    // ERROR [cfire/NON-EXHAUSTIVE-MATCH]: missing Rect\n}",
            "match shape {\n    Circle(r) => { ... }\n    Rect(w, h) => { ... }\n}"
        },
        {
            "cfire/NON-DIVERGING-OR-BLOCK",
            "Non-Diverging Error Recovery Block on Value Binding",
            "When initializing or assigning a variable with `val := fallible() or err { ... }`, the error recovery block must definitely diverge with `return`, `panic(...)`, or `os.exit(...)` to avoid unwrapping an uninitialized value.",
            "fn compute() -> i32 {\n    // ERROR [cfire/NON-DIVERGING-OR-BLOCK]: handler does not diverge\n    x := parse_num() or err {\n        println(\"error: {}\", err.message())\n    }\n    return x\n}",
            "fn compute() -> i32 {\n    x := parse_num() or err {\n        println(\"error: {}\", err.message())\n        return 0\n    }\n    return x\n}"
        },
        {
            "cfire/UNREACHABLE-MATCH-ARM",
            "Unreachable `match` Arm Shadowed by Earlier Pattern",
            "Every arm in a `match` statement or expression must be reachable. Arms appearing after a wildcard `_`, duplicate enum/literal patterns, or slice patterns already subsumed by a broader prefix/suffix pattern (e.g., `[first, ..mid, last]` after `[head, ..tail]`) are rejected at compile time.",
            "match items {\n    [head, ..tail] => { return head }\n    [first, ..mid, last] => { return last } // ERROR [cfire/UNREACHABLE-MATCH-ARM]\n    _ => { return \"\" }\n}",
            "match items {\n    [] => { return \"empty\" }\n    [only] => { return only }\n    [first, ..mid, last] => { return first + last } // OK: size >= 2 is reachable\n}"
        },
        {
            "cfire/MOVE-CALLSITE",
            "Missing Call-Site `move` Marker",
            "Functions declaring `move param: T` take ownership of the caller's argument (`std::move(arg)`). Callers must write `move arg` at the call site so ownership transfer is explicit.",
            "fn consume(move buf: []byte) { ... }\nfn main() {\n    data := []byte(\"payload\")\n    consume(data) // ERROR [cfire/MOVE-CALLSITE]\n}",
            "fn consume(move buf: []byte) { ... }\nfn main() {\n    data := []byte(\"payload\")\n    consume(move data) // OK\n}"
        },
        {
            "cfire/OPTIONAL-OR-ERR",
            "Binding Error Variable `or err` on Optional `T?`",
            "Optional values (`T?`, lowered to `std::optional<T>`) represent absence (`none`), not an error (`cfire::Error`). Use `or fallback` or a parameterless `or { ... }` block on `T?`, and reserve `or err { ... }` for fallible `T!` (`std::expected<T, cfire::Error>`) results.",
            "opt := xs.get(0) or err {\n    return 0 // ERROR [cfire/OPTIONAL-OR-ERR]\n}",
            "opt := xs.get(0) or {\n    return 0 // OK\n}"
        },
        {
            "cfire/USE-AFTER-FREE",
            "Use of a Slice View After Owner Invalidation",
            "Slice views (`s[a..b]`, `xs[a..b]`) track their root owner variable. If the owner is moved (`move x`), reassigned (`x = ...`), or structurally mutated by a reallocating container method (`.push()`, `.pop()`, `.insert()`, `.remove()`, `.clear()`), every view taken before is invalidated, and reading it is rejected.",
            "mut nums: []i32 = [10, 20, 30]\nview := nums[0..2]\nnums.push(40) // may reallocate 'nums'\nprintln(\"{}\", view[0]) // ERROR [cfire/USE-AFTER-FREE]",
            "mut nums: []i32 = [10, 20, 30]\nnums.push(40)\nview := nums[0..2] // view taken after the mutation\nprintln(\"{}\", view[0]) // OK"
        },
        {
            "cfire/DANGLING-POINTER",
            "Inner-Scope Address Escaping to an Outer Pointer (retired with raw pointers)",
            "Raw pointers are not cfire syntax any more, so no pointer can outlive its target; the check remains for code that still reaches it. Keep an index, the value itself, or `own[T]` instead.",
            "mut p := &x // ERROR [cfire/RAW-POINTER]: raw pointers exist only in C++ interop",
            "mut values: []i32 = [1, 2]\nmut at := 0 // an index instead of a pointer\nvalues[at] = 42 // OK"
        },
        {
            "cfire/DANGLING-RETURN",
            "Returning a Pointer to Function-Local Storage (retired with raw pointers)",
            "Functions return values (`T`, `str`, `[]T`) or `own[T]`; a returned `str` or `[]T` is a copy of any view, so nothing returned can borrow a local.",
            "fn bad() -> *i32 { // ERROR [cfire/RAW-POINTER]\n    local := 99\n    return &local\n}",
            "fn good() -> i32 {\n    local := 99\n    return local // OK: returned by value\n}"
        },
        {
            "cfire/ITERATOR-INVALIDATION",
            "Structural Mutation or Move of Collection During `for` Iteration",
            "While iterating over a collection in `for x in col` or `for i, x in col`, structurally mutating (`col.push(...)`, `col.clear()`), reassigning (`col = ...`), or moving (`move col`) the collection is rejected at compile time.",
            "mut items := [1, 2, 3]\nfor x in items {\n    items.push(x * 2) // ERROR [cfire/ITERATOR-INVALIDATION]\n}",
            "items := [1, 2, 3]\nmut doubled: []i32 = []\nfor x in items {\n    doubled.push(x * 2) // OK: mutating separate collection\n}"
        },
        {
            "cfire/NULL-DEREF",
            "Member Access on an Optional Variable That May Be `none`",
            "A variable of type `T?` (`own[T]?`, `Session?`) is tracked across branches. Reading a field or calling a method on it is rejected until the code proves it holds a value: `if s != none { ... }`, an early `return` when it is `none`, `assert(s != none)`, or `if v := s { ... }`. (cfire values are otherwise never null: there are no raw pointers,.)",
            "type Session struct { id: i32 }\nfn find(id: i32) -> Session? {\n    return none\n}\ns := find(1)\nprintln(\"{}\", s.id) // ERROR [cfire/NULL-DEREF]",
            "type Session struct { id: i32 }\nfn find(id: i32) -> Session? {\n    return none\n}\ns := find(1)\nif s != none {\n    println(\"{}\", s.id) // OK: narrowed to present\n}"
        },
        {
            "cfire/INDEX-OUT-OF-BOUNDS",
            "Compile-Time Out-of-Bounds or Negative Constant Sequence Index",
            "Negative integer literal indices (`arr[-1]`) on sequences and non-negative constant indices `>= N` on fixed-size arrays (`[N]T`) or array literals are rejected at compile time. Dynamic indices are verified at runtime via `cfire::index_at`.",
            "arr: [3]i32 = [10, 20, 30]\nprintln(\"{}\", arr[3]) // ERROR [cfire/INDEX-OUT-OF-BOUNDS]",
            "arr: [3]i32 = [10, 20, 30]\nprintln(\"{}\", arr[2]) // OK"
        },
        {
            "cfire/DIVIDE-BY-ZERO",
            "Compile-Time Division or Modulo by Constant Zero",
            "Dividing or taking modulo by a constant zero literal (`x / 0`, `x % 0`, `x /= 0`, `x %= 0`) is rejected at compile time.",
            "x := 100 / 0 // ERROR [cfire/DIVIDE-BY-ZERO]",
            "denom := 4\nx := 100 / denom // OK"
        },
        {
            "cfire/SQL-INJECTION-RISK",
            "Dynamic String Concatenation or Interpolation in SQL Query",
            "Passing a dynamically concatenated or interpolated string (`\"SELECT ... \" + input`) to `db.exec` or `db.query` risks SQL injection. Pass a static SQL string with `?1`, `?2` parameter placeholders instead.",
            "try db.exec(\"DELETE FROM users WHERE name = '\" + user_name + \"'\") // WARNING [cfire/SQL-INJECTION-RISK]",
            "try db.exec(\"DELETE FROM users WHERE name = ?1\", user_name) // OK: parameterized binding"
        },
        {
            "cfire/SHELL-INJECTION-RISK",
            "Dynamic String Concatenation or Interpolation in Shell Command",
            "Passing a dynamically concatenated or interpolated string (`\"ls \" + user_arg`) to `os.exec` or `os.exec_output` invokes `/bin/sh -c` and risks command injection. Use `os.command(binary, args)` to spawn subprocesses without shell interpretation.",
            "out := try os.exec(\"cat \" + untrusted_path) // WARNING [cfire/SHELL-INJECTION-RISK]",
            "res := try os.command(\"cat\", [untrusted_path]) // OK: direct posix_spawnp argv"
        },
        {
            "cfire/RETURN-IN-DEFER",
            "`return` Statement Inside `defer { ... }` Block",
            "`defer { ... }` blocks lower to a C++ RAII scope-exit destructor (`struct _CfireDefer { ~_CfireDefer() { ... } }`) and cannot return a value to the enclosing function.",
            "fn process() -> i32 {\n    defer {\n        return 0 // ERROR [cfire/RETURN-IN-DEFER]\n    }\n    return 1\n}",
            "fn process() -> i32 {\n    defer {\n        cleanup()\n    }\n    return 1 // OK: return from enclosing function\n}"
        },
        {
            "cfire/INVALID-STRUCT-TAG",
            "Duplicate or Malformed Struct Reflection Tag",
            "Struct reflection tags (`json:\"...\"`, `sql:\"...\"`, `db:\"...\"`, `cli:\"...\"`, `default:\"...\"`) are validated at compile time. Duplicate `json`, `sql`/`db`, or `cli` flag names across fields of the same struct, or `default:\"...\"` literals that cannot parse into the field's numeric or boolean type, are rejected at compile time.",
            "type Config struct {\n    Port: i64 `json:\"port\" default:\"not_a_number\"`\n    Alt:  i64 `json:\"port\"` // ERROR [cfire/INVALID-STRUCT-TAG]\n}",
            "type Config struct {\n    Port: i64 `json:\"port\" default:\"8080\"`\n    Alt:  i64 `json:\"alt_port\"` // OK\n}"
        },
        {
            "cfire/JSON-UNSUPPORTED-TYPE",
            "Unsupported Type in Typed `core:json` Call",
            "`json.stringify`, `json.parse[T]`, and `json.schema[T]` require every serialized field of `T` (including nested and cross-package structs/enums) to be a JSON-supported type (primitives, strings, booleans, slices, optionals, unit enums, non-generic structs, or `json.Value`). Pointers, closures, maps, smart pointers, fixed arrays, generic structs, OS/network handles, and payload enums are rejected at compile time unless skipped with `` `json:\"-\"` ``.",
            "import \"core:collections\"\ntype Record struct {\n    name: str `json:\"name\"`\n    meta: collections.Map[str, i64] `json:\"meta\"`\n}\nfn dump(r: Record) -> str { return json.stringify(r) } // ERROR [cfire/JSON-UNSUPPORTED-TYPE]",
            "import \"core:collections\"\ntype Record struct {\n    name: str `json:\"name\"`\n    meta: collections.Map[str, i64] `json:\"-\"`\n}\nfn dump(r: Record) -> str { return json.stringify(r) } // OK"
        },
        {
            "cfire/REDUNDANT-TRY",
            "Redundant `try` on Non-Fallible Expression",
            "`try` propagates errors from fallible `T!` (`std::expected<T, cfire::Error>`) expressions. Applying `try` to a plain value, literal, or non-fallible function call has no effect and is rejected at compile time.",
            "fn add(a: i32, b: i32) -> i32 { return a + b }\nfn main() {\n    x := try add(1, 2) // ERROR [cfire/REDUNDANT-TRY]\n}",
            "fn add(a: i32, b: i32) -> i32 { return a + b }\nfn main() {\n    x := add(1, 2) // OK\n}"
        },
        {
            "cfire/TRY-ON-OPTIONAL",
            "Using `try` on Optional `T?` Instead of `or`",
            "`try` only propagates fallible `T!` errors. Optional `T?` values represent absence (`none`) without an error payload and must be unwrapped using `or fallback` or `or { ... }`.",
            "fn main() {\n    n := try xs.get(0) // ERROR [cfire/TRY-ON-OPTIONAL]\n}",
            "fn main() {\n    n := xs.get(0) or 0 // OK\n}"
        },
        {
            "cfire/TRY-IN-NON-FALLIBLE-FN",
            "`try` Inside Non-Fallible Function",
            "Functions that use `try` (other than `main` and `test`/`fuzz`/`bench` blocks) must declare a fallible `T!` or `void!` return type so propagated errors can be returned to the caller.",
            "fn load() -> str {\n    return try fs.read_text(\"config.json\") // ERROR [cfire/TRY-IN-NON-FALLIBLE-FN]\n}",
            "fn load() -> str! {\n    return try fs.read_text(\"config.json\") // OK\n}"
        },
        {
            "cfire/TRY-IN-DEFER",
            "`try` Inside `defer` Block",
            "`defer` blocks run inside an RAII scope-exit destructor and cannot propagate errors out of the enclosing function with `try`. Handle errors explicitly with `or` inside `defer`.",
            "fn write_log(mut f: fs.File) -> void! {\n    defer {\n        try f.flush() // ERROR [cfire/TRY-IN-DEFER]\n    }\n}",
            "fn write_log(mut f: fs.File) -> void! {\n    defer {\n        f.flush() or err { eprintln(\"flush failed: {}\", err.message()) } // OK\n    }\n}"
        },
        {
            "cfire/INVALID-TRY-CONTEXT",
            "`try` Inside Short-Circuit Operand or `for` Condition",
            "Hoisting `try` before a statement would eagerly evaluate the right-hand side of `&&` / `||` or evaluate a `for <cond> { ... }` loop condition only once before the loop. Hoist the `try` into a separate statement or use `or fallback`.",
            "if ready && (try check_remote()) { // ERROR [cfire/INVALID-TRY-CONTEXT]\n}",
            "if ready {\n    if try check_remote() { ... } // OK\n}"
        },
        {
            "cfire/REDUNDANT-OR",
            "Redundant `or` on Non-Fallible, Non-Optional Expression",
            "`or` provides fallback values or diverging recovery blocks for fallible `T!` and optional `T?` expressions. Using `or` on a plain value or non-fallible call has no effect and is rejected at compile time.",
            "x := (1 + 2) or 0 // ERROR [cfire/REDUNDANT-OR]",
            "x := 1 + 2 // OK"
        },
        {
            "cfire/INVALID-OR-BLOCK-CONTEXT",
            "Block `or { ... }` Inside Short-Circuit Operand or `for` Condition",
            "Block-form `or { ... }` cannot be hoisted out of the right-hand side of `&&` / `||` or a `for <cond> { ... }` condition without breaking short-circuit or per-iteration evaluation. Use value fallback `or fallback` or hoist into a statement.",
            "if ok && (parse_flag() or { return }) { // ERROR [cfire/INVALID-OR-BLOCK-CONTEXT]\n}",
            "if ok && (parse_flag() or false) { // OK\n}"
        },
        {
            "cfire/REDUNDANT-CALLSITE-INTENT",
            "Redundant `mut` Annotation on a Read-Only Parameter",
            "Call-site `mut` annotations are only valid when the target parameter is declared `mut`. Writing `mut` on a read-only parameter misleads readers into thinking the call mutates the argument.",
            "fn show(x: i32) { println(\"{}\", x) }\nfn main() {\n    mut a := 10\n    show(mut a) // ERROR [cfire/REDUNDANT-CALLSITE-INTENT]\n}",
            "fn show(x: i32) { println(\"{}\", x) }\nfn main() {\n    mut a := 10\n    show(a) // OK\n}"
        },
        {
            "cfire/INVALID-MOVE",
            "No-Op `move` on Rvalue or Scalar `Copy` Variable",
            "`move` transfers ownership of an owned variable (`str`, `[]T`, `collections.Map[K, V]`, `own[T]`, structs/enums). Applying `move` to a temporary rvalue/literal (`move 42`, `move foo()`) or to a scalar `Copy` primitive (`i32`, `f64`, `bool`) when not required by a `move` parameter has no effect and is rejected.",
            "mut count := 10\ny := move count // ERROR [cfire/INVALID-MOVE]",
            "mut buf := \"hello\"\ny := move buf // OK: transfers ownership of non-Copy 'str'"
        },
        {
            "cfire/BREAK-OUTSIDE-LOOP",
            "`break` or `continue` Outside of a `for` Loop",
            "`break` and `continue` are only valid inside the body of a `for` loop (and cannot cross closure or `defer` boundaries).",
            "fn helper() {\n    break // ERROR [cfire/BREAK-OUTSIDE-LOOP]\n}",
            "fn helper() {\n    for i in 0..10 {\n        if i == 5 { break } // OK\n    }\n}"
        },
            {"cfire/NO-EFFECT-STMT",
            "Pure Expression Statement With No Side Effects",
            "Standalone expression statements must perform an effect (such as a function/method call, `try`, `or { ... }`, `match`, `break`, or `continue`). Pure expressions like `x == 1` or `a + b` as statements discard their result and are rejected.",
            "mut x := 0\nx == 1 // ERROR [cfire/NO-EFFECT-STMT]: did you mean '=' assignment?",
            "mut x := 0\nx = 1 // OK"
        },
        {
            "cfire/NOT-FORMATTABLE",
            "Type Is Not Formattable in Output or Interpolation",
            "`println`, `print`, `eprintln`, `format`, and `{...}` interpolation require values that implement text formatting (primitives, strings, chars, enums, user structs, tuples, slices, and `core:collections` containers). Closures, function values, raw pointers, and smart pointers cannot be formatted directly.",
            "f := |x: i64| x + 1\nprintln(\"{}\", f) // ERROR [cfire/NOT-FORMATTABLE]",
            "f := |x: i64| x + 1\nprintln(\"{}\", f(1)) // OK"
        },
        {
            "cfire/TYPE-CAPABILITY",
            "Missing Equality, Ordering, or Hashing Capability for Type",
            "User structs auto-derive value `==` and hashing when all of their fields are pure value types, but never derive an implicit field-order `<`. Ordering a struct (`<`, `SortedSet[S]`, `SortedMap[S, V]`, `PriorityQueue[S]`, `MinQueue[S]`), or keying a `Set`/`Map` on a struct with pointers or containers, requires an explicit `by:`, `less:`, `unique_by:`, or `hash:`/`eq:` policy.",
            "type Point struct { x: i64, y: i64 }\nmut ss := make(collections.SortedSet[Point]) // ERROR [cfire/TYPE-CAPABILITY]",
            "type Point struct { x: i64, y: i64 }\nmut ss := make(collections.SortedSet[Point], by: |p| (p.x, p.y)) // OK"
        },
        {
            "cfire/IR-VERIFIER-ERROR",
            "Lowered Typed HIR Verification Failure",
            "An internal compiler invariant failed while validating the lowered typed HIR prior to C++23 code generation (for example, an unclassified expression or `Unknown` type leaking out of Sema on a pure `.cf` file). Please report with a minimal reproducer.",
            "// Triggered only by a compiler bug in Sema -> HIR lowering",
            "// Fixed in the compiler's Sema or HIR lowerer"
        }
    };
    return diags;
}

#undef CFIRE_CATALOG_IMPL_INLINE

} // namespace cfire::doc
#if defined(__clang__)
#pragma clang optimize on
#endif
