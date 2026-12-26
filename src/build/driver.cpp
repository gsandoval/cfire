// src/build/driver.cpp — Translation Unit for Build System Core Implementation

#define CFIRE_BUILDSYS_IMPL 1
#include "../buildsys.hpp"

namespace cfire::build {

auto load_checked_file_for_verify(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir
) -> std::expected<frontend::CheckedFile, std::string> {
    auto prep = prepare_checked_build(
        cf_file, runtime_dir, false, false, "", "", "auto", "auto", false);
    if (!prep) return std::unexpected(prep.error());
    return std::move(prep->first);
}

} // namespace cfire::build
