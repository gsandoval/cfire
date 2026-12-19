#pragma once
// src/ir/mir_lower.hpp — Two-Stage Lowered MIR Pipeline (HIR -> Stage 3A -> Stage 3B)

#include "mir.hpp"

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_MIR_LOWER_INLINE
#else
#define CFIRE_MIR_LOWER_INLINE inline
#endif

namespace cfire::ir {

[[nodiscard]] CFIRE_MIR_LOWER_INLINE auto lower_mir_3a(const IrProgram& hir) -> MirProgram;
CFIRE_MIR_LOWER_INLINE void lower_mir_3b(MirProgram& mir, const IrProgram& hir);
CFIRE_MIR_LOWER_INLINE void lower_mir_3c(
    MirProgram& mir,
    const IrProgram& hir,
    MirTargetAbi abi = host_mir_target_abi());
[[nodiscard]] CFIRE_MIR_LOWER_INLINE auto lower_to_mir(const IrProgram& hir) -> MirProgram;

} // namespace cfire::ir

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_MIR_LOWER_IMPL)
#include "layout.hpp"
#include "mir_lower_3a.hpp"
#include "mir_lower_3b.hpp"
#include "monomorph.hpp"
#include "drop_glue.hpp"

namespace cfire::ir {

CFIRE_MIR_LOWER_INLINE void lower_mir_3c(
    MirProgram& mir,
    const IrProgram& hir,
    MirTargetAbi abi
) {
    monomorphize_mir(mir, hir);
    compute_mir_layouts(mir, abi);
    elaborate_mir_drops(mir);
    mir.stage = MirStage::Stage3C;
}

} // namespace cfire::ir
#endif

#undef CFIRE_MIR_LOWER_INLINE
