#pragma once
// tests/unit/test_build_tasks_and_signing.hpp — Regression tests for CF-278 through CF-283:
// build.Task + PostBuild, standalone CLI codesigning, RunEnv/RunArgs/RunWorkDir,
// build.Workspace fan-out, and path-based LinkLibs.

#include "../test_harness.hpp"
#include "../../src/build/tasks.hpp"

#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace test_build_tasks_and_signing_detail {

struct ScopedTestEnv {
    std::string key;
    std::optional<std::string> old_val{};

    ScopedTestEnv(std::string_view k, std::optional<std::string_view> new_val) : key(k) {
        if (const char* cur = std::getenv(key.c_str())) old_val = cur;
        apply(new_val);
    }
    ~ScopedTestEnv() {
        apply(old_val ? std::optional<std::string_view>(*old_val) : std::nullopt);
    }
    ScopedTestEnv(const ScopedTestEnv&) = delete;
    ScopedTestEnv& operator=(const ScopedTestEnv&) = delete;

private:
    void apply(std::optional<std::string_view> v) {
#if defined(_WIN32)
        ::_putenv_s(key.c_str(), v ? std::string(*v).c_str() : "");
#else
        if (v) ::setenv(key.c_str(), std::string(*v).c_str(), 1);
        else ::unsetenv(key.c_str());
#endif
    }
};

} // namespace test_build_tasks_and_signing_detail

void test_build_tasks_and_signing(const std::filesystem::path& /*rt_dir*/) {
    std::println("--- Running build.Task, CLI signing, Run profiles, Workspace & LinkLibs tests (CF-278..CF-283) ---");
    const std::string cfire = std::filesystem::absolute(cfire_exe()).string();

    // 1. Manifest parsing for CF-278..CF-283 + build.env/build.out/build.manifest_dir/build.cfire_bin
    {
        test_build_tasks_and_signing_detail::ScopedTestEnv ev("CFIRE_BT_TEST_ENV", "hello-env");
        ScopedTempDir parse_tmp("cfire_manifest_bt");
        auto bcf = parse_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "\n"
            "WS := build.Workspace({ Members: [\"apps/a\", \"apps/b\"] })\n"
            "\n"
            "After := build.Task(\"after\", {\n"
            "    Description: \"Post-build hook\",\n"
            "    Command: \"true\",\n"
            "})\n"
            "\n"
            "App := build.Executable({\n"
            "    Name: \"demo\",\n"
            "    Entry: \"main.cf\",\n"
            "    Subsystem: \"cli\",\n"
            "    LinkLibs: [\"vendor/libfoo.a\"],\n"
            "    SignIdentity: \"-\",\n"
            "    SignIdentifier: \"dev.cfire.demo\",\n"
            "    SignRequired: true,\n"
            "    RunEnv: { GREET: \"hi\", FROM_ENV: build.env(\"CFIRE_BT_TEST_ENV\", \"fb\") },\n"
            "    RunArgs: [\"--flag\", \"val\"],\n"
            "    RunWorkDir: \"sub\",\n"
            "    PostBuild: [After],\n"
            "})\n"
            "\n"
            "Smoke := build.Task(\"smoke\", {\n"
            "    Description: \"Run demo\",\n"
            "    DependsOn: [App],\n"
            "    Steps: [\n"
            "        { Command: build.out(App), Args: [\"--one\"], Env: { K: build.manifest_dir() } },\n"
            "        { Command: build.cfire_bin(), Args: [\"version\"] },\n"
            "    ],\n"
            "    Inputs: [\"in.txt\"],\n"
            "    Outputs: [\"out.txt\"],\n"
            "})\n"
        );
        auto parsed = cfire::build::parse_build_cf(bcf);
        require(parsed.has_value(), std::format("parse_build_cf failed: {}", parsed ? "" : parsed.error()));
        require(parsed->workspace_members.size() == 2 &&
                parsed->workspace_members[0] == "apps/a" &&
                parsed->workspace_members[1] == "apps/b",
            "build.Workspace members parsed");
        require(parsed->executables.size() == 1, "one executable parsed");
        const auto& exe = parsed->executables[0];
        require(exe.link_libs.size() == 1 && exe.link_libs[0].ends_with("vendor/libfoo.a"),
            "LinkLibs resolved relative to build.cf");
        require(exe.sign_identity == "-" && exe.sign_identifier == "dev.cfire.demo" &&
                exe.has_sign_required && exe.sign_required,
            "SignIdentity / SignIdentifier / SignRequired parsed");
        require(exe.run_args.size() == 2 && exe.run_args[0] == "--flag" && exe.run_args[1] == "val",
            "RunArgs parsed");
        require(!exe.run_work_dir.empty() && exe.run_work_dir.ends_with("sub"),
            "RunWorkDir resolved relative to build.cf");
        require(exe.run_env.size() == 2 &&
                exe.run_env[1].first == "FROM_ENV" && exe.run_env[1].second == "hello-env",
            "RunEnv + build.env() parsed");
        require(exe.post_build.size() == 1 && exe.post_build[0] == "After",
            "PostBuild target reference parsed");
        require(parsed->tasks.size() == 2, "two tasks parsed");
        const auto& smoke = parsed->tasks[1];
        require(smoke.name == "smoke" && smoke.description == "Run demo", "task metadata parsed");
        require(smoke.depends_on.size() == 1 && smoke.depends_on[0] == "App", "task DependsOn parsed");
        require(smoke.steps.size() == 2 &&
                smoke.steps[0].command == "${target.App.out}" &&
                smoke.steps[1].command == "${cfire_bin}",
            "build.out() and build.cfire_bin() lowered to placeholders");
        require(smoke.inputs.size() == 1 && smoke.outputs.size() == 1, "task Inputs/Outputs parsed");
    }

    // 2. Placeholder expansion unit check
    {
        cfire::build::TaskExpandContext ctx;
        ctx.manifest_dir = "/proj";
        ctx.out_dir = "/proj/out";
        ctx.os = "macos";
        ctx.arch = "arm64";
        ctx.cfire_bin = "/usr/bin/cfire";
        ctx.target_outputs["App"] = "/proj/out/myapp";
        std::string exp = cfire::build::expand_task_placeholders(
            "${manifest_dir}|${out_dir}|${target.App.out}|${os}|${arch}|${cfire_bin}", ctx);
        require(exp == "/proj|/proj/out|/proj/out/myapp|macos|arm64|/usr/bin/cfire",
            std::format("expand_task_placeholders mismatch: {}", exp));
    }

    // 3. CF-278: cfire task --list, --dry-run, cycle detection, freshness skip & PostBuild
    {
        ScopedTempDir task_tmp("cfire_tasks_e2e");
#if !defined(_WIN32)
        task_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "\n"
            "After := build.Task(\"after\", {\n"
            "    Description: \"PostBuild marker\",\n"
            "    Command: \"sh\",\n"
            "    Args: [\"-c\", `echo pb:${target.App.out} > postbuild.txt`],\n"
            "})\n"
            "\n"
            "App := build.Executable({\n"
            "    Name: \"taskapp\",\n"
            "    Entry: \"main.cf\",\n"
            "    PostBuild: [After],\n"
            "})\n"
            "\n"
            "Gen := build.Task(\"gen\", {\n"
            "    Description: \"Freshness test\",\n"
            "    Inputs: [\"in.txt\"],\n"
            "    Outputs: [\"out.txt\"],\n"
            "    Command: \"sh\",\n"
            "    Args: [\"-c\", \"echo run >> gen_count.txt && cp in.txt out.txt\"],\n"
            "})\n"
            "\n"
            "Smoke := build.Task(\"smoke\", {\n"
            "    Description: \"Build and run\",\n"
            "    DependsOn: [App],\n"
            "    Command: build.out(App),\n"
            "    Args: [\"def\"],\n"
            "    Env: { TASK_MSG: \"from-task\" },\n"
            "})\n"
            "\n"
            "CycA := build.Task(\"cyc-a\", { DependsOn: [\"cyc-b\"], Command: \"true\" })\n"
            "CycB := build.Task(\"cyc-b\", { DependsOn: [\"cyc-a\"], Command: \"true\" })\n"
        );
        task_tmp.file("main.cf",
            "package main\n"
            "import \"core:os\"\n"
            "fn main() {\n"
            "    m := os.getenv(\"TASK_MSG\") or \"none\"\n"
            "    a := os.args()\n"
            "    mut s := \"\"\n"
            "    for i in 1..a.length() {\n"
            "        if i > 1 { s = s + \",\" }\n"
            "        s = s + a[i]\n"
            "    }\n"
            "    println(\"APP msg={m} args=[{s}]\")\n"
            "}\n"
        );
        task_tmp.file("in.txt", "hello\n");

        auto ls = run_process({cfire, "task", "--list"}, task_tmp.path, 30);
        require(ls.exit_code == 0 && ls.out.contains("smoke") && ls.out.contains("Build and run"),
            "cfire task --list lists declared tasks");

        auto dr = run_process({cfire, "task", "smoke", "--dry-run"}, task_tmp.path, 30);
        require(dr.exit_code == 0 && dr.out.contains("[dry-run]") && dr.out.contains("taskapp"),
            "cfire task --dry-run prints resolved actions");

        auto cyc = run_process({cfire, "task", "cyc-a"}, task_tmp.path, 30);
        require(cyc.exit_code != 0 && (cyc.out + cyc.err).contains("cyclic task dependency"),
            "cyclic task dependency fails with diagnostic");

        auto sm = run_process({cfire, "task", "smoke", "--", "extra1"}, task_tmp.path, 120);
        require(sm.exit_code == 0 && sm.out.contains("APP msg=from-task args=[def,extra1]"),
            std::format("cfire task smoke builds DependsOn, passes Env + -- args (rc={}, out={}, err={})",
                sm.exit_code, sm.out, sm.err));
        auto pb = cfire::fs::read_text(task_tmp.path / "postbuild.txt").value_or("");
        require(pb.contains("pb:") && pb.contains("taskapp"),
            std::format("PostBuild hook executed with target.App.out (got '{}')", pb));

        auto g1 = run_process({cfire, "task", "gen"}, task_tmp.path, 30);
        require(g1.exit_code == 0, "first gen task run succeeds");
        auto g2 = run_process({cfire, "task", "gen"}, task_tmp.path, 30);
        require(g2.exit_code == 0 && g2.out.contains("skipping task 'gen'"),
            "second gen task run skips when Outputs are up to date");
        auto g3 = run_process({cfire, "task", "gen", "--force"}, task_tmp.path, 30);
        require(g3.exit_code == 0 && !g3.out.contains("skipping task 'gen'"),
            "cfire task --force bypasses freshness skip");
        auto glog = cfire::fs::read_text(task_tmp.path / "gen_count.txt").value_or("");
        std::size_t gcount = static_cast<std::size_t>(std::count(glog.begin(), glog.end(), '\n'));
        require(gcount == 2, std::format("gen ran exactly twice (got {})", gcount));
#endif
    }

    // 4. CF-279 & CF-280: standalone CLI codesigning (macOS) + RunEnv/RunArgs/RunWorkDir
    {
        ScopedTempDir run_tmp("cfire_sign_run");
        std::error_code ec;
        std::filesystem::create_directories(run_tmp.path / "sub", ec);
        run_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "\n"
            "Cli := build.Executable({\n"
            "    Name: \"signcli\",\n"
            "    Entry: \"main.cf\",\n"
            "    Subsystem: \"cli\",\n"
            "    SignIdentity: \"-\",\n"
            "    SignIdentifier: \"dev.cfire.unittest\",\n"
            "    RunEnv: { GREET: \"default-hi\" },\n"
            "    RunArgs: [\"--def\"],\n"
            "    RunWorkDir: \"sub\",\n"
            "})\n"
            "\n"
            "Missing := build.Executable({\n"
            "    Name: \"misscli\",\n"
            "    Entry: \"other.cf\",\n"
            "    Subsystem: \"cli\",\n"
            "    SignIdentity: \"NonExistentIdentityCfireTest\",\n"
            "})\n"
            "\n"
            "ReqMissing := build.Executable({\n"
            "    Name: \"reqmisscli\",\n"
            "    Entry: \"other.cf\",\n"
            "    Subsystem: \"cli\",\n"
            "    SignIdentity: \"NonExistentIdentityCfireTest\",\n"
            "    SignRequired: true,\n"
            "})\n"
        );
        run_tmp.file("main.cf",
            "package main\n"
            "import \"core:os\"\n"
            "fn main() {\n"
            "    g := os.getenv(\"GREET\") or \"missing\"\n"
            "    a := os.args()\n"
            "    mut s := \"\"\n"
            "    for i in 1..a.length() {\n"
            "        if i > 1 { s = s + \",\" }\n"
            "        s = s + a[i]\n"
            "    }\n"
            "    wd := os.cwd()\n"
            "    println(\"GREET={g} ARGS=[{s}] CWD={wd}\")\n"
            "}\n"
        );
        run_tmp.file("other.cf", "package main\nfn main() { println(\"ok\") }\n");

#if defined(__APPLE__)
        auto b1 = run_process({cfire, "build", "signcli"}, run_tmp.path, 120);
        require(b1.exit_code == 0, std::format("build signcli failed: {}{}", b1.out, b1.err));
        auto dv1 = run_process({"codesign", "-dvv", (run_tmp.path / "signcli").string()}, run_tmp.path, 30);
        require((dv1.out + dv1.err).contains("Identifier=dev.cfire.unittest"),
            "codesign sets SignIdentifier on standalone CLI binary");
        auto v1 = run_process({"codesign", "--verify", "--strict", (run_tmp.path / "signcli").string()}, run_tmp.path, 30);
        require(v1.exit_code == 0, "codesign --verify --strict passes");

        auto b2 = run_process({cfire, "build", "signcli", "--sign-identifier", "dev.cfire.override"}, run_tmp.path, 120);
        require(b2.exit_code == 0, "build signcli --sign-identifier succeeds (even on cache hit)");
        auto dv2 = run_process({"codesign", "-dvv", (run_tmp.path / "signcli").string()}, run_tmp.path, 30);
        require((dv2.out + dv2.err).contains("Identifier=dev.cfire.override"),
            "--sign-identifier overrides manifest SignIdentifier");

        auto m_soft = run_process({cfire, "build", "misscli"}, run_tmp.path, 120);
        require(m_soft.exit_code == 0 && (m_soft.out + m_soft.err).contains("skipping codesign"),
            "missing cert soft-warns on default build");
        auto m_rel = run_process({cfire, "build", "misscli", "--release"}, run_tmp.path, 120);
        require(m_rel.exit_code != 0, "missing cert hard-fails under --release");
        auto m_req = run_process({cfire, "build", "reqmisscli"}, run_tmp.path, 120);
        require(m_req.exit_code != 0, "missing cert hard-fails under SignRequired: true");
#endif

        auto r_def = run_process({cfire, "run", "signcli"}, run_tmp.path, 120);
        require(r_def.exit_code == 0 && r_def.out.contains("GREET=default-hi") &&
                r_def.out.contains("ARGS=[--def]") && r_def.out.contains("sub"),
            std::format("cfire run applies RunEnv/RunArgs/RunWorkDir (got '{}')", r_def.out));
        {
            test_build_tasks_and_signing_detail::ScopedTestEnv g("GREET", "env-override");
            auto r_env = run_process({cfire, "run", "signcli"}, run_tmp.path, 120);
            require(r_env.exit_code == 0 && r_env.out.contains("GREET=env-override"),
                "process env overrides RunEnv default");
        }
        auto r_args = run_process({cfire, "run", "signcli", "--", "custom"}, run_tmp.path, 120);
        require(r_args.exit_code == 0 && r_args.out.contains("ARGS=[custom]"),
            "trailing -- args replace RunArgs");
        auto r_empty = run_process({cfire, "run", "signcli", "--"}, run_tmp.path, 120);
        require(r_empty.exit_code == 0 && r_empty.out.contains("ARGS=[]"),
            "bare trailing -- suppresses RunArgs");
    }

    // 5. CF-281: build.Workspace fan-out and --member filter
    {
        ScopedTempDir ws_tmp("cfire_ws_e2e");
        std::error_code ec;
        std::filesystem::create_directories(ws_tmp.path / "apps" / "a", ec);
        std::filesystem::create_directories(ws_tmp.path / "apps" / "b", ec);
        ws_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "WS := build.Workspace({ Members: [\"apps/a\", \"apps/b\"] })\n"
        );
        for (std::string_view m : {"a", "b"}) {
            ws_tmp.file(std::format("apps/{}/build.cf", m),
                std::format(
                    "package build\n"
                    "import \"core:build\"\n"
                    "\n"
                    "App := build.Executable({{\n"
                    "    Name: \"app_{}\",\n"
                    "    Entry: \"main.cf\",\n"
                    "}})\n", m));
            ws_tmp.file(std::format("apps/{}/main.cf", m),
                std::format("package main\n\nfn main() {{\n    println(\"ws {} ok\")\n}}\n", m));
        }
        auto wchk = run_process({cfire, "check"}, ws_tmp.path, 60);
        require(wchk.exit_code == 0 && wchk.out.contains("apps/a") && wchk.out.contains("apps/b") &&
                wchk.out.contains("Workspace 'check' summary"),
            "workspace cfire check fans out across all members");
        auto wfmt = run_process({cfire, "fmt", "--check"}, ws_tmp.path, 60);
        require(wfmt.exit_code == 0 && wfmt.out.contains("Workspace 'fmt' summary"),
            std::format("workspace cfire fmt --check fans out across all members (rc={}, out={}, err={})",
                wfmt.exit_code, wfmt.out, wfmt.err));
        auto wb = run_process({cfire, "build", "--member", "a"}, ws_tmp.path, 120);
        require(wb.exit_code == 0 && wb.out.contains("apps/a") && !wb.out.contains("apps/b"),
            "--member filters workspace build to matching member");
        auto wbad = run_process({cfire, "check", "--member", "nope"}, ws_tmp.path, 30);
        require(wbad.exit_code != 0 && (wbad.out + wbad.err).contains("unknown workspace member"),
            "unknown --member returns clear error");
    }

    // 6. CF-283: Path-based LinkLibs static archive in build.Executable and build.Test
#if !defined(_WIN32)
    {
        ScopedTempDir ll_tmp("cfire_linklibs_e2e");
        std::error_code ec;
        std::filesystem::create_directories(ll_tmp.path / "vendor", ec);
        ll_tmp.file("vendor/foo.c", "int foo_add(int a, int b) { return a + b; }\n");
        ll_tmp.file("vendor/foo.h", "#pragma once\nint foo_add(int a, int b);\n");
        auto cc_r = run_process({"cc", "-c", "vendor/foo.c", "-o", "vendor/foo.o"}, ll_tmp.path, 30);
        require(cc_r.exit_code == 0, "compile vendor/foo.c");
        auto ar_r = run_process({"ar", "rcs", "vendor/libfoo.a", "vendor/foo.o"}, ll_tmp.path, 30);
        require(ar_r.exit_code == 0, "archive vendor/libfoo.a");

        ll_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "App := build.Executable({ Name: \"llapp\", Entry: \"main.cf\", LinkLibs: [\"vendor/libfoo.a\"], Includes: [\"vendor\"] })\n"
            "T := build.Test({ Name: \"lltest\", Entry: \"main_test.cf\", LinkLibs: [\"vendor/libfoo.a\"], Includes: [\"vendor\"] })\n"
        );
        ll_tmp.file("main.cf", "package main\nimport c \"foo.h\"\nfn main() { println(\"sum={c.foo_add(19, 23)}\") }\n");
        ll_tmp.file("main_test.cf", "package main\nimport c \"foo.h\"\ntest \"ll\" { assert_eq(c.foo_add(19, 23), 42) }\n");

        auto lb = run_process({cfire, "build"}, ll_tmp.path, 120);
        require(lb.exit_code == 0, std::format("LinkLibs cfire build failed: {}{}", lb.out, lb.err));
        auto lr = run_process({(ll_tmp.path / "llapp").string()}, ll_tmp.path, 30);
        require(lr.exit_code == 0 && lr.out.contains("sum=42"), "LinkLibs binary runs and returns 42");
        auto lt = run_process({cfire, "test", "--no-cache"}, ll_tmp.path, 120);
        require(lt.exit_code == 0 && lt.out.contains("PASS"), "LinkLibs cfire test passes");
    }
#endif

    std::println("--- PASS: test_build_tasks_and_signing");
}
