#pragma once
// src/verify/verify_cache.hpp — Content-addressed proof cache in .cfire/verify-cache/ (CF-296)

#include "verify_types.hpp"
#include "../build/cache_paths.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::verify {

struct CachedVerifyEntry {
    Verdict verdict = Verdict::Unknown;
    double elapsed_ms = 0.0;
    std::string reason{};
    std::vector<CounterexampleBinding> counterexample{};
};

[[nodiscard]] inline auto compute_verify_cache_key(
    std::string_view smt2_query,
    std::string_view solver_version,
    IntModel model,
    int timeout_ms
) -> std::string {
    std::string payload = std::format("v1|{}|{}|{}|{}",
        solver_version, int_model_name(model), timeout_ms, smt2_query);
    return cfire::build::sha256_hex(payload);
}

[[nodiscard]] inline auto lookup_verify_cache(
    const std::filesystem::path& cache_dir,
    const std::string& key
) -> std::optional<CachedVerifyEntry> {
    if (cache_dir.empty() || key.empty()) return std::nullopt;
    std::error_code ec;
    auto p = cache_dir / (key + ".cache");
    if (!std::filesystem::exists(p, ec)) return std::nullopt;
    std::ifstream ifs(p);
    if (!ifs) return std::nullopt;
    CachedVerifyEntry entry;
    std::string line;
    bool has_verdict = false;
    while (std::getline(ifs, line)) {
        if (line.starts_with("verdict=")) {
            std::string_view v = std::string_view(line).substr(8);
            if (v == "PROVEN") entry.verdict = Verdict::Proven;
            else if (v == "COUNTEREXAMPLE") entry.verdict = Verdict::Counterexample;
            else entry.verdict = Verdict::Unknown;
            has_verdict = true;
        } else if (line.starts_with("elapsed_ms=")) {
            try { entry.elapsed_ms = std::stod(line.substr(11)); } catch (...) {}
        } else if (line.starts_with("reason=")) {
            entry.reason = line.substr(7);
        } else if (line.starts_with("ce=")) {
            std::string_view kv = std::string_view(line).substr(3);
            if (auto eq = kv.find('='); eq != std::string_view::npos) {
                entry.counterexample.push_back({std::string(kv.substr(0, eq)), std::string(kv.substr(eq + 1))});
            }
        }
    }
    return has_verdict ? std::optional<CachedVerifyEntry>(entry) : std::nullopt;
}

inline void store_verify_cache(
    const std::filesystem::path& cache_dir,
    const std::string& key,
    const ClauseResult& cr
) {
    if (cache_dir.empty() || key.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(cache_dir, ec);
    if (ec) return;
    auto p = cache_dir / (key + ".cache");
    std::ofstream ofs(p, std::ios::trunc);
    if (!ofs) return;
    ofs << "verdict=" << verdict_name(cr.verdict) << "\n";
    ofs << "elapsed_ms=" << cr.elapsed_ms << "\n";
    if (!cr.reason.empty()) ofs << "reason=" << cr.reason << "\n";
    for (const auto& b : cr.counterexample) {
        ofs << "ce=" << b.name << "=" << b.value << "\n";
    }
}

} // namespace cfire::verify
