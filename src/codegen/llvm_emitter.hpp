#pragma once
// src/codegen/llvm_emitter.hpp — Sound Eligibility Checker & Direct Opaque-Pointer LLVM IR Emitter

#include "../build/manifest.hpp"
#include "../codegen.hpp"
#include "../ir/mir.hpp"
#include <expected>
#include <string>
#include <vector>

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_LLVM_INLINE
#else
#define CFIRE_LLVM_INLINE inline
#endif

namespace cfire::codegen {

struct LlvmEligibility {
    bool eligible = false;
    std::string reason{};
    std::vector<std::string> reasons{};
};

[[nodiscard]] CFIRE_LLVM_INLINE auto check_llvm_eligibility(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan,
    bool collect_all = false
) -> LlvmEligibility;

[[nodiscard]] CFIRE_LLVM_INLINE auto emit_llvm_ir(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<std::string, std::string>;

[[nodiscard]] CFIRE_LLVM_INLINE auto emit_sharded_llvm_ir(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<cfire::frontend::ShardedEmission, std::string>;

} // namespace cfire::codegen

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_LLVM_EMITTER_IMPL)
#include "llvm_emitter_impl.hpp"
#endif

#undef CFIRE_LLVM_INLINE
