#pragma once
// tests/unit/test_self_hosted_stdlib.hpp — Phase 4 Wave 4E Complete Self-Hosted Stdlib Verification

#include "../test_harness.hpp"
#include "../../src/docgen/catalog.hpp"

void test_self_hosted_stdlib(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_self_hosted_stdlib");
    cfire::StdlibRegistry::instance().init(rt_dir);

    // 1. Zero manual stdlib catalog entries remain; every module comes from runtime/std/**/*.cf.
    const auto& manual = cfire::doc::manual_stdlib_import_paths();
    require(manual.empty(), std::format("expected 0 manual stdlib catalog entries, got {}", manual.size()));

    const auto& catalog = cfire::doc::stdlib_catalog();
    require(catalog.size() >= 40, std::format("expected >= 40 stdlib modules in catalog, got {}", catalog.size()));

    auto& reg = cfire::StdlibRegistry::instance();
    for (const auto& mod : catalog) {
        const auto* entry = reg.find(mod.import_path);
        require(entry != nullptr, std::format("StdlibRegistry contains {}", mod.import_path));
        require(!mod.title.empty(), std::format("{} has non-empty title", mod.import_path));
        require(!mod.overview.empty(), std::format("{} has non-empty overview", mod.import_path));
        require(!mod.functions.empty() || !mod.types.empty(), std::format("{} documents symbols", mod.import_path));
    }

    const auto problems = cfire::doc::catalog_doc_problems();
    require(problems.empty(), std::format("catalog_doc_problems expected empty, got {} problem(s): {}",
        problems.size(), problems.empty() ? std::string() : problems.front()));

    const auto audit = cfire::doc::audit_documentation_catalog(rt_dir);
    require(audit.has_value(), std::format("audit_documentation_catalog failed: {}", audit ? std::string() : audit.error()));

    // 2. runtime/core/str.hpp has been retired into runtime/core/builtin_methods.hpp.
    require(!std::filesystem::exists(rt_dir / "core" / "str.hpp"), "runtime/core/str.hpp must not exist");

    // 3. Negative guards: cfire/STDLIB-ABI-LEAK & cfire/PRIVATE-SYMBOL.
    require_sema_error(R"CF(package main
extern "C" fn puts(s: abi.Ptr) -> i32
fn main() { _ = puts }
)CF", "cfire/STDLIB-ABI-LEAK", "user_extern_c_leak.cf");

    require_sema_error(R"CF(package main
import "core:time"
fn bad(s: abi.StrView) -> abi.Status {
    _ = time.now()
    return abi.Status{code: i32(0)}
}
fn main() {
    _ = time.now()
}
)CF", "cfire/STDLIB-ABI-LEAK", "user_abi_leak.cf");

    {
        ScopedTempDir pdir("p4e_priv_check");
        (void)pdir.file("secretmod/secretmod.cf", R"CF(package secretmod
pub type Box struct {
    id: i64,
    _pin: i64,
}
pub fn make_box(id: i64, pin: i64) -> Box {
    return Box{id: id, _pin: pin}
}
)CF");
        auto main_cf = pdir.file("main.cf", R"CF(package main
import "./secretmod"
fn main() {
    b := secretmod.make_box(1, 42)
    _ = b._pin
}
)CF");
        run_cfire(std::format("check \"{}\"", main_cf.string()))
            .assert_fail("external read of _pin must fail")
            .assert_contains("cfire/PRIVATE-SYMBOL");
    }

    // 4. End-to-end compile+run exercising representative Wave 4B/4C/4D/4E self-hosted modules.
    run_cfire_source(R"CF(package main

import "core:time"
import "core:fs"
import "core:os"
import "core:regex"
import "core:collections" as col
import "ext:gfx/raster"
import "ext:gfx/surface"

fn main() {
    t0 := time.now()
    _ = t0
    wd := os.cwd()
    assert(wd.length() > 0)
    assert(fs.basename("/a/b.cf") == "b.cf" && fs.with_ext("a.txt", ".cf") == "a.cf")

    re := try regex.compile("[0-9]+")
    assert(re.is_match("abc123"))

    mut s := make(col.SortedSet[i64], less: |a, b| a < b)
    _ = s.insert(30)
    _ = s.insert(10)
    _ = s.insert(20)
    assert_eq(s.first() or 0, 10)
    assert_eq(s.last() or 0, 30)

    mut dq := make(col.Deque[str])
    dq.push_back("first")
    dq.push_back("second")
    assert_eq(dq.pop_front() or "", "first")
    assert_eq(dq.length(), 1)

    mut img := raster.create(32, 32, raster.from_hex(0x0B162B))
    img.draw_rect(4.0, 4.0, 24.0, 24.0, raster.from_hex(0xFFAA00))
    assert(img.luma_spread() > f32(0.05))

    surface.init_headless(64.0, 64.0, 1.0)
    defer surface.shutdown_headless()
    surface.begin_frame(surface.from_hex(0x0B162B))
    surface.push_rect(surface.rect(8.0, 8.0, 48.0, 48.0), 4.0, 0.0, surface.from_hex(0x38BDF8), surface.rgba(0.0, 0.0, 0.0, 0.0))
    assert(surface.headless_cmd_count() > 0)

    println("self-hosted-stdlib-ok")
}
)CF", "self_hosted_stdlib_e2e")
        .assert_ok("representative Wave 4B/4C/4D/4E self-hosted stdlib program compiles and runs")
        .assert_contains("self-hosted-stdlib-ok", "stdout confirms self-hosted stdlib e2e passed");

    std::println("--- PASS: test_self_hosted_stdlib");
}
