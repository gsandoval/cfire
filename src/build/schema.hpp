#pragma once
// src/build/schema.hpp — Single Source of Truth for `build.cf` v2 Schema & Retired API Diagnostics

#include <array>
#include <span>
#include <string>
#include <string_view>

namespace cfire::build::schema {

struct FieldSpec {
    std::string_view name;
    std::string_view type;        // Sema type string ("str", "[]str", "bool", "i64", "build.Run", "[]build.Step", "any")
    std::string_view default_val; // Sema default initializer literal
    std::string_view doc;
};

struct StructSpec {
    std::string_view name;
    std::string_view cpp_name;
    std::span<const FieldSpec> fields;
    std::string_view doc;
};

struct RetiredItem {
    std::string_view name;
    std::string_view hint;
};

struct RetiredFieldItem {
    std::string_view struct_name; // "*" applies to all structs
    std::string_view field_name;
    std::string_view hint;
};

inline constexpr std::array<FieldSpec, 14> kPackageFields = {{
    {"backend", "str", "\"\"", "Default backend pin (\"auto\", \"c\", \"llvm\", or \"cpp\")."},
    {"contracts", "str", "\"\"", "Default contract enforcement mode (\"off\", \"requires\", \"requires-invariant\", \"observe\", or \"enforce\")."},
    {"deps", "any", "[]", "External native dependencies (build.CC/CMake/Make/Ninja/Autotools/Git/Archive) attached to all targets."},
    {"pre_build", "any", "[]", "build.Task references run before building any target in this manifest."},
    {"sources", "[]str", "[]", "Native C/C++/ObjC/Swift source files compiled with every target."},
    {"includes", "[]str", "[]", "Header search directories (-I) forwarded to import c / import cpp."},
    {"defines", "any", "{}", "Preprocessor macro definitions (map, list, or string)."},
    {"cflags", "[]str", "[]", "Extra C/C++ compiler flags."},
    {"ldflags", "[]str", "[]", "Extra linker flags."},
    {"pkg_config", "[]str", "[]", "pkg-config package names."},
    {"libraries", "[]str", "[]", "System library names (-l<name>)."},
    {"link_libs", "[]str", "[]", "Explicit static/shared archive paths (.a / .lib)."},
    {"frameworks", "[]str", "[]", "Apple frameworks (-framework <name>; ignored on Linux/Windows)."},
    {"swift_bridging_header", "str", "\"\"", "Objective-C bridging header for Swift sources on Apple targets."},
}};

inline constexpr std::array<FieldSpec, 1> kWorkspaceFields = {{
    {"members", "[]str", "[]", "Member project directories for monorepo fan-out."},
}};

inline constexpr std::array<FieldSpec, 3> kRunFields = {{
    {"args", "[]str", "[]", "Default CLI arguments passed by `cfire run`."},
    {"env", "any", "{}", "Default environment variables (process env takes precedence)."},
    {"work_dir", "str", "\"\"", "Working directory relative to build.cf for `cfire run`."},
}};

inline constexpr std::array<FieldSpec, 6> kSignFields = {{
    {"identity", "str", "\"\"", "Apple codesign identity (\"-\" for ad-hoc)."},
    {"identifier", "str", "\"\"", "Fixed Mach-O signing identifier for standalone CLI binaries."},
    {"required", "bool", "false", "Fail the build if signing fails."},
    {"team_id", "str", "\"\"", "Apple Developer Team ID."},
    {"entitlements", "str", "\"\"", "Path to .entitlements plist."},
    {"provisioning_profile", "str", "\"\"", "Path to .mobileprovision / .provisionprofile."},
}};

inline constexpr std::array<FieldSpec, 17> kAppleExtensionFields = {{
    {"name", "str", "\"\"", "Extension target/bundle name (outputs PlugIns/<name>.appex)."},
    {"bundle_id", "str", "\"\"", "Reverse-DNS CFBundleIdentifier (defaults to <app.bundle_id>.<name>)."},
    {"display_name", "str", "\"\"", "CFBundleDisplayName for the extension bundle (defaults to name)."},
    {"extension_point", "str", "\"\"", "NSExtensionPointIdentifier (e.g. \"com.apple.widgetkit-extension\")."},
    {"principal_class", "str", "\"\"", "Optional NSExtensionPrincipalClass entry."},
    {"entry_point", "str", "\"\"", "Optional linker entry symbol override passed via -e."},
    {"entry", "str", "\"\"", "Optional .cf entry file compiled with -fapplication-extension."},
    {"sources", "[]str", "[]", "Native C/C++/ObjC/Swift source files compiled into the extension."},
    {"includes", "[]str", "[]", "Header search directories (-I) for extension sources."},
    {"defines", "any", "{}", "Preprocessor macro definitions (map, list, or string)."},
    {"cflags", "[]str", "[]", "Extra C/C++/ObjC compiler flags for extension sources."},
    {"ldflags", "[]str", "[]", "Extra linker flags for the extension binary."},
    {"frameworks", "[]str", "[]", "Apple frameworks (-framework <name>) linked into the extension."},
    {"resources", "[]str", "[]", "Resource files or directories bundled into the .appex."},
    {"swift_bridging_header", "str", "\"\"", "Objective-C bridging header for Swift extension sources."},
    {"sign", "build.Sign", "build.Sign{}", "Per-extension signing, entitlements, and provisioning profile."},
    {"info_plist", "any", "{}", "Extra Info.plist key-value entries (string, bool, or []str)."},
}};

inline constexpr std::array<FieldSpec, 12> kAppleFields = {{
    {"bundle_id", "str", "\"\"", "Reverse-DNS CFBundleIdentifier."},
    {"app_name", "str", "\"\"", "Display name for Apple app bundles."},
    {"build_number", "str", "\"\"", "CFBundleVersion build number."},
    {"macos_min", "str", "\"\"", "Minimum macOS deployment target (>= \"13.3\")."},
    {"ios_min", "str", "\"\"", "Minimum iOS deployment target (>= \"15.0\")."},
    {"device_family", "[]str", "[]", "iOS device family entries (\"iphone\", \"ipad\", \"1\", \"2\")."},
    {"orientations", "[]str", "[]", "Supported iOS interface orientations."},
    {"url_schemes", "[]str", "[]", "Custom CFBundleURLSchemes entries."},
    {"privacy_manifest", "str", "\"\"", "Path to PrivacyInfo.xcprivacy."},
    {"scene_delegate", "str", "\"\"", "Custom iOS UISceneDelegate source file."},
    {"info_plist", "any", "{}", "Extra Info.plist key-value entries (string, bool, or []str)."},
    {"extensions", "[]build.AppleExtension", "[]", "Embedded Apple App Extensions (.appex) packaged into PlugIns/."},
}};

inline constexpr std::array<FieldSpec, 1> kWebFields = {{
    {"profile", "str", "\"\"", "WASM shell profile (\"auto\", \"canvas\", or \"cli\")."},
}};

inline constexpr std::array<FieldSpec, 4> kStepFields = {{
    {"command", "str", "\"\"", "Executable name or path (executed directly without shell)."},
    {"args", "[]str", "[]", "Arguments passed directly to command."},
    {"work_dir", "str", "\"\"", "Working directory relative to build.cf."},
    {"env", "any", "{}", "Environment variables merged on top of Task.env."},
}};

inline constexpr std::array<FieldSpec, 30> kExecutableFields = {{
    {"name", "str", "\"\"", "Target binary name (defaults to binding name)."},
    {"entry", "str", "\"\"", "Entry .cf file containing fn main()."},
    {"out_dir", "str", "\"\"", "Output directory relative to build.cf."},
    {"targets", "[]str", "[\"native\"]", "Target list (\"native\", \"wasm\", \"ios-sim\", \"ios\", or target triple)."},
    {"subsystem", "str", "\"auto\"", "Subsystem mode (\"auto\", \"cli\", or \"gui\")."},
    {"backend", "str", "\"\"", "Backend pin (\"auto\", \"c\", \"llvm\", or \"cpp\")."},
    {"contracts", "str", "\"\"", "Contract enforcement mode (\"off\", \"requires\", \"requires-invariant\", \"observe\", or \"enforce\")."},
    {"icon", "str", "\"\"", "Path to .png, .svg, .icns, or .ico icon."},
    {"version", "str", "\"\"", "Semantic application version string."},
    {"resources", "[]str", "[]", "Resource files or directories bundled with the app."},
    {"portable", "bool", "false", "Prefer static libraries and portable rpaths."},
    {"static_link", "bool", "false", "Strictly link statically."},
    {"universal", "bool", "false", "Build macOS arm64+x86_64 universal binary."},
    {"deps", "any", "[]", "External native dependencies (build.CC/CMake/Make/Ninja/Autotools/Git/Archive)."},
    {"pre_build", "any", "[]", "build.Task references run before building this target."},
    {"post_build", "any", "[]", "build.Task references run after building and signing this target."},
    {"sources", "[]str", "[]", "Native C/C++/ObjC/Swift source files compiled with this target."},
    {"includes", "[]str", "[]", "Header search directories (-I) forwarded to import c / import cpp."},
    {"defines", "any", "{}", "Preprocessor macro definitions (map, list, or string)."},
    {"cflags", "[]str", "[]", "Extra C/C++ compiler flags."},
    {"ldflags", "[]str", "[]", "Extra linker flags."},
    {"pkg_config", "[]str", "[]", "pkg-config package names."},
    {"libraries", "[]str", "[]", "System library names (-l<name>)."},
    {"link_libs", "[]str", "[]", "Explicit static/shared archive paths (.a / .lib)."},
    {"frameworks", "[]str", "[]", "Apple frameworks (-framework <name>; ignored on Linux/Windows)."},
    {"swift_bridging_header", "str", "\"\"", "Objective-C bridging header for Swift sources on Apple targets."},
    {"run", "build.Run", "build.Run{}", "Default runtime profile for `cfire run`."},
    {"sign", "build.Sign", "build.Sign{}", "Code signing configuration."},
    {"apple", "build.Apple", "build.Apple{}", "macOS/iOS app bundle configuration."},
    {"web", "build.Web", "build.Web{}", "WebAssembly target configuration."},
}};

inline constexpr std::array<FieldSpec, 29> kTestFields = {{
    {"name", "str", "\"\"", "Test target name (defaults to binding name)."},
    {"entry", "str", "\"\"", "Entry .cf file or directory (defaults to \".\")."},
    {"args", "[]str", "[]", "Default arguments passed to the test binary."},
    {"params", "any", "{}", "Parameterized test matrix map."},
    {"env", "any", "{}", "Environment variables set while running tests."},
    {"work_dir", "str", "\"\"", "Working directory relative to build.cf."},
    {"inputs", "[]str", "[]", "Input data files/directories/globs tracked by test cache."},
    {"filter", "str", "\"\"", "Default test name filter."},
    {"fuzz_runs", "i64", "0", "Number of fuzz iterations."},
    {"seed", "i64", "0", "Deterministic PRNG seed for fuzz tests."},
    {"bench_time", "i64", "0", "Benchmark duration in milliseconds."},
    {"timeout", "i64", "0", "Wall-clock timeout in seconds."},
    {"mem_limit", "i64", "0", "RSS memory limit in MB."},
    {"release", "bool", "false", "Build and run tests with release optimization."},
    {"sanitize", "bool", "false", "Build and run tests with sanitizers enabled."},
    {"backend", "str", "\"\"", "Backend pin (\"auto\", \"c\", \"llvm\", or \"cpp\")."},
    {"contracts", "str", "\"\"", "Contract enforcement mode (\"off\", \"requires\", \"requires-invariant\", \"observe\", or \"enforce\")."},
    {"deps", "any", "[]", "External native dependencies attached to this test target."},
    {"pre_build", "any", "[]", "build.Task references run before building this test target."},
    {"sources", "[]str", "[]", "Native C/C++/ObjC/Swift source files compiled with this test target."},
    {"includes", "[]str", "[]", "Header search directories (-I) forwarded to import c / import cpp."},
    {"defines", "any", "{}", "Preprocessor macro definitions (map, list, or string)."},
    {"cflags", "[]str", "[]", "Extra C/C++ compiler flags."},
    {"ldflags", "[]str", "[]", "Extra linker flags."},
    {"pkg_config", "[]str", "[]", "pkg-config package names."},
    {"libraries", "[]str", "[]", "System library names (-l<name>)."},
    {"link_libs", "[]str", "[]", "Explicit static/shared archive paths (.a / .lib)."},
    {"frameworks", "[]str", "[]", "Apple frameworks (-framework <name>; ignored on Linux/Windows)."},
    {"swift_bridging_header", "str", "\"\"", "Objective-C bridging header for Swift sources on Apple targets."},
}};

inline constexpr std::array<FieldSpec, 10> kTaskFields = {{
    {"name", "str", "\"\"", "Task name invoked via `cfire task <name>` (defaults to binding name)."},
    {"description", "str", "\"\"", "Short description displayed by `cfire task --list`."},
    {"depends_on", "any", "[]", "Task, Executable, Test, or \"member:target\" dependencies."},
    {"command", "str", "\"\"", "Single command executed when `steps` is empty."},
    {"args", "[]str", "[]", "Arguments for single `command`."},
    {"steps", "[]build.Step", "[]", "Ordered list of typed build.Step commands."},
    {"work_dir", "str", "\"\"", "Default working directory relative to build.cf."},
    {"env", "any", "{}", "Default environment variables for task execution."},
    {"inputs", "[]str", "[]", "Input files checked for freshness skip."},
    {"outputs", "[]str", "[]", "Output files checked for freshness skip."},
}};

inline constexpr std::array<FieldSpec, 12> kLocalDepFields = {{
    {"dir", "str", "\"\"", "Local source directory relative to build.cf."},
    {"url", "str", "\"\"", "Optional remote Git or archive URL."},
    {"ref", "str", "\"\"", "Git branch, tag, or commit hash."},
    {"sha256", "str", "\"\"", "SHA-256 checksum for archive verification."},
    {"policy", "str", "\"\"", "Dependency fetch policy (\"fetch\", \"system\", \"vendor\", \"if-missing\")."},
    {"target", "str", "\"\"", "Target library name to build/link."},
    {"sources", "[]str", "[]", "Explicit C/C++/ObjC/Swift source files."},
    {"includes", "[]str", "[]", "Header search directories relative to dependency root."},
    {"defines", "any", "{}", "Preprocessor macro definitions (map, list, or string)."},
    {"cflags", "[]str", "[]", "Extra C/C++ compiler flags."},
    {"swift_bridging_header", "str", "\"\"", "Objective-C bridging header for Swift sources."},
    {"static_link", "bool", "false", "Prefer static archive linkage."},
}};

inline constexpr std::array<FieldSpec, 12> kRemoteDepFields = {{
    {"url", "str", "\"\"", "Remote Git repository or source archive URL."},
    {"ref", "str", "\"\"", "Git branch, tag, or commit hash."},
    {"sha256", "str", "\"\"", "SHA-256 checksum for archive verification."},
    {"policy", "str", "\"\"", "Dependency fetch policy (\"fetch\", \"system\", \"vendor\", \"if-missing\")."},
    {"driver", "str", "\"\"", "Build driver (\"CC\", \"CMake\", \"Make\", \"Ninja\", \"Autotools\")."},
    {"target", "str", "\"\"", "Target library name to build/link."},
    {"sources", "[]str", "[]", "Explicit C/C++/ObjC/Swift source files."},
    {"includes", "[]str", "[]", "Header search directories relative to dependency root."},
    {"defines", "any", "{}", "Preprocessor macro definitions (map, list, or string)."},
    {"cflags", "[]str", "[]", "Extra C/C++ compiler flags."},
    {"swift_bridging_header", "str", "\"\"", "Objective-C bridging header for Swift sources."},
    {"static_link", "bool", "false", "Prefer static archive linkage."},
}};

inline constexpr std::array<StructSpec, 18> kStructs = {{
    {"Package", "cfire::build::PackageSpec", kPackageFields,
        "Package-level manifest defaults in `build.cf` (`build.Package{ ... }`)."},
    {"Workspace", "cfire::build::WorkspaceSpec", kWorkspaceFields,
        "Monorepo workspace configuration in `build.cf` (`build.Workspace{ members: [...] }`)."},
    {"Run", "cfire::build::RunSpec", kRunFields,
        "Default runtime profile nested inside `build.Executable.run`."},
    {"Sign", "cfire::build::SignSpec", kSignFields,
        "Code signing configuration nested inside `build.Executable.sign`."},
    {"AppleExtension", "cfire::build::AppleExtensionSpec", kAppleExtensionFields,
        "Embedded Apple App Extension (.appex) configuration nested inside `build.Apple.extensions`."},
    {"Apple", "cfire::build::AppleSpec", kAppleFields,
        "macOS/iOS app bundle configuration nested inside `build.Executable.apple`."},
    {"Web", "cfire::build::WebSpec", kWebFields,
        "WebAssembly shell configuration nested inside `build.Executable.web`."},
    {"Step", "cfire::build::TaskStepSpec", kStepFields,
        "Typed command step inside `build.Task.steps` (`build.Step{ command: ..., args: [...] }`)."},
    {"Executable", "cfire::build::ExecutableSpec", kExecutableFields,
        "Executable target configuration in `build.cf` (`build.Executable{ ... }`)."},
    {"Test", "cfire::build::TestSpec", kTestFields,
        "Test/benchmark suite configuration in `build.cf` (`build.Test{ ... }`)."},
    {"Task", "cfire::build::TaskSpec", kTaskFields,
        "Runnable workflow task and pre/post-build hook in `build.cf` (`build.Task{ ... }`)."},
    {"CC", "cfire::build::ExternalDepSpec", kLocalDepFields,
        "C/C++/ObjC/Swift source dependency compiled to a static archive (`build.CC{ dir: ..., sources: [...] }`)."},
    {"CMake", "cfire::build::ExternalDepSpec", kLocalDepFields,
        "External CMake dependency (`build.CMake{ dir: ..., target: ... }`)."},
    {"Make", "cfire::build::ExternalDepSpec", kLocalDepFields,
        "External Make dependency (`build.Make{ dir: ..., target: ... }`)."},
    {"Ninja", "cfire::build::ExternalDepSpec", kLocalDepFields,
        "External Ninja dependency (`build.Ninja{ dir: ..., target: ... }`)."},
    {"Autotools", "cfire::build::ExternalDepSpec", kLocalDepFields,
        "External Autotools dependency (`build.Autotools{ dir: ..., target: ... }`)."},
    {"Git", "cfire::build::ExternalDepSpec", kRemoteDepFields,
        "External pinned Git repository dependency (`build.Git{ url: ..., ref: ..., driver: ... }`)."},
    {"Archive", "cfire::build::ExternalDepSpec", kRemoteDepFields,
        "External checksummed source archive dependency (`build.Archive{ url: ..., sha256: ..., driver: ... }`)."},
}};

inline constexpr std::array<std::string_view, 6> kHelperFns = {{
    "os", "arch", "env", "out", "manifest_dir", "cfire_bin",
}};

inline constexpr std::array<std::string_view, 7> kDepDrivers = {{
    "CC", "CMake", "Make", "Ninja", "Autotools", "Git", "Archive",
}};

inline constexpr std::array<RetiredItem, 11> kRetiredTypes = {{
    {"App", "use `build.Executable{ ... }` instead"},
    {"Command", "use `build.Task{ ... }` (or `build.Step{ ... }` inside `Task.steps`) instead"},
    {"Library", "removed; use `build.CC{ ... }` for C/C++ archives or import `.cf` packages directly"},
    {"PkgConfig", "declare `pkg_config: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Link", "declare `libraries: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Libraries", "declare `libraries: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Include", "declare `includes: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Includes", "declare `includes: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Define", "declare `defines: { ... }` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Defines", "declare `defines: { ... }` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Frameworks", "declare `frameworks: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
}};

inline constexpr std::array<RetiredItem, 31> kRetiredCalls = {{
    {"Executable", "use struct literal syntax `build.Executable{ name: \"...\", ... }`"},
    {"App", "use struct literal syntax `build.Executable{ name: \"...\", ... }`"},
    {"Package", "use struct literal syntax `build.Package{ ... }`"},
    {"Test", "use struct literal syntax `build.Test{ name: \"...\", ... }`"},
    {"Task", "use struct literal syntax `build.Task{ name: \"...\", ... }`"},
    {"Workspace", "use struct literal syntax `build.Workspace{ members: [...] }`"},
    {"Step", "use struct literal syntax `build.Step{ command: \"...\", ... }` inside `Task.steps` (or `build.Task{ ... }` for `pre_build`)"},
    {"Command", "use `build.Task{ ... }` (or `build.Step{ ... }` inside `Task.steps`)"},
    {"Library", "removed; use `build.CC{ ... }` for C/C++ archives or import `.cf` packages directly"},
    {"CC", "use struct literal syntax `build.CC{ dir: \"...\", ... }`"},
    {"CMake", "use struct literal syntax `build.CMake{ dir: \"...\", ... }`"},
    {"Make", "use struct literal syntax `build.Make{ dir: \"...\", ... }`"},
    {"Ninja", "use struct literal syntax `build.Ninja{ dir: \"...\", ... }`"},
    {"Autotools", "use struct literal syntax `build.Autotools{ dir: \"...\", ... }`"},
    {"Git", "use struct literal syntax `build.Git{ url: \"...\", ref: \"...\" }`"},
    {"Archive", "use struct literal syntax `build.Archive{ url: \"...\", sha256: \"...\" }`"},
    {"Link", "declare `libraries: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Libraries", "declare `libraries: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"LinkLibs", "declare `link_libs: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"link_libs", "declare `link_libs: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"PkgConfig", "declare `pkg_config: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Include", "declare `includes: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Includes", "declare `includes: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Define", "declare `defines: { ... }` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Defines", "declare `defines: { ... }` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Frameworks", "declare `frameworks: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"CFlags", "declare `cflags: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Flags", "declare `cflags: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"LDFlags", "declare `ldflags: [...]` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Backend", "declare `backend: \"...\"` inside `build.Package{ ... }` or `build.Executable{ ... }`"},
    {"Run", "use struct literal syntax `build.Run{ ... }`"},
}};

inline constexpr std::array<RetiredFieldItem, 88> kRetiredFields = {{
    // Common PascalCase & synonyms across all structs
    {"*", "Name", "use `name`"},
    {"*", "Entry", "use `entry`"},
    {"*", "OutDir", "use `out_dir`"},
    {"*", "Backend", "use `backend`"},
    {"*", "Deps", "use `deps`"},
    {"*", "PreBuild", "use `pre_build`"},
    {"*", "PostBuild", "use `post_build`"},
    {"*", "Sources", "use `sources`"},
    {"*", "Includes", "use `includes`"},
    {"*", "Defines", "use `defines`"},
    {"*", "CFlags", "use `cflags`"},
    {"*", "Flags", "use `cflags`"},
    {"*", "flags", "use `cflags`"},
    {"*", "LDFlags", "use `ldflags`"},
    {"*", "PkgConfig", "use `pkg_config`"},
    {"*", "Libraries", "use `libraries`"},
    {"*", "Libs", "use `libraries`"},
    {"*", "libs", "use `libraries`"},
    {"*", "LinkLibs", "use `link_libs`"},
    {"*", "Frameworks", "use `frameworks`"},
    {"*", "SwiftBridgingHeader", "use `swift_bridging_header`"},
    {"*", "Members", "use `members`"},
    {"*", "Targets", "use `targets`"},
    {"*", "Subsystem", "use `subsystem`"},
    {"*", "Icon", "use `icon`"},
    {"*", "Version", "use `version`"},
    {"*", "Resources", "use `resources`"},
    {"*", "Portable", "use `portable`"},
    {"*", "Static", "use `static_link`"},
    {"*", "static", "use `static_link`"},
    {"*", "Universal", "use `universal`"},
    {"*", "Args", "use `args`"},
    {"*", "Params", "use `params`"},
    {"*", "Env", "use `env`"},
    {"*", "WorkDir", "use `work_dir`"},
    {"*", "Inputs", "use `inputs`"},
    {"*", "Outputs", "use `outputs`"},
    {"*", "Filter", "use `filter`"},
    {"*", "FuzzRuns", "use `fuzz_runs`"},
    {"*", "Seed", "use `seed`"},
    {"*", "BenchTime", "use `bench_time`"},
    {"*", "Timeout", "use `timeout`"},
    {"*", "MemLimit", "use `mem_limit`"},
    {"*", "Release", "use `release`"},
    {"*", "Sanitize", "use `sanitize`"},
    {"*", "Description", "use `description`"},
    {"*", "Desc", "use `description`"},
    {"*", "desc", "use `description`"},
    {"*", "DependsOn", "use `depends_on`"},
    {"*", "Command", "use `command`"},
    {"*", "Steps", "use `steps`"},
    {"*", "Dir", "use `dir`"},
    {"*", "Target", "use `target`"},
    {"*", "Driver", "use `driver`"},
    {"*", "Policy", "use `policy`"},
    {"*", "Url", "use `url`"},
    {"*", "URL", "use `url`"},
    {"*", "Ref", "use `ref`"},
    {"*", "Tag", "use `ref`"},
    {"*", "tag", "use `ref`"},
    {"*", "Commit", "use `ref`"},
    {"*", "commit", "use `ref`"},
    {"*", "Branch", "use `ref`"},
    {"*", "branch", "use `ref`"},
    {"*", "Sha256", "use `sha256`"},
    {"*", "Hash", "use `sha256`"},
    {"*", "Checksum", "use `sha256`"},
    // Flattened Executable fields moved to nested sub-structs
    {"Executable", "RunArgs", "use `run: build.Run{ args: ... }`"},
    {"Executable", "run_args", "use `run: build.Run{ args: ... }`"},
    {"Executable", "RunEnv", "use `run: build.Run{ env: ... }`"},
    {"Executable", "run_env", "use `run: build.Run{ env: ... }`"},
    {"Executable", "RunWorkDir", "use `run: build.Run{ work_dir: ... }`"},
    {"Executable", "run_work_dir", "use `run: build.Run{ work_dir: ... }`"},
    {"Executable", "SignIdentity", "use `sign: build.Sign{ identity: ... }`"},
    {"Executable", "sign_identity", "use `sign: build.Sign{ identity: ... }`"},
    {"Executable", "SignIdentifier", "use `sign: build.Sign{ identifier: ... }`"},
    {"Executable", "sign_identifier", "use `sign: build.Sign{ identifier: ... }`"},
    {"Executable", "SignRequired", "use `sign: build.Sign{ required: ... }`"},
    {"Executable", "sign_required", "use `sign: build.Sign{ required: ... }`"},
    {"Executable", "TeamId", "use `sign: build.Sign{ team_id: ... }`"},
    {"Executable", "TeamID", "use `sign: build.Sign{ team_id: ... }`"},
    {"Executable", "team_id", "use `sign: build.Sign{ team_id: ... }`"},
    {"Executable", "Entitlements", "use `sign: build.Sign{ entitlements: ... }`"},
    {"Executable", "entitlements", "use `sign: build.Sign{ entitlements: ... }`"},
    {"Executable", "ProvisioningProfile", "use `sign: build.Sign{ provisioning_profile: ... }`"},
    {"Executable", "provisioning_profile", "use `sign: build.Sign{ provisioning_profile: ... }`"},
    {"Executable", "BundleId", "use `apple: build.Apple{ bundle_id: ... }`"},
    {"Executable", "BundleID", "use `apple: build.Apple{ bundle_id: ... }`"},
}};

inline constexpr std::array<RetiredFieldItem, 21> kRetiredAppleWebFields = {{
    {"Executable", "Identifier", "use `apple: build.Apple{ bundle_id: ... }`"},
    {"Executable", "bundle_id", "use `apple: build.Apple{ bundle_id: ... }`"},
    {"Executable", "AppName", "use `apple: build.Apple{ app_name: ... }`"},
    {"Executable", "app_name", "use `apple: build.Apple{ app_name: ... }`"},
    {"Executable", "BuildNumber", "use `apple: build.Apple{ build_number: ... }`"},
    {"Executable", "build_number", "use `apple: build.Apple{ build_number: ... }`"},
    {"Executable", "MacosMin", "use `apple: build.Apple{ macos_min: ... }`"},
    {"Executable", "macos_min", "use `apple: build.Apple{ macos_min: ... }`"},
    {"Executable", "IosMin", "use `apple: build.Apple{ ios_min: ... }`"},
    {"Executable", "ios_min", "use `apple: build.Apple{ ios_min: ... }`"},
    {"Executable", "IosDeviceFamily", "use `apple: build.Apple{ device_family: ... }`"},
    {"Executable", "ios_device_family", "use `apple: build.Apple{ device_family: ... }`"},
    {"Executable", "IosOrientations", "use `apple: build.Apple{ orientations: ... }`"},
    {"Executable", "ios_orientations", "use `apple: build.Apple{ orientations: ... }`"},
    {"Executable", "UrlSchemes", "use `apple: build.Apple{ url_schemes: ... }`"},
    {"Executable", "url_schemes", "use `apple: build.Apple{ url_schemes: ... }`"},
    {"Executable", "PrivacyManifest", "use `apple: build.Apple{ privacy_manifest: ... }`"},
    {"Executable", "privacy_manifest", "use `apple: build.Apple{ privacy_manifest: ... }`"},
    {"Executable", "SceneDelegate", "use `apple: build.Apple{ scene_delegate: ... }`"},
    {"Executable", "scene_delegate", "use `apple: build.Apple{ scene_delegate: ... }`"},
    {"Executable", "InfoPlist", "use `apple: build.Apple{ info_plist: ... }`"},
}};

inline constexpr std::array<RetiredFieldItem, 3> kRetiredAppleWebFields2 = {{
    {"Executable", "info_plist", "use `apple: build.Apple{ info_plist: ... }`"},
    {"Executable", "WebProfile", "use `web: build.Web{ profile: ... }`"},
    {"Executable", "web_profile", "use `web: build.Web{ profile: ... }`"},
}};

[[nodiscard]] constexpr auto find_build_struct(std::string_view name) noexcept -> const StructSpec* {
    for (const auto& s : kStructs) {
        if (s.name == name) return &s;
    }
    return nullptr;
}

[[nodiscard]] constexpr auto find_build_field(std::string_view struct_name, std::string_view field_name) noexcept -> const FieldSpec* {
    const auto* s = find_build_struct(struct_name);
    if (!s) return nullptr;
    for (const auto& f : s->fields) {
        if (f.name == field_name) return &f;
    }
    return nullptr;
}

[[nodiscard]] constexpr auto is_helper_fn(std::string_view name) noexcept -> bool {
    for (auto h : kHelperFns) {
        if (h == name) return true;
    }
    return false;
}

[[nodiscard]] constexpr auto is_dep_driver(std::string_view name) noexcept -> bool {
    for (auto d : kDepDrivers) {
        if (d == name) return true;
    }
    return false;
}

[[nodiscard]] constexpr auto retired_build_type_hint(std::string_view name) noexcept -> std::string_view {
    for (const auto& r : kRetiredTypes) {
        if (r.name == name) return r.hint;
    }
    return {};
}

[[nodiscard]] constexpr auto retired_build_call_hint(std::string_view name) noexcept -> std::string_view {
    for (const auto& r : kRetiredCalls) {
        if (r.name == name) return r.hint;
    }
    return {};
}

[[nodiscard]] constexpr auto retired_build_field_hint(std::string_view struct_name, std::string_view field_name) noexcept -> std::string_view {
    for (const auto& r : kRetiredFields) {
        if (r.struct_name == struct_name && r.field_name == field_name) return r.hint;
    }
    for (const auto& r : kRetiredAppleWebFields) {
        if (r.struct_name == struct_name && r.field_name == field_name) return r.hint;
    }
    for (const auto& r : kRetiredAppleWebFields2) {
        if (r.struct_name == struct_name && r.field_name == field_name) return r.hint;
    }
    for (const auto& r : kRetiredFields) {
        if (r.struct_name == "*" && r.field_name == field_name) return r.hint;
    }
    return {};
}

[[nodiscard]] inline auto allowed_fields_csv(const StructSpec& s) -> std::string {
    std::string out;
    for (const auto& f : s.fields) {
        if (!out.empty()) out += ", ";
        out += f.name;
    }
    return out;
}

[[nodiscard]] constexpr auto contains_retired_build_placeholder(std::string_view s) noexcept -> bool {
    return s.find("${manifest_dir}") != std::string_view::npos ||
           s.find("${out_dir}") != std::string_view::npos ||
           s.find("${cfire_bin}") != std::string_view::npos ||
           s.find("${os}") != std::string_view::npos ||
           s.find("${arch}") != std::string_view::npos ||
           s.find("${env.") != std::string_view::npos ||
           s.find("${target.") != std::string_view::npos;
}

} // namespace cfire::build::schema
