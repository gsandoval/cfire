#pragma once
// src/ir/lower.hpp — AST + CheckedFile -> Structured Typed HIR Lowering

#include "ir.hpp"

#ifdef CFIRE_SPLIT_TUS
#define CFIRE_IR_INLINE
#else
#define CFIRE_IR_INLINE inline
#endif

namespace cfire::ir {

[[nodiscard]] CFIRE_IR_INLINE auto lower_to_ir(
    const frontend::CheckedFile& cf,
    bool test_mode = false,
    std::string_view contracts_mode = "",
    bool auto_contract_fuzz = false
) -> IrProgram;

} // namespace cfire::ir

#if !defined(CFIRE_SPLIT_TUS) || defined(CFIRE_IR_LOWER_IMPL)
#include "lower_impl.hpp"
#endif

#undef CFIRE_IR_INLINE
