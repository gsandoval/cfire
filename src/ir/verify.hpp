#pragma once
// src/ir/verify.hpp — Always-On Typed HIR Invariant Verifier

#include "ir.hpp"
#include "../diagnostics.hpp"
#include <vector>

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_IR_VERIFY_INLINE
#else
#define CFIRE_IR_VERIFY_INLINE inline
#endif

namespace cfire::ir {

[[nodiscard]] CFIRE_IR_VERIFY_INLINE auto verify_ir(const IrProgram& prog)
    -> std::vector<cfire::diag::StructuredDiagnostic>;

} // namespace cfire::ir

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_IR_VERIFY_IMPL)
#include "verify_impl.hpp"
#endif

#undef CFIRE_IR_VERIFY_INLINE
