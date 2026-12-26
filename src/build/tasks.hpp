#pragma once
// src/build/tasks.hpp — Declarative `build.Task`, `PostBuild` hooks, Direct Argv Execution & `build.Workspace` Fan-Out

#include "manifest.hpp"
#include "toolchain_layout.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <filesystem>
#include <format>
#if __has_include(<print>)
#include <print>
#endif
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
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
#else
#  include <cerrno>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#endif

namespace cfire::build {

struct TaskExpandContext {
    std::string manifest_dir{};
    std::string out_dir{};
    std::string os{};
    std::string arch{};
    std::string cfire_bin{};
    std::unordered_map<std::string, std::string> target_outputs{};
};

[[nodiscard]] inline auto resolve_self_cfire_binary(const std::filesystem::path& runtime_dir) -> std::filesystem::path {
    std::error_code ec;
#if defined(__APPLE__)
    char ep[4096];
    std::uint32_t sz = sizeof(ep);
    if (_NSGetExecutablePath(ep, &sz) == 0) {
        std::filesystem::path p(ep);
        auto canon = std::filesystem::weakly_canonical(p, ec);
        if (!ec && !canon.empty() && std::filesystem::is_regular_file(canon, ec)) return canon;
        if (std::filesystem::is_regular_file(p, ec)) return p;
    }
#elif defined(__linux__)
    char ep[4096];
    ssize_t len = ::readlink("/proc/self/exe", ep, sizeof(ep) - 1);
    if (len > 0) {
        ep[len] = '\0';
        std::filesystem::path p(ep);
        if (std::filesystem::is_regular_file(p, ec)) return p;
    }
#elif defined(_WIN32)
    wchar_t wep[4096];
    DWORD wlen = ::GetModuleFileNameW(nullptr, wep, 4096);
    if (wlen > 0 && wlen < 4096) {
        std::filesystem::path p(std::wstring_view(wep, wlen));
        if (std::filesystem::is_regular_file(p, ec)) return p;
    }
#endif
    if (!runtime_dir.empty()) {
        auto cand = runtime_dir.parent_path() /
#if defined(_WIN32)
            "cfire.exe";
#else
            "cfire";
#endif
        if (std::filesystem::is_regular_file(cand, ec)) return cand;
    }
    return std::filesystem::path("cfire");
}

#if defined(_WIN32)
[[nodiscard]] inline auto win32_quote_arg(std::string_view arg) -> std::string {
    if (arg.empty()) return "\"\"";
    bool need_quote = false;
    for (char c : arg) {
        if (c == ' ' || c == '\t' || c == '"' || c == '\n' || c == '\r') {
            need_quote = true;
            break;
        }
    }
    if (!need_quote) return std::string(arg);
    std::string out;
    out.push_back('"');
    std::size_t backslashes = 0;
    for (char c : arg) {
        if (c == '\\') {
            ++backslashes;
        } else if (c == '"') {
            out.append(backslashes * 2 + 1, '\\');
            out.push_back('"');
            backslashes = 0;
        } else {
            out.append(backslashes, '\\');
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2, '\\');
    out.push_back('"');
    return out;
}

[[nodiscard]] inline auto win32_utf8_to_wide(std::string_view s) -> std::wstring {
    if (s.empty()) return {};
    int needed = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring w(static_cast<std::size_t>(needed), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), needed);
    return w;
}
#endif

[[nodiscard]] inline auto run_direct_argv_live(
    const std::vector<std::string>& argv,
    const std::filesystem::path& work_dir,
    const std::vector<std::pair<std::string, std::string>>& env
) -> int {
    if (argv.empty() || argv[0].empty()) {
        std::println(stderr, "error: empty command argv");
        return 1;
    }
    std::error_code ec;
    if (!work_dir.empty() && (!std::filesystem::is_directory(work_dir, ec) || ec)) {
        std::println(stderr, "error: working directory '{}' does not exist or is not a directory", work_dir.string());
        return 1;
    }
#if defined(_WIN32)
    std::string cmdline;
    for (std::size_t i = 0; i < argv.size(); ++i) {
        if (i > 0) cmdline.push_back(' ');
        cmdline += win32_quote_arg(argv[i]);
    }
    std::wstring wcmd = win32_utf8_to_wide(cmdline);
    std::wstring wcwd = work_dir.empty() ? std::wstring{} : work_dir.wstring();

    std::vector<std::pair<std::string, std::optional<std::string>>> saved_env;
    for (const auto& [k, v] : env) {
        if (k.empty()) continue;
        const char* cur = std::getenv(k.c_str());
        saved_env.emplace_back(k, cur ? std::optional<std::string>(cur) : std::nullopt);
        ::_putenv_s(k.c_str(), v.c_str());
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = ::GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = ::GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi{};
    BOOL ok = ::CreateProcessW(
        nullptr,
        wcmd.data(),
        nullptr,
        nullptr,
        TRUE,
        0,
        nullptr,
        wcwd.empty() ? nullptr : wcwd.c_str(),
        &si,
        &pi
    );

    for (auto it = saved_env.rbegin(); it != saved_env.rend(); ++it) {
        ::_putenv_s(it->first.c_str(), it->second.has_value() ? it->second->c_str() : "");
    }
    if (!ok) {
        std::println(stderr, "error: failed to execute '{}' (win32 error {})", argv[0], ::GetLastError());
        return 127;
    }
    ::WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD raw_rc = 1;
    ::GetExitCodeProcess(pi.hProcess, &raw_rc);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return static_cast<int>(raw_rc);
#else
    std::fflush(stdout);
    std::fflush(stderr);
    pid_t pid = ::fork();
    if (pid < 0) {
        std::println(stderr, "error: fork() failed for '{}'", argv[0]);
        return 1;
    }
    if (pid == 0) {
        if (!work_dir.empty()) {
            if (::chdir(work_dir.c_str()) != 0) {
                std::fprintf(stderr, "error: chdir('%s') failed: %s\n", work_dir.c_str(), std::strerror(errno));
                ::_exit(126);
            }
        }
        for (const auto& [k, v] : env) {
            if (!k.empty()) ::setenv(k.c_str(), v.c_str(), 1);
        }
        std::vector<char*> c_argv;
        c_argv.reserve(argv.size() + 1);
        for (const auto& a : argv) c_argv.push_back(const_cast<char*>(a.c_str()));
        c_argv.push_back(nullptr);
        ::execvp(c_argv[0], c_argv.data());
        std::fprintf(stderr, "error: failed to execute '%s': %s\n", argv[0].c_str(), std::strerror(errno));
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return 1;
        }
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
#endif
}

[[nodiscard]] inline auto expand_task_placeholders(
    std::string_view input,
    const TaskExpandContext& ctx
) -> std::string {
    std::string out;
    out.reserve(input.size() + 16);
    std::size_t i = 0;
    while (i < input.size()) {
        if (input[i] == '$' && i + 1 < input.size() && input[i + 1] == '{') {
            auto end = input.find('}', i + 2);
            if (end != std::string_view::npos) {
                std::string_view key = input.substr(i + 2, end - (i + 2));
                if (key == "manifest_dir") {
                    out += ctx.manifest_dir;
                    i = end + 1;
                    continue;
                }
                if (key == "out_dir") {
                    out += ctx.out_dir;
                    i = end + 1;
                    continue;
                }
                if (key == "os") {
                    out += ctx.os;
                    i = end + 1;
                    continue;
                }
                if (key == "arch") {
                    out += ctx.arch;
                    i = end + 1;
                    continue;
                }
                if (key == "cfire_bin") {
                    out += ctx.cfire_bin;
                    i = end + 1;
                    continue;
                }
                if (key.starts_with("env.")) {
                    std::string var(key.substr(4));
                    if (const char* ev = std::getenv(var.c_str())) out += ev;
                    i = end + 1;
                    continue;
                }
                if (key.starts_with("target.") && key.ends_with(".out") && key.size() > 11) {
                    std::string tname(key.substr(7, key.size() - 11));
                    if (auto it = ctx.target_outputs.find(tname); it != ctx.target_outputs.end()) {
                        out += it->second;
                        i = end + 1;
                        continue;
                    }
                }
            }
        }
        out.push_back(input[i++]);
    }
    return out;
}

[[nodiscard]] inline auto resolve_exe_output_path(
    const std::filesystem::path& manifest_dir,
    const ExecutableSpec& exe,
    const std::string& target_triple
) -> std::filesystem::path {
    std::string tgt = !target_triple.empty()
        ? target_triple
        : (!exe.targets.empty() ? exe.targets.front() : std::string("native"));
    bool is_wasm_standalone = (tgt == "wasm32-unknown-unknown" || tgt == "wasm-standalone");
    bool is_wasm = is_wasm_standalone || (tgt == "wasm" || tgt == "web" || tgt.starts_with("wasm32"));
    std::filesystem::path base_out = exe.out_dir.empty() ? manifest_dir : (manifest_dir / exe.out_dir);
    if (is_wasm_standalone) return base_out / (exe.name + ".wasm");
    if (is_wasm) return base_out / (exe.name + ".html");
    std::error_code ec;
    auto cand = base_out / exe.name;
    std::filesystem::path out_p = std::filesystem::is_directory(cand, ec) ? (cand / exe.name) : cand;
    bool is_win = (tgt.find("windows") != std::string::npos || tgt.find("win32") != std::string::npos || tgt.find("mingw") != std::string::npos);
#if defined(_WIN32)
    if (tgt.empty() || tgt == "native") is_win = true;
#endif
    if (is_win && out_p.extension() != ".exe") out_p += ".exe";
    return out_p;
}

[[nodiscard]] inline auto make_task_expand_context(
    const ParsedBuildCf& parsed,
    const std::filesystem::path& manifest_dir,
    const std::filesystem::path& runtime_dir,
    const std::string& target_triple
) -> TaskExpandContext {
    TaskExpandContext ctx;
    std::error_code ec;
    auto canon_dir = std::filesystem::weakly_canonical(manifest_dir.empty() ? std::filesystem::path(".") : manifest_dir, ec);
    std::filesystem::path base_dir = (!ec && !canon_dir.empty()) ? canon_dir : std::filesystem::absolute(manifest_dir, ec);
    ctx.manifest_dir = base_dir.string();
    ctx.out_dir = base_dir.string();
    std::string os_name = "linux";
#if defined(_WIN32)
    os_name = "windows";
#elif defined(__APPLE__)
    os_name = "macos";
#endif
    std::string arch_name = "x64";
#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
    arch_name = "arm64";
#endif
    ctx.os = os_name;
    ctx.arch = arch_name;
    ctx.cfire_bin = resolve_self_cfire_binary(runtime_dir).string();
    for (const auto& exe : parsed.executables) {
        auto out_p = resolve_exe_output_path(base_dir, exe, target_triple).string();
        if (!exe.name.empty()) ctx.target_outputs[exe.name] = out_p;
        if (!exe.var_name.empty()) ctx.target_outputs[exe.var_name] = out_p;
    }
    return ctx;
}

[[nodiscard]] inline auto resolve_task_steps(const TaskSpec& task) -> std::vector<TaskStepSpec> {
    std::vector<TaskStepSpec> out;
    if (!task.steps.empty()) {
        for (const auto& st : task.steps) {
            TaskStepSpec eff = st;
            if (eff.work_dir.empty()) eff.work_dir = task.work_dir;
            if (eff.env.empty()) {
                eff.env = task.env;
            } else if (!task.env.empty()) {
                std::vector<std::pair<std::string, std::string>> merged = task.env;
                for (const auto& [k, v] : eff.env) {
                    auto it = std::find_if(merged.begin(), merged.end(), [&](const auto& kv) { return kv.first == k; });
                    if (it != merged.end()) it->second = v;
                    else merged.emplace_back(k, v);
                }
                eff.env = std::move(merged);
            }
            out.push_back(std::move(eff));
        }
    } else if (!task.command.empty()) {
        out.push_back(TaskStepSpec{task.command, task.args, task.work_dir, task.env});
    }
    return out;
}

[[nodiscard]] inline auto is_task_up_to_date(
    const TaskSpec& task,
    const std::filesystem::path& manifest_dir,
    const TaskExpandContext& ctx
) -> bool {
    if (task.inputs.empty() || task.outputs.empty()) return false;
    std::error_code ec;
    std::filesystem::file_time_type max_in = std::filesystem::file_time_type::min();
    for (const auto& raw : task.inputs) {
        std::filesystem::path p(expand_task_placeholders(raw, ctx));
        if (p.is_relative()) p = manifest_dir / p;
        auto ft = std::filesystem::last_write_time(p, ec);
        if (ec) return false;
        if (ft > max_in) max_in = ft;
    }
    std::filesystem::file_time_type min_out = std::filesystem::file_time_type::max();
    for (const auto& raw : task.outputs) {
        std::filesystem::path p(expand_task_placeholders(raw, ctx));
        if (p.is_relative()) p = manifest_dir / p;
        auto ft = std::filesystem::last_write_time(p, ec);
        if (ec) return false;
        if (ft < min_out) min_out = ft;
    }
    return min_out >= max_in;
}

inline void print_dry_run_step(
    const std::vector<std::string>& argv,
    const std::filesystem::path& work_dir,
    const std::vector<std::pair<std::string, std::string>>& env
) {
    std::string env_s;
    for (const auto& [k, v] : env) {
        if (!env_s.empty()) env_s.push_back(' ');
        env_s += std::format("{}={}", k, v);
    }
    std::string cmd_s;
    for (std::size_t i = 0; i < argv.size(); ++i) {
        if (i > 0) cmd_s.push_back(' ');
        if (argv[i].find_first_of(" \t\"") != std::string::npos) {
            cmd_s += std::format("\"{}\"", argv[i]);
        } else {
            cmd_s += argv[i];
        }
    }
    if (!work_dir.empty()) std::print("  (cwd: {}) ", work_dir.string());
    else std::print("  ");
    if (!env_s.empty()) std::print("{} ", env_s);
    std::println("{}", cmd_s);
}

[[nodiscard]] inline auto execute_single_task(
    const TaskSpec& task,
    const TaskExpandContext& ctx,
    const std::filesystem::path& manifest_dir,
    const std::vector<std::string>& extra_args,
    bool dry_run,
    bool force
) -> std::expected<void, std::string> {
    const std::string label = !task.name.empty() ? task.name : task.var_name;
    if (!force && is_task_up_to_date(task, manifest_dir, ctx)) {
        std::println("note: skipping task '{}' (outputs up to date; pass --force to rerun)", label);
        return {};
    }
    auto steps = resolve_task_steps(task);
    if (steps.empty()) {
        if (dry_run) std::println("[dry-run] task '{}': (no steps)", label);
        return {};
    }
    if (dry_run) {
        std::println("[dry-run] task '{}':", label);
    } else {
        std::println("==> Running task '{}'...", label);
    }
    for (std::size_t si = 0; si < steps.size(); ++si) {
        const auto& st = steps[si];
        std::vector<std::string> argv;
        argv.push_back(expand_task_placeholders(st.command, ctx));
        for (const auto& a : st.args) argv.push_back(expand_task_placeholders(a, ctx));
        if (si + 1 == steps.size()) {
            for (const auto& ea : extra_args) argv.push_back(ea);
        }
        std::filesystem::path wd;
        if (!st.work_dir.empty()) {
            wd = expand_task_placeholders(st.work_dir, ctx);
            if (wd.is_relative()) wd = manifest_dir / wd;
        } else {
            wd = manifest_dir;
        }
        std::vector<std::pair<std::string, std::string>> env;
        env.reserve(st.env.size());
        for (const auto& [k, v] : st.env) {
            env.emplace_back(k, expand_task_placeholders(v, ctx));
        }
        if (dry_run) {
            print_dry_run_step(argv, wd, env);
            continue;
        }
        int rc = run_direct_argv_live(argv, wd, env);
        if (rc != 0) {
            return std::unexpected(std::format("error: task '{}' step {} ('{}') exited with code {}",
                label, si + 1, argv[0], rc));
        }
    }
    return {};
}

[[nodiscard]] inline auto run_post_build_hooks(
    const ParsedBuildCf& parsed,
    const ExecutableSpec& exe,
    const std::filesystem::path& manifest_dir,
    const std::filesystem::path& built_bin,
    const std::filesystem::path& runtime_dir,
    const std::string& target_triple,
    bool dry_run = false
) -> std::expected<void, std::string> {
    if (exe.post_build.empty()) return {};
    auto ctx = make_task_expand_context(parsed, manifest_dir, runtime_dir, target_triple);
    std::error_code ec;
    auto abs_bin = std::filesystem::weakly_canonical(built_bin, ec);
    const std::string bin_s = (!ec && !abs_bin.empty()) ? abs_bin.string() : built_bin.string();
    if (!exe.name.empty()) ctx.target_outputs[exe.name] = bin_s;
    if (!exe.var_name.empty()) ctx.target_outputs[exe.var_name] = bin_s;

    for (const auto& ref : exe.post_build) {
        const TaskSpec* matched_task = nullptr;
        for (const auto& t : parsed.tasks) {
            if (t.var_name == ref || t.name == ref) {
                matched_task = &t;
                break;
            }
        }
        if (matched_task) {
            if (auto r = execute_single_task(*matched_task, ctx, manifest_dir, {}, dry_run, /*force=*/false); !r) {
                return r;
            }
            continue;
        }
        const PreBuildCommandSpec* matched_step = nullptr;
        for (const auto& pb : parsed.pre_build_commands) {
            if (pb.var_name == ref || pb.command == ref) {
                matched_step = &pb;
                break;
            }
        }
        if (matched_step) {
            std::vector<std::string> argv;
            argv.push_back(expand_task_placeholders(matched_step->command, ctx));
            for (const auto& a : matched_step->args) argv.push_back(expand_task_placeholders(a, ctx));
            std::filesystem::path wd = manifest_dir;
            if (!matched_step->work_dir.empty()) {
                wd = expand_task_placeholders(matched_step->work_dir, ctx);
                if (wd.is_relative()) wd = manifest_dir / wd;
            }
            if (dry_run) {
                std::println("[dry-run] PostBuild '{}':", ref);
                print_dry_run_step(argv, wd, {});
                continue;
            }
            int rc = run_direct_argv_live(argv, wd, {});
            if (rc != 0) {
                return std::unexpected(std::format("error: PostBuild hook '{}' exited with code {}", ref, rc));
            }
            continue;
        }
        return std::unexpected(std::format("error: unknown PostBuild hook '{}' on executable '{}'", ref, exe.name));
    }
    return {};
}

[[nodiscard]] inline auto run_task_command(
    const std::filesystem::path& bcf_path,
    const std::string& task_filter,
    const std::vector<std::string>& extra_args,
    const std::filesystem::path& runtime_dir,
    const std::string& target_triple,
    bool list_only,
    bool dry_run,
    bool force
) -> int {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(bcf_path, ec) || ec) {
        std::println(stderr, "error: build.cf not found at '{}'", bcf_path.string());
        return 1;
    }
    auto parsed = parse_build_cf(bcf_path, target_triple);
    if (!parsed) {
        std::println(stderr, "error parsing {}: {}", bcf_path.string(), parsed.error());
        return 1;
    }
    std::filesystem::path manifest_dir = bcf_path.parent_path().empty() ? std::filesystem::path(".") : bcf_path.parent_path();
    auto ctx = make_task_expand_context(*parsed, manifest_dir, runtime_dir, target_triple);

    if (list_only || task_filter.empty()) {
        if (parsed->tasks.empty()) {
            std::println("No build.Task targets declared in {}.", bcf_path.string());
            return 0;
        }
        std::println("Tasks in {}:", bcf_path.string());
        std::size_t max_w = 0;
        for (const auto& t : parsed->tasks) {
            std::string nm = !t.name.empty() ? t.name : t.var_name;
            max_w = std::max(max_w, nm.size());
        }
        for (const auto& t : parsed->tasks) {
            std::string nm = !t.name.empty() ? t.name : t.var_name;
            if (!t.description.empty()) {
                std::println("  {:<{}}  {}", nm, max_w, t.description);
            } else {
                std::println("  {}", nm);
            }
        }
        return 0;
    }

    auto find_task = [&](std::string_view ref) -> const TaskSpec* {
        for (const auto& t : parsed->tasks) {
            if (t.name == ref || t.var_name == ref) return &t;
        }
        return nullptr;
    };
    auto find_exe = [&](std::string_view ref) -> const ExecutableSpec* {
        for (const auto& e : parsed->executables) {
            if (e.name == ref || e.var_name == ref) return &e;
        }
        return nullptr;
    };
    auto find_test = [&](std::string_view ref) -> const TestSpec* {
        for (const auto& ts : parsed->tests) {
            if (ts.name == ref || ts.var_name == ref) return &ts;
        }
        return nullptr;
    };

    const TaskSpec* root_task = find_task(task_filter);
    if (!root_task) {
        std::println(stderr, "error: unknown task '{}' in {}", task_filter, bcf_path.string());
        if (!parsed->tasks.empty()) {
            std::println(stderr, "Available tasks:");
            for (const auto& t : parsed->tasks) {
                std::println(stderr, "  {}", !t.name.empty() ? t.name : t.var_name);
            }
        }
        return 1;
    }

    enum class DepKind { Task, Exe, Test, WorkspaceTarget };
    struct DepAction {
        DepKind kind;
        std::string key;
        const TaskSpec* task{nullptr};
        const ExecutableSpec* exe{nullptr};
        const TestSpec* test{nullptr};
        std::filesystem::path ws_member_dir{};
        std::string ws_target{};
    };

    std::vector<DepAction> plan_order;
    std::unordered_set<std::string> done_keys;
    std::vector<std::string> active_stack;

    auto visit_task = [&](auto& self, const TaskSpec& t) -> std::expected<void, std::string> {
        const std::string tkey = "task:" + (!t.name.empty() ? t.name : t.var_name);
        if (done_keys.contains(tkey)) return {};
        const std::string label = !t.name.empty() ? t.name : t.var_name;
        if (auto it = std::find(active_stack.begin(), active_stack.end(), label); it != active_stack.end()) {
            std::string cycle;
            for (; it != active_stack.end(); ++it) cycle += *it + " -> ";
            cycle += label;
            return std::unexpected(std::format("error: cyclic task dependency: {}", cycle));
        }
        active_stack.push_back(label);
        for (const auto& dep_ref : t.depends_on) {
            if (auto colon = dep_ref.find(':'); colon != std::string::npos) {
                std::string mref = dep_ref.substr(0, colon);
                std::string tref = dep_ref.substr(colon + 1);
                std::filesystem::path mdir = manifest_dir / mref;
                if (!std::filesystem::is_directory(mdir, ec)) {
                    active_stack.pop_back();
                    return std::unexpected(std::format("error: workspace member '{}' in dependency '{}' not found", mref, dep_ref));
                }
                std::string key = "ws:" + dep_ref;
                if (done_keys.insert(key).second) {
                    plan_order.push_back(DepAction{DepKind::WorkspaceTarget, key, nullptr, nullptr, nullptr, mdir, tref});
                }
                continue;
            }
            if (const auto* dt = find_task(dep_ref)) {
                if (auto r = self(self, *dt); !r) {
                    active_stack.pop_back();
                    return r;
                }
                continue;
            }
            if (const auto* ex = find_exe(dep_ref)) {
                std::string key = "exe:" + ex->name;
                if (done_keys.insert(key).second) {
                    plan_order.push_back(DepAction{DepKind::Exe, key, nullptr, ex, nullptr, {}, {}});
                }
                continue;
            }
            if (const auto* ts = find_test(dep_ref)) {
                std::string key = "test:" + ts->name;
                if (done_keys.insert(key).second) {
                    plan_order.push_back(DepAction{DepKind::Test, key, nullptr, nullptr, ts, {}, {}});
                }
                continue;
            }
            active_stack.pop_back();
            return std::unexpected(std::format("error: unknown dependency '{}' referenced by task '{}'", dep_ref, label));
        }
        active_stack.pop_back();
        done_keys.insert(tkey);
        plan_order.push_back(DepAction{DepKind::Task, tkey, &t, nullptr, nullptr, {}, {}});
        return {};
    };

    if (auto vr = visit_task(visit_task, *root_task); !vr) {
        std::println(stderr, "{}", vr.error());
        return 1;
    }

    const std::string self_bin = ctx.cfire_bin;
    for (const auto& act : plan_order) {
        if (act.kind == DepKind::Exe) {
            std::vector<std::string> argv{self_bin, "build", bcf_path.string(), act.exe->name};
            if (!target_triple.empty()) {
                argv.push_back("--target");
                argv.push_back(target_triple);
            }
            if (dry_run) {
                std::println("[dry-run] build executable '{}':", act.exe->name);
                print_dry_run_step(argv, manifest_dir, {});
            } else {
                int rc = run_direct_argv_live(argv, manifest_dir, {});
                if (rc != 0) {
                    std::println(stderr, "error: building dependency '{}' failed (exit {})", act.exe->name, rc);
                    return rc;
                }
            }
        } else if (act.kind == DepKind::Test) {
            std::vector<std::string> argv{self_bin, "test", bcf_path.string(), act.test->name};
            if (dry_run) {
                std::println("[dry-run] run test '{}':", act.test->name);
                print_dry_run_step(argv, manifest_dir, {});
            } else {
                int rc = run_direct_argv_live(argv, manifest_dir, {});
                if (rc != 0) {
                    std::println(stderr, "error: test dependency '{}' failed (exit {})", act.test->name, rc);
                    return rc;
                }
            }
        } else if (act.kind == DepKind::WorkspaceTarget) {
            auto abs_mdir = std::filesystem::weakly_canonical(act.ws_member_dir, ec);
            if (ec || abs_mdir.empty()) abs_mdir = std::filesystem::absolute(act.ws_member_dir, ec);
            std::vector<std::string> argv{self_bin, "build", ".", act.ws_target};
            if (!target_triple.empty()) {
                argv.push_back("--target");
                argv.push_back(target_triple);
            }
            if (dry_run) {
                std::println("[dry-run] build workspace target '{}:{}':", act.ws_member_dir.string(), act.ws_target);
                print_dry_run_step(argv, abs_mdir, {});
            } else {
                int rc = run_direct_argv_live(argv, abs_mdir, {});
                if (rc != 0) {
                    std::println(stderr, "error: workspace dependency '{}:{}' failed (exit {})",
                        act.ws_member_dir.string(), act.ws_target, rc);
                    return rc;
                }
            }
        } else if (act.kind == DepKind::Task && act.task != nullptr) {
            const bool is_root = (act.task == root_task);
            auto r = execute_single_task(*act.task, ctx, manifest_dir, is_root ? extra_args : std::vector<std::string>{}, dry_run, force);
            if (!r) {
                std::println(stderr, "{}", r.error());
                return 1;
            }
        }
    }
    return 0;
}

[[nodiscard]] inline auto workspace_member_matches(
    const std::string& raw_member,
    const std::filesystem::path& member_dir,
    const std::string& filter
) -> bool {
    if (filter.empty()) return false;
    std::string norm_m = std::filesystem::path(raw_member).lexically_normal().generic_string();
    std::string norm_f = std::filesystem::path(filter).lexically_normal().generic_string();
    if (norm_m == norm_f || raw_member == filter) return true;
    if (member_dir.filename().string() == filter) return true;
    if (norm_m.ends_with("/" + norm_f)) return true;
    return false;
}

[[nodiscard]] inline auto try_run_workspace_fanout(
    std::string_view sub,
    const std::filesystem::path& target_path,
    const std::vector<std::string>& member_filters,
    int argc,
    char** argv,
    const std::filesystem::path& runtime_dir,
    bool require_workspace_only = true
) -> std::optional<int> {
    std::error_code ec;
    std::filesystem::path bcf_path;
    std::filesystem::path raw_t = target_path.empty() ? std::filesystem::path(".") : target_path;
    if ((sub == "check" || sub == "fix" || sub == "fmt") &&
        raw_t.filename() == "build.cf" && member_filters.empty()) {
        return std::nullopt;
    }
    if (raw_t.filename() == "build.cf" && std::filesystem::is_regular_file(raw_t, ec)) {
        bcf_path = raw_t;
    } else if (std::filesystem::is_directory(raw_t, ec) && std::filesystem::is_regular_file(raw_t / "build.cf", ec)) {
        bcf_path = raw_t / "build.cf";
    } else {
        if (!member_filters.empty()) {
            std::println(stderr, "error: --member requires a build.cf declaring build.Workspace");
            return 1;
        }
        return std::nullopt;
    }

    auto parsed = parse_build_cf(bcf_path);
    if (!parsed) return std::nullopt;
    if (parsed->workspace_members.empty()) {
        if (!member_filters.empty()) {
            std::println(stderr, "error: --member requires build.Workspace in {}", bcf_path.string());
            return 1;
        }
        return std::nullopt;
    }
    if (require_workspace_only && member_filters.empty()) {
        if ((sub == "build" && !parsed->executables.empty()) ||
            ((sub == "test" || sub == "bench") && !parsed->tests.empty())) {
            return std::nullopt;
        }
    }

    std::filesystem::path ws_root = bcf_path.parent_path().empty() ? std::filesystem::path(".") : bcf_path.parent_path();
    std::vector<std::pair<std::string, std::filesystem::path>> selected;
    if (member_filters.empty()) {
        for (const auto& m : parsed->workspace_members) {
            selected.emplace_back(m, (ws_root / m).lexically_normal());
        }
    } else {
        for (const auto& mf : member_filters) {
            bool matched = false;
            for (const auto& m : parsed->workspace_members) {
                std::filesystem::path md = (ws_root / m).lexically_normal();
                if (workspace_member_matches(m, md, mf)) {
                    auto dup = std::find_if(selected.begin(), selected.end(), [&](const auto& p) { return p.first == m; });
                    if (dup == selected.end()) selected.emplace_back(m, md);
                    matched = true;
                }
            }
            if (!matched) {
                std::println(stderr, "error: unknown workspace member '{}' in {}", mf, bcf_path.string());
                std::println(stderr, "Available members:");
                for (const auto& m : parsed->workspace_members) std::println(stderr, "  {}", m);
                return 1;
            }
        }
    }

    // Build forwarded flags (strip `--member`, original target dir/build.cf, preserve `-- <args>`).
    // Resolve relative path flags against the caller's original CWD before running each member inside `mdir`.
    const auto original_cwd = std::filesystem::current_path(ec);
    static const std::unordered_set<std::string_view> kPathFlags = {
        "--sysroot", "--include", "--link-lib", "--entitlements",
        "--provisioning-profile", "--icon", "--output", "-o"
    };
    auto resolve_fwd_path_val = [&](std::string_view flag, std::string_view raw_val) -> std::string {
        if (raw_val.empty() || original_cwd.empty() || !kPathFlags.contains(flag)) {
            return std::string(raw_val);
        }
        std::filesystem::path vp(raw_val);
        if (vp.is_absolute()) return std::string(raw_val);
        std::filesystem::path cand = (original_cwd / vp).lexically_normal();
        std::error_code pec;
        if (flag == "--output" || flag == "-o" || std::filesystem::exists(cand, pec)) {
            return cand.string();
        }
        return std::string(raw_val);
    };
    std::vector<std::string> fwd_flags;
    std::vector<std::string> trailing_args;
    bool after_dashdash = false;
    bool skipped_target = false;
    static const std::unordered_set<std::string_view> kValueFlags = {
        "--target", "--sysroot", "--backend", "--web-profile", "--subsystem",
        "--name", "--app-name", "--bundle-id", "--icon", "--device",
        "--ios-min", "--macos-min", "--sign", "--sign-identifier",
        "--provisioning-profile", "--entitlements", "--expect-alive", "--screenshot",
        "--port", "-p", "--link-lib", "--include", "--pkg-config", "--define", "-D",
        "--only", "--filter", "--arg", "--fuzz-runs", "--seed", "--bench-time",
        "--timeout", "--mem-limit", "--output", "-o", "--cxx", "--cc", "--emxx", "--ar", "--ld"
    };
    for (int i = 2; i < argc; ++i) {
        std::string_view a = argv[i];
        if (after_dashdash) {
            trailing_args.emplace_back(a);
            continue;
        }
        if (a == "--") {
            after_dashdash = true;
            continue;
        }
        if (a == "--member") {
            if (i + 1 < argc) ++i;
            continue;
        }
        if (a.starts_with("--member=")) continue;
        if (kValueFlags.contains(a) && i + 1 < argc) {
            fwd_flags.emplace_back(a);
            fwd_flags.push_back(resolve_fwd_path_val(a, argv[++i]));
            continue;
        }
        if (auto eq = a.find('='); eq != std::string_view::npos) {
            std::string_view fk = a.substr(0, eq);
            if (kPathFlags.contains(fk)) {
                fwd_flags.push_back(std::format("{}={}", fk, resolve_fwd_path_val(fk, a.substr(eq + 1))));
                continue;
            }
        }
        if (a.starts_with("-")) {
            fwd_flags.emplace_back(a);
            continue;
        }
        if (!skipped_target) {
            std::filesystem::path ap(a);
            if (ap == raw_t || ap.filename() == "build.cf" || std::filesystem::is_directory(ap, ec)) {
                skipped_target = true;
                continue;
            }
        }
        fwd_flags.emplace_back(a);
    }

    const std::string self_bin = resolve_self_cfire_binary(runtime_dir).string();
    struct MemberResult {
        std::string name;
        int rc{0};
        std::uint64_t elapsed_ms{0};
    };
    std::vector<MemberResult> results;
    int overall_rc = 0;

    for (const auto& [mname, mdir] : selected) {
        if (!std::filesystem::is_directory(mdir, ec) || ec) {
            std::println(stderr, "error: workspace member directory '{}' does not exist", mdir.string());
            results.push_back(MemberResult{mname, 1, 0});
            overall_rc = 1;
            continue;
        }
        auto abs_mdir = std::filesystem::weakly_canonical(mdir, ec);
        if (ec || abs_mdir.empty()) abs_mdir = std::filesystem::absolute(mdir, ec);
        std::println("==> [workspace {}] cfire {} .", mname, sub);
        std::vector<std::string> child_argv;
        child_argv.push_back(self_bin);
        child_argv.emplace_back(sub);
        for (const auto& f : fwd_flags) child_argv.push_back(f);
        child_argv.emplace_back(".");
        if (after_dashdash) {
            child_argv.emplace_back("--");
            for (const auto& ta : trailing_args) child_argv.push_back(ta);
        }
        auto t0 = std::chrono::steady_clock::now();
        int rc = run_direct_argv_live(child_argv, abs_mdir, {});
        auto ms = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
        results.push_back(MemberResult{mname, rc, ms});
        if (rc != 0) overall_rc = rc;
    }

    std::println("\nWorkspace '{}' summary ({} member(s)):", sub, results.size());
    std::size_t max_w = 0;
    for (const auto& r : results) max_w = std::max(max_w, r.name.size());
    for (const auto& r : results) {
        std::println("  {:<{}}  {}  ({} ms)", r.name, max_w, r.rc == 0 ? "PASS" : "FAIL", r.elapsed_ms);
    }
    return overall_rc;
}

} // namespace cfire::build
