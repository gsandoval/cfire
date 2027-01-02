// Parse + Sema + Typed HIR/MIR Lowering + Verifier + C++23 / C11 / LLVM IR Emission fuzzer.
#include "../../src/sema.hpp"
#include "../../src/ir/lower.hpp"
#include "../../src/ir/verify.hpp"
#include "../../src/ir/mir_lower.hpp"
#include "../../src/ir/mir_verify.hpp"
#include "../../src/codegen.hpp"
#include "../../src/codegen/c11_emitter.hpp"
#include "../../src/codegen/llvm_emitter.hpp"
#include "../../src/build/manifest.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size == 0 || size > 64 * 1024) return 0;
    std::string_view src(reinterpret_cast<const char*>(data), size);
    auto ast = cfire::frontend::parse_source("fuzz.cf", src);
    if (!ast) return 0;
    auto checked = cfire::frontend::analyze(std::move(*ast));
    if (!checked || !checked->errors.empty()) return 0;
    // Standalone fuzz_lower does not run package_loader, so unloaded relative imports
    // leave imported package symbols opaque (cfire check rejects them with UNRESOLVED-PACKAGE).
    for (const auto& imp : checked->ast.imports) {
        if (!imp.is_foreign() &&
            (imp.path.starts_with("./") || imp.path.starts_with("../") || imp.path.ends_with(".cf"))) {
            return 0;
        }
    }
    auto prog = cfire::ir::lower_to_ir(*checked, !checked->ast.tests.empty());
    auto verrs = cfire::ir::verify_ir(prog);
    if (verrs.empty()) {
        auto mir = cfire::ir::lower_mir_3a(prog);
        verrs = cfire::ir::verify_mir_3a(mir);
        if (verrs.empty()) {
            cfire::ir::lower_mir_3b(mir, prog);
            verrs = cfire::ir::verify_mir_3b(mir);
        }
        if (verrs.empty()) {
            cfire::ir::lower_mir_3c(mir, prog);
            verrs = cfire::ir::verify_mir_3c(mir);
        }
        if (verrs.empty()) {
            prog.mir = std::make_shared<cfire::ir::MirProgram>(std::move(mir));
        }
    }
    if (!verrs.empty()) {
        const bool strict_ir = std::getenv("CFIRE_FUZZ_STRICT_IR") != nullptr;
        const std::string& msg = verrs[0].message;
        const bool structural_bug =
            msg.contains("unlowered '_'") ||
            msg.contains("duplicate local binding") ||
            msg.contains("IrOwnCopy") ||
            msg.contains("missing resolved cpp_symbol") ||
            msg.contains("missing method_name") ||
            msg.contains("missing enum/variant") ||
            msg.contains("MIR invariant violation");
        if (strict_ir || structural_bug) {
            std::fprintf(stderr, "fuzz_lower IR/MIR verifier violation (%d:%d): %s\n",
                verrs[0].line, verrs[0].col, msg.c_str());
            std::abort();
        }
        return 0;
    }
    auto cpp = cfire::frontend::emit_cpp(prog);
    (void)cpp;
    if (prog.mir) {
        cfire::build::BuildPlan fuzz_plan{};
        if (cfire::codegen::check_c11_eligibility(prog, *prog.mir, fuzz_plan).eligible) {
            auto c11 = cfire::codegen::emit_c11(prog, *prog.mir, fuzz_plan);
            (void)c11;
        }
        if (cfire::codegen::check_llvm_eligibility(prog, *prog.mir, fuzz_plan).eligible) {
            auto ll = cfire::codegen::emit_llvm_ir(prog, *prog.mir, fuzz_plan);
            (void)ll;
        }
    }
    return 0;
}
