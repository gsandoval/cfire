#pragma once
// src/codegen/llvm_emitter_impl.hpp — Sound Eligibility Checker & Direct Opaque-Pointer LLVM IR Emitter
//
// Direct `.ll` LLVM IR Backend (`--backend=llvm`, `Q107`):
// - Lowers Stage 3C MIR directly to modern opaque-pointer (`ptr`) LLVM IR (`.ll`).
// - Calls precompiled pointer-and-scalar `cfire_ll_*` C-ABI helpers in `libcfire_rt_core.a`
//   (zero struct-by-value cross-ABI exposure across SysV / Win64 / DarwinArm64 / Wasm32).
// - Emits native `.cf` DWARF `LineTablesOnly` metadata (`!DICompileUnit`, `!DIFile`,
//   `!DISubprogram`, `!DILocation`).
// - Compiles & links directly via system `clang -x ir -Wno-override-module`.

#include "../build/pch.hpp"
#include "../ir/layout.hpp"
#include "mir_type_queries.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace cfire::codegen {

#include "llvm/llvm_helpers.hpp"
#include "llvm/llvm_eligibility.hpp"
#include "llvm/llvm_emitter_core.hpp"
#include "llvm/llvm_emit_body.hpp"
#include "llvm/llvm_stdlib_and_drop.hpp"
};

} // namespace llvm_detail

[[nodiscard]] CFIRE_LLVM_INLINE auto check_llvm_eligibility(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan,
    bool collect_all
) -> LlvmEligibility {
    llvm_detail::LlvmEligibilityChecker checker(hir, mir, plan, collect_all);
    return checker.run();
}

[[nodiscard]] CFIRE_LLVM_INLINE auto emit_llvm_ir(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<std::string, std::string> {
    llvm_detail::LlvmEmitter emitter(hir, mir, plan);
    return emitter.emit();
}

} // namespace cfire::codegen
