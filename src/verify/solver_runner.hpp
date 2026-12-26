#pragma once
// src/verify/solver_runner.hpp — External Z3/cvc5 runner & counterexample model decoder (CF-295)

#include "verify_types.hpp"
#include "../clang_bridge.hpp"
#include "detail/cfire_cache_paths.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cfire::verify {

struct SolverInfo {
    std::string kind{};    // "z3" or "cvc5"
    std::filesystem::path path{};
    std::string version{};
};

[[nodiscard]] inline auto find_smt_solver(std::string_view preferred = "auto") -> std::optional<SolverInfo> {
    auto try_bin = [](const std::filesystem::path& p, std::string_view kind) -> std::optional<SolverInfo> {
        std::error_code ec;
        if (!std::filesystem::exists(p, ec) || std::filesystem::is_directory(p, ec)) return std::nullopt;
        int rc = 0;
        std::string ver = cfire::bridge::run_command_capture(std::format("\"{}\" --version", p.string()), rc, true);
        if (rc != 0) return std::nullopt;
        if (auto nl = ver.find('\n'); nl != std::string::npos) ver.resize(nl);
        while (!ver.empty() && (ver.back() == '\r' || ver.back() == ' ')) ver.pop_back();
        return SolverInfo{std::string(kind), p, std::move(ver)};
    };

    auto search_kind = [&](std::string_view kind) -> std::optional<SolverInfo> {
        if (const char* path_env = std::getenv("PATH")) {
            std::string_view pv(path_env);
            std::size_t pos = 0;
#if defined(_WIN32)
            constexpr char sep = ';';
            std::string fname = std::string(kind) + ".exe";
#else
            constexpr char sep = ':';
            std::string fname(kind);
#endif
            while (pos <= pv.size()) {
                std::size_t next = pv.find(sep, pos);
                std::string_view dir = (next == std::string_view::npos) ? pv.substr(pos) : pv.substr(pos, next - pos);
                if (!dir.empty()) {
                    if (auto found = try_bin(std::filesystem::path(dir) / fname, kind)) return found;
                }
                if (next == std::string_view::npos) break;
                pos = next + 1;
            }
        }
#if !defined(_WIN32)
        for (std::string_view d : {"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin"}) {
            if (auto found = try_bin(std::filesystem::path(d) / kind, kind)) return found;
        }
#endif
        return std::nullopt;
    };

    if (preferred == "z3") return search_kind("z3");
    if (preferred == "cvc5") return search_kind("cvc5");
    if (auto z = search_kind("z3")) return z;
    return search_kind("cvc5");
}

[[nodiscard]] inline auto run_smt_solver(
    const SolverInfo& solver,
    std::string_view smt2,
    int timeout_ms
) -> SolverRunResult {
    SolverRunResult res;
    cfire::detail::SecureTempDir tdir("cfire_verify");
    if (!tdir.ok()) {
        res.status = "error";
        res.error = "could not create temporary directory for SMT query";
        return res;
    }
    auto qpath = tdir.path() / "query.smt2";
    {
        std::ofstream ofs(qpath, std::ios::binary | std::ios::trunc);
        ofs.write(smt2.data(), static_cast<std::streamsize>(smt2.size()));
    }
    std::string cmd;
    if (solver.kind == "cvc5") {
        cmd = std::format("\"{}\" --produce-models --tlimit={} \"{}\"", solver.path.string(), std::max(100, timeout_ms), qpath.string());
    } else {
        int timeout_sec = std::max(1, (timeout_ms + 999) / 1000);
        cmd = std::format("\"{}\" -T:{} \"{}\"", solver.path.string(), timeout_sec, qpath.string());
    }
    auto t0 = std::chrono::steady_clock::now();
    int rc = 0;
    std::string out = cfire::bridge::run_command_capture(cmd, rc, true);
    auto t1 = std::chrono::steady_clock::now();
    res.elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    res.raw_output = out;

    // Parse first meaningful status token
    std::istringstream iss(out);
    std::string line;
    while (std::getline(iss, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.empty()) continue;
        if (line == "unsat" || line == "sat" || line == "unknown" || line == "timeout") {
            res.status = line;
            return res;
        }
    }
    res.status = (rc == 0) ? "unknown" : "error";
    if (res.status == "error") res.error = out;
    return res;
}

[[nodiscard]] inline auto decode_smt_scalar_value(std::string_view raw, IntModel /*model*/) -> std::string {
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t' || raw.front() == '\n' || raw.front() == '\r')) raw.remove_prefix(1);
    while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t' || raw.back() == '\n' || raw.back() == '\r')) raw.remove_suffix(1);
    if (raw == "true" || raw == "false") return std::string(raw);
    if (raw.starts_with("(- ") && raw.ends_with(")")) {
        auto inner = raw.substr(3, raw.size() - 4);
        while (!inner.empty() && inner.front() == ' ') inner.remove_prefix(1);
        return "-" + std::string(inner);
    }
    if (raw.starts_with("#x")) {
        try {
            std::uint64_t uv = std::stoull(std::string(raw.substr(2)), nullptr, 16);
            return std::to_string(static_cast<std::int64_t>(uv));
        } catch (...) {
            return std::string(raw);
        }
    }
    if (raw.starts_with("#b")) {
        std::uint64_t uv = 0;
        for (char c : raw.substr(2)) {
            if (c == '0' || c == '1') uv = (uv << 1) | static_cast<std::uint64_t>(c - '0');
        }
        return std::to_string(static_cast<std::int64_t>(uv));
    }
    if (raw.starts_with("(_ bv")) {
        auto rest = raw.substr(5);
        auto sp = rest.find(' ');
        if (sp != std::string_view::npos) return std::string(rest.substr(0, sp));
    }
    return std::string(raw);
}

[[nodiscard]] inline auto decode_smt_model(
    std::string_view raw_output,
    const std::vector<std::pair<std::string, std::string>>& sym_map,
    IntModel model
) -> std::vector<CounterexampleBinding> {
    std::unordered_map<std::string, std::string> lookup;
    for (const auto& [smt_n, disp_n] : sym_map) lookup[smt_n] = disp_n;

    std::vector<CounterexampleBinding> out;
    std::size_t pos = 0;
    const std::string_view needle = "(define-fun ";
    while ((pos = raw_output.find(needle, pos)) != std::string_view::npos) {
        pos += needle.size();
        std::size_t name_end = raw_output.find_first_of(" \t\r\n(", pos);
        if (name_end == std::string_view::npos) break;
        std::string smt_name(raw_output.substr(pos, name_end - pos));
        pos = name_end;

        // Skip parameter list `()`
        std::size_t lp = raw_output.find('(', pos);
        if (lp == std::string_view::npos) break;
        std::size_t rp = raw_output.find(')', lp);
        if (rp == std::string_view::npos) break;
        pos = rp + 1;
        while (pos < raw_output.size() && (raw_output[pos] == ' ' || raw_output[pos] == '\t' || raw_output[pos] == '\n' || raw_output[pos] == '\r')) ++pos;

        // Skip sort (atom or balanced parens)
        if (pos < raw_output.size() && raw_output[pos] == '(') {
            int depth = 0;
            while (pos < raw_output.size()) {
                if (raw_output[pos] == '(') ++depth;
                else if (raw_output[pos] == ')') { if (--depth == 0) { ++pos; break; } }
                ++pos;
            }
        } else {
            std::size_t sort_end = raw_output.find_first_of(" \t\r\n", pos);
            if (sort_end == std::string_view::npos) break;
            pos = sort_end;
        }
        while (pos < raw_output.size() && (raw_output[pos] == ' ' || raw_output[pos] == '\t' || raw_output[pos] == '\n' || raw_output[pos] == '\r')) ++pos;

        // Parse value expression up to the closing ')' of define-fun
        std::size_t val_start = pos;
        int depth = 1;
        while (pos < raw_output.size() && depth > 0) {
            if (raw_output[pos] == '(') ++depth;
            else if (raw_output[pos] == ')') --depth;
            if (depth > 0) ++pos;
        }
        std::string_view val_raw = raw_output.substr(val_start, pos - val_start);
        if (pos < raw_output.size()) ++pos;

        if (auto it = lookup.find(smt_name); it != lookup.end()) {
            out.push_back(CounterexampleBinding{it->second, decode_smt_scalar_value(val_raw, model)});
        }
    }
    return out;
}

} // namespace cfire::verify
