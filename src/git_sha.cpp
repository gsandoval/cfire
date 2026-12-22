#include "version.hpp"

namespace cfire::version {

auto git_sha() noexcept -> std::string_view {
#ifdef CFIRE_GIT_SHA
    constexpr std::string_view compiled_sha = CFIRE_GIT_SHA;
    if (!compiled_sha.empty() && compiled_sha != "dev") {
        return compiled_sha;
    }
#endif
    if (!is_unexpanded_format(kArchiveGitSha)) {
        return kArchiveGitSha;
    }
    return "dev";
}

} // namespace cfire::version
