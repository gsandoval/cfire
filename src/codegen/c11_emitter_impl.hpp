// src/codegen/c11_emitter_impl.hpp — Sound Eligibility Checker & Strict ISO C11 PureBackend Emitter

#include "../build/pch.hpp"
#include "../frontend/display_path.hpp"
#include "../ir/layout.hpp"
#include "../stdlib_registry.hpp"
#include "mir_type_queries.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cfire::codegen {

#include "c11/c11_helpers.hpp"
#include "c11/c11_eligibility.hpp"
#include "c11/c11_emitter_core.hpp"
#include "c11/c11_runtime_bridges.hpp"
#include "c11/c11_type_helpers.hpp"
#include "c11/c11_emit_body.hpp"
};

} // namespace c11_detail

[[nodiscard]] CFIRE_C11_INLINE auto check_c11_eligibility(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan,
    bool collect_all
) -> C11Eligibility {
    c11_detail::EligibilityChecker checker(hir, mir, plan, collect_all);
    return checker.check();
}

[[nodiscard]] CFIRE_C11_INLINE auto emit_c11(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<std::string, std::string> {
    if (auto elig = check_c11_eligibility(hir, mir, plan); !elig.eligible) {
        return std::unexpected(std::format("C11 PureBackend rejected module: {}", elig.reason));
    }
    c11_detail::C11Emitter emitter(hir, mir, plan);
    return emitter.emit();
}

} // namespace cfire::codegen
