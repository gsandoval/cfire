#pragma once
// src/ir/mir_verify.hpp — Always-On Structural & Ownership MIR Verifiers (Stage 3A & 3B)

#include "mir.hpp"
#include "../diagnostics.hpp"
#include <vector>

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_MIR_VERIFY_INLINE
#else
#define CFIRE_MIR_VERIFY_INLINE inline
#endif

namespace cfire::ir {

[[nodiscard]] CFIRE_MIR_VERIFY_INLINE auto verify_mir_3a(const MirProgram& mir)
    -> std::vector<cfire::diag::StructuredDiagnostic>;

[[nodiscard]] CFIRE_MIR_VERIFY_INLINE auto verify_mir_3b(const MirProgram& mir)
    -> std::vector<cfire::diag::StructuredDiagnostic>;

[[nodiscard]] CFIRE_MIR_VERIFY_INLINE auto verify_mir_3c(const MirProgram& mir)
    -> std::vector<cfire::diag::StructuredDiagnostic>;

} // namespace cfire::ir

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_MIR_VERIFY_IMPL)
#include "mir_verify_impl.hpp"
#endif

#undef CFIRE_MIR_VERIFY_INLINE
