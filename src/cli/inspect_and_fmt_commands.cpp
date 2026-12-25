// src/cli/inspect_and_fmt_commands.cpp — Translation Unit for `fmt`, `outline`, and `inspect`

#define CFIRE_FMT_IMPL 1
#include "common_args.hpp"
#include "inspect_and_outline.hpp"
#include "dispatch.hpp"
#include "usage.hpp"
#include "../formatter.hpp"
#include "../build/symbolizer.hpp"
#include "../build/tasks.hpp"
#include "../build/deps.hpp"
#include "../frontend/display_path.hpp"
#include "../../runtime/detail/cfire_demangle.hpp"

#include <cctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#if __has_include(<print>)
#include <print>
#endif
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::cli {

namespace {

[[nodiscard]] inline auto is_itanium_ident_char(unsigned char c) noexcept -> bool {
    return std::isalnum(c) != 0 || c == '_' || c == '$';
}

[[nodiscard]] inline auto is_hex_digit(unsigned char c) noexcept -> bool {
    return std::isxdigit(c) != 0;
}

[[nodiscard]] inline auto demangle_tokens_in_text(std::string_view input) -> std::string {
    std::string out;
    out.reserve(input.size());
    std::size_t i = 0;
    while (i < input.size()) {
        bool at_boundary = (i == 0) || !is_itanium_ident_char(static_cast<unsigned char>(input[i - 1]));
        if (at_boundary) {
            std::size_t z_off = std::string_view::npos;
            if (input.substr(i).starts_with("__Z")) z_off = i;
            else if (input.substr(i).starts_with("_Z")) z_off = i;
            if (z_off != std::string_view::npos) {
                std::size_t j = z_off + (input[z_off + 1] == '_' ? 3 : 2);
                while (j < input.size() && is_itanium_ident_char(static_cast<unsigned char>(input[j]))) ++j;
                if (j > z_off + 3) {
                    std::string_view sym = input.substr(i, j - i);
                    std::string clean = cfire::detail::demangle::demangle_cfire_symbol_str(sym);
                    if (!clean.empty()) {
                        out.append(clean);
                        i = j;
                        continue;
                    }
                }
            }
        }
        out.push_back(input[i++]);
    }
    return out;
}

[[nodiscard]] inline auto run_demangle_subcommand(int argc, char** argv, const std::filesystem::path& runtime_dir) -> int {
    std::filesystem::path bin_path;
    std::filesystem::path project_root;
    std::uint64_t explicit_load_addr = 0;
    bool has_load_addr = false;
    std::vector<std::string> pos;

    for (int i = 2; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--bin" && i + 1 < argc) {
            bin_path = argv[++i];
        } else if (arg.starts_with("--bin=")) {
            bin_path = arg.substr(6);
        } else if (arg == "--load-addr" && i + 1 < argc) {
            explicit_load_addr = cfire::build::symbolizer_detail::parse_hex_u64(argv[++i]);
            has_load_addr = true;
        } else if (arg.starts_with("--load-addr=")) {
            explicit_load_addr = cfire::build::symbolizer_detail::parse_hex_u64(arg.substr(12));
            has_load_addr = true;
        } else if (arg == "--project-root" && i + 1 < argc) {
            project_root = argv[++i];
        } else if (arg.starts_with("--project-root=")) {
            project_root = arg.substr(15);
        } else if (arg.starts_with("-")) {
            std::println(stderr, "error: unknown flag '{}' for 'cfire demangle' (expected --bin, --load-addr, --project-root)", arg);
            return 2;
        } else {
            pos.emplace_back(arg);
        }
    }

    std::string raw_text;
    std::error_code ec;
    if (pos.size() == 1 && std::filesystem::is_regular_file(pos[0], ec)) {
        std::ifstream f(pos[0], std::ios::binary);
        if (!f) {
            std::println(stderr, "error: failed to open '{}'", pos[0]);
            return 1;
        }
        raw_text.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    } else if (!pos.empty()) {
        for (std::size_t idx = 0; idx < pos.size(); ++idx) {
            if (idx > 0) raw_text.push_back('\n');
            raw_text.append(pos[idx]);
        }
    } else {
        raw_text.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
    }

    std::string cleaned = demangle_tokens_in_text(raw_text);

    if (bin_path.empty()) {
        std::print("{}", cleaned);
        if (!cleaned.empty() && cleaned.back() != '\n') std::println("");
        return 0;
    }

    if (!std::filesystem::exists(bin_path, ec)) {
        std::println(stderr, "error: binary '{}' not found for --bin symbolization", bin_path.string());
        return 1;
    }

    if (project_root.empty()) {
        project_root = std::filesystem::current_path(ec);
    }
    auto anchors = cfire::frontend::build_display_path_anchors(
        project_root / "main.cf", {}, cfire::build::get_package_cache_root(), runtime_dir);

    auto lines = cfire::build::symbolizer_detail::split_lines(cleaned);
    std::vector<std::optional<std::size_t>> line_to_frame(lines.size(), std::nullopt);
    std::vector<bool> line_has_rel_offset(lines.size(), false);
    cfire::build::BacktraceMeta meta;
    if (has_load_addr) {
        meta.base = explicit_load_addr;
    }
#if defined(__APPLE__)
    const std::uint64_t default_rel_base = 0x100000000ULL;
#elif defined(_WIN32)
    const std::uint64_t default_rel_base = 1ULL;
#else
    const std::uint64_t default_rel_base = 0ULL;
#endif

    bool any_rel_offset = false;
    for (std::size_t li = 0; li < lines.size(); ++li) {
        std::string_view ln = lines[li];
        // Support `base=0x...` from meta/logs if `--load-addr` wasn't passed explicitly
        if (!has_load_addr && ln.starts_with("base=0x")) {
            meta.base = cfire::build::symbolizer_detail::parse_hex_u64(ln.substr(5));
            continue;
        }
        // Check for standalone `[+0x<hex>]` offset tag
        if (auto p_rel = ln.find("[+0x"); p_rel != std::string_view::npos) {
            std::size_t hstart = p_rel + 4;
            std::size_t hend = hstart;
            while (hend < ln.size() && is_hex_digit(static_cast<unsigned char>(ln[hend]))) ++hend;
            if (hend > hstart && hend < ln.size() && ln[hend] == ']') {
                std::uint64_t off = cfire::build::symbolizer_detail::parse_hex_u64(ln.substr(hstart, hend - hstart));
                any_rel_offset = true;
                line_has_rel_offset[li] = true;
                cfire::build::RawBacktraceFrame rf;
                rf.pc = off;
                rf.in_main_exe = true;
                line_to_frame[li] = meta.frames.size();
                meta.frames.push_back(std::move(rf));
                continue;
            }
        }
        // Check for explicit `0x<hex>` address token on the line
        if (auto p_hex = ln.find("0x"); p_hex != std::string_view::npos) {
            std::size_t hstart = p_hex + 2;
            std::size_t hend = hstart;
            while (hend < ln.size() && is_hex_digit(static_cast<unsigned char>(ln[hend]))) ++hend;
            if (hend > hstart) {
                std::uint64_t addr = cfire::build::symbolizer_detail::parse_hex_u64(ln.substr(hstart, hend - hstart));
                if (addr != 0) {
                    cfire::build::RawBacktraceFrame rf;
                    rf.pc = addr;
                    rf.in_main_exe = true;
                    line_to_frame[li] = meta.frames.size();
                    meta.frames.push_back(std::move(rf));
                }
            }
        }
    }

    if (any_rel_offset && meta.base == 0 && !has_load_addr) {
        meta.base = default_rel_base;
        for (std::size_t li = 0; li < lines.size(); ++li) {
            if (line_has_rel_offset[li] && line_to_frame[li].has_value()) {
                meta.frames[*line_to_frame[li]].pc += meta.base;
            }
        }
    } else if (any_rel_offset && meta.base > 0) {
        for (std::size_t li = 0; li < lines.size(); ++li) {
            if (line_has_rel_offset[li] && line_to_frame[li].has_value() &&
                meta.frames[*line_to_frame[li]].pc < meta.base) {
                meta.frames[*line_to_frame[li]].pc += meta.base;
            }
        }
    }

    auto resolved_frames = meta.frames.empty()
        ? std::vector<cfire::build::SymbolizedFrame>{}
        : cfire::build::resolve_symbolized_frames(bin_path, meta, anchors);

    for (std::size_t li = 0; li < lines.size(); ++li) {
        std::string_view ln = lines[li];
        if (line_to_frame[li].has_value() && *line_to_frame[li] < resolved_frames.size()) {
            const auto& rf = resolved_frames[*line_to_frame[li]];
            if (!rf.file.empty() && rf.line > 0) {
                if (auto p_rel = ln.find("[+0x"); p_rel != std::string_view::npos) {
                    auto p_end = ln.find(']', p_rel);
                    if (p_end != std::string_view::npos) {
                        std::string_view before = ln.substr(0, p_rel);
                        while (!before.empty() && before.back() == ' ') before.remove_suffix(1);
                        std::string replaced_before;
                        if (!rf.name.empty()) {
                            auto sp = before.rfind(' ');
                            std::string_view last_tok = (sp == std::string_view::npos) ? before : before.substr(sp + 1);
                            bool is_raw_hex = last_tok.size() > 2 && last_tok.starts_with("0x");
                            for (std::size_t k = 2; is_raw_hex && k < last_tok.size(); ++k) {
                                char hc = last_tok[k];
                                if (!((hc >= '0' && hc <= '9') || (hc >= 'a' && hc <= 'f') || (hc >= 'A' && hc <= 'F'))) {
                                    is_raw_hex = false;
                                }
                            }
                            if (is_raw_hex && sp != std::string_view::npos) {
                                replaced_before.assign(before.substr(0, sp + 1));
                                replaced_before.append(rf.name);
                                before = replaced_before;
                            }
                        }
                        std::string_view after = ln.substr(p_end + 1);
                        std::println("{} ({}:{}){}", before, rf.file, rf.line, after);
                        continue;
                    }
                }
                std::println("{}  -> {} ({}:{})", ln, rf.name, rf.file, rf.line);
                continue;
            }
        }
        std::println("{}", ln);
    }
    return 0;
}

} // namespace

auto run_inspect_and_fmt_commands(std::string_view sub, int argc, char** argv, const std::filesystem::path& runtime_dir) -> int {
    if (sub == "demangle" || sub == "symbolize") {
        return run_demangle_subcommand(argc, argv, runtime_dir);
    }
    if (sub == "fmt") {
        bool check_only = false;
        bool to_stdout = false;
        std::vector<std::string> fmt_members;
        std::filesystem::path target_path = ".";
        for (int i = 2; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--check") {
                check_only = true;
            } else if (arg == "--stdout") {
                to_stdout = true;
            } else if (arg == "--member" && i + 1 < argc) {
                fmt_members.emplace_back(argv[++i]);
            } else if (arg.starts_with("--member=")) {
                fmt_members.emplace_back(arg.substr(9));
            } else if (arg.starts_with("-")) {
                // an unknown flag must not fall through to rewriting files in place.
                std::println(stderr, "error: unknown flag '{}' for 'cfire fmt' (expected --check, --stdout, --member)", arg);
                return 2;
            } else {
                target_path = arg;
            }
        }
        if (auto ws_rc = cfire::build::try_run_workspace_fanout(
                "fmt", target_path, fmt_members, argc, argv, runtime_dir, false)) {
            return *ws_rc;
        }
        auto res = cfire::fmt::format_path(target_path, check_only, to_stdout);
        if (!res) {
            std::println(stderr, "{}", res.error());
            return 1;
        }
        if (check_only && *res > 0) {
            std::println(stderr, "✗ {} file(s) need formatting (run `cfire fmt {}`)", *res, target_path.string());
            return 1;
        }
        if (!to_stdout) {
            std::println("✓ cfire fmt: {} ({} file(s) updated)", target_path.string(), *res);
        }
        return 0;
    }

    if (sub == "outline") {
        return cfire::cli::run_outline_subcommand(argc, argv);
    }

    // sub == "inspect"
    cfire::cli::CommonCliArgs args;
    if (auto err = cfire::cli::parse_common_cli_args(sub, argc, argv, args)) {
        return *err;
    }
    return cfire::cli::run_inspect_subcommand(
        args.target, runtime_dir, args.run_args, args.extra_includes, args.json_mode, args.extra_pkg_configs, args.extra_defines
    );
}

} // namespace cfire::cli
