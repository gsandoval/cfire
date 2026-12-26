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
        // CF-286: workspace member test reading relative ./fixture.txt must run with cwd = member dir
        ws_tmp.file("apps/a/fixture.txt", "member-cwd-ok\n");
        ws_tmp.file("apps/a/main_test.cf",
            "package main\n"
            "import \"core:fs\"\n"
            "\n"
            "test \"reads relative fixture inside member cwd\" {\n"
            "    raw := try fs.read_text(\"./fixture.txt\")\n"
            "    assert(raw.contains(\"member-cwd-ok\"))\n"
            "}\n"
        );
        ws_tmp.file("apps/b/main_test.cf",
            "package main\n"
            "\n"
            "test \"ws b ok\" {\n"
            "    assert_eq(1 + 1, 2)\n"
            "}\n"
        );
        auto wchk = run_process({cfire, "check"}, ws_tmp.path, 60);
        require(wchk.exit_code == 0 && wchk.out.contains("apps/a") && wchk.out.contains("apps/b") &&
                wchk.out.contains("Workspace 'check' summary"),
            "workspace cfire check fans out across all members");
        auto wtest = run_process({cfire, "test", "--no-cache"}, ws_tmp.path, 120);
        require(wtest.exit_code == 0 && wtest.out.contains("Workspace 'test' summary"),
            std::format("workspace cfire test runs members in member CWD (rc={}, out={}, err={})",
                wtest.exit_code, wtest.out, wtest.err));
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

    // 7. CF-284 & CF-287: Sema manifest parity + heterogeneous DependsOn/PostBuild + top-level build.* helpers
    {
        test_build_tasks_and_signing_detail::ScopedTestEnv ev("CFIRE_TOP_ENV", "top-val");
        ScopedTempDir sema_tmp("cfire_manifest_sema_parity");
        auto bcf = sema_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "\n"
            "top_env := build.env(\"CFIRE_TOP_ENV\", \"fallback\")\n"
            "top_os := build.os()\n"
            "top_arch := build.arch()\n"
            "top_dir := build.manifest_dir()\n"
            "top_cfire := build.cfire_bin()\n"
            "\n"
            "Pkg := build.Package({\n"
            "    LinkLibs: [\"vendor/a.a\"],\n"
            "    Backend: \"c\",\n"
            "    SwiftBridgingHeader: \"Bridge.h\",\n"
            "})\n"
            "\n"
            "WS := build.Workspace({ Members: [\"apps/a\"] })\n"
            "\n"
            "After := build.Task(\"after\", {\n"
            "    Description: \"Post hook\",\n"
            "    Command: top_cfire,\n"
            "    Args: [\"version\"],\n"
            "    Env: { K: top_env, OS: top_os, ARCH: top_arch, DIR: top_dir },\n"
            "})\n"
            "\n"
            "App := build.Executable({\n"
            "    Name: \"parityapp\",\n"
            "    Entry: \"main.cf\",\n"
            "    Backend: \"c\",\n"
            "    LinkLibs: [\"vendor/a.a\"],\n"
            "    SignIdentity: \"-\",\n"
            "    SignIdentifier: \"dev.cfire.parity\",\n"
            "    SignRequired: false,\n"
            "    RunEnv: { K: top_env },\n"
            "    RunArgs: [\"--x\"],\n"
            "    RunWorkDir: \".\",\n"
            "    PostBuild: [After, \"after\"],\n"
            "    Entitlements: \"ent.plist\",\n"
            "    ProvisioningProfile: \"dev.mobileprovision\",\n"
            "    PrivacyManifest: \"PrivacyInfo.xcprivacy\",\n"
            "    SceneDelegate: \"Scene.swift\",\n"
            "    SwiftBridgingHeader: \"Bridge.h\",\n"
            "    Version: \"1.0.0\",\n"
            "    BuildNumber: \"42\",\n"
            "    Resources: [\"res\"],\n"
            "    IosMin: \"17.0\",\n"
            "    IosOrientations: [\"portrait\"],\n"
            "    IosDeviceFamily: [1, 2],\n"
            "    InfoPlist: { NSHumanReadableCopyright: \"demo\" },\n"
            "})\n"
            "\n"
            "top_out := build.out(App)\n"
            "\n"
            "T := build.Test({\n"
            "    Name: \"paritytest\",\n"
            "    Entry: \"main_test.cf\",\n"
            "    Backend: \"c\",\n"
            "    LinkLibs: [\"vendor/a.a\"],\n"
            "    Timeout: 30,\n"
            "    MemLimit: 512,\n"
            "    Env: { K: top_env },\n"
            "})\n"
            "\n"
            "Smoke := build.Task(\"smoke\", {\n"
            "    Description: \"Mixed DependsOn and Steps\",\n"
            "    DependsOn: [App, \"../studio/engine:mechadrop\"],\n"
            "    Steps: [\n"
            "        { Command: top_out, Args: [\"a\"] },\n"
            "        { Command: top_cfire, Args: [\"version\"] },\n"
            "    ],\n"
            "    Inputs: [\"in.txt\"],\n"
            "    Outputs: [\"out.txt\"],\n"
            "})\n"
        );
        auto parsed = cfire::build::parse_build_cf(bcf);
        require(parsed.has_value(), std::format("CF-287 parse_build_cf failed: {}", parsed ? "" : parsed.error()));
        require(parsed->tasks.size() == 2 &&
                parsed->tasks[0].env.size() == 4 &&
                parsed->tasks[0].env[0].second == "top-val" &&
                parsed->tasks[1].steps.size() == 2 &&
                parsed->tasks[1].steps[0].command == "${target.App.out}",
            "CF-287 top-level build.env/os/arch/manifest_dir/cfire_bin/out bindings reused cleanly");

        auto chk = run_process({cfire, "check", bcf.string()}, sema_tmp.path, 30);
        require(chk.exit_code == 0,
            std::format("CF-284 cfire check build.cf failed (rc={}, out={}, err={})", chk.exit_code, chk.out, chk.err));

        auto bad_bcf = sema_tmp.file("bad_build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "Bad := build.NotARealThing()\n"
        );
        auto bad_parsed = cfire::build::parse_build_cf(bad_bcf);
        require(!bad_parsed.has_value() && bad_parsed.error().contains("INVALID-BUILD-VALUE"),
            "CF-287 typo'd top-level build.* call still rejected with INVALID-BUILD-VALUE");
    }

    // 8. CF-285: Flat-C11 sharded codegen must not leak user method types into unrelated stdlib shards
    //    and must include matching ABI headers whenever a shard transitively wraps runtime handles.
    {
        ScopedTempDir ws_time_tmp("cfire_c11_shard_ws_time");
        ws_time_tmp.file("main.cf",
            "package main\n"
            "import \"core:net/websocket\"\n"
            "import \"core:time\"\n"
            "import \"core:sync\"\n"
            "\n"
            "type FakeClient struct {\n"
            "    ws: websocket.Conn\n"
            "    counter: i64\n"
            "}\n"
            "\n"
            "fn (mut c: FakeClient) wait_for(ms: i64) -> bool {\n"
            "    c.counter = c.counter + ms\n"
            "    return c.counter > 0\n"
            "}\n"
            "\n"
            "fn (c: FakeClient) format() -> str {\n"
            "    return \"fake:{c.counter}\"\n"
            "}\n"
            "\n"
            "fn assert_true(cond: bool, msg: str) -> void! {\n"
            "    if !cond { return error(\"assert_true failed: {msg}\") }\n"
            "}\n"
            "\n"
            "fn verify_client(mut c: FakeClient) -> void! {\n"
            "    try assert_true(c.wait_for(5), \"wait_for\")\n"
            "    try assert_true(c.format() == \"fake:5\", \"format\")\n"
            "}\n"
            "\n"
            "fn main() {\n"
            "    t := time.now_ms()\n"
            "    assert(t > 0)\n"
            "    mut c := FakeClient{ws: websocket.Conn{}, counter: 0}\n"
            "    try verify_client(mut c)\n"
            "    println(\"shard-iso-ok\")\n"
            "}\n"
        );
        auto r = run_process({cfire, "build", "--backend", "c", "-o", "ws_time_app", "main.cf"}, ws_time_tmp.path, 120);
        require(r.exit_code == 0,
            std::format("CF-285 Flat-C11 build with websocket.Conn + core:time failed (rc={}, out={}, err={})",
                r.exit_code, r.out, r.err));
        auto run_r = run_process({(ws_time_tmp.path / "ws_time_app").string()}, ws_time_tmp.path, 30);
        require(run_r.exit_code == 0 && run_r.out.contains("shard-iso-ok"), "CF-285 binary executes cleanly");
        auto time_shard = ws_time_tmp.path / ".cfire" / "gen" / "shards" / "main" / "std_core_time.c";
        if (std::filesystem::exists(time_shard)) {
            auto ts_src = cfire::fs::read_text(time_shard).value_or("");
            require(!ts_src.contains("FakeClient") && !ts_src.contains("cfire_ws_conn_destroy"),
                "CF-285 std_core_time.c shard must not pull in unrelated FakeClient or cfire_ws_conn_destroy");
        }
    }

    // 9. CF-288: Drop-glue O(Exits * Locals) explosion guard across Flat-C11 and LLVM + defer cleanup accuracy
    {
        ScopedTempDir dg_tmp("cfire_drop_glue_scale");
        std::string src =
            "package main\n"
            "\n"
            "mut g_drops := 0\n"
            "\n"
            "fn fallible_step(x: i64, fail_at: i64) -> str! {\n"
            "    if x == fail_at { return error(\"boom-{x}\") }\n"
            "    return \"v{x}\"\n"
            "}\n"
            "\n"
            "fn many_tries(fail_at: i64) -> str! {\n"
            "    defer { g_drops = g_drops + 1 }\n";
        for (int i = 0; i < 60; ++i) {
            src += std::format("    s{} := try fallible_step({}, fail_at)\n", i, i);
        }
        src +=
            "    defer { g_drops = g_drops + 10 }\n";
        for (int i = 60; i < 120; ++i) {
            src += std::format("    _ = try fallible_step({}, fail_at)\n", i);
        }
        src +=
            "    return s0 + s59\n"
            "}\n"
            "\n"
            "fn main() {\n"
            "    g_drops = 0\n"
            "    r_ok := try many_tries(999)\n"
            "    assert_eq(r_ok, \"v0v59\")\n"
            "    assert_eq(g_drops, 11)\n"
            "    g_drops = 0\n"
            "    r_err := many_tries(10) or \"caught\"\n"
            "    assert_eq(r_err, \"caught\")\n"
            "    assert_eq(g_drops, 1)\n";
        for (int i = 0; i < 80; ++i) {
            src += std::format("    _ = try fallible_step({}, 999)\n", i);
        }
        src +=
            "    println(\"drop-glue-scale-ok\")\n"
            "}\n";
        dg_tmp.file("main.cf", src);

        for (std::string_view backend : {"c", "llvm"}) {
            std::string out_name = std::format("dg_{}", backend);
            auto b = run_process({cfire, "build", "--backend", std::string(backend), "-o", out_name, "main.cf"}, dg_tmp.path, 120);
            require(b.exit_code == 0,
                std::format("CF-288 build --backend {} failed (rc={}, out={}, err={})", backend, b.exit_code, b.out, b.err));
            auto rr = run_process({(dg_tmp.path / out_name).string()}, dg_tmp.path, 30);
            require(rr.exit_code == 0 && rr.out.contains("drop-glue-scale-ok"),
                std::format("CF-288 run --backend {} failed (rc={}, out={}, err={})", backend, rr.exit_code, rr.out, rr.err));
        }
        // Assert Flat-C11 emitted linear shared cleanup drops instead of O(Exits * Locals)
        auto gen_c = dg_tmp.path / ".cfire" / "gen" / "main.c";
        if (!std::filesystem::exists(gen_c)) {
            gen_c = dg_tmp.path / ".cfire" / "gen" / "shards" / "main" / "main.c";
        }
        if (std::filesystem::exists(gen_c)) {
            auto c_src = cfire::fs::read_text(gen_c).value_or("");
            std::size_t drop_calls = 0;
            std::size_t pos = 0;
            while ((pos = c_src.find("cfire_drop_", pos)) != std::string::npos) {
                ++drop_calls;
                pos += 11;
            }
            require(drop_calls < 1500,
                std::format("CF-288 drop-glue regression: expected <1500 cfire_drop_ occurrences, got {}", drop_calls));
        }
    }

    std::println("--- PASS: test_build_tasks_and_signing");
}
