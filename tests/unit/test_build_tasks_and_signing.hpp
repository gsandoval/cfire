#pragma once
// tests/unit/test_build_tasks_and_signing.hpp — Regression tests for build.cf v2,
// build.Task + pre_build/post_build, standalone CLI codesigning, build.Run/Sign/Apple/Web,
// build.Workspace fan-out, LinkLibs, explicit deps scoping, native interpolation, and drop-glue scale.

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
    std::println("--- Running build.cf v2, Task, signing, Run profile, Workspace, LinkLibs & drop-glue tests ---");
    const std::string cfire = std::filesystem::absolute(cfire_exe()).string();

    // 1. Manifest parsing for build.cf v2 + build.env/build.out/build.manifest_dir/build.cfire_bin
    {
        test_build_tasks_and_signing_detail::ScopedTestEnv ev("CFIRE_BT_TEST_ENV", "hello-env");
        ScopedTempDir parse_tmp("cfire_manifest_bt");
        auto bcf = parse_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "\n"
            "ws := build.Workspace{ members: [\"apps/a\", \"apps/b\"] }\n"
            "\n"
            "after := build.Task{\n"
            "    name: \"after\",\n"
            "    description: \"Post-build hook\",\n"
            "    command: \"true\",\n"
            "}\n"
            "\n"
            "app := build.Executable{\n"
            "    name: \"demo\",\n"
            "    entry: \"main.cf\",\n"
            "    subsystem: \"cli\",\n"
            "    link_libs: [\"vendor/libfoo.a\"],\n"
            "    post_build: [after],\n"
            "    sign: build.Sign{\n"
            "        identity: \"-\",\n"
            "        identifier: \"dev.cfire.demo\",\n"
            "        required: true,\n"
            "    },\n"
            "    run: build.Run{\n"
            "        env: { GREET: \"hi\", FROM_ENV: build.env(\"CFIRE_BT_TEST_ENV\", \"fb\") },\n"
            "        args: [\"--flag\", \"val\"],\n"
            "        work_dir: \"sub\",\n"
            "    },\n"
            "}\n"
            "\n"
            "smoke := build.Task{\n"
            "    name: \"smoke\",\n"
            "    description: \"Run demo\",\n"
            "    depends_on: [app],\n"
            "    steps: [\n"
            "        build.Step{ command: build.out(app), args: [\"--one\"], env: { K: build.manifest_dir() } },\n"
            "        build.Step{ command: build.cfire_bin(), args: [\"version\"] },\n"
            "    ],\n"
            "    inputs: [\"in.txt\"],\n"
            "    outputs: [\"out.txt\"],\n"
            "}\n"
        );
        auto parsed = cfire::build::parse_build_cf(bcf);
        require(parsed.has_value(), std::format("parse_build_cf failed: {}", parsed ? "" : parsed.error()));
        require(parsed->workspace_members.size() == 2 &&
                parsed->workspace_members[0] == "apps/a" &&
                parsed->workspace_members[1] == "apps/b",
            "build.Workspace members parsed");
        require(parsed->executables.size() == 1, "one executable parsed");
        const auto& exe = parsed->executables[0];
        require(exe.link_libs.size() == 1 &&
                std::filesystem::path(exe.link_libs[0]).generic_string().ends_with("vendor/libfoo.a"),
            "link_libs resolved relative to build.cf");
        require(exe.sign_identity == "-" && exe.sign_identifier == "dev.cfire.demo" &&
                exe.has_sign_required && exe.sign_required,
            "sign.identity / sign.identifier / sign.required parsed");
        require(exe.run_args.size() == 2 && exe.run_args[0] == "--flag" && exe.run_args[1] == "val",
            "run.args parsed");
        require(!exe.run_work_dir.empty() && exe.run_work_dir.ends_with("sub"),
            "run.work_dir resolved relative to build.cf");
        require(exe.run_env.size() == 2 &&
                exe.run_env[1].first == "FROM_ENV" && exe.run_env[1].second == "hello-env",
            "run.env + build.env() parsed");
        require(exe.post_build.size() == 1 && exe.post_build[0] == "after",
            "post_build target reference parsed");
        require(parsed->tasks.size() == 2, "two tasks parsed");
        const auto& smoke = parsed->tasks[1];
        require(smoke.name == "smoke" && smoke.description == "Run demo", "task metadata parsed");
        require(smoke.depends_on.size() == 1 && smoke.depends_on[0] == "app", "task depends_on parsed");
        require(smoke.steps.size() == 2 &&
                (smoke.steps[0].command.ends_with("demo") || smoke.steps[0].command.ends_with("demo.exe")) &&
                !smoke.steps[1].command.empty() &&
                !smoke.steps[0].command.contains('\x1f') &&
                !smoke.steps[1].command.contains('\x1f'),
            "build.out() and build.cfire_bin() resolved directly during parse");
        require(smoke.inputs.size() == 1 && smoke.outputs.size() == 1, "task inputs/outputs parsed");
    }

    // 2. Internal marker expansion & arch consistency unit check
    {
        cfire::build::TaskExpandContext ctx;
        ctx.cfire_bin = "/usr/bin/cfire";
        ctx.target_outputs["app"] = "/proj/out/myapp";
        std::string exp = cfire::build::expand_task_placeholders(
            "\x1f" "CFIRE_OUT:app" "\x1f|\x1f" "CFIRE_BIN" "\x1f|${arch}", ctx);
        require(exp == "/proj/out/myapp|/usr/bin/cfire|${arch}",
            std::format("expand_task_placeholders expands internal markers only (got '{}')", exp));
    }

    // 3. cfire task --list, --dry-run, cycle detection, freshness skip & post_build (with -o override)
    {
        ScopedTempDir task_tmp("cfire_tasks_e2e");
#if !defined(_WIN32)
        task_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "\n"
            "app := build.Executable{\n"
            "    name: \"taskapp\",\n"
            "    entry: \"main.cf\",\n"
            "    post_build: [\"after\"],\n"
            "}\n"
            "\n"
            "after := build.Task{\n"
            "    name: \"after\",\n"
            "    description: \"PostBuild marker\",\n"
            "    command: \"sh\",\n"
            "    args: [\"-c\", \"echo pb:{build.out(app)} > postbuild.txt\"],\n"
            "}\n"
            "\n"
            "gen := build.Task{\n"
            "    name: \"gen\",\n"
            "    description: \"Freshness test\",\n"
            "    inputs: [\"in.txt\"],\n"
            "    outputs: [\"out.txt\"],\n"
            "    command: \"sh\",\n"
            "    args: [\"-c\", \"echo run >> gen_count.txt && cp in.txt out.txt\"],\n"
            "}\n"
            "\n"
            "smoke := build.Task{\n"
            "    name: \"smoke\",\n"
            "    description: \"Build and run\",\n"
            "    depends_on: [app],\n"
            "    command: build.out(app),\n"
            "    args: [\"def\"],\n"
            "    env: { TASK_MSG: \"from-task\" },\n"
            "}\n"
            "\n"
            "cyc_a := build.Task{ name: \"cyc-a\", depends_on: [\"cyc-b\"], command: \"true\" }\n"
            "cyc_b := build.Task{ name: \"cyc-b\", depends_on: [\"cyc-a\"], command: \"true\" }\n"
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
            std::format("cfire task smoke builds depends_on, passes env + -- args (rc={}, out={}, err={})",
                sm.exit_code, sm.out, sm.err));
        auto pb = cfire::fs::read_text(task_tmp.path / "postbuild.txt").value_or("");
        require(pb.contains("pb:") && pb.contains("taskapp"),
            std::format("post_build hook executed with build.out(app) (got '{}')", pb));

        // Verify -o override updates build.out(app) inside post_build hook
        auto custom_out = task_tmp.path / "custom_taskapp";
        auto cb = run_process({cfire, "build", "taskapp", "-o", custom_out.string()}, task_tmp.path, 120);
        require(cb.exit_code == 0, std::format("custom -o build failed: {}{}", cb.out, cb.err));
        auto pb_custom = cfire::fs::read_text(task_tmp.path / "postbuild.txt").value_or("");
        require(pb_custom.contains("custom_taskapp"),
            std::format("post_build hook reflects -o override path (got '{}')", pb_custom));

        auto g1 = run_process({cfire, "task", "gen"}, task_tmp.path, 30);
        require(g1.exit_code == 0, "first gen task run succeeds");
        auto g2 = run_process({cfire, "task", "gen"}, task_tmp.path, 30);
        require(g2.exit_code == 0 && g2.out.contains("skipping task 'gen'"),
            "second gen task run skips when outputs are up to date");
        auto g3 = run_process({cfire, "task", "gen", "--force"}, task_tmp.path, 30);
        require(g3.exit_code == 0 && !g3.out.contains("skipping task 'gen'"),
            "cfire task --force bypasses freshness skip");
        auto glog = cfire::fs::read_text(task_tmp.path / "gen_count.txt").value_or("");
        std::size_t gcount = static_cast<std::size_t>(std::count(glog.begin(), glog.end(), '\n'));
        require(gcount == 2, std::format("gen ran exactly twice (got {})", gcount));
#endif
    }

    // 4. Standalone CLI codesigning (macOS) + build.Run{ args, env, work_dir }
    {
        ScopedTempDir run_tmp("cfire_sign_run");
        std::error_code ec;
        std::filesystem::create_directories(run_tmp.path / "sub", ec);
        run_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "\n"
            "cli := build.Executable{\n"
            "    name: \"signcli\",\n"
            "    entry: \"main.cf\",\n"
            "    subsystem: \"cli\",\n"
            "    sign: build.Sign{\n"
            "        identity: \"-\",\n"
            "        identifier: \"dev.cfire.unittest\",\n"
            "    },\n"
            "    run: build.Run{\n"
            "        env: { GREET: \"default-hi\" },\n"
            "        args: [\"--def\"],\n"
            "        work_dir: \"sub\",\n"
            "    },\n"
            "}\n"
            "\n"
            "missing := build.Executable{\n"
            "    name: \"misscli\",\n"
            "    entry: \"other.cf\",\n"
            "    subsystem: \"cli\",\n"
            "    sign: build.Sign{\n"
            "        identity: \"NonExistentIdentityCfireTest\",\n"
            "    },\n"
            "}\n"
            "\n"
            "req_missing := build.Executable{\n"
            "    name: \"reqmisscli\",\n"
            "    entry: \"other.cf\",\n"
            "    subsystem: \"cli\",\n"
            "    sign: build.Sign{\n"
            "        identity: \"NonExistentIdentityCfireTest\",\n"
            "        required: true,\n"
            "    },\n"
            "}\n"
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
            "codesign sets sign.identifier on standalone CLI binary");
        auto v1 = run_process({"codesign", "--verify", "--strict", (run_tmp.path / "signcli").string()}, run_tmp.path, 30);
        require(v1.exit_code == 0, "codesign --verify --strict passes");

        auto b2 = run_process({cfire, "build", "signcli", "--sign-identifier", "dev.cfire.override"}, run_tmp.path, 120);
        require(b2.exit_code == 0, "build signcli --sign-identifier succeeds (even on cache hit)");
        auto dv2 = run_process({"codesign", "-dvv", (run_tmp.path / "signcli").string()}, run_tmp.path, 30);
        require((dv2.out + dv2.err).contains("Identifier=dev.cfire.override"),
            "--sign-identifier overrides manifest sign.identifier");

        auto m_soft = run_process({cfire, "build", "misscli"}, run_tmp.path, 120);
        require(m_soft.exit_code == 0 && (m_soft.out + m_soft.err).contains("skipping codesign"),
            "missing cert soft-warns on default build");
        auto m_rel = run_process({cfire, "build", "misscli", "--release"}, run_tmp.path, 120);
        require(m_rel.exit_code != 0, "missing cert hard-fails under --release");
        auto m_req = run_process({cfire, "build", "reqmisscli"}, run_tmp.path, 120);
        require(m_req.exit_code != 0, "missing cert hard-fails under sign.required: true");
#endif

        auto r_def = run_process({cfire, "run", "signcli"}, run_tmp.path, 120);
        require(r_def.exit_code == 0 && r_def.out.contains("GREET=default-hi") &&
                r_def.out.contains("ARGS=[--def]") && r_def.out.contains("sub"),
            std::format("cfire run applies run.env/args/work_dir (got '{}')", r_def.out));
        {
            test_build_tasks_and_signing_detail::ScopedTestEnv g("GREET", "env-override");
            auto r_env = run_process({cfire, "run", "signcli"}, run_tmp.path, 120);
            require(r_env.exit_code == 0 && r_env.out.contains("GREET=env-override"),
                "process env overrides run.env default");
        }
        auto r_args = run_process({cfire, "run", "signcli", "--", "custom"}, run_tmp.path, 120);
        require(r_args.exit_code == 0 && r_args.out.contains("ARGS=[custom]"),
            "trailing -- args replace run.args");
        auto r_empty = run_process({cfire, "run", "signcli", "--"}, run_tmp.path, 120);
        require(r_empty.exit_code == 0 && r_empty.out.contains("ARGS=[]"),
            "bare trailing -- suppresses run.args");
    }

    // 5. build.Workspace fan-out and --member filter
    {
        ScopedTempDir ws_tmp("cfire_ws_e2e");
        std::error_code ec;
        std::filesystem::create_directories(ws_tmp.path / "apps" / "a", ec);
        std::filesystem::create_directories(ws_tmp.path / "apps" / "b", ec);
        ws_tmp.file("build.cf",
            "package build\n"
            "import \"core:build\"\n"
            "ws := build.Workspace{ members: [\"apps/a\", \"apps/b\"] }\n"
        );
        for (std::string_view m : {"a", "b"}) {
            ws_tmp.file(std::format("apps/{}/build.cf", m),
                std::format(
                    "package build\n"
                    "import \"core:build\"\n"
                    "\n"
                    "app := build.Executable{{\n"
                    "    name: \"app_{}\",\n"
                    "    entry: \"main.cf\",\n"
                    "}}\n", m));
            ws_tmp.file(std::format("apps/{}/main.cf", m),
                std::format("package main\n\nfn main() {{\n    println(\"ws {} ok\")\n}}\n", m));
        }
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

    // 6. Path-based link_libs static archive in build.Executable and build.Test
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
            "app := build.Executable{ name: \"llapp\", entry: \"main.cf\", link_libs: [\"vendor/libfoo.a\"], includes: [\"vendor\"] }\n"
            "t := build.Test{ name: \"lltest\", entry: \"main_test.cf\", link_libs: [\"vendor/libfoo.a\"], includes: [\"vendor\"] }\n"
        );
        ll_tmp.file("main.cf", "package main\nimport c \"foo.h\"\nfn main() { println(\"sum={c.foo_add(19, 23)}\") }\n");
        ll_tmp.file("main_test.cf", "package main\nimport c \"foo.h\"\ntest \"ll\" { assert_eq(c.foo_add(19, 23), 42) }\n");

        auto lb = run_process({cfire, "build"}, ll_tmp.path, 120);
        require(lb.exit_code == 0, std::format("link_libs cfire build failed: {}{}", lb.out, lb.err));
        auto lr = run_process({(ll_tmp.path / "llapp").string()}, ll_tmp.path, 30);
        require(lr.exit_code == 0 && lr.out.contains("sum=42"), "link_libs binary runs and returns 42");
        auto lt = run_process({cfire, "test", "--no-cache"}, ll_tmp.path, 120);
        require(lt.exit_code == 0 && lt.out.contains("PASS"), "link_libs cfire test passes");
    }
#endif

    // 7. Sema manifest parity + grouped sub-structs + top-level build.* helpers + native interpolation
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
            "joined := \"{top_env}/\\{lit\\}/{top_arch}\"\n"
            "raw_lit := `${LITERAL_NOT_EXPANDED}`\n"
            "\n"
            "pkg := build.Package{\n"
            "    link_libs: [\"vendor/a.a\"],\n"
            "    backend: \"c\",\n"
            "    swift_bridging_header: \"Bridge.h\",\n"
            "}\n"
            "\n"
            "ws := build.Workspace{ members: [\"apps/a\"] }\n"
            "\n"
            "after := build.Task{\n"
            "    name: \"after\",\n"
            "    description: \"Post hook\",\n"
            "    command: top_cfire,\n"
            "    args: [\"version\"],\n"
            "    env: { K: top_env, OS: top_os, ARCH: top_arch, DIR: top_dir, J: joined },\n"
            "}\n"
            "\n"
            "app := build.Executable{\n"
            "    name: \"parityapp\",\n"
            "    entry: \"main.cf\",\n"
            "    backend: \"c\",\n"
            "    link_libs: [\"vendor/a.a\"],\n"
            "    swift_bridging_header: \"Bridge.h\",\n"
            "    version: \"1.0.0\",\n"
            "    resources: [\"res\"],\n"
            "    post_build: [after, \"after\"],\n"
            "    run: build.Run{\n"
            "        env: { K: top_env },\n"
            "        args: [\"--x\"],\n"
            "        work_dir: \".\",\n"
            "    },\n"
            "    sign: build.Sign{\n"
            "        identity: \"-\",\n"
            "        identifier: \"dev.cfire.parity\",\n"
            "        required: false,\n"
            "        team_id: \"TEAM123\",\n"
            "        entitlements: \"ent.plist\",\n"
            "        provisioning_profile: \"dev.mobileprovision\",\n"
            "    },\n"
            "    apple: build.Apple{\n"
            "        bundle_id: \"dev.cfire.parity\",\n"
            "        app_name: \"Parity\",\n"
            "        build_number: \"42\",\n"
            "        ios_min: \"17.0\",\n"
            "        macos_min: \"14.0\",\n"
            "        orientations: [\"portrait\"],\n"
            "        device_family: [\"iphone\", \"ipad\"],\n"
            "        privacy_manifest: \"PrivacyInfo.xcprivacy\",\n"
            "        scene_delegate: \"Scene.swift\",\n"
            "        url_schemes: [\"cfire\"],\n"
            "        info_plist: { NSHumanReadableCopyright: \"demo\" },\n"
            "    },\n"
            "    web: build.Web{\n"
            "        profile: \"canvas\",\n"
            "    },\n"
            "}\n"
            "\n"
            "top_out := build.out(app)\n"
            "\n"
            "t := build.Test{\n"
            "    name: \"paritytest\",\n"
            "    entry: \"main_test.cf\",\n"
            "    backend: \"c\",\n"
            "    link_libs: [\"vendor/a.a\"],\n"
            "    timeout: 30,\n"
            "    mem_limit: 512,\n"
            "    work_dir: \".\",\n"
            "    args: [top_out],\n"
            "    env: { K: top_env, OUT: top_out },\n"
            "}\n"
            "\n"
            "smoke := build.Task{\n"
            "    name: \"smoke\",\n"
            "    description: \"Mixed depends_on and typed steps\",\n"
            "    depends_on: [app, \"../studio/engine:mechadrop\"],\n"
            "    steps: [\n"
            "        build.Step{ command: top_out, args: [\"a\"] },\n"
            "        build.Step{ command: top_cfire, args: [\"version\"] },\n"
            "    ],\n"
            "    inputs: [\"in.txt\"],\n"
            "    outputs: [\"out.txt\"],\n"
            "}\n"
        );
        auto parsed = cfire::build::parse_build_cf(bcf);
        require(parsed.has_value(), std::format("v2 parse_build_cf failed: {}", parsed ? "" : parsed.error()));
        require(parsed->backend == "c" &&
                parsed->link_libs.size() == 1 &&
                parsed->swift_bridging_header == "Bridge.h",
            "build.Package honors backend, link_libs, swift_bridging_header");
        require(parsed->tasks.size() == 2 &&
                parsed->tasks[0].env[2].second != "x64" &&
                (parsed->tasks[0].env[2].second == "arm64" || parsed->tasks[0].env[2].second == "x86_64" || parsed->tasks[0].env[2].second == "wasm32"),
            "build.arch() returns canonical arm64/x86_64/wasm32 (never x64)");
        require(parsed->tasks[0].env[4].second == std::format("top-val/{{lit}}/{}", parsed->tasks[0].env[2].second),
            std::format("native string interpolation + escaped braces work in build.cf (got '{}')",
                parsed->tasks[0].env[4].second));
        require(parsed->tests.size() == 1 &&
                parsed->tests[0].args.size() == 1 &&
                (parsed->tests[0].args[0].ends_with("parityapp") || parsed->tests[0].args[0].ends_with("parityapp.exe")) &&
                (parsed->tests[0].env[1].second.ends_with("parityapp") || parsed->tests[0].env[1].second.ends_with("parityapp.exe")),
            "build.out(app) resolves inside build.Test args and env");
        require(parsed->tasks[1].steps.size() == 2 &&
                (parsed->tasks[1].steps[0].command.ends_with("parityapp") || parsed->tasks[1].steps[0].command.ends_with("parityapp.exe")),
            "build.out(app) resolves inside build.Step");

        auto chk = run_process({cfire, "check", bcf.string()}, sema_tmp.path, 30);
        require(chk.exit_code == 0,
            std::format("v2 cfire check build.cf failed (rc={}, out={}, err={})", chk.exit_code, chk.out, chk.err));

        // Explicit raw-string non-placeholder backtick text stays strictly literal
        auto raw_ok_bcf = sema_tmp.file("raw_ok.cf",
            "package build\n"
            "import \"core:build\"\n"
            "t := build.Task{ name: \"r\", command: `echo ${FOO}` }\n"
        );
        auto raw_ok = cfire::build::parse_build_cf(raw_ok_bcf);
        require(raw_ok.has_value() && raw_ok->tasks[0].command == "echo ${FOO}",
            "raw backtick strings without retired build placeholders stay strictly literal");
    }

    // 8. Flat-C11 sharded codegen must not leak user method types into unrelated stdlib shards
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
            std::format("Flat-C11 build with websocket.Conn + core:time failed (rc={}, out={}, err={})",
                r.exit_code, r.out, r.err));
        auto run_r = run_process({(ws_time_tmp.path / "ws_time_app").string()}, ws_time_tmp.path, 30);
        require(run_r.exit_code == 0 && run_r.out.contains("shard-iso-ok"), "shard isolation binary executes cleanly");
        auto time_shard = ws_time_tmp.path / ".cfire" / "gen" / "shards" / "main" / "std_core_time.c";
        if (std::filesystem::exists(time_shard)) {
            auto ts_src = cfire::fs::read_text(time_shard).value_or("");
            require(!ts_src.contains("FakeClient") && !ts_src.contains("cfire_ws_conn_destroy"),
                "std_core_time.c shard must not pull in unrelated FakeClient or cfire_ws_conn_destroy");
        }
    }

    // 9. Drop-glue O(Exits * Locals) explosion guard across Flat-C11 and LLVM + defer cleanup accuracy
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
                std::format("drop-glue build --backend {} failed (rc={}, out={}, err={})", backend, b.exit_code, b.out, b.err));
            auto rr = run_process({(dg_tmp.path / out_name).string()}, dg_tmp.path, 30);
            require(rr.exit_code == 0 && rr.out.contains("drop-glue-scale-ok"),
                std::format("drop-glue run --backend {} failed (rc={}, out={}, err={})", backend, rr.exit_code, rr.out, rr.err));
        }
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
                std::format("drop-glue regression: expected <1500 cfire_drop_ occurrences, got {}", drop_calls));
        }

        // Regression: CFG worklist in drop_glue.hpp must still visit successor blocks when bb0 has zero may-init bits.
        auto z_cf = dg_tmp.file("zero_entry_match.cf",
            "package main\n"
            "fn pick_match(word: str, idx: i64) -> str {\n"
            "    m := match idx {\n"
            "        0 => word[0..4],\n"
            "        _ => \"{word}!\"\n"
            "    }\n"
            "    return \"{m}\"\n"
            "}\n"
            "fn main() { println(\"{}\", pick_match(\"abcd\", 1)) }\n"
        );
        auto mir_out = run_process({cfire, "emit-ir", "--stage=mir", z_cf.string()}, dg_tmp.path, 60);
        require(mir_out.exit_code == 0,
            std::format("zero_entry_match emit-ir failed (rc={}, out={}, err={})", mir_out.exit_code, mir_out.out, mir_out.err));
        const auto pm_pos = mir_out.out.find("fn @pick_match");
        require(pm_pos != std::string::npos, "zero_entry_match MIR must contain @pick_match");
        const auto pm_end = mir_out.out.find("\n  fn @", pm_pos + 1);
        const std::string pm_mir = mir_out.out.substr(pm_pos, pm_end == std::string::npos ? 2048 : pm_end - pm_pos);
        require(pm_mir.contains("Drop(%") && pm_mir.contains("fn=@__cfire_drop_"),
            std::format("pick_match join/exit block must drop arm-allocated locals:\n{}", pm_mir));
        auto fmt_buf_drop_count = [&]() {
            std::size_t n = 0;
            std::size_t p = 0;
            while ((p = pm_mir.find("Drop(%", p)) != std::string::npos) { ++n; p += 6; }
            return n;
        }();
        require(fmt_buf_drop_count >= 3,
            std::format("pick_match must drop return fmt buf, arm fmt buf, and arm str (>=3 drops, got {}):\n{}", fmt_buf_drop_count, pm_mir));

        // Regression: extern/stdlib MirCallDirect (find_fn_by_sym == nullptr) borrows its args,
        // so caller-owned temporaries (e.g. `["a", "b", "c"]` passed to `str.join`) must still be dropped at exit.
        auto ext_arg_cf = dg_tmp.file("ext_direct_arg_drop.cf",
            "package main\n"
            "fn main() {\n"
            "    s := str.join([\"a\", \"b\", \"c\"], \",\")\n"
            "    println(\"{}\", s)\n"
            "}\n"
        );
        auto ea_mir_out = run_process({cfire, "emit-ir", "--stage=mir", ext_arg_cf.string()}, dg_tmp.path, 60);
        require(ea_mir_out.exit_code == 0,
            std::format("ext_direct_arg_drop emit-ir failed (rc={}, out={}, err={})", ea_mir_out.exit_code, ea_mir_out.out, ea_mir_out.err));
        const auto m_pos = ea_mir_out.out.find("fn @main");
        require(m_pos != std::string::npos, "ext_direct_arg_drop MIR must contain @main");
        const auto m_end = ea_mir_out.out.find("\n  layout ", m_pos + 1);
        const std::string m_mir = ea_mir_out.out.substr(m_pos, m_end == std::string::npos ? 2048 : m_end - m_pos);
        std::size_t main_drops = 0;
        for (std::size_t p = 0; (p = m_mir.find("Drop(%", p)) != std::string::npos; p += 6) ++main_drops;
        require(main_drops >= 2,
            std::format("main must drop both result str and temporary []str passed to str.join (>=2 drops, got {}):\n{}", main_drops, m_mir));
    }

    // 10. build.cf v2 strict regressions: schema parity, explicit deps/pre_build scoping, and RETIRED-API matrix
    {
        // 10a. Single-source-of-truth parity: schema.hpp <-> builtin_methods.hpp <-> runtime/std/core/build/build.cf
        const auto build_cf_std = cfire::fs::read_text("runtime/std/core/build/build.cf").value_or("");
        for (const auto& s : cfire::build::schema::kStructs) {
            const auto* ss = cfire::frontend::find_stdlib_struct("build", s.name);
            require(ss != nullptr, std::format("builtin_methods missing build.{}", s.name));
            const auto sfields = cfire::frontend::stdlib_struct_fields(*ss);
            require(sfields.size() == s.fields.size(),
                std::format("field count drift on build.{}", s.name));
            require(build_cf_std.contains(std::format("pub type {} struct", s.name)),
                std::format("runtime/std/core/build/build.cf missing type {}", s.name));
            for (const auto& f : s.fields) {
                require(build_cf_std.contains(std::format("{}: ", f.name)),
                    std::format("runtime/std/core/build/build.cf missing field {}.{}", s.name, f.name));
            }
        }
        for (auto h : cfire::build::schema::kHelperFns) {
            require(build_cf_std.contains(std::format("pub fn {}(", h)),
                std::format("runtime/std/core/build/build.cf missing helper {}", h));
        }

        // 10b. Explicit deps and pre_build scoping (no invisible global leakage across targets)
#if !defined(_WIN32)
        {
            ScopedTempDir sc_tmp("cfire_explicit_scoping");
            sc_tmp.file("dep_a/a.h", "#pragma once\nint dep_a_val(void);\n");
            sc_tmp.file("dep_a/a.c", "int dep_a_val(void) { return 11; }\n");
            sc_tmp.file("build.cf",
                "package build\n"
                "import \"core:build\"\n"
                "\n"
                "dep_a := build.CC{ dir: \"./dep_a\", sources: [\"a.c\"], includes: [\".\"] }\n"
                "gen_a := build.Task{\n"
                "    name: \"gen-a\",\n"
                "    command: \"sh\",\n"
                "    args: [\"-c\", \"touch gen_a.marker\"],\n"
                "}\n"
                "app_a := build.Executable{\n"
                "    name: \"app_a\",\n"
                "    entry: \"a.cf\",\n"
                "    deps: [dep_a],\n"
                "    pre_build: [gen_a],\n"
                "}\n"
                "app_b := build.Executable{\n"
                "    name: \"app_b\",\n"
                "    entry: \"b.cf\",\n"
                "}\n"
            );
            sc_tmp.file("a.cf", "package main\nimport c \"a.h\"\nfn main() { println(\"a={c.dep_a_val()}\") }\n");
            sc_tmp.file("b.cf", "package main\nfn main() { println(\"b=ok\") }\n");

            auto chk = run_process({cfire, "check", "."}, sc_tmp.path, 60);
            require(chk.exit_code == 0, std::format("cfire check failed: {}{}", chk.out, chk.err));
            require(!std::filesystem::exists(sc_tmp.path / "gen_a.marker"),
                "cfire check must NOT execute side-effectful pre_build tasks");

            auto bb = run_process({cfire, "build", "app_b"}, sc_tmp.path, 120);
            require(bb.exit_code == 0, std::format("build app_b failed: {}{}", bb.out, bb.err));
            require(!std::filesystem::exists(sc_tmp.path / "gen_a.marker"),
                "app_a pre_build task must NOT run when building app_b");

            auto ba = run_process({cfire, "build", "app_a"}, sc_tmp.path, 120);
            require(ba.exit_code == 0, std::format("build app_a failed: {}{}", ba.out, ba.err));
            require(std::filesystem::exists(sc_tmp.path / "gen_a.marker"),
                "app_a pre_build task MUST run when building app_a");
            auto ra = run_process({(sc_tmp.path / "app_a").string()}, sc_tmp.path, 30);
            require(ra.exit_code == 0 && ra.out.contains("a=11"), "app_a links dep_a cleanly");
        }
#endif

        // 10c. cfire/RETIRED-API matrix in BOTH parse_build_cf AND cfire check build.cf
        ScopedTempDir ret_tmp("cfire_build_v2_retired");
        struct RetiredCase {
            const char* label;
            const char* src;
            const char* expect_code;
        };
        const RetiredCase cases[] = {
            {"call_syntax", "package build\nimport \"core:build\"\na := build.Executable(\"x\", { entry: \"main.cf\" })\n", "RETIRED-API"},
            {"pascal_field", "package build\nimport \"core:build\"\na := build.Executable{ Entry: \"main.cf\" }\n", "RETIRED-API"},
            {"flat_sign_identity", "package build\nimport \"core:build\"\na := build.Executable{ entry: \"main.cf\", SignIdentity: \"-\" }\n", "RETIRED-API"},
            {"flat_run_args", "package build\nimport \"core:build\"\na := build.Executable{ entry: \"main.cf\", RunArgs: [\"-v\"] }\n", "RETIRED-API"},
            {"flat_bundle_id", "package build\nimport \"core:build\"\na := build.Executable{ entry: \"main.cf\", BundleId: \"a.b\" }\n", "RETIRED-API"},
            {"flat_web_profile", "package build\nimport \"core:build\"\na := build.Executable{ entry: \"main.cf\", WebProfile: \"canvas\" }\n", "RETIRED-API"},
            {"synonym_libs", "package build\nimport \"core:build\"\np := build.Package{ Libs: [\"z\"] }\n", "RETIRED-API"},
            {"synonym_flags", "package build\nimport \"core:build\"\np := build.Package{ Flags: [\"-O2\"] }\n", "RETIRED-API"},
            {"synonym_tag", "package build\nimport \"core:build\"\ng := build.Git{ url: \"https://example.com/a.git\", Tag: \"v1\" }\n", "RETIRED-API"},
            {"synonym_static", "package build\nimport \"core:build\"\na := build.Executable{ entry: \"main.cf\", Static: true }\n", "RETIRED-API"},
            {"retired_app", "package build\nimport \"core:build\"\na := build.App{ entry: \"main.cf\" }\n", "RETIRED-API"},
            {"retired_library", "package build\nimport \"core:build\"\na := build.Library{ sources: [\"a.c\"] }\n", "RETIRED-API"},
            {"retired_command", "package build\nimport \"core:build\"\na := build.Command{ command: \"true\" }\n", "RETIRED-API"},
            {"retired_link_call", "package build\nimport \"core:build\"\n_ := build.Link(\"z\")\n", "RETIRED-API"},
            {"retired_define_call", "package build\nimport \"core:build\"\n_ := build.Define(\"FOO\", \"1\")\n", "RETIRED-API"},
            {"retired_placeholder_env", "package build\nimport \"core:build\"\nt := build.Task{ command: `${env.HOME}/bin` }\n", "RETIRED-API"},
            {"retired_placeholder_out", "package build\nimport \"core:build\"\nt := build.Task{ command: `${target.app.out}` }\n", "RETIRED-API"},
            {"unknown_field_exe", "package build\nimport \"core:build\"\na := build.Executable{ entry: \"main.cf\", bogus_xyz: true }\n", "INVALID-BUILD-VALUE"},
            {"unknown_field_pkg", "package build\nimport \"core:build\"\np := build.Package{ bogus_xyz: true }\n", "INVALID-BUILD-VALUE"},
        };
        for (const auto& c : cases) {
            auto p = ret_tmp.file(std::format("case_{}/build.cf", c.label), c.src);
            auto pr = cfire::build::parse_build_cf(p);
            require(!pr.has_value() && pr.error().contains(c.expect_code),
                std::format("parse_build_cf case '{}' expected {}, got: {}",
                    c.label, c.expect_code, pr ? "<ok>" : pr.error()));
            auto cr = run_process({cfire, "check", p.string()}, p.parent_path(), 30);
            std::string expect_sema = (std::string_view(c.expect_code) == "INVALID-BUILD-VALUE")
                ? "UNKNOWN-FIELD"
                : c.expect_code;
            require(cr.exit_code != 0 && (cr.out + cr.err).contains(expect_sema),
                std::format("cfire check case '{}' expected {}, got rc={} out={} err={}",
                    c.label, expect_sema, cr.exit_code, cr.out, cr.err));
        }

        // Anonymous step literal rejected by parse_build_cf
        auto anon_p = ret_tmp.file("case_anon_step/build.cf",
            "package build\nimport \"core:build\"\nt := build.Task{ steps: [{ command: \"true\" }] }\n");
        auto anon_r = cfire::build::parse_build_cf(anon_p);
        require(!anon_r.has_value() && anon_r.error().contains("RETIRED-API"),
            std::format("anonymous build.Task steps literal rejected (got: {})", anon_r ? "<ok>" : anon_r.error()));

        // Unknown build.out() target rejected cleanly
        auto bad_out_p = ret_tmp.file("case_bad_out/build.cf",
            "package build\nimport \"core:build\"\nt := build.Task{ command: build.out(\"missing_app\") }\n");
        auto bad_out_r = cfire::build::parse_build_cf(bad_out_p);
        require(!bad_out_r.has_value() && bad_out_r.error().contains("INVALID-BUILD-VALUE"),
            std::format("unknown build.out() target rejected (got: {})", bad_out_r ? "<ok>" : bad_out_r.error()));
    }

    std::println("--- PASS: test_build_tasks_and_signing");
}
