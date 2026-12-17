#pragma once
// src/docgen/catalog_type_docs.hpp — Types describing documented stdlib structs, enums, handles, and manifest entries.
// Populated from canonical `runtime/std/**/*.cf` doc-comments by `StdlibRegistry`.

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
    std::string alias_target{};

    // The bare name (`Channel` for `Channel[T]`), which is what the `types` list and code use.
    [[nodiscard]] auto bare_name() const -> std::string_view {
        std::string_view n = name;
        return n.substr(0, n.find('['));
    }
};

} // namespace cfire::doc
