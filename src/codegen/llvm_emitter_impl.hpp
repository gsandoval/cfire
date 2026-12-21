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

[[nodiscard]] CFIRE_LLVM_INLINE auto emit_sharded_llvm_ir(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<cfire::frontend::ShardedEmission, std::string> {
    struct Bucket {
        std::string id;
        std::string pkg_name;
        bool is_stdlib = false;
        bool is_main = false;
        std::unordered_set<ir::SymId> fns;
        std::unordered_set<ir::SymId> globals;
    };
    std::map<std::string, Bucket> buckets;
    auto& main_b = buckets["main"];
    main_b.id = "main";
    main_b.pkg_name = "main";
    main_b.is_stdlib = false;
    main_b.is_main = true;

    auto bucket_key_for = [](const std::string& pkg, bool is_std, bool force_main) -> std::tuple<std::string, std::string, bool> {
        if (force_main || (!is_std && (pkg.empty() || pkg == "main"))) {
            return {"main", "main", false};
        }
        std::string clean = llvm_detail::sanitize_sym(pkg.empty() ? "std" : pkg);
        std::string prefix = is_std ? "std_" : "pkg_";
        return {prefix + clean, pkg.empty() ? "std" : pkg, is_std};
    };

    for (const auto& fn : mir.functions) {
        if (fn.is_generic_template || fn.is_extern_c || !fn.type_params.empty()) continue;
        bool force_main = fn.is_main || fn.is_global_init;
        auto [key, pname, is_std] = bucket_key_for(fn.package_name, fn.is_stdlib, force_main);
        auto& b = buckets[key];
        b.id = key;
        b.pkg_name = pname;
        b.is_stdlib = is_std;
        b.is_main = (key == "main");
        b.fns.insert(fn.sym);
    }
    for (const auto& gv : mir.globals) {
        auto [key, pname, is_std] = bucket_key_for(gv.package_name, gv.is_stdlib, false);
        auto& b = buckets[key];
        b.id = key;
        b.pkg_name = pname;
        b.is_stdlib = is_std;
        b.is_main = (key == "main");
        b.globals.insert(gv.sym);
    }

    cfire::frontend::ShardedEmission out;
    std::vector<const Bucket*> ordered;
    ordered.reserve(buckets.size());
    ordered.push_back(&buckets.at("main"));
    for (const auto& [k, b] : buckets) {
        if (k == "main") continue;
        if (b.fns.empty() && b.globals.empty()) continue;
        ordered.push_back(&b);
    }

    for (const Bucket* b : ordered) {
        llvm_detail::LlvmShardSpec spec;
        spec.enabled = (ordered.size() >= 2);
        spec.emit_entry_point = b->is_main;
        spec.is_stdlib_shard = b->is_stdlib;
        spec.source_name = b->is_main ? plan.entry_file : (b->id + ".cf");
        spec.owned_fns = b->fns;
        spec.owned_globals = b->globals;

        llvm_detail::LlvmEmitter emitter(hir, mir, plan, spec);
        auto ir_res = emitter.emit();
        if (!ir_res) return std::unexpected(ir_res.error());

        cfire::frontend::CppUnit unit;
        unit.id = b->id;
        unit.pkg_name = b->pkg_name;
        unit.source_path = spec.source_name;
        unit.filename = b->id + ".ll";
        unit.is_stdlib = b->is_stdlib;
        unit.cpp = std::move(*ir_res);
        out.units.push_back(std::move(unit));
    }
    return out;
}

} // namespace cfire::codegen
