#pragma once
// tests/unit/test_mir_c11_backend.hpp — Stage 3C MIR, Layout ABI & C11 PureBackend Tests

#include "../test_harness.hpp"
#include "../../src/codegen.hpp"

namespace phase5_test_detail {

struct BackendModeGuard {
    std::string prev;
    explicit BackendModeGuard(std::string next) : prev(cfire::build::g_backend_mode) {
        cfire::build::g_backend_mode = std::move(next);
    }
    ~BackendModeGuard() {
        cfire::build::g_backend_mode = prev;
    }
};

[[nodiscard]] inline auto compile_stage3c_from_source(
    const std::string& src,
    cfire::ir::MirTargetAbi abi,
    const std::string& filename = "phase5_test.cf"
) -> std::pair<std::unique_ptr<cfire::frontend::CheckedFile>, cfire::ir::MirProgram> {
    auto parsed = cfire::frontend::parse_source(filename, src);
    require(parsed.has_value(), std::format("parse_source({}) failed", filename));
    if (!parsed) return {nullptr, {}};
    auto chk_res = cfire::frontend::analyze(std::move(*parsed));
    require(chk_res.has_value(), std::format("analyze({}) failed: {}", filename, chk_res ? "" : chk_res.error()));
    if (!chk_res) return {nullptr, {}};
    auto cf = std::make_unique<cfire::frontend::CheckedFile>(std::move(*chk_res));
    auto hir = cfire::ir::lower_to_ir(*cf, false);
    auto hir_errs = cfire::ir::verify_ir(hir);
    require(hir_errs.empty(), std::format("verify_ir({}) had {} errors", filename, hir_errs.size()));
    auto mir = cfire::ir::lower_mir_3a(hir);
    auto m3a_errs = cfire::ir::verify_mir_3a(mir);
    require(m3a_errs.empty(), std::format("verify_mir_3a({}) had {} errors", filename, m3a_errs.size()));
    cfire::ir::lower_mir_3b(mir, hir);
    auto m3b_errs = cfire::ir::verify_mir_3b(mir);
    require(m3b_errs.empty(), std::format("verify_mir_3b({}) had {} errors", filename, m3b_errs.size()));
    cfire::ir::lower_mir_3c(mir, hir, abi);
    return {std::move(cf), std::move(mir)};
}

inline void write_and_diff(
    ScopedTempDir& dir,
    const std::filesystem::path& rt_dir,
    const std::string& name,
    const std::string& src
) {
    auto sub = dir.path / name;
    std::filesystem::create_directories(sub);
    auto cf_path = sub / (name + ".cf");
    {
        std::ofstream ofs(cf_path);
        ofs << src;
    }
#if defined(_WIN32)
    constexpr bool kSan = false;
#else
    constexpr bool kSan = true;
#endif
    std::filesystem::path bin_cpp = sub / (name + "_cpp");
    std::filesystem::path bin_c = sub / (name + "_c");
    {
        BackendModeGuard g("cpp");
        auto r = cfire::build::build_native(cf_path, rt_dir, bin_cpp, false, kSan);
        require(r.has_value() && r->resolved_backend == "cpp",
            std::format("wave6 cpp build({}) failed: {}", name, r ? "" : r.error()));
    }
    {
        BackendModeGuard g("c");
        auto r = cfire::build::build_native(cf_path, rt_dir, bin_c, false, kSan);
        require(r.has_value() && r->resolved_backend == "c",
            std::format("wave6 c build({}) failed: {}", name, r ? "" : r.error()));
    }
    int rc_cpp = 0, rc_c = 0;
    std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
    std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
    require(rc_cpp == 0, std::format("wave6 cpp run({}) rc={}: {}", name, rc_cpp, out_cpp));
    require(rc_c == 0, std::format("wave6 c run({}) rc={}: {}", name, rc_c, out_c));
    require(out_cpp == out_c, std::format("wave6 diff mismatch for {}:\nCPP:\n{}\nC:\n{}", name, out_cpp, out_c));
}

} // namespace phase5_test_detail

void test_mir_c11_backend_core(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_mir_c11_backend_core");
    using namespace phase5_test_detail;

    // 1. Layout ABI cross-checks across SysV, Win64, DarwinArm64, and Wasm32
    {
        const std::string layout_src = R"CF(package main

type Padded struct {
    a: u8
    b: u64
    c: u8
}

type Choice enum {
    Empty,
    Num(i64),
    Text(str)
}

fn use_types(s: str, xs: []i32, arr: [3]u16, f: fn(i64) -> i64) -> i64! {
    p := Padded{a: 1, b: 42, c: 2}
    opt: i64? = 7
    ch := Choice::Num(9)
    return f(i64(p.a) + i64(p.b) + i64(p.c) + i64(xs.length()) + i64(s.length()) + i64(arr[0]) + (opt or 0))
}

fn main() {
    cb := |x: i64| x + 1
    arr: [3]u16 = [1, 2, 3]
    _ = use_types("hi", [10, 20], arr, cb) or 0
}
)CF";

        const std::vector<cfire::ir::MirTargetAbi> abis = {
            cfire::ir::MirTargetAbi::SysV,
            cfire::ir::MirTargetAbi::Win64,
            cfire::ir::MirTargetAbi::DarwinArm64,
            cfire::ir::MirTargetAbi::Wasm32,
        };
        for (auto abi : abis) {
            auto [cf, mir] = compile_stage3c_from_source(layout_src, abi, "layout_abi.cf");
            if (!cf) break;
            auto diags = cfire::ir::verify_mir_3c(mir);
            require(diags.empty(), std::format("verify_mir_3c(abi={}) failed: {}",
                cfire::ir::mir_target_abi_name(abi), diags.empty() ? "" : diags[0].message));

            const cfire::ir::MirTypeLayout* str_lay = nullptr;
            const cfire::ir::MirTypeLayout* vec_lay = nullptr;
            const cfire::ir::MirTypeLayout* err_lay = nullptr;
            const cfire::ir::MirTypeLayout* clo_lay = nullptr;
            const cfire::ir::MirTypeLayout* pad_lay = nullptr;
            for (const auto& l : mir.layouts) {
                const auto& td = cf->type_table.get(l.type);
                if (l.type == cfire::frontend::TypeId::Str()) str_lay = &l;
                else if (td.kind == cfire::frontend::TypeKind::Slice && td.elem_type == cfire::frontend::TypeId::Int32()) vec_lay = &l;
                else if (l.type == cfire::frontend::TypeId::Error()) err_lay = &l;
                else if (td.kind == cfire::frontend::TypeKind::Function) clo_lay = &l;
                else if (td.name == "Padded") pad_lay = &l;
            }
            require(str_lay != nullptr, "Str layout missing");
            require(vec_lay != nullptr, "[]i32 layout missing");
            require(err_lay != nullptr, "Error layout missing");
            require(clo_lay != nullptr, "Function/closure layout missing");
            require(pad_lay != nullptr && pad_lay->field_offsets.size() == 3, "Padded struct layout missing");

            if (abi == cfire::ir::MirTargetAbi::Wasm32) {
                require(str_lay->size == 12 && str_lay->align == 4 && str_lay->needs_drop, "Wasm32 str layout mismatch");
                require(vec_lay->size == 12 && vec_lay->align == 4 && vec_lay->needs_drop, "Wasm32 vec layout mismatch");
                require(clo_lay->size == 12 && clo_lay->align == 4 && clo_lay->needs_drop, "Wasm32 closure layout mismatch");
                require(pad_lay->align == 8 && pad_lay->size == 24 && pad_lay->field_offsets[1] == 8 && pad_lay->field_offsets[2] == 16,
                    "Wasm32 Padded layout mismatch");
            } else {
                require(str_lay->size == 24 && str_lay->align == 8 && str_lay->needs_drop, "64-bit str layout mismatch");
                require(vec_lay->size == 24 && vec_lay->align == 8 && vec_lay->needs_drop, "64-bit vec layout mismatch");
                require(err_lay->size == 40 && err_lay->align == 8 && err_lay->needs_drop, "64-bit error layout mismatch");
                require(clo_lay->size == 24 && clo_lay->align == 8 && clo_lay->needs_drop, "64-bit closure layout mismatch");
                require(pad_lay->align == 8 && pad_lay->size == 24 && pad_lay->stride == 24 &&
                        pad_lay->field_offsets[0] == 0 && pad_lay->field_offsets[1] == 8 && pad_lay->field_offsets[2] == 16,
                    "64-bit Padded layout mismatch");
            }
        }
    }

    // 2. Generic monomorphization + kMaxMonoDepth recursion guard negative test
    {
        const std::string mono_src = R"CF(package main

type PairBox[T] struct {
    first: T
    second: T
}

fn pick_first[T](b: PairBox[T]) -> T {
    return b.first
}

fn main() {
    a := PairBox[i64]{first: 10, second: 20}
    b := PairBox[str]{first: "ok", second: "no"}
    println("{} {}", pick_first[i64](a), pick_first[str](b))
}
)CF";
        auto [cf, mir] = compile_stage3c_from_source(mono_src, cfire::ir::MirTargetAbi::SysV, "mono_ok.cf");
        if (cf) {
            auto diags = cfire::ir::verify_mir_3c(mir);
        require(diags.empty(), "mono verify_mir_3c failed");
        bool has_fn_i64 = false, has_fn_str = false, has_st_i64 = false, has_st_str = false;
        for (const auto& inst : mir.mono_instances) {
            if (inst.type_args.empty()) continue;
            if (inst.is_fn) {
                if (inst.type_args[0] == cfire::frontend::TypeId::Int64()) has_fn_i64 = true;
                if (inst.type_args[0] == cfire::frontend::TypeId::Str()) has_fn_str = true;
            } else {
                if (inst.type_args[0] == cfire::frontend::TypeId::Int64()) has_st_i64 = true;
                if (inst.type_args[0] == cfire::frontend::TypeId::Str()) has_st_str = true;
            }
        }
        require(has_fn_i64 && has_fn_str && has_st_i64 && has_st_str, "expected concrete mono_instances for i64 and str");
        }
    }
    {
        // Recursive generic specialization exceeding kMaxMonoDepth
        const std::string deep_src = R"CF(package main

type Wrap[T] struct {
    val: T
}

fn recurse[T](w: Wrap[T], depth: i64) -> i64 {
    if depth <= 0 {
        return 0
    }
    next := Wrap[Wrap[T]]{val: w}
    return 1 + recurse[Wrap[T]](next, depth - 1)
}

fn main() {
    base := Wrap[i64]{val: 1}
    println("{}", recurse[i64](base, 2))
}
)CF";
        auto [cf, mir] = compile_stage3c_from_source(deep_src, cfire::ir::MirTargetAbi::SysV, "mono_deep.cf");
        if (cf) {
            require(!mir.stage3c_errors.empty(), "expected kMaxMonoDepth overflow to record stage3c_errors");
            auto diags = cfire::ir::verify_mir_3c(mir);
            require(!diags.empty(), "expected verify_mir_3c to fail when kMaxMonoDepth exceeded");
        }
    }

    // 3. Drop glue synthesis, move-elision & Stage 3C negative verifier checks
    {
        const std::string drop_src = R"CF(package main

type Holder struct {
    label: str
    nums: []i64
}

fn consume(h: Holder) -> i64 {
    return i64(h.nums.length())
}

fn main() {
    kept := Holder{label: "stay", nums: [1, 2]}
    moved := Holder{label: "go", nums: [3, 4, 5]}
    n := consume(move moved)
    println("{} {}", kept.label, n)
}
)CF";
        auto [cf, mir] = compile_stage3c_from_source(drop_src, cfire::ir::MirTargetAbi::SysV, "drop_elide.cf");
        if (cf) {
            require(cfire::ir::verify_mir_3c(mir).empty(), "drop_elide Stage 3C verify failed");
            require(!mir.drop_glues.empty(), "expected synthesized MirDropGlueFn entries");
            bool saw_holder_glue = false;
            for (const auto& dg : mir.drop_glues) {
                const auto& td = cf->type_table.get(dg.type);
                if (td.name == "Holder" && dg.field_drops.size() == 2) saw_holder_glue = true;
            }
            require(saw_holder_glue, "expected drop glue for Holder with 2 droppable fields");

            // Verify negative checks on mutated MIR
            auto wrong_stage = mir;
            wrong_stage.stage = cfire::ir::MirStage::Stage3B;
            require(!cfire::ir::verify_mir_3c(wrong_stage).empty(), "Stage 3B program must fail verify_mir_3c");

            auto bad_drop_glue = mir;
            bad_drop_glue.drop_glues[0].size = 0;
            require(!cfire::ir::verify_mir_3c(bad_drop_glue).empty(), "invalid drop glue size=0 must fail verify_mir_3c");
        }
    }

    // 4. emit-ir --stage=3c | --stage=mono | --stage=mir
    {
        auto golden_cf = std::filesystem::path(rt_dir).parent_path() / "tests" / "golden" / "control_flow.cf";
        for (std::string_view stage : {"3c", "mono", "mir"}) {
            auto res = cfire::build::analyze_and_emit_ir(
                golden_cf, rt_dir, false, false, "", "", "auto", "console", false,
                {}, {}, {}, {}, stage);
            require(res.has_value(), std::format("analyze_and_emit_ir(--stage={}) failed: {}", stage, res ? "" : res.error()));
            if (res) {
                require(res->first.contains("MirProgram(stage=3C"), std::format("stage {} dump missing Stage 3C header", stage));
                require(res->first.contains("layout ") && res->first.contains("drop_glue "),
                    std::format("stage {} dump missing layout/drop_glue", stage));
            }
        }
    }

    // 5. Dual-backend router: --backend=auto vs --backend=c rejection
    {
        ScopedTempDir dir("p5_routing");
        auto pure_cf = dir.file("pure.cf", R"CF(package main
fn main() { println("ok") }
)CF");
        auto cpp_cf = dir.file("with_cpp.cf", R"CF(package main
import cpp "<vector>"
fn main() { println("ok") }
)CF");
        auto hb_cf = dir.file("with_build.cf", R"CF(package main
import "core:build"
fn main() {
    println("ok")
}
)CF");
        auto col_cf = dir.file("with_collections.cf", R"CF(package main
import "core:collections" as c
fn main() {
    mut s := make(c.Set[i64])
    s.insert(1)
    println("{}", s.length())
}
)CF");
        auto http_cf = dir.file("with_http.cf", R"CF(package main
import "core:net/http"
fn main() {
    if false {
        _ = http.get("http://127.0.0.1:1")
    }
    println("ok")
}
)CF");

        {
            BackendModeGuard g("auto");
            auto b_pure = cfire::build::build_native(pure_cf, rt_dir, dir.path / "pure_auto");
            require(b_pure.has_value() && b_pure->resolved_backend == "c",
                std::format("--backend=auto should route pure .cf to 'c': {}", b_pure ? b_pure->resolved_backend : b_pure.error()));

#if !defined(_WIN32)
            auto b_pure_san = cfire::build::build_native(pure_cf, rt_dir, dir.path / "pure_auto_san", false, true);
            require(b_pure_san.has_value() && b_pure_san->resolved_backend == "c",
                std::format("--backend=auto (sanitized) should route pure .cf to 'c': {}", b_pure_san ? b_pure_san->resolved_backend : b_pure_san.error()));
#endif

            auto b_cpp = cfire::build::build_native(cpp_cf, rt_dir, dir.path / "cpp_auto");
            require(b_cpp.has_value() && b_cpp->resolved_backend == "cpp",
                "--backend=auto should route import cpp to 'cpp'");

            auto b_col = cfire::build::build_native(col_cf, rt_dir, dir.path / "col_auto");
            require(b_col.has_value() && b_col->resolved_backend == "c",
                std::format("--backend=auto should route core:collections to 'c': {}", b_col ? b_col->resolved_backend : b_col.error()));

            auto b_http = cfire::build::build_native(http_cf, rt_dir, dir.path / "http_auto");
            require(b_http.has_value() && b_http->resolved_backend == "c",
                std::format("--backend=auto should route core:net/http to 'c': {}", b_http ? b_http->resolved_backend : b_http.error()));

            auto b_hb = cfire::build::build_native(hb_cf, rt_dir, dir.path / "hb_auto");
            require(b_hb.has_value() && b_hb->resolved_backend == "cpp",
                "--backend=auto should route HeaderBacked core:build to 'cpp'");
        }
        {
            BackendModeGuard g("c");
            auto b_col_c = cfire::build::build_native(col_cf, rt_dir, dir.path / "col_c");
            require(b_col_c.has_value() && b_col_c->resolved_backend == "c",
                std::format("--backend=c must support core:collections: {}", b_col_c ? "" : b_col_c.error()));

            auto b_http_c = cfire::build::build_native(http_cf, rt_dir, dir.path / "http_c");
            require(b_http_c.has_value() && b_http_c->resolved_backend == "c",
                std::format("--backend=c must support core:net/http: {}", b_http_c ? "" : b_http_c.error()));

            auto b_cpp_rej = cfire::build::build_native(cpp_cf, rt_dir, dir.path / "cpp_c");
            require(!b_cpp_rej.has_value(), "--backend=c must reject import cpp");
            if (!b_cpp_rej) {
                require(b_cpp_rej.error().contains("cannot compile") || b_cpp_rej.error().contains("C++"),
                    std::format("unexpected --backend=c reject error: {}", b_cpp_rej.error()));
            }
            auto b_hb_rej = cfire::build::build_native(hb_cf, rt_dir, dir.path / "hb_c");
            require(!b_hb_rej.has_value(), "--backend=c must reject HeaderBacked core:build");
        }
    }

    // 6. Differential execution (--backend=c vs --backend=cpp + --sanitize ASan/UBSan 0 leaks)
    {
        ScopedTempDir dir("p5_diff");
        const auto repo_root = rt_dir.parent_path();
        std::vector<std::pair<std::string, std::filesystem::path>> programs = {
            {"control_flow", repo_root / "tests" / "golden" / "control_flow.cf"},
            {"error_handling", repo_root / "tests" / "golden" / "error_handling.cf"},
            {"functions_and_intents", repo_root / "tests" / "golden" / "functions_and_intents.cf"},
        };

        std::string diff_src = R"CF(package main

import "core:math" as m
import "core:fs"
import "core:crypto/sha256"
import "core:encoding/hex"

type Msg enum {
    Empty,
    Pair(str, i64),
}

fn first_or[T](xs: []T, fallback: T) -> T {
    if xs.length() == 0 {
        return fallback
    }
    return xs[0]
}

fn divide(a: i64, b: i64) -> i64! {
    if b == 0 {
        return error("div0")
    }
    return a / b
}

fn compute(flag: bool, p: str) -> str! {
    mut cleanup := "init"
    defer { cleanup = "done" }

    mut opt: i64? = none
    if flag {
        opt = 10
    }
    x := try opt.or_error("no val", 77)
    q := try divide(x * 4, 2)

    mut xs: []i64 = [1, 2]
    xs.push(q)
    top := xs.pop() or -1
    head := first_or[str](["alpha", "beta"], "none")

    msg := Msg::Pair(head, top)
    tag := match msg {
        Msg::Empty => "empty",
        Msg::Pair(name, v) => format("{}:{}", name, v),
    }

    mul := |k: i64| k + x
    try fs.write_text(p, tag)
    read_back := try fs.read_text(p)
    digest := sha256.hash_bytes(read_back.bytes())
    hex_full := hex.encode(digest)
    hex_prefix := hex_full[0..8]
    try fs.remove(p)

    s := i32(1).wrapping_shl(33)
    c := i32(1).checked_shl(40) or -1
    t := (-5).try_as[u8]() or u8(9)
    return format("{}|{}|{}|{}|{}|{:.2}|{}", tag, mul(5), s, c, t, m.hypot(3.0, 4.0), hex_prefix)
}

fn main() {
    p := "__CFIRE_TMP_PATH__"
    r1 := compute(true, p) or err {
        println("err={}:{}", err.code(), err.message())
        return
    }
    println("{}", r1)
    r2 := compute(false, p) or err {
        println("none_err={}:{}", err.code(), err.message())
        return
    }
    println("{} || {}", r1, r2)
}
)CF";
        {
            auto pos = diff_src.find("__CFIRE_TMP_PATH__");
            if (pos != std::string::npos) {
                diff_src.replace(pos, 18, (dir.path / "p5_diff_tmp.txt").generic_string());
            }
        }
        auto diff_pure = dir.file("pure_stdlib_diff.cf", diff_src);
        programs.emplace_back("pure_stdlib_diff", diff_pure);

        for (const auto& [name, cf_path] : programs) {
#if defined(_WIN32)
            // MSYS2 clang64 + Win11 ucrtbase ASan interceptor aborts in HeapAlloc during CRT startup;
            // still run differential C vs C++ parity unsanitized on Windows (ASan/UBSan runs on macOS/Linux).
            constexpr bool kDiffSanitize = false;
#else
            constexpr bool kDiffSanitize = true;
#endif
            std::filesystem::path bin_cpp = dir.path / (name + "_cpp");
            std::filesystem::path bin_c = dir.path / (name + "_c");
            {
                BackendModeGuard g("cpp");
                auto r = cfire::build::build_native(cf_path, rt_dir, bin_cpp, false, kDiffSanitize);
                require(r.has_value() && r->resolved_backend == "cpp",
                    std::format("diff cpp sanitize build({}) failed: {}", name, r ? "" : r.error()));
            }
            {
                BackendModeGuard g("c");
                auto r = cfire::build::build_native(cf_path, rt_dir, bin_c, false, kDiffSanitize);
                require(r.has_value() && r->resolved_backend == "c",
                    std::format("diff c sanitize build({}) failed: {}", name, r ? "" : r.error()));
            }
            int rc_cpp = 0, rc_c = 0;
            std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
            std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
            require(rc_cpp == 0, std::format("diff cpp run({}) rc={}: {}", name, rc_cpp, out_cpp));
            require(rc_c == 0, std::format("diff c run({}) rc={}: {}", name, rc_c, out_c));
            require(out_cpp == out_c, std::format("diff output mismatch for {}:\nCPP:\n{}\nC:\n{}", name, out_cpp, out_c));
        }
    }

    // 7. Backend observability: multi-reason EligibilityChecker & --explain-backend CLI
    {
        ScopedTempDir dir("phase6_explain_backend");
        auto pure_cf = dir.file("pure.cf", R"CF(package main
fn main() {
    println("pure")
}
)CF");
        auto fallback_cf = dir.file("fallback.cf", R"CF(package main
import "core:build"

fn main() {
    println("ok")
}
)CF");
        // Verify single-reason vs collect_all behavior on multi-blocker TU
        auto [cf, mir] = compile_stage3c_from_source(
            std::string("package main\nimport \"core:build\"\nimport cpp \"math.h\"\nfn main() {\n    println(\"ok\")\n}\n"),
            cfire::ir::MirTargetAbi::SysV,
            fallback_cf.string()
        );
        cfire::ir::IrProgram hir = cfire::ir::lower_to_ir(*cf, false);
        hir.mir = std::make_shared<cfire::ir::MirProgram>(mir);
        cfire::build::BuildPlan dummy_plan;
        dummy_plan.backend_mode = "auto";

        auto first_only = cfire::codegen::check_c11_eligibility(hir, *hir.mir, dummy_plan, false);
        require(!first_only.eligible && first_only.reasons.size() == 1,
            std::format("collect_all=false should stop after 1 reason, got {}", first_only.reasons.size()));

        auto all_reasons = cfire::codegen::check_c11_eligibility(hir, *hir.mir, dummy_plan, true);
        require(!all_reasons.eligible && all_reasons.reasons.size() >= 2,
            std::format("collect_all=true should report multiple reasons, got {}", all_reasons.reasons.size()));

        // Verify CLI --explain-backend on pure file, fallback file, and --help
        auto help_res = run_cfire("build --help");
        help_res.assert_ok("cfire build --help succeeds")
                .assert_contains("--explain-backend", "build help documents --explain-backend");

        auto pure_bin = dir.path / "pure_bin";
        auto pure_res = run_cfire(std::format("build --explain-backend -o \"{}\" \"{}\"",
            pure_bin.string(), pure_cf.string()));
        pure_res.assert_ok("build --explain-backend on pure file succeeds")
                .assert_contains("[cfire] backend: c (Flat-C11 PureBackend)", "pure file explains C11 backend");

        auto pure_ll_res = run_cfire(std::format("build --backend=llvm --explain-backend -o \"{}\" \"{}\"",
            (dir.path / "pure_ll_bin").string(), pure_cf.string()));
        pure_ll_res.assert_ok("build --backend=llvm --explain-backend succeeds")
                   .assert_contains("[cfire] backend: llvm (Direct LLVM IR PureBackend)", "explicit --backend=llvm explains LLVM backend");

        auto fb_bin = dir.path / "fb_bin";
        auto fb_res = run_cfire(std::format("build --explain-backend -o \"{}\" \"{}\"",
            fb_bin.string(), fallback_cf.string()));
        fb_res.assert_ok("build --explain-backend on fallback file succeeds")
              .assert_contains("[cfire] backend: cpp (fallback from Flat-C11", "fallback explains C++ reason")
              .assert_contains("core:build", "fallback lists core:build blocker");
    }

    std::println("--- PASS: test_mir_c11_backend_core");
}

void test_mir_c11_backend_wave6a12(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_mir_c11_backend_wave6a12");
    using namespace phase5_test_detail;

    // 8. Wave 6A-1 & 6A-2 differential tests: own[T] / shared[T] ARC, runtime globals & mutations,
    //    type aliases, and C-ABI stdlib (core:time calendar, core:sync/context) under ASan
    {
        ScopedTempDir dir("phase6_wave6a12");
        auto write_and_diff = [&](const std::string& name, const std::string& src) {
            phase5_test_detail::write_and_diff(dir, rt_dir, name, src);
        };

        write_and_diff("arc_own_shared", R"CF(package main

type Node struct {
    id: i64
    label: str
}

fn (mut self: Node) bump(delta: i64) {
    self.id = self.id + delta
}

fn (self: Node) summary() -> str {
    return "{self.id}:{self.label}"
}

fn consume_own(move n: own[Node]) -> str {
    return "{n.id}:{n.label}"
}

fn bump_and_drop_scope(s1: shared[Node]) {
    mut s2 := s1
    s3 := s2
    s2.bump(5)
    println("shared={} {}", s1.id, s3.summary())
}

fn main() {
    o := make(own[Node], Node{id: 10, label: "own"})
    println("own={} sum={}", o.id, o.summary())
    got := consume_own(move o)
    println("got={}", got)

    s1 := make(shared[Node], Node{id: 20, label: "sh"})
    bump_and_drop_scope(s1)
    println("after_inner s1={}", s1.summary())
}
)CF");

        write_and_diff("runtime_globals", R"CF(package main

type Config struct {
    name: str
    count: i64
}

fn init_cfg(n: i64) -> Config {
    return Config{name: "boot", count: n}
}

mut g_cfg := init_cfg(7)
mut g_items := ["alpha", "beta"]
mut g_fixed := Config{name: "fixed", count: 3}
mut g_eff: i32 = -1
mut g_eff_calls: i32 = 0

fn make_ok_id() -> i32! {
    g_eff_calls = g_eff_calls + 1
    return 42
}

fn ensure_eff() -> i32 {
    if g_eff < 0 {
        g_eff = make_ok_id() or -1
    }
    return g_eff
}

fn add_item(mut xs: []str, s: str) {
    xs.push(s)
}

fn main() {
    g_cfg.count = g_cfg.count + 5
    add_item(mut g_items, "gamma")
    c := g_cfg
    e1 := ensure_eff()
    e2 := ensure_eff()
    println("{} {} {} {} {} eff={} {} calls={}", c.name, c.count, g_items.length(), g_items[2], g_fixed.name, e1, e2, g_eff_calls)
}
)CF");

        write_and_diff("alias_time_ctx", R"CF(package main

import "core:time"
import "core:sync/context"

type RawColor struct {
    r: u8
    g: u8
    b: u8
}

pub type Color = RawColor

fn describe_color(c: Color) -> str {
    return "{c.r},{c.g},{c.b}"
}

fn main() {
    col := RawColor{r: 12, g: 34, b: 56}
    println("color={}", describe_color(col))

    dt := time.from_unix_seconds(1700000000)
    println("utc={}-{}-{} {}:{}:{}", dt.year(), dt.month(), dt.day(), dt.hour(), dt.minute(), dt.second())

    bg := context.background()
    (ctx, cancel) := context.with_cancel(bg)
    _ = ctx.on_cancel(|| {
        println("cancel_cb")
    })
    cancel("stop")
    println("cancelled={} reason={}", ctx.is_cancelled(), ctx.reason())
}
)CF");

        write_and_diff("audio_wave", R"CF(package main

import "core:os"
import "ext:audio"

fn main() {
    os.setenv("CFIRE_HEADLESS_TEST", "1")
    try audio.init(48000, 2)
    defer audio.close()
    tone := audio.gen_tone(audio.Waveform::Sine, 440.0, 0.05, 0.5)
    snd := audio.load_sound_from_wave(tone)
    println("frames={} playing={}", tone.frame_count(), snd.is_playing())
}
)CF");

        write_and_diff("wave6a2_numeric_builtins", R"CF(package main

fn main() {
    b2: i64 = 2
    b3: u8 = 3
    p_i := b2.pow(10)
    p_u := b3.pow(4)
    p_f := (2.5).pow(2.0)
    println("pow={} {} {:.2}", p_i, p_u, p_f)

    n8: i8 = -1
    p8: i8 = 8
    u8v: u8 = 0b10110000
    u64v: u64 = 64
    println("bits={} {} {} {} pot={},{},{}",
        n8.count_ones(), p8.leading_zeros(), u8v.trailing_zeros(), u64v.leading_zeros(),
        n8.is_power_of_two(), p8.is_power_of_two(), u64v.is_power_of_two())

    dq := (-7).div_euclid(3)
    dr := (-7).rem_euclid(3)
    fr := (-1.5).rem_euclid(1.0)
    println("euclid={} {} {:.2}", dq, dr, fr)

    m5: i8 = -5
    u250: u8 = 250
    u5: u8 = 5
    i100: i8 = 100
    i120: i8 = 120
    im120: i8 = -120
    i50: i8 = 50
    u10: u8 = 10
    min8: i8 = -128
    cn_none := min8.checked_neg() == none
    println("chk={},{},{}",
        cn_none, min8.checked_abs() or i8(99), m5.checked_abs() or i8(0))

    println("wrap={} {} {} {} {} {}",
        u250.wrapping_add(10), u5.wrapping_sub(10), i100.wrapping_mul(2),
        min8.wrapping_div(-1), min8.wrapping_neg(), min8.wrapping_abs())

    println("sat={} {} {} {} {} {}",
        i120.saturating_add(20), im120.saturating_sub(20), i50.saturating_mul(3),
        min8.saturating_div(-1), min8.saturating_neg(), u10.saturating_sub(20))

    x := -2.25
    println("rnd={:.2} {:.2} {:.2} {:.2} {:.2}",
        x.floor(), x.ceil(), x.round(), x.trunc(), x.fract())
    println("alg={:.3} {:.3} {:.3} {:.3} {:.3} {:.3} {:.3}",
        (9.0).sqrt(), (27.0).cbrt(), (2.0).powi(5), (0.0).exp(), (1.0).ln(), (8.0).log2(), (100.0).log10())
    println("trg={:.3} {:.3} {:.3} {:.2} {:.3}",
        (0.0).sin(), (0.0).cos(), (0.0).tan(), (3.14159265358979323846).to_degrees(), (180.0).to_radians())
    inf_v := 1.0 / 0.0
    nan_v := 0.0 / 0.0
    println("cls={} {} {} {}",
        nan_v.is_nan(), inf_v.is_inf(), (1.5).is_finite(), inf_v.is_finite())
}
)CF");

        write_and_diff("wave6a2_str_char_slice", R"CF(package main

fn main() {
    raw := "  hello world  "
    println("tr=[{}][{}]", raw.trim_start(), raw.trim_end())
    println("sp={}|{}", "cf:alpha".strip_prefix("cf:") or "none", "file.cf".strip_suffix(".cf") or "none")

    parts := "a:b:c:d".split_n(":", 2)
    uparts := "ab".split_n("", 2)
    lns := "l1\r\nl2\nl3\n".lines()
    println("spn={} {},{} lns={},{},{}", parts.length(), parts[1], uparts[0], lns.length(), lns[0], lns[1])

    mut s := "foo bar foo".replace("foo", "baz").replace_all("baz", "qux")
    s.replace_range(0, 3, "hi")
    s.push('!')
    popped := s.pop() or '?'
    println("mut={} pop={} rep={} ul={}/{} chs={} g={} c={} ix={}",
        s, popped, "ab".repeat(3), "Hi!".to_upper(), "Hi!".to_lower(),
        "aé".chars().length(), "aé".get(1) or 'x', "hello".contains('e'),
        "banana".index_of("na", 3) or -1)

    c1 := 'é'
    c2 := '\u{00A0}'
    c3 := '7'
    c4 := 'A'
    println("ch={},{},{},{},{},{},{},{}",
        c1.is_ascii(), c2.is_whitespace(), c4.is_alphabetic(), c3.is_digit(),
        c3.is_alphanumeric(), c1.len_utf8(), c4.to_lower(), 'z'.to_upper())

    mut xs := ["one", "two", "three"]
    rev := xs.reversed()
    xs.reverse()
    xs.insert(1, "mid")
    rm := xs.remove(0)
    srm := xs.swap_remove(0)
    more := ["x", "y"]
    xs.extend(more)
    xs.truncate(3)
    println("sl={} {} {} rm={} srm={} g={} c={} ix={}",
        rev[0], rev[2], xs.length(), rm, srm,
        xs.get(1) or "none", xs.contains("x"), xs.index_of("x") or -1)
    println("fl={} {}", xs.first() or "none", xs.last() or "none")
}
)CF");

        write_and_diff("wave6a2_sqlite_cabi", R"CF(package main

import "ext:db/sqlite"

type Item struct {
    id: i32 `sql:"id"`
    big: i64 `sql:"big"`
    name: str `sql:"name"`
    score: f64 `sql:"score"`
    active: bool `sql:"active"`
    raw: []byte `sql:"raw"`
    vec: []f32 `sql:"vec"`
}

fn open_mem() -> sqlite.Conn! {
    return try sqlite.open(":memory:")
}

fn setup_db(mut db: sqlite.Conn) -> void! {
    try db.exec("CREATE TABLE items (id INTEGER, big INTEGER, name TEXT, score REAL, active INTEGER, raw BLOB, vec BLOB)")
    try db.set_user_version(3)
}

fn main() {
    mut db := try open_mem()
    try setup_db(mut db)
    v0 := try db.user_version()
    println("uv={}", v0)

    b: []byte = [byte(1), byte(2), byte(3)]
    fv: []f32 = [f32(0.5), f32(1.5)]
    try db.exec("INSERT INTO items VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)", i32(7), i64(9000000000), "alpha", 42.5, true, b, fv)

    _ = db.tx |mut tx| {
        try tx.exec("INSERT INTO items VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)", i32(8), i64(11), "rolled", 1.0, false, b, fv)
        return error("abort")
    }
    try db.tx |mut tx| {
        try tx.exec("INSERT INTO items VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)", i32(9), i64(22), "beta", 9.25, false, b, fv)
    }

    rows := try db.query[Item]("SELECT id, big, name, score, active, raw, vec FROM items ORDER BY id ASC")
    println("n={}", rows.length())
    for r in rows {
        println("r={} {} {} {:.2} {} bl={} vl={} {:.1}",
            r.id, r.big, r.name, r.score, r.active, r.raw.length(), r.vec.length(), r.vec[1])
    }

    si := try db.query_scalar_i64("SELECT COUNT(*) FROM items")
    sf := try db.query_scalar_f64("SELECT MAX(score) FROM items")
    ss := try db.query_scalar_str("SELECT name FROM items WHERE id = ?1", i32(9))
    sm := try db.query_scalar_str("SELECT name FROM items WHERE id = ?1", i32(999))
    println("sc={} {:.2} {} {}", si or -1, sf or -1.0, ss or "none", sm or "none")
}
)CF");

        write_and_diff("wave6a2_fn_callback", R"CF(package main

fn add_ten(x: i64) -> i64 {
    return x + 10
}

fn apply(v: i64, cb: fn(i64) -> i64) -> i64 {
    return cb(v)
}

fn wrap_fn(cb: fn(i64) -> i64) -> fn(i64) -> i64 {
    return |x: i64| -> i64 { return cb(x) + 10 }
}

fn main() {
    f: fn(i64) -> i64 = add_ten
    w1 := wrap_fn(add_ten)
    offset := 3
    w2 := wrap_fn(|x: i64| -> i64 { return x * 2 + offset })
    println("cb={} {} w={} {}", apply(5, add_ten), f(32), w1(7), w2(4))
}
)CF");
    }

    std::println("--- PASS: test_mir_c11_backend_wave6a12");
}

void test_mir_c11_backend_wave6a3(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_mir_c11_backend_wave6a3");
    using namespace phase5_test_detail;

    {
        ScopedTempDir dir("phase6_wave6a3");
        auto write_and_diff = [&](const std::string& name, const std::string& src) {
            phase5_test_detail::write_and_diff(dir, rt_dir, name, src);
        };

        write_and_diff("wave6a3_json_dynamic_and_join", R"CF(package main

import "core:json"

type Tag struct {
    k: str
}

fn (t: Tag) to_string() -> str {
    return "[{t.k}]"
}

fn main() {
    doc := try json.parse_dynamic(`{"ok":true,"n":7,"f":2.5,"msg":"hi \"there\"","arr":[10,"x",false],"obj":{"inner":99}}`)
    ks := doc.keys()
    arr := doc["arr"].as_array()
    opt_hit := doc.get("msg")
    opt_miss := doc.get("missing")
    at_hit := doc["arr"].at(1)
    at_miss := doc["arr"].at(9)
    eq_copy := try json.parse_dynamic(`{"ok":true,"n":7,"f":2.5,"msg":"hi \"there\"","arr":[10,"x",false],"obj":{"inner":99}}`)

    println("types={} {} {} {} {} {} {} {}",
        doc["obj"].is_object(), doc["arr"].is_array(), doc["ok"].is_bool(),
        doc["n"].is_int(), doc["f"].is_float(), doc["n"].is_number(),
        doc["msg"].is_string(), doc["missing"].is_null())
    println("vals={} {} {:.1} {} {} {} {} {} {}",
        doc["ok"].as_bool(), doc["n"].as_int(), doc["f"].as_float(), doc["msg"].as_str(),
        doc.size(), doc["arr"].length(), ks.length(), arr.length(), doc == eq_copy)
    println("opt={} {} {} {}",
        opt_hit != none, opt_miss != none, at_hit != none, at_miss != none)
    if hv := opt_hit {
        println("h={}", hv.as_str())
    }
    if av := at_hit {
        println("a={}", av.as_str())
    }
    println("esc={} dyn={}", json.escape_string("a\"b\nc"), json.stringify_dynamic(doc["obj"], 0))
    println("fmt={}", doc["obj"])

    mut ksum: i64 = 0
    for k in ks {
        ksum += i64(k.length())
    }
    for el in arr {
        println("el={}", el)
    }

    grid: [2]char = ['x', 'y']
    tags := [Tag{k: "p"}, Tag{k: "q"}]
    println("jn={}|{}|{}|{}|{}|{}|{}",
        str.join(["a", "b", "c"], ","),
        str.join([1, 2, 3], "-"),
        str.join([1, 2, 3]),
        str.join(['a', 'b'], " "),
        str.join(grid, "-"),
        str.join(tags, "::"),
        ksum)
}
)CF");

        write_and_diff("wave6a3_json_reflection_schema", R"CF(package main

import "core:json"

type Mode enum {
    Fast
    Safe
}

type Child struct {
    id:     i32   `json:"id" validate:"min=1,max=100"`
    label:  str   `json:"label" default:"anon" desc:"Human label" validate:"non_empty,min_len=2,max_len=16"`
    secret: str   `json:"-" default:"hidden"`
    extra:  json.Value `json:"extra"`
}

type Config struct {
    mode:  Mode           `json:"mode"`
    env:   str            `json:"env" validate:"oneof=dev|prod"`
    flags: []bool         `json:"flags" validate:"min_len=1,max_len=4"`
    opt:   i64?           `json:"opt"`
    child: Child          `json:"child"`
    pips:  [][]json.Value `json:"pips"`
}

fn main() {
    raw := `{"mode":"Safe","env":"prod","flags":[true,false],"opt":null,"child":{"id":42,"label":null,"extra":{"k":9}},"pips":[[1,"a"],[2,"b"]]}`
    cfg := try json.parse[Config](raw)
    println("parsed={} {} {} {} {} {} {} {} {}",
        cfg.mode == Mode::Safe, cfg.env, cfg.flags.length(), cfg.opt != none,
        cfg.child.id, cfg.child.label, cfg.child.secret,
        cfg.child.extra["k"].as_int(), cfg.pips[1][1].as_str())

    enc := json.stringify(cfg)
    cfg2 := try json.parse[Config](enc)
    println("rt={} {} {} {}", cfg2.mode == Mode::Safe, cfg2.child.id, cfg2.child.label, cfg2.pips[0][0].as_int())

    sch := json.schema[Config]()
    println("sch={} {} {} {} {} {}",
        sch.contains("\"minimum\":1"),
        sch.contains("\"maximum\":100"),
        sch.contains("\"minLength\":2"),
        sch.contains("\"enum\":[\"dev\",\"prod\"]"),
        sch.contains("\"description\":\"Human label\""),
        !sch.contains("secret"))

    // Error & partial cleanup paths (verified under ASan/LSan for 0 leaks)
    bad1 := json.parse[Config]("{bad") or Config{mode: Mode::Fast}
    bad2 := json.parse[Config](`{"mode":"Safe","env":"qa","flags":[true],"child":{"id":42},"pips":[]}`) or Config{mode: Mode::Fast}
    bad3 := json.parse[[]Child](`[{"id":1,"label":"ok","extra":{}},{"id":999,"label":"bad","extra":{}}]`) or []
    println("errs={} {} {}", bad1.mode == Mode::Fast, bad2.mode == Mode::Fast, bad3.length())
}
)CF");

        write_and_diff("wave6a3_tuples_and_nested_slices", R"CF(package main

type CellRec struct {
    val: i32
}

fn narrow_tup(ok: bool) -> (bool, i32, f32) {
    if !ok {
        return (false, -1, 0.25)
    }
    t := (true, i64(7), f64(1.5))
    return t
}

fn split_or_empty(s: str) -> []str {
    parts := if s.length() > 0 { s.split(",") } else { [] }
    return parts
}

fn main() {
    mut recs := [CellRec{val: 1}, CellRec{val: 2}]
    recs[0].val = 9
    mut grid: [][]i32 = [[1, 2], [3, 4]]
    grid[0][1] = 7

    mut rows: [][]i32 = []
    rows.push([])
    rows[0].push(5)

    p0 := split_or_empty("")
    p1 := split_or_empty("x,y")
    (a1, b1, c1) := narrow_tup(false)
    (a2, b2, c2) := narrow_tup(true)
    println("ns={} {} {} p={} {} t={} {} {:.2} | {} {} {:.1}",
        recs[0].val, grid[0][1], rows[0][0],
        p0.length(), p1.length(),
        a1, b1, c1, a2, b2, c2)
}
)CF");

        write_and_diff("wave6a3_assert_u64_and_nested_grid", R"CF(package main

type PairRec struct {
    a: i32
    tag: str
}

type GridHolder struct {
    cells: [][]i32
}

fn splitmix_step(mut state: u64, day_idx: i64) -> u64 {
    mut s := u64(day_idx) * u64(0x9E3779B97F4A7C15)
    s = s ^ u64(0x434C454156454447)
    s = state + s + u64(0x9E3779B97F4A7C15)
    mut z := (s ^ (s >> 30)) * u64(0xBF58476D1CE4E5B9)
    z = (z ^ (z >> 27)) * u64(0x94D049BB133111EB)
    return z ^ (z >> 31)
}

fn maybe_val(ok: bool) -> i32? {
    if !ok { return none }
    return 42
}

fn main() {
    xs := [i32(2), i32(3), i32(5)]
    assert_eq(xs, [i32(2), i32(3), i32(5)])
    assert_ne(xs, [i32(2), i32(3), i32(6)])
    assert_eq(xs.length(), 3)
    none_i32: i32? = none
    some_i32: i32? = 42
    assert_eq(maybe_val(false), none_i32)
    assert_ne(maybe_val(true), none_i32)
    assert_eq(maybe_val(true), some_i32)
    assert(maybe_val(false) == none)
    assert(maybe_val(true) != none)
    assert_eq(PairRec{a: 7, tag: "ok"}, PairRec{a: 7, tag: "ok"})

    mut st := u64(0x9E3779B97F4A7C15)
    mut r0 := splitmix_step(mut st, 20794)
    r1 := splitmix_step(mut r0, 20795)

    holder := GridHolder{
        cells: [
            [0, 1, 0, 0],
            [1, 0, 1, 1],
        ],
    }
    mut local_g: [][]i32 = [[1, 2], [3, 4]]
    assert_eq(holder.cells[0], [i32(0), i32(1), i32(0), i32(0)])
    assert_eq(holder.cells[1], [i32(1), i32(0), i32(1), i32(1)])
    println("sm={} {} grid={} {} | {} {}",
        r0, r1,
        holder.cells[0][1], holder.cells[1][3],
        local_g[0][1], local_g[1][0])
}
)CF");

        // Cross-package unit + tagged enums: equality, formatting, str.join, json round-trip
        {
            const std::string name = "wave6a3_cross_pkg_enum";
            auto pkg_dir = dir.path / name;
            auto sub_dir = pkg_dir / "sub";
            std::filesystem::create_directories(sub_dir);
            {
                std::ofstream ofs(sub_dir / "enums.cf");
                ofs << R"CF(package sub

pub type Mode enum {
    Off,
    On,
    Auto
}

pub type Msg enum {
    Empty,
    Text(str)
}
)CF";
            }
            auto cf_path = pkg_dir / "main.cf";
            {
                std::ofstream ofs(cf_path);
                ofs << R"CF(package main

import "core:json"
import "./sub"

type Settings struct {
    mode: sub.Mode
    note: str
}

fn main() {
    m1 := sub.Mode::Off
    m2 := sub.Mode::On
    m3 := sub.Mode::Auto
    assert(m1 == sub.Mode::Off)
    assert(m1 != sub.Mode::On)
    assert_eq(m2, sub.Mode::On)
    assert_ne(m2, m3)

    modes := [m1, m2, m3]
    assert_eq(modes, [sub.Mode::Off, sub.Mode::On, sub.Mode::Auto])
    assert_ne(modes, [sub.Mode::Off, sub.Mode::Auto, sub.Mode::Auto])

    raw := json.stringify(Settings{mode: sub.Mode::Auto, note: "cross"})
    parsed := try json.parse[Settings](raw)
    assert_eq(parsed.mode, sub.Mode::Auto)

    a := sub.Msg::Text("hi")
    b := sub.Msg::Text("hi")
    c := sub.Msg::Text("yo")
    d := sub.Msg::Empty
    assert(a == b)
    assert(a != c)
    assert(a != d)
    assert_eq(a, b)
    assert_ne(a, c)
    assert_ne(a, d)

    println("modes={} | joined={} | json={} | eq={} {}",
        m1, str.join(modes, ","), raw, parsed.mode == sub.Mode::Auto, a == b)
}
)CF";
            }
#if defined(_WIN32)
            constexpr bool kSan = false;
#else
            constexpr bool kSan = true;
#endif
            std::filesystem::path bin_cpp = pkg_dir / (name + "_cpp");
            std::filesystem::path bin_c = pkg_dir / (name + "_c");
            {
                BackendModeGuard g("cpp");
                auto r = cfire::build::build_native(cf_path, rt_dir, bin_cpp, false, kSan);
                require(r.has_value() && r->resolved_backend == "cpp",
                    std::format("wave6a3 cpp build({}) failed: {}", name, r ? "" : r.error()));
            }
            {
                BackendModeGuard g("c");
                auto r = cfire::build::build_native(cf_path, rt_dir, bin_c, false, kSan);
                require(r.has_value() && r->resolved_backend == "c",
                    std::format("wave6a3 c build({}) failed: {}", name, r ? "" : r.error()));
            }
            int rc_cpp = 0, rc_c = 0;
            std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
            std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
            require(rc_cpp == 0, std::format("wave6a3 cpp run({}) rc={}: {}", name, rc_cpp, out_cpp));
            require(rc_c == 0, std::format("wave6a3 c run({}) rc={}: {}", name, rc_c, out_c));
            require(out_cpp == out_c, std::format("wave6a3 diff mismatch for {}:\nCPP:\n{}\nC:\n{}", name, out_cpp, out_c));
        }
    }

    std::println("--- PASS: test_mir_c11_backend_wave6a3");
}

void test_mir_c11_backend_wave6b_sync_col(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_mir_c11_backend_wave6b_sync_col");
    using namespace phase5_test_detail;

    {
        ScopedTempDir dir("phase6_wave6b1");
        auto write_and_diff = [&](const std::string& name, const std::string& src) {
            phase5_test_detail::write_and_diff(dir, rt_dir, name, src);
        };

        // Wave 6B-1: Verify tests/golden/concurrency_and_closures.cf routes to backend: c and matches C++ output
        {
            const auto golden_cf = rt_dir.parent_path() / "tests" / "golden" / "concurrency_and_closures.cf";
            std::filesystem::path bin_cpp = dir.path / "golden_conc_cpp";
            std::filesystem::path bin_c = dir.path / "golden_conc_c";
#if defined(_WIN32)
            constexpr bool kSan = false;
#else
            constexpr bool kSan = true;
#endif
            {
                BackendModeGuard g("cpp");
                auto r = cfire::build::build_native(golden_cf, rt_dir, bin_cpp, false, kSan);
                require(r.has_value() && r->resolved_backend == "cpp", "golden concurrency cpp build");
            }
            {
                BackendModeGuard g("c");
                auto r = cfire::build::build_native(golden_cf, rt_dir, bin_c, false, kSan);
                require(r.has_value() && r->resolved_backend == "c", "golden concurrency c build");
            }
            auto exp_res = run_cfire(std::format("build --explain-backend -o \"{}\" \"{}\"",
                (dir.path / "golden_conc_exp").string(),
                golden_cf.string()));
            exp_res.assert_ok("explain-backend on concurrency_and_closures succeeds")
                .assert_contains("backend: c", "concurrency_and_closures routes to backend: c");

            int rc_cpp = 0, rc_c = 0;
            std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
            std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
            require(rc_cpp == 0 && rc_c == 0,
                std::format("golden concurrency exit code: cpp={} ({}) c={} ({})", rc_cpp, out_cpp, rc_c, out_c));
            for (std::string_view expected : {"worker 1 finished", "worker 2 finished", "closure result: 15"}) {
                require(out_cpp.find(expected) != std::string::npos,
                    std::format("golden concurrency cpp missing '{}': {}", expected, out_cpp));
                require(out_c.find(expected) != std::string::npos,
                    std::format("golden concurrency c missing '{}': {}", expected, out_c));
            }
        }

        // Wave 6B-1: Comprehensive core:sync + async.scope differential parity (ASan + TSan)
        write_and_diff("wave6b1_sync_and_async", R"CF(package main

import "core:sync"
import "core:sync/context"

fn square_scope(xs: []i32) -> []i32 {
    return async.scope(workers: 2) |scope| {
        for x in xs {
            scope.spawn || {
                return x * x
            }
        }
    }
}

fn main() {
    // Mutex[i64] + guard + with_lock + try_lock + Mutex[str] droppable payload
    mu := make(sync.Mutex[i64], 10)
    if mut g := mu.try_lock() {
        g.value = g.get() + 5
    }
    w_res := mu.with_lock(|mut v| {
        v += 7
        return v
    })
    mu.set(mu.get() + 3)

    smu := make(sync.Mutex[str], "init")
    _ = smu.with_lock(|mut s| {
        s = "updated"
    })
    mut sg := smu.lock()
    sg.value = "done-" + sg.value

    // Mutex[void]
    vm := make(sync.Mutex[void])
    vm.lock()
    assert(!vm.try_lock())
    vm.unlock()
    assert(vm.try_lock())
    vm.unlock()
    v_res := vm.with_lock(|| -> i64 { return 99 })

    // Atomic[i64], Atomic[i32], Atomic[bool]
    a64 := make(sync.Atomic[i64], 10)
    aa := a64.add(5)
    sa := a64.sub(3)
    a64.store(42)
    a32 := make(sync.Atomic[i32], -2)
    _ = a32.add(5)
    ab := make(sync.Atomic[bool], false)
    ab.store(true)

    // Channel[str] (droppable elements, for-in cursor, recv_ctx normal & cancelled, plus unread drop)
    sch := make(sync.Channel[str], capacity: 4)
    sch.send("one")
    sch.send("two")
    assert_eq(sch.length(), 2)
    assert_eq(sch.try_recv() or "none", "one")

    bg := context.background()
    (ctx_ok, _cancel_ok) := context.with_cancel(bg)
    assert_eq(try sch.recv_ctx(ctx_ok), "two")

    (ctx_bad, cancel_bad) := context.with_cancel(bg)
    cancel_bad("halt")
    ctx_err := (sch.recv_ctx(ctx_bad) or "err") == "err"
    assert(ctx_err)
    assert(sch.recv_timeout(5) == none)

    iter_ch := make(sync.Channel[str], capacity: 4)
    iter_ch.send("a")
    iter_ch.send("b")
    iter_ch.close()
    mut collected: []str = []
    for item in iter_ch {
        collected.push(item)
    }

    // Channel with unread droppable items destroyed at scope exit (tests ASan 0 leaks)
    leak_chk := make(sync.Channel[str], capacity: 4)
    leak_chk.send("unread_1")
    leak_chk.send("unread_2")

    // async.scope: Task[T].join(), return async.scope, x := async.scope, nested spawn, defer, slot capture
    mut deferred_flag := 0
    mut slots: []i32 = [1, 2, 3]
    labels := async.scope(workers: 3) |scope| {
        defer {
            deferred_flag = 1
        }
        for i, v in slots {
            scope.spawn |mut slots[i]| {
                slots[i] = v * 10
                return "s:{i}"
            }
        }
    }
    sq := square_scope([2, 3, 4])

    mut joined_val: str = ""
    async.scope(workers: 2) |scope| {
        t := scope.spawn || -> str {
            return "joined"
        }
        joined_val = t.join()
    }

    println("mu={} {} {} | vm={} | atm={} {} {} {} {} | ctx={} | col={} | sq={} {} {} | lab={} {} {} | df={} | j={} | sl={} {}",
        mu.get(), w_res, sg.get(), v_res,
        aa, sa, a64.load(), a32.load(), ab.load(),
        ctx_err, str.join(collected, ","), sq[0], sq[1], sq[2], labels[0], labels[1], labels[2],
        deferred_flag, joined_val, slots[0], slots[2])
}
)CF");

#if !defined(_WIN32)
        // Wave 6B-1: TSan race-check build on --backend=c for multi-threaded async.scope + Mutex + Atomic + Channel
        {
            struct SanGuard {
                std::string prev;
                explicit SanGuard(std::string next) : prev(cfire::build::g_sanitizer_set) {
                    cfire::build::g_sanitizer_set = std::move(next);
                }
                ~SanGuard() { cfire::build::g_sanitizer_set = std::move(prev); }
            } sg("thread");
            BackendModeGuard bg("c");

            const std::string name = "wave6b1_tsan";
            auto cf_path = dir.path / (name + ".cf");
            require(cfire::fs::write_text(cf_path, R"CF(package main

import "core:sync"

fn main() {
    atm := make(sync.Atomic[i64], 0)
    mu := make(sync.Mutex[i64], 0)
    ch := make(sync.Channel[i64], capacity: 32)
    mut slots: []i64 = [0, 0, 0, 0]

    vals := async.scope(workers: 4) |scope| {
        for i, _ in slots {
            scope.spawn |mut slots[i]| {
                slots[i] = (i + 1) * 10
                atm.add(1)
                _ = mu.with_lock(|mut v| { v += 1 })
                ch.send(i + 1)
                return slots[i]
            }
        }
    }
    async.scope(workers: 4) |scope| {
        for _ in 0..2 {
            scope.spawn || {
                atm.add(1)
                scope.spawn || {
                    atm.add(1)
                }
            }
        }
    }
    ch.close()
    mut csum: i64 = 0
    for x in ch { csum += x }
    println("atm={} mu={} csum={} vals={} slots={}", atm.load(), mu.get(), csum, vals[3], slots[3])
}
)CF").has_value(), "write wave6b1 TSan test file");
            std::filesystem::path bin_tsan = dir.path / (name + "_c_tsan");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_tsan, false, /*sanitize=*/true);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave6b1 TSan build failed: {}", r ? "" : r.error()));
            int rc = 0;
            std::string out = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_tsan.string()) + " 2>&1", rc);
            require(rc == 0, std::format("wave6b1 TSan run failed rc={}: {}", rc, out));
            require(out.find("WARNING: ThreadSanitizer") == std::string::npos,
                std::format("wave6b1 TSan reported data race:\n{}", out));
            require(out.find("atm=8 mu=4 csum=10 vals=40 slots=40") != std::string::npos,
                std::format("wave6b1 TSan unexpected output: {}", out));
        }
#endif
    }

    // 13. Wave 6B-2 differential tests: core:collections, custom predicates, structural eq/hash/ord/fmt,
    //     map indexing & loops, slice/array sorting, move-only OwnedNode, and omitted collection fields under ASan
    {
        ScopedTempDir dir("phase6_wave6b2");
#if defined(_WIN32)
        constexpr bool kSan = false;
#else
        constexpr bool kSan = true;
#endif
        const std::filesystem::path cf_path = dir.path / "wave6b2_col.cf";
        require(cfire::fs::write_text(cf_path, R"CF(package main

import "core:collections" as c

type Color enum { Red, Blue }

type Location enum {
    Absolute(str, i64, i64),
    Between(str, str, str),
    NoneSpot
}

type Pt struct {
    x: i64
    y: i64
}

type Bucket struct {
    count: i64
    items: []i64
}

type Scene struct {
    title: str
    areas: c.Map[str, f64]
}

type OwnedNode struct {
    key: i64
    buf: own[i64]
}

fn ci_hash(s: str) -> u64 {
    mut h: u64 = 0x811c9dc5
    for b in s.to_lower().bytes() {
        h = (h ^ u64(b)) * 16777619
    }
    return h
}

fn main() {
    // Set[T] + algebra + unique_by + OwnedNode drop
    mut sa := make(c.Set[i64])
    sa.insert(1); sa.insert(2); sa.insert(3)
    mut sb := make(c.Set[i64])
    sb.insert(2); sb.insert(3); sb.insert(4)
    su := sa.union(sb)
    si := sa.intersection(sb)
    sd := sa.difference(sb)
    sx := sa.symmetric_difference(sb)
    assert(si.is_subset(sa) && sa.is_superset(si) && sd.is_disjoint(sb))

    mut uniq := make(c.Set[str], unique_by: |s| s.to_lower())
    uniq.insert("Alpha"); uniq.insert("alpha"); uniq.insert("Beta")
    mut u_sl := uniq.to_slice()
    u_sl.sort()

    mut owned_set := make(c.Set[OwnedNode], unique_by: |n| n.key)
    owned_set.insert(OwnedNode{key: 10, buf: make(own[i64], 1)})
    owned_set.insert(OwnedNode{key: 10, buf: make(own[i64], 2)})

    // SortedSet (less:, by: + unique_by:, eq:+hash:)
    mut desc := make(c.SortedSet[i64], less: |a, b| a > b)
    desc.insert(10); desc.insert(30); desc.insert(20)

    mut ci_set := make(c.SortedSet[str], eq: |a, b| a.to_lower() == b.to_lower(), hash: |s| ci_hash(s))
    ci_set.insert("beta"); ci_set.insert("Alpha"); ci_set.insert("ALPHA")

    // Map[K, V] (tuple, struct, array keys), omitted collection struct field, upsert/remove/keys/values/entries
    mut m := make(c.Map[str, i64])
    m["a"] = 1
    _ = m.upsert("b", 2)
    mut ents := m.entries()
    ents.sort_by_key(|e| -e.value)
    mut mkeys := m.keys()
    mkeys.sort()

    mut buckets := make(c.Map[str, Bucket])
    buckets["k"].count = 4
    buckets["k"].items.push(11)

    mut scene := Scene{title: "CAD"}
    scene.areas["sq"] = 16.0

    mut tm := make(c.Map[(i64, i64), i64])
    tm[(1, 2)] = 7
    mut pm := make(c.Map[Pt, str])
    pm[Pt{x: 3, y: 4}] = "ok"
    mut am := make(c.Map[[2]i64, i64])
    am[[5, 6]] = 99

    mut sm := make(c.SortedMap[str, i64], by: |k| -k.length(), eq: |a, b| a == b)
    sm["a"] = 1; sm["bbb"] = 3; sm["cc"] = 2

    // PriorityQueue & MinQueue & Deque
    mut pq := make(c.PriorityQueue[i64])
    pq.push(5); pq.push(9); pq.push(2)
    pq_top := pq.top()
    pq_pop := pq.pop() or -1

    mut mq := make(c.MinQueue[Pt], by: |p| p.x + p.y)
    mq.push(Pt{x: 4, y: 5}); mq.push(Pt{x: 1, y: 2})
    mq_pop := mq.pop() or Pt{x: 0, y: 0}

    mut dq := make(c.Deque[Location])
    loc := Location::Absolute("A", 1, 2)
    b1 := Location::Between("B", "C", "D")
    n1 := Location::NoneSpot
    dq.push_back(loc)
    dq.push_front(b1)
    dq.push_back(n1)
    mut locs: []str = []
    for item in dq { locs.push("{item.to_string()}") }
    mut sorted_locs := [b1, loc, n1]
    sorted_locs.sort()

    mut loop_sum: i64 = 0
    for k, v in sm { loop_sum += k.length() + v }

    println("alg={} {} {} {} uniq={} own={} desc={}:{} ci={} | m={} ents={}:{} keys={} bk={} sc={} tk={} pk={} ak={} sm={} | pq={},{} mq={},{} dq={} sl={} ord={} sum={}",
        su.length(), si.length(), sd.length(), sx.length(), str.join(u_sl, ","), owned_set.length(),
        desc.first() or -1, desc.last() or -1, ci_set.length(),
        m.contains("b"), ents[0].key, ents[0].value, str.join(mkeys, ","),
        buckets["k"].items[0], scene.areas["sq"], tm[(1, 2)], pm[Pt{x: 3, y: 4}], am[[5, 6]], sm.length(),
        pq_top, pq_pop, mq_pop.x, mq_pop.y, str.join(locs, ","), sorted_locs[0].to_string(),
        Color::Red < Color::Blue && loc < Location::Between("B", "C", "D"), loop_sum)
}
)CF").has_value(), "write wave6b2_col.cf");

        const std::filesystem::path bin_cpp = dir.path / "wave6b2_cpp";
        const std::filesystem::path bin_c = dir.path / "wave6b2_c";
        {
            BackendModeGuard g("cpp");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_cpp, false, kSan);
            require(r.has_value() && r->resolved_backend == "cpp",
                std::format("wave6b2 cpp build failed: {}", r ? "" : r.error()));
        }
        {
            BackendModeGuard g("c");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_c, false, kSan);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave6b2 c build failed: {}", r ? "" : r.error()));
        }
        int rc_cpp = 0, rc_c = 0;
        std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
        std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
        require(rc_cpp == 0, std::format("wave6b2 cpp run rc={}: {}", rc_cpp, out_cpp));
        require(rc_c == 0, std::format("wave6b2 c run rc={}: {}", rc_c, out_c));
        require(out_cpp == out_c, std::format("wave6b2 diff mismatch:\nCPP:\n{}\nC:\n{}", out_cpp, out_c));
        require(out_c.contains("alg=4 2 1 2 uniq=Alpha,Beta own=1 desc=30:10 ci=2 | m=true ents=b:2 keys=a,b bk=11 sc=16 tk=7 pk=ok ak=99 sm=3 | pq=9,9 mq=1,2 dq=Between,Absolute,NoneSpot sl=Absolute ord=true sum=12"),
            std::format("wave6b2 unexpected output: {}", out_c));
    }

    std::println("--- PASS: test_mir_c11_backend_wave6b_sync_col");
}

void test_mir_c11_backend_wave6b_ext(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_mir_c11_backend_wave6b_ext");
    using namespace phase5_test_detail;

    // 14. Wave 6B-3: core:net/http & core:net/websocket sandbox-safe ASan differential test
    {
        ScopedTempDir dir("phase6_wave6b3_http_ws");
#if defined(_WIN32)
        constexpr bool kSan = false;
#else
        constexpr bool kSan = true;
#endif
        const auto cf_path = dir.file("wave6b3_http_ws.cf", R"CF(package main

import "core:net/http" as h
import "core:net/websocket" as w

fn main() -> void! {
    dlim := h.ServerLimits{}
    clim := h.ServerLimits{max_body_bytes: 2048, workers: 2}

    raw_req := "POST /search/books?q=cfire&sort=asc HTTP/1.1\r\nHost: localhost\r\nX-Custom-Header: Alpha\r\nContent-Length: 5\r\n\r\nhello"
    parsed := try h.parse_request(raw_req)

    mut r_text := h.Response.text(200, "hi")
    r_text.set_header("X-Tag", "v1")
    r_json := h.Response.json(201, "{\"ok\":true}")
    r_html := h.Response.html(200, "<b>ok</b>")
    r_redir := h.Response.redirect("/next", 307)

    mut router := make(h.Router)
    router.use(|mut req: h.Request| -> h.Response? {
        if req.path == "/blocked" {
            return h.Response.text(403, "denied")
        }
        return none
    })
    router.get("/users/:id", |req: h.Request| -> h.Response {
        return h.Response.text(200, "u:" + req.param("id"))
    })
    router.post("/users/:id", |req: h.Request| -> h.Response {
        return h.Response.json(201, "{\"id\":\"" + req.param("id") + "\"}")
    })
    router.get("/files/*rest", |req: h.Request| -> h.Response {
        return h.Response.text(200, "f:" + req.param("rest"))
    })

    res_u := router.dispatch(h.Request{method: "GET", path: "/users/42"})
    res_p := router.dispatch(h.Request{method: "POST", path: "/users/7"})
    res_f := router.dispatch(h.Request{method: "GET", path: "/files/a/b.txt"})
    res_b := router.dispatch(h.Request{method: "GET", path: "/blocked"})
    res_405 := router.dispatch(h.Request{method: "DELETE", path: "/users/42"})
    res_404 := router.dispatch(h.Request{method: "GET", path: "/nope"})

    (mut ws_a, mut ws_b) := try w.pair()
    try ws_a.send_text("ping-ws")
    ws_got := try ws_b.recv_text()
    try ws_b.send_binary([byte(1), byte(2), byte(3)])
    ws_bin := try ws_a.recv_binary()
    ws_open_before := ws_a.is_open()
    ws_a.close(1000, "done")
    ws_b.close(1000, "done")

    println("lim={}:{} parse={}:{}:{}:{}:{} resp={}:{}:{}:{} rtr={}|{}|{}|{}|{}|{}:{} ws={}:{}:{}",
        dlim.max_body_bytes, clim.max_body_bytes,
        parsed.method, parsed.path, parsed.query("q"), parsed.header("x-custom-header"), parsed.body,
        r_text.status, r_json.status_code, r_html.status_code, r_redir.status_code,
        res_u.body, res_p.body, res_f.body, res_b.status_code, res_405.status_code, res_404.status_code, res_404.body,
        ws_got, ws_bin.length(), ws_open_before)
}
)CF");

        const std::filesystem::path bin_cpp = dir.path / "wave6b3_cpp";
        const std::filesystem::path bin_c = dir.path / "wave6b3_c";
        {
            BackendModeGuard g("cpp");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_cpp, false, kSan);
            require(r.has_value() && r->resolved_backend == "cpp",
                std::format("wave6b3 cpp build failed: {}", r ? "" : r.error()));
        }
        {
            BackendModeGuard g("c");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_c, false, kSan);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave6b3 c build failed: {}", r ? "" : r.error()));
        }
        int rc_cpp = 0, rc_c = 0;
        std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
        std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
        require(rc_cpp == 0, std::format("wave6b3 cpp run rc={}: {}", rc_cpp, out_cpp));
        require(rc_c == 0, std::format("wave6b3 c run rc={}: {}", rc_c, out_c));
        require(out_cpp == out_c, std::format("wave6b3 diff mismatch:\nCPP:\n{}\nC:\n{}", out_cpp, out_c));
        require(out_c.contains("lim=10485760:2048 parse=POST:/search/books:cfire:Alpha:hello resp=200:201:200:307 rtr=u:42|{\"id\":\"7\"}|f:a/b.txt|403|405|404:404 Not Found: /nope ws=ping-ws:3:true"),
            std::format("wave6b3 unexpected output: {}", out_c));
    }

    // 15. Wave 6B-4a ext:webui ASan differential parity test (aliased import, builder closure captures, fallible RPC, events/history, security defaults, defer close).
    {
        ScopedTempDir dir("phase6_wave6b4a_webui");
#if defined(_WIN32)
        constexpr bool kSan = false;
#else
        constexpr bool kSan = true;
#endif
        const auto cf_path = dir.file("wave6b4a_webui.cf", R"CF(package main

import "ext:webui"

type RpcReq struct {
    n: i64
}

type RpcRes struct {
    doubled: i64
    tag: str
}

fn build_app() -> webui.App {
    mut app := make(webui.App, "Wave6B4a", 800, 600)
    app.set_html("<!doctype html><html><body>wave6b4a</body></html>")
    app.embed_asset("/app.css", "body{}", "text/css")
    app.set_state("mode", "ready")

    app.bind[RpcReq]("double") |req| {
        if req.n < 0 {
            return error("neg:{req.n}")
        }
        app.emit("rpc:double", "{req.n}")
        return RpcRes{ doubled: req.n * 2, tag: app.get_state("mode") }
    }
    app.bind_action("act") || {
        return app.get_state("mode")
    }
    app.bind_raw("raw") |s| {
        return "raw:{s}"
    }
    app.on("window:fullscreen") |payload| {
        app.set_state("fs_last", payload)
    }
    return app
}

fn call_neg(mut app: webui.App) -> str! {
    return try app.call_rpc("double", "{\"n\":-5}")
}

fn main() {
    mut app := build_app()
    defer app.close()

    sec := "{app.devtools_enabled()},{app.context_menu_enabled()},{app.browser_keys_enabled()}"
    mime := app.resolve_asset_mime("/app.css")

    ok_res := try app.call_rpc("double", "{\"n\":21}")
    err_res := call_neg(mut app) or "caught_err"
    act_res := try app.call_rpc("act", "{}")
    raw_res := try app.call_rpc("raw", "hi")

    app.fullscreen()
    fs_on := app.get_state("fs_last")
    app.fullscreen()
    fs_off := app.get_state("fs_last")

    mut seen_ev := ""
    app.on("ui:note") |p| {
        seen_ev = p
    }
    app.dispatch_event("ui:note", "{\"k\":7}")

    app.emit("tick", "v1")
    app.emit_bytes("bin", []byte("xy"))
    cnt := app.emitted_events_count("tick")
    last := app.last_emitted_payload("tick")
    app.clear_history()
    cnt_after := app.emitted_events_count("tick")

    println("sec={} mime={} rpc={}|{}|{}|{} fs={}|{} ev={} hist={}:{}:{}",
        sec, mime, ok_res, err_res, act_res, raw_res,
        fs_on, fs_off, seen_ev, cnt, last, cnt_after)
}
)CF");

        const std::filesystem::path bin_cpp = dir.path / "wave6b4a_cpp";
        const std::filesystem::path bin_c = dir.path / "wave6b4a_c";
        {
            BackendModeGuard g("cpp");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_cpp, false, kSan);
            require(r.has_value() && r->resolved_backend == "cpp",
                std::format("wave6b4a cpp build failed: {}", r ? "" : r.error()));
        }
        {
            BackendModeGuard g("c");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_c, false, kSan);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave6b4a c build failed: {}", r ? "" : r.error()));
        }
        int rc_cpp = 0, rc_c = 0;
        std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
        std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
        require(rc_cpp == 0, std::format("wave6b4a cpp run rc={}: {}", rc_cpp, out_cpp));
        require(rc_c == 0, std::format("wave6b4a c run rc={}: {}", rc_c, out_c));
        require(out_cpp == out_c, std::format("wave6b4a diff mismatch:\nCPP:\n{}\nC:\n{}", out_cpp, out_c));
        require(out_c.contains("sec=false,false,false mime=text/css rpc={\"doubled\":42,\"tag\":\"ready\"}|caught_err|\"ready\"|raw:hi fs={\"fullscreen\":true}|{\"fullscreen\":false} ev={\"k\":7} hist=1:\"v1\":0"),
            std::format("wave6b4a unexpected output: {}", out_c));
    }

    // 16. Wave 6B-4b ext:ai ASan differential parity test (local/SIMD, docs/zip, mock/sequence, stream, generate_struct retry, McpServer, Agent multi-turn + validator retry).
    {
        ScopedTempDir dir("phase6_wave6b4b_ai");
#if defined(_WIN32)
        constexpr bool kSan = false;
#else
        constexpr bool kSan = true;
#endif
        const auto cf_path = dir.file("wave6b4b_ai.cf", R"CF(package main

import "ext:ai" as ai

type CalcArgs struct {
    n: i64 `json:"n" desc:"Input integer"`
}

type PlanReply struct {
    label: str `json:"label" validate:"non_empty"`
}

fn main() -> void! {
    mut lc := ai.local()
    lc.set_model("local-v1")
    lang := lc.detect_language("Bonjour le monde cfire")
    v1 := try lc.embed("alpha beta gamma")
    v2 := ai.normalize(v1)
    sim_ok := ai.cosine_similarity(v1, v2) > 0.9
    dist_ok := ai.l2_distance(v1, v2) < 0.5
    dot_ok := ai.dot_product(v1, v2) > 0.5

    mime := ai.detect_mime_type("notes.md", [])
    doc_s := try ai.parse_document("# H1\nHello world from cfire", "notes.md")
    doc_b := try ai.parse_document([]byte("# H1\nHello world from bytes"), "notes.md")
    dchunks := ai.chunk_document(doc_s, 64, 8)
    tchunks := ai.chunk_text("one two three four five", 64, 8)
    zbytes := ai.create_zip([ai.ZipEntry{name: "a.txt", content: "hello"}])

    // ai.mock with closure turn state & generate_struct self-correction retry
    mut gs_turn := 0
    mc := ai.mock(|msgs, tools| -> ai.ChatResponse! {
        _ = msgs
        _ = tools
        gs_turn += 1
        if gs_turn == 1 {
            return ai.ChatResponse{text: "{\"label\":\"\"}"}
        }
        return ai.ChatResponse{text: "{\"label\":\"fixed\"}"}
    })
    gen_ok := try mc.generate_struct[PlanReply]("make plan")

    // ai.mock_sequence: chat, chat_with_tools, stream, generate_struct_once
    seq := ai.mock_sequence([
        ai.ChatResponse{text: "seq1"},
        ai.ChatResponse{text: "seq2", tool_calls: [ai.ToolCall{id: "c1", name: "add1", arguments_json: "{\"n\":10}"}]},
        ai.ChatResponse{text: "chunk-stream"},
        ai.ChatResponse{text: "{\"label\":\"once\"}"}
    ])
    c1 := try seq.chat([ai.user("hello")])
    tdef := ai.tool_def[CalcArgs]("add1", "Add one")
    c2 := try seq.chat_with_tools([ai.user("compute")], [tdef])
    mut streamed := ""
    _ = try seq.stream([ai.user("st")], |tok| {
        streamed += tok
    })
    gen_once := try seq.generate_struct_once[PlanReply]("once", "sys")

    // McpServer: register_tool + register_tool_action + JSON-RPC + use_mcp
    mut mcp := make(ai.McpServer, "smoke-mcp", "1.0.0")
    mcp.register_tool[CalcArgs]("double_num", "Double input") |a| {
        return "{a.n * 2}"
    }
    mcp.register_tool_action("ping", "Ping tool") || {
        return "pong"
    }
    rpc_init := mcp.handle_jsonrpc("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\"}")
    rpc_list := mcp.handle_jsonrpc("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}")
    rpc_call := mcp.handle_jsonrpc("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"ping\",\"arguments\":{}}}")

    // Agent: use_mcp + register_tool (with error retry) + run_struct + run_struct_validated
    mut ag_turn := 0
    ag_cli := ai.mock(|msgs, tools| -> ai.ChatResponse! {
        _ = msgs
        _ = tools
        ag_turn += 1
        if ag_turn == 1 {
            return ai.ChatResponse{text: "", tool_calls: [ai.ToolCall{id: "tc1", name: "checked_inc", arguments_json: "{\"n\":-1}"}]}
        }
        if ag_turn == 2 {
            return ai.ChatResponse{text: "", tool_calls: [ai.ToolCall{id: "tc2", name: "double_num", arguments_json: "{\"n\":21}"}]}
        }
        if ag_turn == 3 {
            return ai.ChatResponse{text: "done"}
        }
        if ag_turn == 4 {
            return ai.ChatResponse{text: "{\"label\":\"draft\"}"}
        }
        return ai.ChatResponse{text: "{\"label\":\"validated\"}"}
    })
    mut agent := make(ai.Agent, ag_cli, "mock", "sys")
    agent.use_mcp(mcp)
    agent.register_tool[CalcArgs]("checked_inc", "Increment positive") |a| {
        if a.n < 0 {
            return error("negative:{a.n}")
        }
        return "{a.n + 1}"
    }
    agent.set_max_steps(8)
    agent.set_max_retries(2)
    run_txt := try agent.run("start")
    rs_ok := try agent.run_struct_validated[PlanReply]("finalize", |p: PlanReply| -> void! {
        if p.label == "draft" {
            return error("reject draft")
        }
    })
    h_len := agent.history().length()
    agent.clear_history()
    h_after := agent.history().length()

    println("model={} vec={}:{}:{} doc={}:{}:{}:{}:{}:{} gen={}:{} seq={}:{}:{} mcp={}:{}:{} ag={}:{}:{}:{}",
        lc.model(), sim_ok, dist_ok, dot_ok,
        !lang.is_empty(), mime, doc_s.sections.length(), doc_b.sections.length(),
        dchunks.length() >= 1 && tchunks.length() >= 1, zbytes.length() > 0,
        gen_ok.label, gen_once.label,
        c1.text, c2.tool_calls.length(), streamed,
        rpc_init.contains("smoke-mcp"), rpc_list.contains("double_num"), rpc_call.contains("pong"),
        run_txt, rs_ok.label, h_len >= 4, h_after)
}
)CF");

        const std::filesystem::path bin_cpp = dir.path / "wave6b4b_cpp";
        const std::filesystem::path bin_c = dir.path / "wave6b4b_c";
        {
            BackendModeGuard g("cpp");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_cpp, false, kSan);
            require(r.has_value() && r->resolved_backend == "cpp",
                std::format("wave6b4b cpp build failed: {}", r ? "" : r.error()));
        }
        {
            BackendModeGuard g("c");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_c, false, kSan);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave6b4b c build failed: {}", r ? "" : r.error()));
        }
        int rc_cpp = 0, rc_c = 0;
        std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
        std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
        require(rc_cpp == 0, std::format("wave6b4b cpp run rc={}: {}", rc_cpp, out_cpp));
        require(rc_c == 0, std::format("wave6b4b c run rc={}: {}", rc_c, out_c));
        require(out_cpp == out_c, std::format("wave6b4b diff mismatch:\nCPP:\n{}\nC:\n{}", out_cpp, out_c));
        require(out_c.contains("model=local-v1 vec=true:true:true doc=true:text/markdown:1:1:true:true gen=fixed:once seq=seq1:1:chunk-stream mcp=true:true:true ag=done:validated:true:0"),
            std::format("wave6b4b unexpected output: {}", out_c));
    }

    std::println("--- PASS: test_mir_c11_backend_wave6b_ext");
}

void test_mir_c11_backend_wave7_tako_ffi(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_mir_c11_backend_wave7_tako_ffi");
    using namespace phase5_test_detail;

    // 17. Wave 6B-4c: ext:tako on Flat-C11 (ASan differential parity with --backend=cpp)
    {
#if defined(_WIN32)
        constexpr bool kSan = false;
#else
        constexpr bool kSan = true;
#endif
        ScopedTempDir dir("phase6_wave6b4c");
        auto cf_path = dir.file("wave6b4c.cf", R"CF(package main

import "ext:tako"

type Item struct {
    id: str `entity:"id" json:"id"`
    name: str `json:"name"`
    score: i64 `json:"score"`
}

fn main() -> void! {
    mut app := tako.new_test_app()
    defer app.close()
    u := app.sign_in("alice")
    app.set_secret("API_KEY", "s3cr3t")
    app.set_host("demo.tako.test")
    ctx := app.ctx()

    items := tako.entity[Item]("w6b4c_items")
    try items.put(ctx, Item{id: "a1", name: "alpha", score: 10})
    got := try items.get(ctx, "a1")
    try items.tx(ctx, |tx: tako.Tx[Item]| -> void! {
        try tx.put(Item{id: "a2", name: "beta", score: 20})
        _ = try tx.get("a2")
    })
    mut q := items.query().where("name", "==", "alpha").limit(5)
    found := try q.all(ctx)
    try items.remove(ctx, "a1")
    try items.remove(ctx, "a2")

    bk := tako.bucket("w6b4c_bk")
    try bk.put(ctx, "hello.txt", "world", "text/plain")
    bl := try bk.get(ctx, "hello.txt")
    su := try bk.signed_url(ctx, "hello.txt", "GET", 60, "")
    try bk.remove(ctx, "hello.txt")

    c := tako.cache[str]("w6b4c_cache", 60)
    try c.set(ctx, "k1", "v1", 60)
    raw_cv := c.get(ctx, "k1")
    cv: str = raw_cv or "missing"
    try c.remove(ctx, "k1")

    lk := tako.lock("w6b4c_lock")
    try lk.with_lease(ctx, 10, || -> void! {})

    jq := tako.queue[Item]("w6b4c_q", tako.QueueOpts{})
    try jq.publish(ctx, Item{id: "q1", name: "job", score: 1}, 0)
    tp := tako.topic[Item]("w6b4c_t")
    try tp.publish(ctx, Item{id: "t1", name: "ev", score: 2})

    sec := tako.secret("API_KEY")
    sv := try sec.value()
    cnt := tako.counter("w6b4c_c")
    cnt.inc(ctx, 1)
    hist := tako.histogram("w6b4c_h")
    hist.observe(ctx, 1.5)

    mut s3 := tako.NewS3Service()
    try s3.CreateBucket("b1")
    etag := try s3.PutObject("b1", "k", "payload", "text/plain")
    obj := try s3.GetObject("b1", "k")

    mut sqs := tako.NewSQSService()
    qurl := try sqs.CreateQueue("q1", false)
    mid := try sqs.SendMessage(qurl, "hello", "", "")
    msgs := try sqs.ReceiveMessages(qurl, 1)

    hreq := tako.HttpReq{method: "GET", path: "/x", raw_query: "a=hi&b=true&i=42", body: "", ctx_id: ctx.id}
    rd := tako.redirect(302, "/next")
    hr := tako.json_res(201, "{}")

    println("u={} ent={}:{} bk={}:{} cache={} sec={} s3={}:{}:{} sqs={}:{}:{} req={}:{}:{} res={}:{}",
        u.id, got.name, found.length(),
        bl.data, !su.is_empty(), cv, sv,
        !etag.is_empty(), obj.Body, obj.ContentType,
        !mid.is_empty(), msgs.length(), msgs[0].Body,
        hreq.query_string("a"), hreq.query_bool("b"), hreq.query_i64("i"),
        hr.status, rd)
}
)CF");

        const std::filesystem::path bin_cpp = dir.path / "wave6b4c_cpp";
        const std::filesystem::path bin_c = dir.path / "wave6b4c_c";
        {
            BackendModeGuard g("cpp");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_cpp, false, kSan);
            require(r.has_value() && r->resolved_backend == "cpp",
                std::format("wave6b4c cpp build failed: {}", r ? "" : r.error()));
        }
        {
            BackendModeGuard g("c");
            auto r = cfire::build::build_native(cf_path, rt_dir, bin_c, false, kSan);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave6b4c c build failed: {}", r ? "" : r.error()));
        }
        int rc_cpp = 0, rc_c = 0;
        std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_cpp.string()) + " 2>&1", rc_cpp);
        std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_c.string()) + " 2>&1", rc_c);
        require(rc_cpp == 0, std::format("wave6b4c cpp run rc={}: {}", rc_cpp, out_cpp));
        require(rc_c == 0, std::format("wave6b4c c run rc={}: {}", rc_c, out_c));
        require(out_cpp == out_c, std::format("wave6b4c diff mismatch:\nCPP:\n{}\nC:\n{}", out_cpp, out_c));
        require(out_c.contains("u=alice ent=alpha:1 bk=world:true cache=v1 sec=s3cr3t s3=true:payload:text/plain sqs=true:1:hello req=hi:true:42 res=201:__tako_redirect:302:/next"),
            std::format("wave6b4c unexpected output: {}", out_c));
    }

    // 18. Phase 7 Wave 7A+7B: First-class `import c`, `build.CC` .cpp/.mm bridges, and `import cpp` opt-in
    {
        ScopedTempDir dir("phase7_wave7ab_ffi");
#if defined(_WIN32)
        constexpr bool kSan = false;
#else
        constexpr bool kSan = true;
#endif
        // 18a: Pure C header via `import c` (unaliased + aliased) with differential parity vs --backend=cpp
        auto c_hdr = dir.file("c_math.h", R"H(#pragma once
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
#define C_MAGIC 42
static inline int32_t add_i32(int32_t a, int32_t b) { return a + b; }
static inline int32_t greet_len(const char* s) { return s ? (int32_t)strlen(s) : 0; }
static inline int32_t sum_bytes(const uint8_t* p, int64_t n) {
    int32_t acc = 0;
    for (int64_t i = 0; i < n; ++i) acc += (int32_t)p[i];
    return acc;
}
static inline void write_out(int32_t* out, int32_t v) { if (out) *out = v * 2; }
static inline const char* greeting(void) { return "hello-c11"; }
#ifdef __cplusplus
}
#endif
)H");
        (void)c_hdr;
        auto cf_18a = dir.file("wave7a_import_c.cf", R"CF(package main

import c "c_math.h"
import c "c_math.h" as cm

fn main() {
    s := "cfire"
    sv := s[0..3]
    vlen := cm.greet_len(sv)
    buf := [byte(10), byte(20), byte(30)]
    mut out: i32 = 0
    cm.write_out(mut out, i32(7))
    println("add={} magic={} len={} vlen={} sum={} out={} greet={}",
        c.add_i32(i32(19), i32(23)), i32(c.C_MAGIC),
        cm.greet_len(s), vlen,
        cm.sum_bytes(buf, buf.length()), out, str(cm.greeting()))
}
)CF");
        auto bin_18a_c = dir.path / "wave7a_c";
        auto bin_18a_cpp = dir.path / "wave7a_cpp";
        {
            BackendModeGuard g("auto");
            auto r = cfire::build::build_native(cf_18a, rt_dir, bin_18a_c, false, kSan);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave7a import c auto must pick Flat-C11 PureBackend: {}", r ? r->resolved_backend : r.error()));
        }
        {
            BackendModeGuard g("cpp");
            auto r = cfire::build::build_native(cf_18a, rt_dir, bin_18a_cpp, false, kSan);
            require(r.has_value() && r->resolved_backend == "cpp",
                std::format("wave7a import c cpp build failed: {}", r ? "" : r.error()));
        }
        int rc_c = 0, rc_cpp = 0;
        std::string out_c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_18a_c.string()) + " 2>&1", rc_c);
        std::string out_cpp = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_18a_cpp.string()) + " 2>&1", rc_cpp);
        require(rc_c == 0 && rc_cpp == 0, std::format("wave7a run failed c={} ({}) cpp={} ({})", rc_c, out_c, rc_cpp, out_cpp));
        require(out_c == out_cpp, std::format("wave7a diff mismatch:\nCPP:\n{}\nC:\n{}", out_cpp, out_c));
        require(out_c.contains("add=42 magic=42 len=5 vlen=3 sum=60 out=14 greet=hello-c11"),
            std::format("wave7a unexpected output: {}", out_c));

        // 18b: build.CC C++ bridge (.cpp) -> extern "C" header -> import c (Flat-C11 + standalone CMake eject)
        auto bdir = dir.subpath("cpp_bridge_app");
        auto dep_dir = bdir / "c_deps" / "cppbridge";
        std::filesystem::create_directories(dep_dir);
        dir.file("cpp_bridge_app/c_deps/cppbridge/cpp_bridge.h", R"H(#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void* acc_new(void);
void acc_push(void* h, int32_t v);
int32_t acc_sum(void* h);
void acc_free(void* h);
#ifdef __cplusplus
}
#endif
)H");
        dir.file("cpp_bridge_app/c_deps/cppbridge/cpp_bridge.cpp", R"CPP(#include "cpp_bridge.h"
#include <numeric>
#include <vector>
struct Accumulator { std::vector<int32_t> vals; };
extern "C" {
void* acc_new(void) { return new Accumulator(); }
void acc_push(void* h, int32_t v) { static_cast<Accumulator*>(h)->vals.push_back(v); }
int32_t acc_sum(void* h) {
    auto* a = static_cast<Accumulator*>(h);
    return std::accumulate(a->vals.begin(), a->vals.end(), int32_t(0));
}
void acc_free(void* h) { delete static_cast<Accumulator*>(h); }
}
)CPP");
        dir.file("cpp_bridge_app/build.cf", R"CF(package build
import "core:build"

cpp_bridge := build.CC{
    dir: "./c_deps/cppbridge",
    sources: ["cpp_bridge.cpp"],
    includes: ["."],
}

app := build.Executable{
    name: "cpp-bridge-demo",
    entry: "main.cf",
    deps: [cpp_bridge],
}
)CF");
        auto cf_18b = dir.file("cpp_bridge_app/main.cf", R"CF(package main
import c "cpp_bridge.h" as acc

fn main() {
    h := acc.acc_new()
    defer acc.acc_free(h)
    acc.acc_push(h, i32(10))
    acc.acc_push(h, i32(32))
    println("acc_sum={}", acc.acc_sum(h))
}
)CF");
        auto bin_18b = dir.path / "wave7b_cpp_bridge";
        {
            BackendModeGuard g("auto");
            auto r = cfire::build::build_native(cf_18b, rt_dir, bin_18b, false, kSan);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave7b cpp bridge auto must pick Flat-C11: {}", r ? r->resolved_backend : r.error()));
        }
        int rc_18b = 0;
        std::string out_18b = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_18b.string()) + " 2>&1", rc_18b);
        require(rc_18b == 0 && out_18b.contains("acc_sum=42"),
            std::format("wave7b cpp bridge output rc={}: {}", rc_18b, out_18b));
        {
            BackendModeGuard g("auto");
            auto ej_dir = dir.subpath("wave7b_eject");
            auto ej = cfire::build::eject_cmake(cf_18b, rt_dir, ej_dir);
            require(ej.has_value() && *ej == "c",
                std::format("wave7b eject must select C11: {}", ej ? *ej : ej.error()));
            require(std::filesystem::exists(ej_dir / "main.c"), "wave7b eject writes main.c");
            require(std::filesystem::exists(ej_dir / "vendor" / "cpp_bridge" / "cpp_bridge.cpp"),
                "wave7b eject copies vendor/cpp_bridge/cpp_bridge.cpp");
            int cmake_check = 0;
            (void)cfire::bridge::run_command_capture("which cmake", cmake_check);
            if (cmake_check == 0) {
                int brc = 0;
                std::string cmd = std::format("cmake -S \"{}\" -B \"{}/build\" && cmake --build \"{}/build\" && \"{}/build/app\"",
                    ej_dir.string(), ej_dir.string(), ej_dir.string(), ej_dir.string());
                std::string bout = cfire::bridge::run_command_capture(cmd, brc);
                require(brc == 0 && bout.contains("acc_sum=42"),
                    std::format("wave7b ejected C11 + CppBridge build/run failed (rc={}): {}", brc, bout));
            }
        }

#if defined(__APPLE__)
        // 18c: build.CC Objective-C++ (.mm) bridge -> extern "C" header -> import c (Flat-C11)
        auto mdir = dir.subpath("apple_bridge_app");
        auto mdep = mdir / "c_deps" / "applebridge";
        std::filesystem::create_directories(mdep);
        dir.file("apple_bridge_app/c_deps/applebridge/apple_bridge.h", R"H(#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int32_t ns_upper_len(const char* s);
#ifdef __cplusplus
}
#endif
)H");
        dir.file("apple_bridge_app/c_deps/applebridge/apple_bridge.mm", R"OBJCXX(#include "apple_bridge.h"
#import <Foundation/Foundation.h>
extern "C" int32_t ns_upper_len(const char* s) {
    if (!s) return 0;
    @autoreleasepool {
        NSString* ns = [[NSString stringWithUTF8String:s] uppercaseString];
        return (int32_t)[ns length];
    }
}
)OBJCXX");
        dir.file("apple_bridge_app/build.cf", R"CF(package build
import "core:build"

apple_bridge := build.CC{
    dir: "./c_deps/applebridge",
    sources: ["apple_bridge.mm"],
    includes: ["."],
}

app := build.Executable{
    name: "apple-bridge-demo",
    entry: "main.cf",
    deps: [apple_bridge],
    frameworks: ["Foundation"],
}
)CF");
        auto cf_18c = dir.file("apple_bridge_app/main.cf", R"CF(package main
import c "apple_bridge.h" as macbr

fn main() {
    println("ns_len={}", macbr.ns_upper_len("cfire"))
}
)CF");
        auto bin_18c = dir.path / "wave7b_mm_bridge";
        {
            BackendModeGuard g("auto");
            auto r = cfire::build::build_native(cf_18c, rt_dir, bin_18c, false, kSan);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("wave7b mm bridge auto must pick Flat-C11: {}", r ? r->resolved_backend : r.error()));
        }
        int rc_18c = 0;
        std::string out_18c = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_18c.string()) + " 2>&1", rc_18c);
        require(rc_18c == 0 && out_18c.contains("ns_len=5"),
            std::format("wave7b mm bridge output rc={}: {}", rc_18c, out_18c));
#endif

        // 18d: explicit `import cpp` routes to --backend=cpp under --backend=auto
        auto cf_18d = dir.file("wave7a_import_cpp.cf", R"CF(package main
import cpp "<vector>"
fn main() {
    _ = cpp.std_vector_dummy
}
)CF");
        auto cf_18d_ok = dir.file("wave7a_import_cpp_ok.cf", R"CF(package main
import cpp "<vector>"
fn main() {
    println("cpp-opt-in")
}
)CF");
        (void)cf_18d;
        auto bin_18d = dir.path / "wave7a_cpp_opt_in";
        {
            BackendModeGuard g("auto");
            auto r = cfire::build::build_native(cf_18d_ok, rt_dir, bin_18d, false, false);
            require(r.has_value() && r->resolved_backend == "cpp",
                std::format("wave7a import cpp must route to C++23: {}", r ? r->resolved_backend : r.error()));
        }

        // Regression: reading .length() on a struct's Vec field in Flat-C11 must not deep-clone the Vec
        auto cf_no_clone = dir.file("no_clone_field_len.cf", R"CF(package main

type Img struct {
    pixels: []u8,
}

fn (self: Img) pixel_count() -> i64 {
    return self.pixels.length()
}

fn read_slice_len(xs: []u8) -> i64 {
    return xs.length()
}

fn call_slice_len(img: Img) -> i64 {
    return read_slice_len(img.pixels)
}

fn main() {
    mut px: []u8 = []
    px.push(1)
    px.push(2)
    px.push(3)
    img := Img{ pixels: px }
    println("len={} call={}", img.pixel_count(), call_slice_len(img))
}
)CF");
        auto bin_no_clone = dir.path / "no_clone_field_len";
        {
            BackendModeGuard g("c");
            auto r = cfire::build::build_native(cf_no_clone, rt_dir, bin_no_clone, false, false);
            require(r.has_value() && r->resolved_backend == "c",
                std::format("no_clone_field_len build failed: {}", r ? r->resolved_backend : r.error()));
        }
        bool checked_c = false;
        auto gen_dir = dir.path / ".cfire" / "gen";
        if (std::filesystem::exists(gen_dir)) {
            for (const auto& ent : std::filesystem::recursive_directory_iterator(gen_dir)) {
                if (ent.is_regular_file() && ent.path().extension() == ".c") {
                    std::ifstream ifs(ent.path());
                    std::string csrc((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                    if (csrc.contains("pixel_count")) {
                        checked_c = true;
                        auto pos = csrc.find("pixel_count(");
                        if (pos != std::string::npos) {
                            auto fn_end = csrc.find("\n}\n", pos);
                            std::string body = csrc.substr(pos, fn_end == std::string::npos ? 1024 : fn_end - pos);
                            require(!body.contains("cfire_clone_"),
                                std::format("pixel_count must not deep-clone field Vec on .length():\n{}", body));
                        }
                    }
                }
            }
        }
        require(checked_c, "no_clone_field_len must inspect generated C file containing pixel_count");
        int rc_nc = 0;
        std::string out_nc = cfire::bridge::run_command_capture(cfire::bridge::shell_quote(bin_no_clone.string()) + " 2>&1", rc_nc);
        require(rc_nc == 0 && out_nc.contains("len=3 call=3"),
            std::format("no_clone_field_len output rc={}: {}", rc_nc, out_nc));
    }

    std::println("--- PASS: test_mir_c11_backend_wave7_tako_ffi");
}
