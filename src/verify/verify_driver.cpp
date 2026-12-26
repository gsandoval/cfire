// src/verify/verify_driver.cpp — Translation unit for Tier 2 `cfire verify` (CF-294..CF-297)

#include "verify_driver.hpp"
#include "smt_encoder.hpp"
#include "solver_runner.hpp"
#include "verify_cache.hpp"

#include "../buildsys.hpp"
#include "../ir/lower.hpp"
#include "detail/cfire_cache_paths.hpp"

#if defined(CFIRE_SPLIT_TUS)
namespace cfire::build {
auto load_checked_file_for_verify(
    const std::filesystem::path& cf_file,
    const std::filesystem::path& runtime_dir
) -> std::expected<frontend::CheckedFile, std::string>;
} // namespace cfire::build
#endif

#include <filesystem>
#include <format>
#include <fstream>
#if __has_include(<print>)
#include <print>
#endif
#include <sstream>
#include <string>
#include <string_view>

namespace cfire::verify {

namespace {

[[nodiscard]] auto json_esc(std::string_view s) -> std::string {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    return out;
}

} // namespace

auto verify_ir_program(const ir::IrProgram& prog, const VerifyOptions& opts) -> VerifyReport {
    VerifyReport report;
    auto vcs = encode_program_vcs(prog, opts);

    std::optional<SolverInfo> solver;
    if (opts.mock_solver) {
        report.solver_name = "mock";
        report.solver_version = opts.mock_solver_version.empty() ? "mock-1.0" : opts.mock_solver_version;
    } else {
        solver = find_smt_solver(opts.solver);
        if (!solver) {
            report.error = std::format(
                "no SMT solver found (searched for '{}'); install z3 (e.g. 'brew install z3' or 'apt install z3') or cvc5 to run 'cfire verify'",
                opts.solver);
            return report;
        }
        report.solver_name = solver->kind;
        report.solver_version = solver->version;
    }

    for (auto& vc : vcs) {
        ClauseResult cr;
        cr.fn_name = vc.fn_name;
        cr.file = vc.file;
        cr.line = vc.line;
        cr.kind = vc.kind;
        cr.expr_text = vc.expr_text;
        cr.model = vc.model;
        cr.smt2_query = vc.smt2_query;

        if (!vc.unsupported_reason.empty()) {
            cr.verdict = Verdict::Unknown;
            cr.reason = vc.unsupported_reason;
            ++report.unknown;
            report.results.push_back(std::move(cr));
            continue;
        }

        const std::string ckey = opts.no_cache
            ? std::string{}
            : compute_verify_cache_key(vc.smt2_query, report.solver_version, vc.model, opts.timeout_ms);
        if (!opts.no_cache && !opts.cache_dir.empty()) {
            if (auto hit = lookup_verify_cache(opts.cache_dir, ckey)) {
                cr.verdict = hit->verdict;
                cr.elapsed_ms = hit->elapsed_ms;
                cr.reason = hit->reason;
                cr.counterexample = hit->counterexample;
                cr.from_cache = true;
                ++report.cached;
                if (cr.verdict == Verdict::Proven) ++report.proven;
                else if (cr.verdict == Verdict::Counterexample) ++report.counterexamples;
                else ++report.unknown;
                report.results.push_back(std::move(cr));
                continue;
            }
        }

        SolverRunResult sres = opts.mock_solver
            ? opts.mock_solver(vc.smt2_query, opts.timeout_ms)
            : run_smt_solver(*solver, vc.smt2_query, opts.timeout_ms);
        cr.elapsed_ms = sres.elapsed_ms;

        if (sres.status == "unsat") {
            cr.verdict = Verdict::Proven;
            ++report.proven;
        } else if (sres.status == "sat") {
            cr.verdict = Verdict::Counterexample;
            cr.counterexample = decode_smt_model(sres.raw_output, vc.sym_map, vc.model);
            ++report.counterexamples;
        } else {
            cr.verdict = Verdict::Unknown;
            cr.reason = !sres.error.empty() ? sres.error : sres.status;
            ++report.unknown;
        }

        if (!opts.no_cache && !opts.cache_dir.empty()) {
            store_verify_cache(opts.cache_dir, ckey, cr);
        }
        report.results.push_back(std::move(cr));
    }

    return report;
}

auto verify_checked_file(const frontend::CheckedFile& cf, const VerifyOptions& opts) -> VerifyReport {
    auto ir_prog = cfire::ir::lower_to_ir(cf, false, "off", false);
    return verify_ir_program(ir_prog, opts);
}

auto verify_path(
    const std::filesystem::path& target,
    const std::filesystem::path& runtime_dir,
    const VerifyOptions& opts
) -> VerifyReport {
    std::error_code ec;
    std::filesystem::path cf_file = target;
    if (std::filesystem::is_directory(cf_file, ec)) {
        if (std::filesystem::exists(cf_file / "main.cf", ec)) cf_file = cf_file / "main.cf";
        else {
            VerifyReport r;
            r.error = std::format("no main.cf found in directory '{}'", target.string());
            return r;
        }
    }
    if (!std::filesystem::exists(cf_file, ec)) {
        VerifyReport r;
        r.error = std::format("file not found: '{}'", cf_file.string());
        return r;
    }

#if defined(CFIRE_SPLIT_TUS)
    auto prep = cfire::build::load_checked_file_for_verify(cf_file, runtime_dir);
    if (!prep) {
        VerifyReport r;
        r.error = prep.error();
        return r;
    }
    const frontend::CheckedFile& checked_ref = *prep;
#else
    auto prep = cfire::build::prepare_checked_build(
        cf_file, runtime_dir, false, false, "", "", "auto", "auto", false);
    if (!prep) {
        VerifyReport r;
        r.error = prep.error();
        return r;
    }
    const frontend::CheckedFile& checked_ref = prep->first;
#endif

    VerifyOptions eff_opts = opts;
    if (eff_opts.cache_dir.empty() && !eff_opts.no_cache) {
        eff_opts.cache_dir = cf_file.parent_path() / ".cfire" / "verify-cache";
    }
    return verify_checked_file(checked_ref, eff_opts);
}

auto verify_source(
    std::string_view filename,
    std::string_view code,
    const std::filesystem::path& runtime_dir,
    const VerifyOptions& opts
) -> VerifyReport {
    cfire::detail::SecureTempDir tmp("cfire_verify_src");
    if (!tmp.ok()) {
        VerifyReport r;
        r.error = "could not create temporary directory for verification";
        return r;
    }
    auto p = tmp.path() / std::filesystem::path(filename).filename();
    {
        std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
        ofs.write(code.data(), static_cast<std::streamsize>(code.size()));
    }
    VerifyOptions eff_opts = opts;
    eff_opts.no_cache = true;
    return verify_path(p, runtime_dir, eff_opts);
}

auto format_verify_report_text(const VerifyReport& report) -> std::string {
    std::ostringstream ss;
    if (!report.error.empty()) {
        ss << "error: " << report.error << "\n";
        return ss.str();
    }
    for (const auto& cr : report.results) {
        std::string fname = cr.file.empty() ? "<unknown>" : std::filesystem::path(cr.file).filename().string();
        ss << std::format("{:<14} [{}] {} ({}:{}) {}: {}{}\n",
            verdict_name(cr.verdict),
            int_model_name(cr.model),
            cr.fn_name,
            fname,
            cr.line,
            cr.kind,
            cr.expr_text,
            cr.from_cache ? " (cached)" : std::format(" ({:.1f} ms)", cr.elapsed_ms));
        if (cr.verdict == Verdict::Counterexample && !cr.counterexample.empty()) {
            ss << "  counterexample:";
            for (const auto& b : cr.counterexample) {
                ss << " " << b.name << "=" << b.value;
            }
            ss << "\n";
        }
        if (cr.verdict == Verdict::Unknown && !cr.reason.empty()) {
            ss << "  reason: " << cr.reason << "\n";
        }
    }
    ss << std::format("\nSummary ({}): {} proven, {} counterexample(s), {} unknown ({} cached)\n",
        report.solver_name.empty() ? "none" : report.solver_name,
        report.proven, report.counterexamples, report.unknown, report.cached);
    return ss.str();
}

auto format_verify_report_json(const VerifyReport& report) -> std::string {
    std::ostringstream ss;
    ss << "{";
    ss << std::format("\"solver\":\"{}\",\"solver_version\":\"{}\",",
        json_esc(report.solver_name), json_esc(report.solver_version));
    ss << std::format("\"proven\":{},\"counterexamples\":{},\"unknown\":{},\"cached\":{},",
        report.proven, report.counterexamples, report.unknown, report.cached);
    ss << std::format("\"error\":\"{}\",\"results\":[", json_esc(report.error));
    for (std::size_t i = 0; i < report.results.size(); ++i) {
        if (i > 0) ss << ",";
        const auto& cr = report.results[i];
        ss << std::format(
            "{{\"fn\":\"{}\",\"file\":\"{}\",\"line\":{},\"kind\":\"{}\",\"expr\":\"{}\","
            "\"verdict\":\"{}\",\"model\":\"{}\",\"elapsed_ms\":{:.2f},\"cached\":{},\"reason\":\"{}\",\"counterexample\":[",
            json_esc(cr.fn_name), json_esc(cr.file), cr.line, json_esc(cr.kind),
            json_esc(cr.expr_text), verdict_name(cr.verdict), int_model_name(cr.model),
            cr.elapsed_ms, cr.from_cache ? "true" : "false", json_esc(cr.reason));
        for (std::size_t j = 0; j < cr.counterexample.size(); ++j) {
            if (j > 0) ss << ",";
            ss << std::format("{{\"name\":\"{}\",\"value\":\"{}\"}}",
                json_esc(cr.counterexample[j].name), json_esc(cr.counterexample[j].value));
        }
        ss << "]}";
    }
    ss << "]}\n";
    return ss.str();
}

} // namespace cfire::verify

namespace cfire::cli {

auto run_verify_command(int argc, char** argv, const std::filesystem::path& runtime_dir) -> int {
    cfire::verify::VerifyOptions opts;
    std::filesystem::path target = ".";

    for (int i = 2; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--bv") {
            opts.force_bv = true;
        } else if (arg == "--json") {
            opts.json_mode = true;
        } else if (arg == "--no-cache") {
            opts.no_cache = true;
        } else if (arg.starts_with("--solver=")) {
            opts.solver = std::string(arg.substr(9));
        } else if (arg == "--solver" && i + 1 < argc) {
            opts.solver = argv[++i];
        } else if (arg.starts_with("--timeout-ms=")) {
            try { opts.timeout_ms = std::stoi(std::string(arg.substr(13))); } catch (...) {}
        } else if (arg == "--timeout-ms" && i + 1 < argc) {
            try { opts.timeout_ms = std::stoi(argv[++i]); } catch (...) {}
        } else if (arg.starts_with("--filter=")) {
            opts.filter = std::string(arg.substr(9));
        } else if (arg == "--filter" && i + 1 < argc) {
            opts.filter = argv[++i];
        } else if (!arg.starts_with("-")) {
            target = std::filesystem::path(arg);
        } else {
            std::println(stderr, "error: unknown flag '{}' for 'cfire verify'", arg);
            return 2;
        }
    }

    auto report = cfire::verify::verify_path(target, runtime_dir, opts);
    if (opts.json_mode) {
        std::print("{}", cfire::verify::format_verify_report_json(report));
    } else {
        std::print("{}", cfire::verify::format_verify_report_text(report));
    }
    if (!report.error.empty() || report.counterexamples > 0) return 1;
    return 0;
}

} // namespace cfire::cli
