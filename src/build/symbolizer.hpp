#pragma once
// src/build/symbolizer.hpp — Cross-Platform DWARF / PDB Crash Backtrace Symbolizer & Formatter

#include "../clang_bridge.hpp"
#include "../frontend/display_path.hpp"
#include "../../runtime/detail/cfire_demangle.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  if __has_include(<dbghelp.h>)
#    include <dbghelp.h>
#    define CFIRE_SYMBOLIZER_HAS_DBGHELP_H 1
#  endif
#endif

namespace cfire::build {

struct RawBacktraceFrame {
    std::uint64_t pc = 0;
    bool in_main_exe = false;
    std::string fallback_name{};
};

struct BacktraceMeta {
    std::uint64_t base = 0;
    std::uint64_t pe_image_base = 0;
    bool test_crashed = false;
    std::string active_test{};
    std::vector<RawBacktraceFrame> frames{};
};

struct SymbolizedFrame {
    std::string name{};
    std::string file{};
    int line = 0;
    bool internal = false;
};

namespace symbolizer_detail {

[[nodiscard]] inline auto parse_hex_u64(std::string_view sv) noexcept -> std::uint64_t {
    if (sv.starts_with("0x") || sv.starts_with("0X")) sv.remove_prefix(2);
    if (sv.empty()) return 0;
    std::uint64_t val = 0;
    auto [p, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val, 16);
    (void)p;
    return ec == std::errc{} ? val : 0;
}

[[nodiscard]] inline auto split_lines(std::string_view text) -> std::vector<std::string_view> {
    std::vector<std::string_view> out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) {
            out.push_back(text.substr(pos));
            break;
        }
        std::string_view line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        out.push_back(line);
        pos = nl + 1;
    }
    return out;
}

[[nodiscard]] inline auto is_runtime_or_sys_source_path(std::string_view raw_file) noexcept -> bool {
    if (raw_file.empty() || raw_file == "??" || raw_file == "<cfire-synthetic>") return false;
    if (raw_file.ends_with("cfire_prelude.hpp") || raw_file.ends_with("cfire_test_runtime.hpp") ||
        raw_file.ends_with("cfire_demangle.hpp")) {
        return true;
    }
    if (raw_file.starts_with("/usr/include/") || raw_file.starts_with("/Library/Developer/") ||
        raw_file.contains("/include/c++/")) {
        return true;
    }
    return false;
}

// Parse "<file>:<line>" or "<file>:<line>:<col>" from the right.
inline void parse_file_line(std::string_view loc, std::string& out_file, int& out_line) {
    out_file.clear();
    out_line = 0;
    if (loc.empty() || loc == "??:0" || loc == "??:?") return;
    // Strip trailing discriminator notes like " (discriminator 1)"
    if (auto sp = loc.find(" (discriminator"); sp != std::string_view::npos) {
        loc = loc.substr(0, sp);
    }
    auto last_colon = loc.rfind(':');
    if (last_colon == std::string_view::npos) return;
    std::string_view last_part = loc.substr(last_colon + 1);
    int last_num = 0;
    auto [p1, ec1] = std::from_chars(last_part.data(), last_part.data() + last_part.size(), last_num);
    if (ec1 != std::errc{} || p1 != last_part.data() + last_part.size()) return;

    std::string_view before_last = loc.substr(0, last_colon);
    if (auto prev_colon = before_last.rfind(':'); prev_colon != std::string_view::npos) {
        std::string_view mid_part = before_last.substr(prev_colon + 1);
        int mid_num = 0;
        auto [p2, ec2] = std::from_chars(mid_part.data(), mid_part.data() + mid_part.size(), mid_num);
        if (ec2 == std::errc{} && p2 == mid_part.data() + mid_part.size() && mid_num >= 0) {
            out_file = std::string(before_last.substr(0, prev_colon));
            out_line = mid_num;
            return;
        }
    }
    out_file = std::string(before_last);
    out_line = last_num;
}

#if defined(__APPLE__)
inline auto resolve_with_atos(
    const std::filesystem::path& binary_path,
    std::uint64_t load_base,
    const std::vector<std::uint64_t>& pcs,
    std::vector<std::pair<std::string, std::string>>& out_sym_loc
) -> bool {
    out_sym_loc.clear();
    out_sym_loc.resize(pcs.size());
    if (pcs.empty()) return true;
    std::error_code ec;
    if (!std::filesystem::exists("/usr/bin/atos", ec)) return false;

    std::vector<std::string> argv;
    argv.reserve(pcs.size() + 6);
    argv.push_back("/usr/bin/atos");
    argv.push_back("-o");
    argv.push_back(binary_path.string());
    if (load_base > 0) {
        argv.push_back("-l");
        argv.push_back(std::format("0x{:x}", load_base));
    }
    for (std::uint64_t pc : pcs) {
        argv.push_back(std::format("0x{:x}", pc));
    }

    int rc = -1;
    std::string out = cfire::bridge::run_argv_capture(argv, rc);
    if (rc != 0 || out.empty()) return false;

    auto lines = split_lines(out);
    bool any_resolved = false;
    for (std::size_t i = 0; i < pcs.size() && i < lines.size(); ++i) {
        std::string_view line = lines[i];
        if (line.empty()) continue;
        // Typical atos output: "sym (in bin) (file.cf:84)" or "0x1000... (in bin)"
        if (auto last_lp = line.rfind('('); last_lp != std::string_view::npos && line.back() == ')') {
            std::string_view inside = line.substr(last_lp + 1, line.size() - last_lp - 2);
            if (!inside.starts_with("in ")) {
                out_sym_loc[i].second = std::string(inside);
                line = line.substr(0, last_lp);
                while (!line.empty() && line.back() == ' ') line.remove_suffix(1);
                any_resolved = true;
            }
        }
        if (auto in_lp = line.rfind(" (in "); in_lp != std::string_view::npos) {
            line = line.substr(0, in_lp);
        }
        if (!line.empty() && !line.starts_with("0x")) {
            out_sym_loc[i].first = std::string(line);
            any_resolved = true;
        }
    }
    return any_resolved;
}
#endif

[[nodiscard]] inline auto read_pe_image_base(const std::filesystem::path& bin_path) noexcept -> std::uint64_t {
#if defined(_WIN32)
    std::ifstream f(bin_path, std::ios::binary);
    if (!f) return 0;
    IMAGE_DOS_HEADER dos{};
    if (!f.read(reinterpret_cast<char*>(&dos), sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    f.seekg(dos.e_lfanew);
    IMAGE_NT_HEADERS nt{};
    if (!f.read(reinterpret_cast<char*>(&nt), sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE) return 0;
    return static_cast<std::uint64_t>(nt.OptionalHeader.ImageBase);
#else
    (void)bin_path;
    return 0;
#endif
}

[[nodiscard]] inline auto find_tool_on_path_or_exe_dir(std::string_view tool_name) -> std::string {
    std::error_code ec;
#if defined(_WIN32)
    std::string exe_name = std::string(tool_name) + ".exe";
#else
    std::string exe_name = std::string(tool_name);
#endif
    auto check_dir = [&](const std::filesystem::path& dir) -> std::string {
        if (dir.empty()) return {};
        auto cand = dir / exe_name;
        if (std::filesystem::is_regular_file(cand, ec)) return cand.string();
        ec.clear();
        return {};
    };

    std::string cxx = cfire::build::resolve_cxx_compiler();
    if (!cxx.empty()) {
        if (auto found = check_dir(std::filesystem::path(cxx).parent_path()); !found.empty()) {
            return found;
        }
    }

    if (const char* path_env = std::getenv("PATH"); path_env && *path_env) {
#if defined(_WIN32)
        constexpr char sep = ';';
#else
        constexpr char sep = ':';
#endif
        std::string_view pv(path_env);
        std::size_t pos = 0;
        while (pos <= pv.size()) {
            std::size_t next = pv.find(sep, pos);
            std::string_view dir = (next == std::string_view::npos) ? pv.substr(pos) : pv.substr(pos, next - pos);
            if (auto found = check_dir(std::filesystem::path(dir)); !found.empty()) {
                return found;
            }
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }
    }

#if defined(_WIN32)
    for (const char* fallback_dir : {
            "C:/msys64/clang64/bin", "C:/msys64/ucrt64/bin",
            "C:/msys64/mingw64/bin", "C:/Program Files/LLVM/bin"}) {
        if (auto found = check_dir(fallback_dir); !found.empty()) return found;
    }
#endif
    return {};
}

#if defined(_WIN32)
[[nodiscard]] inline auto run_argv_stdout_only(const std::vector<std::string>& argv, int& exit_code) -> std::string {
    exit_code = -1;
    if (argv.empty()) return {};
    auto to_wide = [](std::string_view u8) -> std::wstring {
        if (u8.empty()) return {};
        int n = ::MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), nullptr, 0);
        if (n <= 0) return {};
        std::wstring w(static_cast<std::size_t>(n), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), w.data(), n);
        return w;
    };
    auto quote_win_arg = [](std::string_view a) -> std::string {
        bool need_quote = a.empty() || a.find_first_of(" \t\n\v\"") != std::string_view::npos;
        if (!need_quote) return std::string(a);
        std::string out = "\"";
        std::size_t bs = 0;
        for (char c : a) {
            if (c == '\\') {
                ++bs;
            } else if (c == '"') {
                out.append(bs * 2 + 1, '\\');
                out.push_back('"');
                bs = 0;
            } else {
                out.append(bs, '\\');
                out.push_back(c);
                bs = 0;
            }
        }
        out.append(bs * 2, '\\');
        out.push_back('"');
        return out;
    };

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hRead = nullptr;
    HANDLE hWrite = nullptr;
    if (!::CreatePipe(&hRead, &hWrite, &sa, 0)) return {};
    ::SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);
    HANDLE hNull = ::CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    std::string cmdline;
    for (std::size_t i = 0; i < argv.size(); ++i) {
        if (i > 0) cmdline.push_back(' ');
        cmdline += quote_win_arg(argv[i]);
    }
    std::wstring wexe = to_wide(argv[0]);
    std::wstring wcmd = to_wide(cmdline);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = hWrite;
    si.hStdError = (hNull != INVALID_HANDLE_VALUE) ? hNull : hWrite;
    si.hStdInput = INVALID_HANDLE_VALUE;
    PROCESS_INFORMATION pi{};
    BOOL ok = ::CreateProcessW(
        wexe.c_str(), wcmd.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    ::CloseHandle(hWrite);
    if (hNull != INVALID_HANDLE_VALUE) ::CloseHandle(hNull);
    if (!ok) {
        ::CloseHandle(hRead);
        return {};
    }

    std::string out;
    char buf[4096];
    DWORD nread = 0;
    while (::ReadFile(hRead, buf, sizeof(buf), &nread, nullptr) && nread > 0) {
        out.append(buf, nread);
    }
    ::CloseHandle(hRead);
    ::WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD raw_rc = 1;
    if (::GetExitCodeProcess(pi.hProcess, &raw_rc)) exit_code = static_cast<int>(raw_rc);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return out;
}
#endif

inline auto resolve_with_llvm_symbolizer(
    const std::string& tool_path,
    const std::filesystem::path& binary_path,
    bool relative_addrs,
    const std::vector<std::uint64_t>& addrs,
    std::vector<std::pair<std::string, std::string>>& out_sym_loc
) -> bool {
    out_sym_loc.clear();
    out_sym_loc.resize(addrs.size());
    if (tool_path.empty() || addrs.empty()) return false;

    std::vector<std::string> argv;
    argv.push_back(tool_path);
    argv.push_back("--obj=" + binary_path.string());
    argv.push_back("--no-inlines");
    argv.push_back("--demangle=false");
    if (relative_addrs) argv.push_back("--relative-address");
    for (std::uint64_t a : addrs) {
        argv.push_back(std::format("0x{:x}", a));
    }

    int rc = -1;
#if defined(_WIN32)
    std::string out = run_argv_stdout_only(argv, rc);
#else
    std::string out = cfire::bridge::run_argv_capture(argv, rc);
#endif
    if (rc != 0 || out.empty()) return false;

    auto lines = split_lines(out);
    // Output has groups separated by an empty line: [func_name, file:line:col, ""]
    std::vector<std::string_view> non_empty;
    non_empty.reserve(lines.size());
    for (auto l : lines) {
        if (!l.empty()) non_empty.push_back(l);
    }
    bool any = false;
    for (std::size_t i = 0; i < addrs.size() && (i * 2 + 1) < non_empty.size(); ++i) {
        std::string_view fn = non_empty[i * 2];
        std::string_view loc = non_empty[i * 2 + 1];
        if (fn != "??") {
            out_sym_loc[i].first = std::string(fn);
            any = true;
        }
        if (!loc.starts_with("??")) {
            out_sym_loc[i].second = std::string(loc);
            any = true;
        }
    }
    return any;
}

inline auto resolve_with_addr2line(
    const std::string& tool_path,
    const std::filesystem::path& binary_path,
    const std::vector<std::uint64_t>& addrs,
    std::vector<std::pair<std::string, std::string>>& out_sym_loc
) -> bool {
    out_sym_loc.clear();
    out_sym_loc.resize(addrs.size());
    if (tool_path.empty() || addrs.empty()) return false;

    std::vector<std::string> argv;
    argv.push_back(tool_path);
    argv.push_back("-e");
    argv.push_back(binary_path.string());
    argv.push_back("-f");
    for (std::uint64_t a : addrs) {
        argv.push_back(std::format("0x{:x}", a));
    }

    int rc = -1;
#if defined(_WIN32)
    std::string out = run_argv_stdout_only(argv, rc);
#else
    std::string out = cfire::bridge::run_argv_capture(argv, rc);
#endif
    if (rc != 0 || out.empty()) return false;

    auto lines = split_lines(out);
    bool any = false;
    for (std::size_t i = 0; i < addrs.size() && (i * 2 + 1) < lines.size(); ++i) {
        std::string_view fn = lines[i * 2];
        std::string_view loc = lines[i * 2 + 1];
        if (!fn.empty() && fn != "??") {
            out_sym_loc[i].first = std::string(fn);
            any = true;
        }
        if (!loc.empty() && !loc.starts_with("??")) {
            out_sym_loc[i].second = std::string(loc);
            any = true;
        }
    }
    return any;
}

#if defined(_WIN32) && defined(CFIRE_SYMBOLIZER_HAS_DBGHELP_H)
inline auto resolve_with_win32_dbghelp(
    const std::filesystem::path& binary_path,
    std::uint64_t runtime_base,
    std::uint64_t pe_image_base,
    const std::vector<std::uint64_t>& pcs,
    std::vector<std::pair<std::string, std::string>>& out_sym_loc
) -> bool {
    out_sym_loc.clear();
    out_sym_loc.resize(pcs.size());
    if (pcs.empty()) return false;
    HMODULE mod = ::LoadLibraryA("dbghelp.dll");
    if (!mod) return false;

    using SymInitFn = BOOL(__stdcall*)(HANDLE, PCSTR, BOOL);
    using SymCleanupFn = BOOL(__stdcall*)(HANDLE);
    using SymLoadModExFn = DWORD64(__stdcall*)(HANDLE, HANDLE, PCSTR, PCSTR, DWORD64, DWORD, void*, DWORD);
    using SymFromAddrFn = BOOL(__stdcall*)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
    using SymGetLineFn = BOOL(__stdcall*)(HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64);

    auto sym_init = reinterpret_cast<SymInitFn>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymInitialize")));
    auto sym_cleanup = reinterpret_cast<SymCleanupFn>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymCleanup")));
    auto sym_load = reinterpret_cast<SymLoadModExFn>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymLoadModuleEx")));
    auto sym_from_addr = reinterpret_cast<SymFromAddrFn>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymFromAddr")));
    auto sym_get_line = reinterpret_cast<SymGetLineFn>(reinterpret_cast<void*>(::GetProcAddress(mod, "SymGetLineFromAddr64")));
    if (!sym_init || !sym_load || !sym_from_addr) return false;

    HANDLE fake_proc = reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(0x12345678ULL));
    if (!sym_init(fake_proc, nullptr, FALSE)) return false;

    std::uint64_t disk_base = read_pe_image_base(binary_path);
    const DWORD64 mod_base = (disk_base != 0) ? disk_base : ((pe_image_base != 0) ? pe_image_base : 0x140000000ULL);
    std::string bin_s = binary_path.string();
    DWORD64 loaded = sym_load(fake_proc, nullptr, bin_s.c_str(), nullptr, mod_base, 0, nullptr, 0);
    bool any = false;
    if (loaded != 0) {
        for (std::size_t i = 0; i < pcs.size(); ++i) {
            DWORD64 addr = (runtime_base != 0 && pcs[i] >= runtime_base)
                ? (loaded + (pcs[i] - runtime_base))
                : pcs[i];
            alignas(8) char sym_buf[sizeof(SYMBOL_INFO) + 256]{};
            auto* si = reinterpret_cast<SYMBOL_INFO*>(sym_buf);
            si->SizeOfStruct = sizeof(SYMBOL_INFO);
            si->MaxNameLen = 255;
            DWORD64 disp = 0;
            if (sym_from_addr(fake_proc, addr, &disp, si)) {
                si->Name[255] = '\0';
                out_sym_loc[i].first = si->Name;
                any = true;
            }
            if (sym_get_line) {
                IMAGEHLP_LINE64 ln{};
                ln.SizeOfStruct = sizeof(ln);
                DWORD col = 0;
                if (sym_get_line(fake_proc, addr, &col, &ln) && ln.FileName) {
                    out_sym_loc[i].second = std::format("{}:{}", ln.FileName, ln.LineNumber);
                    any = true;
                }
            }
        }
    }
    if (sym_cleanup) sym_cleanup(fake_proc);
    return any;
}
#endif

} // namespace symbolizer_detail

[[nodiscard]] inline auto parse_bt_meta_file(const std::filesystem::path& meta_path) -> std::optional<BacktraceMeta> {
    std::ifstream in(meta_path, std::ios::binary);
    if (!in) return std::nullopt;
    BacktraceMeta meta;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string_view sv(line);
        if (sv.starts_with("base=")) {
            meta.base = symbolizer_detail::parse_hex_u64(sv.substr(5));
        } else if (sv.starts_with("image_base=")) {
            meta.pe_image_base = symbolizer_detail::parse_hex_u64(sv.substr(11));
        } else if (sv.starts_with("test_crashed=")) {
            meta.test_crashed = (sv.substr(13) == "1");
        } else if (sv.starts_with("active_test=")) {
            meta.active_test = std::string(sv.substr(12));
        } else if (sv.starts_with("frame=")) {
            std::string_view rest = sv.substr(6);
            auto sp1 = rest.find(' ');
            if (sp1 == std::string_view::npos) continue;
            RawBacktraceFrame rf;
            rf.pc = symbolizer_detail::parse_hex_u64(rest.substr(0, sp1));
            std::string_view after1 = rest.substr(sp1 + 1);
            auto sp2 = after1.find(' ');
            if (sp2 != std::string_view::npos) {
                rf.in_main_exe = (after1.substr(0, sp2) == "1");
                rf.fallback_name = std::string(after1.substr(sp2 + 1));
            } else {
                rf.in_main_exe = (after1 == "1");
            }
            meta.frames.push_back(std::move(rf));
        }
    }
    if (meta.frames.empty()) return std::nullopt;
    return meta;
}

[[nodiscard]] inline auto format_symbolized_frames(
    const std::vector<SymbolizedFrame>& frames,
    bool test_crashed
) -> std::string {
    std::vector<const SymbolizedFrame*> kept;
    kept.reserve(frames.size());
    for (const auto& f : frames) {
        if (!f.internal) kept.push_back(&f);
    }
    if (kept.empty()) {
        for (std::size_t i = 0; i < frames.size() && kept.size() < 24; ++i) {
            kept.push_back(&frames[i]);
        }
    }

    auto format_one = [](int idx, const SymbolizedFrame& f, std::string_view suffix) -> std::string {
        if (!f.file.empty() && f.line > 0) {
            return std::format("  #{}  {} ({}:{}){}\n", idx, f.name, f.file, f.line, suffix);
        }
        return std::format("  #{}  {}{}\n", idx, f.name, suffix);
    };

    std::string out = "backtrace:\n";
    int disp_idx = 0;
    std::size_t k = 0;
    while (k < kept.size() && disp_idx < 24) {
        const auto& cur = *kept[k];
        std::size_t rep = 1;
        while (k + rep < kept.size() &&
               kept[k + rep]->name == cur.name &&
               kept[k + rep]->file == cur.file) {
            ++rep;
        }
        if (rep > 1) {
            out += format_one(disp_idx++, cur, std::format("  (repeated {}x)", rep));
            k += rep;
            continue;
        }

        if (k + 3 < kept.size() &&
            kept[k]->name == kept[k + 2]->name && kept[k]->file == kept[k + 2]->file &&
            kept[k + 1]->name == kept[k + 3]->name && kept[k + 1]->file == kept[k + 3]->file &&
            (kept[k]->name != kept[k + 1]->name || kept[k]->file != kept[k + 1]->file)) {
            std::size_t cyc = 2;
            while (k + cyc * 2 + 1 < kept.size() &&
                   kept[k]->name == kept[k + cyc * 2]->name && kept[k]->file == kept[k + cyc * 2]->file &&
                   kept[k + 1]->name == kept[k + cyc * 2 + 1]->name && kept[k + 1]->file == kept[k + cyc * 2 + 1]->file) {
                ++cyc;
            }
            out += format_one(disp_idx++, *kept[k], "");
            out += format_one(disp_idx++, *kept[k + 1], std::format("  (cycle repeated {}x)", cyc));
            k += cyc * 2;
            continue;
        }

        out += format_one(disp_idx++, cur, "");
        ++k;
    }

    if (test_crashed) {
        out += "FAIL (test runner crashed; remaining tests were not run)\n";
    }
    return out;
}

[[nodiscard]] inline auto resolve_symbolized_frames(
    const std::filesystem::path& binary_path,
    const BacktraceMeta& meta,
    const cfire::frontend::DisplayPathAnchors& anchors
) -> std::vector<SymbolizedFrame> {
    using namespace symbolizer_detail;

    std::vector<std::uint64_t> main_pcs;
    std::vector<std::size_t> main_frame_indices;
    for (std::size_t i = 0; i < meta.frames.size(); ++i) {
        if (meta.frames[i].in_main_exe && meta.frames[i].pc != 0) {
            main_frame_indices.push_back(i);
            main_pcs.push_back(meta.frames[i].pc);
        }
    }
    if (main_pcs.empty() && meta.base != 0) {
        for (std::size_t i = 0; i < meta.frames.size(); ++i) {
            std::uint64_t pc = meta.frames[i].pc;
            if (pc >= meta.base && (pc - meta.base) < 0x10000000ULL) {
                main_frame_indices.push_back(i);
                main_pcs.push_back(pc);
            }
        }
    }

    std::vector<std::pair<std::string, std::string>> resolved(main_pcs.size());
    std::error_code ec;
    if (!binary_path.empty() && std::filesystem::exists(binary_path, ec) && !main_pcs.empty()) {
#if defined(__APPLE__)
        if (!resolve_with_atos(binary_path, meta.base, main_pcs, resolved)) {
            if (auto sym_tool = find_tool_on_path_or_exe_dir("llvm-symbolizer"); !sym_tool.empty()) {
                std::vector<std::uint64_t> rel_pcs;
                rel_pcs.reserve(main_pcs.size());
                for (std::uint64_t pc : main_pcs) {
                    rel_pcs.push_back((meta.base != 0 && pc >= meta.base) ? (pc - meta.base) : pc);
                }
                (void)resolve_with_llvm_symbolizer(sym_tool, binary_path, true, rel_pcs, resolved);
            }
        }
#elif defined(_WIN32)
        auto has_any_loc = [](const std::vector<std::pair<std::string, std::string>>& v) {
            for (const auto& [fn, loc] : v) {
                if (!loc.empty()) return true;
            }
            return false;
        };
        bool ok = false;
        if (auto sym_tool = find_tool_on_path_or_exe_dir("llvm-symbolizer"); !sym_tool.empty()) {
            std::vector<std::uint64_t> rel_pcs;
            rel_pcs.reserve(main_pcs.size());
            for (std::uint64_t pc : main_pcs) {
                rel_pcs.push_back((meta.base != 0 && pc >= meta.base) ? (pc - meta.base) : pc);
            }
            ok = resolve_with_llvm_symbolizer(sym_tool, binary_path, true, rel_pcs, resolved);
            if (!ok || !has_any_loc(resolved)) {
                std::uint64_t pe_base = read_pe_image_base(binary_path);
                if (pe_base == 0) pe_base = meta.pe_image_base;
                if (pe_base == 0) pe_base = 0x140000000ULL;
                std::vector<std::uint64_t> abs_pcs;
                abs_pcs.reserve(main_pcs.size());
                for (std::uint64_t r : rel_pcs) abs_pcs.push_back(pe_base + r);
                std::vector<std::pair<std::string, std::string>> abs_resolved;
                bool abs_ok = resolve_with_llvm_symbolizer(sym_tool, binary_path, false, abs_pcs, abs_resolved);
                if (abs_ok && (!ok || has_any_loc(abs_resolved))) {
                    resolved = std::move(abs_resolved);
                    ok = abs_ok;
                }
            }
        }
        if (!ok || !has_any_loc(resolved)) {
            std::string a2l = find_tool_on_path_or_exe_dir("llvm-addr2line");
            if (a2l.empty()) a2l = find_tool_on_path_or_exe_dir("addr2line");
            if (!a2l.empty()) {
                std::vector<std::uint64_t> target_pcs;
                target_pcs.reserve(main_pcs.size());
                std::uint64_t pe_base = read_pe_image_base(binary_path);
                if (pe_base == 0) pe_base = meta.pe_image_base;
                if (pe_base == 0) pe_base = 0x140000000ULL;
                for (std::uint64_t pc : main_pcs) {
                    target_pcs.push_back((meta.base != 0 && pc >= meta.base) ? (pe_base + (pc - meta.base)) : pc);
                }
                std::vector<std::pair<std::string, std::string>> a2l_resolved;
                bool a2l_ok = resolve_with_addr2line(a2l, binary_path, target_pcs, a2l_resolved);
                if (a2l_ok && (!ok || has_any_loc(a2l_resolved))) {
                    resolved = std::move(a2l_resolved);
                    ok = a2l_ok;
                }
            }
        }
#  if defined(CFIRE_SYMBOLIZER_HAS_DBGHELP_H)
        if (!ok) {
            (void)resolve_with_win32_dbghelp(binary_path, meta.base, meta.pe_image_base, main_pcs, resolved);
        }
#  endif
#else
        std::vector<std::uint64_t> rel_pcs;
        rel_pcs.reserve(main_pcs.size());
        for (std::uint64_t pc : main_pcs) {
            rel_pcs.push_back((meta.base != 0 && pc >= meta.base) ? (pc - meta.base) : pc);
        }
        bool ok = false;
        if (auto sym_tool = find_tool_on_path_or_exe_dir("llvm-symbolizer"); !sym_tool.empty()) {
            ok = resolve_with_llvm_symbolizer(sym_tool, binary_path, meta.base != 0, rel_pcs, resolved);
        }
        if (!ok) {
            if (auto a2l = find_tool_on_path_or_exe_dir("addr2line"); !a2l.empty()) {
                (void)resolve_with_addr2line(a2l, binary_path, rel_pcs, resolved);
            }
        }
#endif
    }

    std::vector<std::pair<std::string, std::string>> per_frame(meta.frames.size());
    for (std::size_t j = 0; j < main_frame_indices.size() && j < resolved.size(); ++j) {
        per_frame[main_frame_indices[j]] = std::move(resolved[j]);
    }

    std::vector<SymbolizedFrame> sym_frames;
    sym_frames.reserve(meta.frames.size());
    for (std::size_t i = 0; i < meta.frames.size(); ++i) {
        const auto& rf = meta.frames[i];
        SymbolizedFrame sf;

        const std::string& raw_sym = per_frame[i].first;
        const std::string& raw_loc = per_frame[i].second;
        if (!raw_sym.empty()) {
            sf.name = cfire::detail::demangle::demangle_cfire_symbol_str(raw_sym, meta.active_test);
        }
        // Keep friendly `test "..."` / `bench "..."` / `fuzz "..."` labels or fallback if unresolved.
        if (sf.name.empty() ||
            rf.fallback_name.starts_with("test \"") ||
            rf.fallback_name.starts_with("bench \"") ||
            rf.fallback_name.starts_with("fuzz \"")) {
            if (!rf.fallback_name.empty()) sf.name = rf.fallback_name;
        }
        if (sf.name.empty()) {
            sf.name = std::format("0x{:x}", rf.pc);
        }

        std::string raw_file;
        int raw_line = 0;
        if (!raw_loc.empty()) {
            parse_file_line(raw_loc, raw_file, raw_line);
        }
        sf.internal = cfire::detail::demangle::is_internal_bt_frame(sf.name) ||
                      is_runtime_or_sys_source_path(raw_file);
        if (!raw_file.empty() && raw_file != "<cfire-synthetic>" && raw_line > 0) {
            sf.file = cfire::frontend::collapse_display_path(raw_file, anchors);
            sf.line = raw_line;
        }
        sym_frames.push_back(std::move(sf));
    }
    return sym_frames;
}

[[nodiscard]] inline auto symbolize_backtrace(
    const std::filesystem::path& binary_path,
    const BacktraceMeta& meta,
    const cfire::frontend::DisplayPathAnchors& anchors
) -> std::string {
    auto sym_frames = resolve_symbolized_frames(binary_path, meta, anchors);
    return format_symbolized_frames(sym_frames, meta.test_crashed);
}

} // namespace cfire::build
