#pragma once
// tests/unit/test_phase5_mir_c11.hpp — Phase 5 Stage 3C MIR, Layout ABI & C11 PureBackend Tests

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

} // namespace phase5_test_detail

void test_phase5_mir_c11(const std::filesystem::path& rt_dir) {
    std::println("=== RUN   test_phase5_mir_c11");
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
        auto hb_cf = dir.file("with_collections.cf", R"CF(package main
import "core:collections" as c
fn main() {
    mut s := make(c.Set[i64])
    s.insert(1)
    println("{}", s.length())
}
)CF");

        {
            BackendModeGuard g("auto");
            auto b_pure = cfire::build::build_native(pure_cf, rt_dir, dir.path / "pure_auto");
            require(b_pure.has_value() && b_pure->resolved_backend == "c",
                std::format("--backend=auto should route pure .cf to 'c': {}", b_pure ? b_pure->resolved_backend : b_pure.error()));

            auto b_cpp = cfire::build::build_native(cpp_cf, rt_dir, dir.path / "cpp_auto");
            require(b_cpp.has_value() && b_cpp->resolved_backend == "cpp",
                "--backend=auto should route import cpp to 'cpp'");

            auto b_hb = cfire::build::build_native(hb_cf, rt_dir, dir.path / "hb_auto");
            require(b_hb.has_value() && b_hb->resolved_backend == "cpp",
                "--backend=auto should route core:collections to 'cpp'");
        }
        {
            BackendModeGuard g("c");
            auto b_cpp_rej = cfire::build::build_native(cpp_cf, rt_dir, dir.path / "cpp_c");
            require(!b_cpp_rej.has_value(), "--backend=c must reject import cpp");
            if (!b_cpp_rej) {
                require(b_cpp_rej.error().contains("cannot compile") || b_cpp_rej.error().contains("C++"),
                    std::format("unexpected --backend=c reject error: {}", b_cpp_rej.error()));
            }
            auto b_hb_rej = cfire::build::build_native(hb_cf, rt_dir, dir.path / "hb_c");
            require(!b_hb_rej.has_value(), "--backend=c must reject HeaderBacked core:collections");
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

    std::println("--- PASS: test_phase5_mir_c11");
}
