#pragma once
// src/docgen/catalog.hpp — Single-Source-Of-Truth Metadata Catalog (`core:*` Stdlib & Semantic Diagnostics)

#include "catalog_types.hpp"
#include "catalog_examples.hpp"
#include "../stdlib_registry.hpp"
#include "../lexer.hpp"
#include "../parser.hpp"
#include "../sema/builtin_methods.hpp"
#include <algorithm>
#include <expected>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cfire::doc {

// the builtin-type surface (methods, associated items, `make`), rendered from src/sema/builtin_methods.hpp
// as a documentation-only module. It is not importable and is not part of stdlib_catalog().
[[nodiscard]] inline auto builtin_types_doc() -> const StdModuleDoc& {
    static const StdModuleDoc doc = [] {
        StdModuleDoc m;
        m.import_path = "builtin";
        m.ns_alias = "builtin";
        m.title = "Builtin Types: Methods, Associated Items & make";
        m.link_flags = "(always available)";
        m.overview = "Operations on values of builtin types are methods on the value: `s.trim()`, `xs.sort()`, `m.keys()`, `x.abs()`, `f.sqrt()`. "
                     "Searches return `T?`, never `-1`. Limits and parsing belong to the type: `i32.MAX`, `f64.NAN`, `i32.parse(s) -> i32!`. "
                     "Bridge wrappers explicitly via `opt.or_error(msg[, code]) -> T!` and `res.ignore_error() -> T?`. "
                     "`make` is the one construction builtin, and the type decides where memory lives: `make(T, args)` is a value, "
                     "`make(own[T], args)` / `make(shared[T], args)` are heap-owned, and `make([]T, len[, cap])` is a slice. In the table, `Self` is the receiver type, "
                     "`T` the element type and `K`/`V` the map key/value types.";
        struct Kind { std::uint16_t bit; std::string_view recv; std::string_view cpp; };
        constexpr Kind kinds[] = {
            {cfire::frontend::BmInt, "i64", "x"}, {cfire::frontend::BmFloat, "f64", "f"},
            {cfire::frontend::BmChar, "char", "ch"}, {cfire::frontend::BmStr, "str", "s"},
            {cfire::frontend::BmSlice, "[]T", "xs"}, {cfire::frontend::BmArray, "[N]T", "arr"},
            {cfire::frontend::BmSeqView, "SeqView[T]", "view"},
            {cfire::frontend::BmOptional, "T?", "opt"}, {cfire::frontend::BmFallible, "T!", "res"},
        };
        for (const auto& k : kinds) {
            for (const auto& bm : cfire::frontend::kBuiltinMethods) {
                if ((bm.recv & k.bit) == 0) continue;
                std::string sig = cfire::frontend::builtin_method_signature(bm);
                sig.insert(3, std::format("({}: {}) ", k.cpp, k.recv));
                if (std::string_view req = cfire::frontend::elem_constraint_label(bm.elem_req); !req.empty()) {
                    sig += " ";
                    sig += req;
                }
                std::string lowered = bm.lowered ? std::format("cfire::bm::{}({}, ...)", bm.name, k.cpp)
                    : (bm.name == "or_error" ? std::string("cfire::bm::or_error(opt, ...)")
                    : (bm.name == "ignore_error" ? std::string("cfire::bm::ignore_error(res)")
                    : std::string("(dedicated lowering)")));
                m.functions.push_back({std::format("{}.{}", k.recv, bm.name), sig, lowered, std::string(bm.summary), std::string(bm.example), {}, std::string(bm.guarantees)});
            }
        }
        for (const auto& c : cfire::frontend::kBuiltinAssocConsts) {
            const bool is_float = (c.recv & cfire::frontend::BmFloat) != 0;
            std::string_view t = is_float ? "f64" : "i64";
            std::string_view cpp_t = is_float ? std::string_view("double") : std::string_view("std::int64_t");
            std::string lowered = std::vformat(c.cpp, std::make_format_args(cpp_t));
            m.functions.push_back({std::format("{}.{}", t, c.name), std::format("const {}.{}: {}", is_float ? "<float>" : "<int>", c.name, c.name == "BITS" ? "u32" : "Self"),
                                   lowered, std::string(c.summary), std::format("v := {}.{}", is_float ? "f64" : "i32", c.name)});
        }
        for (const auto& af : cfire::frontend::kBuiltinAssocFns) {
            std::string entry_name = (af.owner == "own[T]")
                ? std::string("own.from_raw")
                : std::format("{}.{}", af.owner, af.name);
            std::string sig = cfire::frontend::builtin_assoc_signature(af);
            // Insert qualifier (`str.join(...)`, `T.parse(...)`, `own[T].from_raw(...)`).
            if (sig.starts_with("fn ")) {
                sig.insert(3, std::string(af.owner) + ".");
            }
            std::string lowered = (af.owner == "str" && af.name == "join") ? std::string("cfire::bm::join(items, sep)")
                : (af.owner == "str" && af.name == "from_utf8") ? std::string("cfire::str_from_utf8(bytes)")
                : (af.owner == "str" && af.name == "from_utf8_lossy") ? std::string("cfire::str_from_utf8_lossy(bytes)")
                : (af.owner == "char" && af.name == "from_u32") ? std::string("cfire::char_from_u32(code)")
                : (af.owner == "T" && af.name == "parse") ? std::string("cfire::bm::parse<T>(s, \"T\")")
                : std::string("std::unique_ptr<T>(ptr)");
            m.functions.push_back({std::move(entry_name), std::move(sig), std::move(lowered),
                                   std::string(af.summary), std::string(af.example), {}, std::string(af.guarantees)});
        }
        m.functions.push_back({"make(T)", "make(T) / make(T, args...)", "T{} / cfire_ctor_T(args...)",
                               "A value of `T`: default field values, or the type's constructor `fn (T) make(...) -> T` (one per type).",
                               "p := make(Point, 3, 4)"});
        m.functions.push_back({"make(own[T])", "make(own[T], args...) / make(shared[T], args...)", "cfire::make_own<T>(...) / cfire::make_shared_ptr<T>(...)",
                               "A heap-owned `T` (`unique_ptr` / `shared_ptr`), built from one `T` value or the constructor's arguments.",
                               "node := make(own[Node], Node{v: 1})"});
        m.functions.push_back({"make([]T)", "make([]T, len) / make([]T, len, cap)", "cfire::make_slice<T>(len[, cap])",
                               "`len` zero-filled elements, optionally with `cap` reserved; a negative size or `cap < len` panics.",
                               "buf := make([]byte, 0, 4096)"});
        m.functions.push_back({"make(collections.Map[K, V])", "make(collections.Map[K, V][, unique_by: ..., eq: ..., hash: ...])", "cfire::collections::make_map<K, V>(...)",
                               "Constructs a hash map (`core:collections`) with optional custom uniqueness hooks (iteration order is unspecified; use `collections.SortedMap[K, V]` for ordered keys).",
                               "mut counts := make(collections.Map[str, i32])"});
        m.functions.push_back({"own.release", "fn (o: own[T]) release() -> *mut T", "o.release()",
                               "Gives up ownership for C interop: returns the raw pointer and moves `o`, so any later use is `cfire/USE-AFTER-MOVE`. Not available on `shared[T]`.",
                               "c_api_take(buf.release())"});
        return m;
    }();
    return doc;
}

// what `cfire doc` and `cfire doc --check` refuse in the stdlib catalog. Every type a module lists has a
// cfire-terms description and nothing is described that the module does not list; every function has a summary
// and an example; no signature uses a C++ spelling (`std::`, a `T&` reference return, a `*` raw pointer).
[[nodiscard]] inline auto catalog_doc_problems() -> std::vector<std::string> {
    std::vector<std::string> out;
    for (const auto& mod : stdlib_catalog()) {
        for (const auto& t : mod.types) {
            auto it = std::ranges::find_if(mod.type_docs, [&](const StdTypeDoc& td) { return td.bare_name() == t; });
            if (it == mod.type_docs.end()) out.push_back(std::format("{}: type `{}` has no entry in src/docgen/catalog_type_docs.hpp", mod.import_path, t));
            else if (it->summary.empty()) out.push_back(std::format("{}: type `{}` has an empty summary", mod.import_path, t));
        }
        for (const auto& td : mod.type_docs) {
            if (std::ranges::find(mod.types, std::string(td.bare_name())) == mod.types.end())
                out.push_back(std::format("{}: `{}` is documented but is not in the module's `types` list", mod.import_path, td.name));
        }
        for (const auto& fn : mod.functions) {
            if (fn.summary.empty()) out.push_back(std::format("{}: `{}` has no summary", mod.import_path, fn.name));
            if (fn.example.empty()) out.push_back(std::format("{}: `{}` has no example", mod.import_path, fn.name));
            const std::string_view sig = fn.cf_sig;
            bool ref_return = false;
            for (std::size_t i = 1; i < sig.size(); ++i) {
                if (sig[i] == '&' && (std::isalnum(static_cast<unsigned char>(sig[i - 1])) || sig[i - 1] == ']' || sig[i - 1] == '>')) ref_return = true;
            }
            if (sig.contains("std::") || sig.contains('*') || ref_return)
                out.push_back(std::format("{}: `{}` has a C++ spelling in its signature: {}", mod.import_path, fn.name, fn.cf_sig));
        }
    }
    return out;
}

// The modules shown in the reference: the builtin-type surface first, then stdlib_catalog().
[[nodiscard]] inline auto reference_modules() -> std::vector<StdModuleDoc> {
    std::vector<StdModuleDoc> out;
    out.push_back(builtin_types_doc());
    for (const auto& m : stdlib_catalog()) out.push_back(m);
    return out;
}

struct DiscoveredModule {
    std::string import_path;
    std::string header_rel_path;
    bool is_vendor{false};
};

[[nodiscard]] inline auto discover_runtime_modules(const std::filesystem::path& runtime_dir) -> std::vector<DiscoveredModule> {
    std::vector<DiscoveredModule> discovered;
    std::error_code ec;

    // 1. Scan runtime/core
    auto core_dir = runtime_dir / "core";
    if (std::filesystem::exists(core_dir, ec)) {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(core_dir, ec)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".hpp") continue;
            auto rel = std::filesystem::relative(entry.path(), core_dir).string();
            if (rel == "cli.hpp") discovered.push_back({"core:cli", "core/" + rel, false});
            else if (rel == "compress.hpp") discovered.push_back({"ext:compress/zstd", "core/" + rel, false});
            else if (rel == "fs.hpp") discovered.push_back({"core:fs", "core/" + rel, false});
            else if (rel == "json.hpp") discovered.push_back({"core:json", "core/" + rel, false});
            else if (rel == "log.hpp") discovered.push_back({"core:log", "core/" + rel, false});
            else if (rel == "net.hpp") discovered.push_back({"core:net", "core/" + rel, false});
            else if (rel == "net/http.hpp") discovered.push_back({"core:net/http", "core/" + rel, false});
            else if (rel == "net/ipc.hpp") discovered.push_back({"core:net/ipc", "core/" + rel, false});
            else if (rel == "net/tls.hpp") discovered.push_back({"core:net/tls", "core/" + rel, false});
            else if (rel == "net/url.hpp") discovered.push_back({"core:net/url", "core/" + rel, false});
            else if (rel == "net/websocket.hpp") discovered.push_back({"core:net/websocket", "core/" + rel, false});
            else if (rel == "ssh.hpp") discovered.push_back({"ext:net/ssh", "core/" + rel, false});
            else if (rel == "os.hpp") discovered.push_back({"core:os", "core/" + rel, false});
            else if (rel == "regex.hpp") discovered.push_back({"core:regex", "core/" + rel, false});
            else if (rel == "sqlite.hpp") discovered.push_back({"ext:db/sqlite", "core/" + rel, false});
            else if (rel == "time.hpp") discovered.push_back({"core:time", "core/" + rel, false});
            else if (rel == "unicode.hpp") discovered.push_back({"core:unicode", "core/" + rel, false});
            else if (rel == "audio.hpp") discovered.push_back({"ext:audio", "core/" + rel, false});
            else if (rel == "haptics.hpp") discovered.push_back({"ext:haptics", "core/" + rel, false});
            else if (rel == "platform.hpp") discovered.push_back({"ext:platform", "core/" + rel, false});
            else if (rel == "gfx/raster.hpp" || rel == "gfx\\raster.hpp") discovered.push_back({"ext:gfx/raster", "core/gfx/raster.hpp", false});
            else if (rel == "gfx/surface.hpp" || rel == "gfx\\surface.hpp") discovered.push_back({"ext:gfx/surface", "core/gfx/surface.hpp", false});
            else if (rel == "tako.hpp") discovered.push_back({"ext:tako", "core/" + rel, false});
            else if (rel == "ai.hpp") discovered.push_back({"ext:ai", "core/" + rel, false});
            else if (rel == "webui.hpp") discovered.push_back({"ext:webui", "core/" + rel, false});
            else if (rel == "sodium.hpp") discovered.push_back({"ext:crypto/sodium", "core/" + rel, false});
            else if (rel == "keychain.hpp") discovered.push_back({"core:keychain", "core/" + rel, false});
            else if (rel == "crypto.hpp") {
                discovered.push_back({"core:crypto/sha256", "core/" + rel, false});
                discovered.push_back({"core:crypto/hmac", "core/" + rel, false});
                discovered.push_back({"core:crypto/aes", "core/" + rel, false});
                discovered.push_back({"core:crypto/blake3", "core/" + rel, false});
            } else if (rel == "encoding.hpp") {
                discovered.push_back({"core:encoding/base64", "core/" + rel, false});
                discovered.push_back({"core:encoding/hex", "core/" + rel, false});
                discovered.push_back({"core:encoding/csv", "core/" + rel, false});
            } else if (rel == "math.hpp") {
                discovered.push_back({"core:math", "core/" + rel, false});
                discovered.push_back({"core:rand", "core/" + rel, false});
            } else if (rel == "collections.hpp") {
                discovered.push_back({"core:collections", "core/" + rel, false});
            } else if (rel == "sync.hpp") {
                discovered.push_back({"core:sync", "core/" + rel, false});
                discovered.push_back({"core:sync/context", "core/" + rel, false});
            }
        }
    }

    // 2. Scan runtime/vendor
    auto vendor_dir = runtime_dir / "vendor";
    if (std::filesystem::exists(vendor_dir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(vendor_dir, ec)) {
            if (!entry.is_regular_file()) continue;
            auto stem = entry.path().stem().string();
            discovered.push_back({"vendor:" + stem, "vendor/" + entry.path().filename().string(), true});
        }
    }

    cfire::StdlibRegistry::instance().init(runtime_dir);
    std::vector<DiscoveredModule> filtered;
    filtered.reserve(discovered.size());
    for (auto& d : discovered) {
        if (!d.is_vendor && cfire::StdlibRegistry::instance().find(d.import_path) != nullptr) {
            continue;
        }
        filtered.push_back(std::move(d));
    }
    for (const auto& entry : cfire::StdlibRegistry::instance().all_entries()) {
        filtered.push_back({entry.import_path, std::format("std/{}", entry.std_dir.filename().string()), false});
    }
    return filtered;
}

[[nodiscard]] inline auto audit_documentation_catalog(const std::filesystem::path& runtime_dir) -> std::expected<void, std::string> {
    auto discovered = discover_runtime_modules(runtime_dir);
    const auto& catalog = stdlib_catalog();

    // Dual-catalog conflict check: a module cannot live in BOTH manual catalog_entries and runtime/std/
    for (const auto& mp : manual_stdlib_import_paths()) {
        if (cfire::StdlibRegistry::instance().find(mp) != nullptr) {
            return std::unexpected(std::format(
                "Documentation audit failure: dual-catalog conflict for '{}' (exists in both src/docgen/stdlib_catalog_entries.hpp and runtime/std/). Remove the manual entry.",
                mp));
        }
    }

    // 0. Verify stdlib_catalog is strictly sorted alphabetically by import_path
    for (size_t i = 1; i < catalog.size(); ++i) {
        if (catalog[i - 1].import_path >= catalog[i].import_path) {
            return std::unexpected(std::format(
                "Documentation audit failure: stdlib_catalog() must be strictly sorted alphabetically by import_path.\n"
                "Found '{}' before '{}'. Please keep entries in src/docgen/catalog.hpp sorted alphabetically.",
                catalog[i - 1].import_path, catalog[i].import_path));
        }
    }

    std::unordered_map<std::string, const StdModuleDoc*> cat_map;
    for (const auto& mod : catalog) {
        cat_map[mod.import_path] = &mod;
    }

    // 1. Verify every discovered module has a catalog entry
    for (const auto& disc : discovered) {
        if (!cat_map.contains(disc.import_path)) {
            return std::unexpected(std::format(
                "Documentation audit failure: module '{}' (from {}) exists in runtime but is missing from stdlib_catalog() in src/docgen/catalog.hpp.\n"
                "To fix: register '{}' in stdlib_catalog() in src/docgen/catalog_types.hpp with functions, signatures, summaries, and examples.",
                disc.import_path, disc.header_rel_path, disc.import_path));
        }
    }

    // 2. Verify every catalog module has functions, examples, and descriptions
    for (const auto& mod : catalog) {
        if (mod.functions.empty()) {
            return std::unexpected(std::format(
                "Documentation audit failure: module '{}' has 0 functions documented in stdlib_catalog().\n"
                "To fix: document public functions with signatures, lowering, summaries, and examples in src/docgen/catalog_types.hpp.",
                mod.import_path));
        }
        for (const auto& fn : mod.functions) {
            if (fn.name.empty() || fn.cf_sig.empty() || fn.summary.empty() || fn.example.empty()) {
                return std::unexpected(std::format(
                    "Documentation audit failure: function '{}.{}' has incomplete documentation in stdlib_catalog().\n"
                    "Name, signature, summary, and example must all be non-empty.",
                    mod.import_path, fn.name));
            }
        }

        // 3. Verify practical runnable code example exists
        auto practical_ex = detail::module_practical_example(mod.import_path);
        if (practical_ex.empty()) {
            return std::unexpected(std::format(
                "Documentation audit failure: module '{}' has no practical code example in detail::module_practical_example().\n"
                "To fix: add a complete, runnable Cfire example in src/docgen/catalog_examples.hpp detail::module_practical_example().",
                mod.import_path));
        }

        // 4. Verify practical code example is syntactically valid Cfire code
        auto parse_res = frontend::parse_source_resilient(std::string(mod.import_path) + ".cf", practical_ex);
        if (!parse_res.ok()) {
            std::string errs;
            for (const auto& e : parse_res.errors) errs += "  - " + e + "\n";
            return std::unexpected(std::format(
                "Documentation audit failure: practical example for module '{}' has syntax errors:\n{}Source:\n{}",
                mod.import_path, errs, practical_ex));
        }
    }

    return {};
}

} // namespace cfire::doc
