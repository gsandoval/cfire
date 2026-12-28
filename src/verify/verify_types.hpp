#pragma once
// src/verify/verify_types.hpp — Shared types for Tier 2 optional static SMT verification (CF-294..CF-298)

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::verify {

enum class IntModel {
    Algebra,
    BitVec64,
};

[[nodiscard]] inline auto int_model_name(IntModel m) noexcept -> std::string_view {
    return (m == IntModel::BitVec64) ? "BV64" : "Int";
}

enum class Verdict {
    Proven,
    Counterexample,
    Unknown,
};

[[nodiscard]] inline auto verdict_name(Verdict v) noexcept -> std::string_view {
    switch (v) {
        case Verdict::Proven: return "PROVEN";
        case Verdict::Counterexample: return "COUNTEREXAMPLE";
        case Verdict::Unknown: return "UNKNOWN";
    }
    return "UNKNOWN";
}

struct SolverRunResult {
    std::string status{};     // "unsat", "sat", "unknown", "timeout", "error"
    std::string raw_output{};
    std::string error{};
    double elapsed_ms = 0.0;
};

struct VerifyOptions {
    std::string solver = "auto"; // "auto", "z3", "cvc5"
    bool force_bv = false;
    int timeout_ms = 5000;
    bool no_cache = false;
    bool json_mode = false;
    std::string filter{};
    std::filesystem::path cache_dir{};
    std::function<SolverRunResult(std::string_view smt2, int timeout_ms)> mock_solver{};
    std::string mock_solver_version{};
};

struct CounterexampleBinding {
    std::string name{};
    std::string value{};
};

struct ClauseResult {
    std::string fn_name{};
    std::string file{};
    int line = 1;
    std::string kind{};      // "requires", "ensures", "invariant", "div-zero", "bounds", "cast-range", "overflow"
    std::string expr_text{};
    Verdict verdict = Verdict::Unknown;
    IntModel model = IntModel::Algebra;
    double elapsed_ms = 0.0;
    bool from_cache = false;
    std::string reason{};
    std::vector<CounterexampleBinding> counterexample{};
    std::string smt2_query{};
};

struct VerifyReport {
    std::vector<ClauseResult> results{};
    std::string solver_name{};
    std::string solver_version{};
    std::string error{};
    int proven = 0;
    int counterexamples = 0;
    int unknown = 0;
    int cached = 0;
};

} // namespace cfire::verify
