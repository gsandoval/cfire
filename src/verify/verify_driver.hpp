#pragma once
// src/verify/verify_driver.hpp — Driver, report formatting, and CLI entrypoint for `cfire verify` (CF-297)

#include "verify_types.hpp"
#include "../ir/ir.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace cfire::verify {

[[nodiscard]] auto verify_ir_program(
    const ir::IrProgram& prog,
    const VerifyOptions& opts
) -> VerifyReport;

[[nodiscard]] auto verify_checked_file(
    const frontend::CheckedFile& cf,
    const VerifyOptions& opts
) -> VerifyReport;

[[nodiscard]] auto verify_path(
    const std::filesystem::path& target,
    const std::filesystem::path& runtime_dir,
    const VerifyOptions& opts
) -> VerifyReport;

[[nodiscard]] auto verify_source(
    std::string_view filename,
    std::string_view code,
    const std::filesystem::path& runtime_dir,
    const VerifyOptions& opts
) -> VerifyReport;

[[nodiscard]] auto format_verify_report_text(const VerifyReport& report) -> std::string;
[[nodiscard]] auto format_verify_report_json(const VerifyReport& report) -> std::string;

} // namespace cfire::verify

namespace cfire::cli {

auto run_verify_command(int argc, char** argv, const std::filesystem::path& runtime_dir) -> int;

} // namespace cfire::cli
