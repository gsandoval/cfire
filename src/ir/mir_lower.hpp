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
[[nodiscard]] CFIRE_MIR_LOWER_INLINE auto lower_to_mir(const IrProgram& hir) -> MirProgram;

} // namespace cfire::ir

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_MIR_LOWER_IMPL)
#include "mir_lower_3a.hpp"
#include "mir_lower_3b.hpp"
#endif

#undef CFIRE_MIR_LOWER_INLINE
