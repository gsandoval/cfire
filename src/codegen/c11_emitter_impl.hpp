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

[[nodiscard]] CFIRE_C11_INLINE auto emit_sharded_c11(
    const cfire::ir::IrProgram& hir,
    const cfire::ir::MirProgram& mir,
    const cfire::build::BuildPlan& plan
) -> std::expected<cfire::frontend::ShardedEmission, std::string> {
    if (auto elig = check_c11_eligibility(hir, mir, plan); !elig.eligible) {
        return std::unexpected(std::format("C11 PureBackend rejected module: {}", elig.reason));
    }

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
        std::string clean = c11_detail::c_ident(pkg.empty() ? "std" : pkg);
        std::string prefix = is_std ? "std_" : "pkg_";
        return {prefix + clean, pkg.empty() ? "std" : pkg, is_std};
    };

    for (const auto& fn : mir.functions) {
        if (fn.is_generic_template || fn.is_extern_c) continue;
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
        c11_detail::C11ShardSpec spec;
        spec.enabled = (ordered.size() >= 2);
        spec.emit_entry_point = b->is_main;
        spec.is_stdlib_shard = b->is_stdlib;
        spec.owned_fns = b->fns;
        spec.owned_globals = b->globals;

        c11_detail::C11Emitter emitter(hir, mir, plan, spec);
        auto c_res = emitter.emit();
        if (!c_res) return std::unexpected(c_res.error());

        cfire::frontend::CppUnit unit;
        unit.id = b->id;
        unit.pkg_name = b->pkg_name;
        unit.source_path = b->is_main ? plan.entry_file : (b->id + ".cf");
        unit.filename = b->id + ".c";
        unit.is_stdlib = b->is_stdlib;
        unit.cpp = std::move(*c_res);
        out.units.push_back(std::move(unit));
    }
    return out;
}

} // namespace cfire::codegen
