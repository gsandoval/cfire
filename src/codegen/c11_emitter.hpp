#pragma once
// src/codegen/c11_emitter.hpp — Sound Eligibility Checker & Strict ISO C11 PureBackend Emitter

#include "../build/manifest.hpp"
#include "../codegen.hpp"
#include "../ir/mir.hpp"
#include <expected>
#include <string>

#include <vector>

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_C11_INLINE
#else
#define CFIRE_C11_INLINE inline
#endif

namespace cfire::codegen {

struct C11Eligibility {
    bool eligible = false;
    std::string reason{};
    std::vector<std::string> reasons{};
};

[[nodiscard]] CFIRE_C11_INLINE auto check_c11_eligibility(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan,
    bool collect_all = false
) -> C11Eligibility;

[[nodiscard]] CFIRE_C11_INLINE auto emit_c11(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<std::string, std::string>;

[[nodiscard]] CFIRE_C11_INLINE auto emit_sharded_c11(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<cfire::frontend::ShardedEmission, std::string>;

} // namespace cfire::codegen

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_C11_EMITTER_IMPL)
#include "c11_emitter_impl.hpp"
#endif

#undef CFIRE_C11_INLINE
