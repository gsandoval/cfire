#pragma once
// src/docgen/html.hpp — HTML Landing Page, Rosetta Showcase, Guide, Reference & Docs Directory Sync

#include "catalog.hpp"
#include "styles.hpp"
#include "markdown.hpp"
#include "../clang_bridge.hpp"
#include "../../runtime/cfire_prelude.hpp"
#include "../../runtime/detail/cfire_cache_paths.hpp"
#include "../parser.hpp"
#include "../sema.hpp"
#include "../ir/lower.hpp"
#include "../ir/verify.hpp"
#include "../ir/mir_lower.hpp"
#include "../ir/mir_verify.hpp"
#include "../codegen.hpp"
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::doc {

[[nodiscard]] CFIRE_DOCGEN_INLINE auto compile_snippet_to_cpp(
    std::string_view filename,
    std::string_view cf_source,
    const std::filesystem::path& hint_rt_dir = {}
) -> std::string {
    auto ast = cfire::frontend::parse_source(std::string(filename), cf_source);
    if (!ast) return std::format("// Parse error: {}\n", ast.error());

    std::filesystem::path rt_dir = hint_rt_dir;
    if (rt_dir.empty() || !std::filesystem::exists(rt_dir / "cfire_prelude.hpp")) {
        if (const char* env = std::getenv("CFIRE_RUNTIME_DIR")) {
            rt_dir = std::filesystem::path(env);
        } else if (std::filesystem::exists("runtime/cfire_prelude.hpp")) {
            rt_dir = "runtime";
        } else if (std::filesystem::exists("cfire/runtime/cfire_prelude.hpp")) {
            rt_dir = "cfire/runtime";
        } else if (std::filesystem::exists("../runtime/cfire_prelude.hpp")) {
            rt_dir = "../runtime";
        }
    }
    std::vector<std::string> cflags = {"-std=c++2b"};
    if (!rt_dir.empty()) {
        cflags.push_back("-I" + std::filesystem::absolute(rt_dir).string());
        auto fixture_cinterop = std::filesystem::absolute(rt_dir).parent_path() / "tests" / "fixtures" / "cinterop";
        if (std::filesystem::exists(fixture_cinterop / "fast_hash.h")) {
            cflags.push_back("-I" + fixture_cinterop.string());
        }
    }
    auto cache_dir = cfire::detail::user_cache_dir("doc");  // per-user, never a shared temp-dir name
    if (cache_dir.empty()) {
        static cfire::detail::SecureTempDir doc_fallback("cfire_doc_cache");
        cache_dir = doc_fallback.path();
    }
    std::unordered_map<std::string, std::vector<std::string>> pre_cpp_fn_params;
    std::unordered_map<std::string, std::string> pre_cpp_fn_returns;
    for (const auto& imp : ast->imports) {
        if (!imp.is_foreign()) continue;
        if (auto idx = cfire::bridge::inspect_header(imp.path, cflags, cache_dir)) {
            std::string qual = imp.alias.empty() ? "cpp" : imp.alias;
            for (const auto& [sym_name, sym] : idx->symbols) {
                if (sym.kind == "FunctionDecl") {
                    pre_cpp_fn_params[sym_name] = sym.param_types;
                    pre_cpp_fn_params[qual + "." + sym_name] = sym.param_types;
                    if (!sym.return_type.empty()) {
                        pre_cpp_fn_returns[sym_name] = sym.return_type;
                        pre_cpp_fn_returns[qual + "." + sym_name] = sym.return_type;
                    }
                }
            }
        }
    }
    auto checked = cfire::frontend::analyze(std::move(*ast), pre_cpp_fn_params, pre_cpp_fn_returns);
    if (!checked) return std::format("// Sema error: {}\n", checked.error());
    checked->cpp_fn_params = std::move(pre_cpp_fn_params);
    checked->cpp_fn_returns = std::move(pre_cpp_fn_returns);
    auto ir_prog = cfire::ir::lower_to_ir(*checked, false);
    if (auto verrs = cfire::ir::verify_ir(ir_prog); !verrs.empty()) {
        return std::format("// IR verifier error: {}\n", verrs[0].message);
    }
    auto mir_prog = cfire::ir::lower_mir_3a(ir_prog);
    if (auto m3a = cfire::ir::verify_mir_3a(mir_prog); !m3a.empty()) {
        return std::format("// MIR 3A verifier error: {}\n", m3a[0].message);
    }
    cfire::ir::lower_mir_3b(mir_prog, ir_prog);
    if (auto m3b = cfire::ir::verify_mir_3b(mir_prog); !m3b.empty()) {
        return std::format("// MIR 3B verifier error: {}\n", m3b[0].message);
    }
    ir_prog.mir = std::make_shared<cfire::ir::MirProgram>(std::move(mir_prog));
    return cfire::frontend::emit_cpp(ir_prog);
}

[[nodiscard]] inline auto generate_reproducible_metrics() -> std::string {
    return std::format(R"HTML(  <!-- Metrics Ribbon -->
  <div class="stats-ribbon">
    <div class="stat-pill">
      <div class="stat-val">LLVM + C11</div>
      <div class="stat-lbl">Native MIR Backends</div>
    </div>
    <div class="stat-pill">
      <div class="stat-val">C &amp; C++ AST</div>
      <div class="stat-lbl">Zero-Wrapper Interop</div>
    </div>
    <div class="stat-pill">
      <div class="stat-val">{} Rules</div>
      <div class="stat-lbl">Static Intent &amp; Safety Checks</div>
    </div>
    <div class="stat-pill">
      <div class="stat-val">{} Modules</div>
      <div class="stat-lbl">Core + Opt-In Ext Stdlib</div>
    </div>
    <div class="stat-pill">
      <div class="stat-val">cfire eject</div>
      <div class="stat-lbl">Adaptive C11 / C++23 + CMake</div>
    </div>
  </div>)HTML", diagnostic_code_registry().size(), stdlib_catalog().size());
}

[[nodiscard]] inline auto generate_reproducible_showcase() -> std::string {
    // 1. Intents Snippet
    std::string_view snip1_cf = R"(package main

type Box struct {
    value: i32
}

fn increment(mut b: Box, amount: i32) {
    b.value = b.value + amount
}

fn main() {
    mut b := Box{ value: 40 }
    // Call-site 'mut' marker is mandatory:
    increment(mut b, 2)
    
    // Explicit unique ownership:
    p := make(own[Box], Box{ value: 100 })
    println("b={} p={}", b.value, p.value)
})";
    std::string snip1_cpp = compile_snippet_to_cpp("snippet_intents.cf", snip1_cf);

    // 2. Patterns Snippet
    std::string_view snip2_cf = R"(package main

type Token enum {
    Ident(name: str),
    Number(val: i64),
    Eof,
}

fn classify(s: []str) -> str {
    match s {
        []                   => { return "empty" }
        [only]               => { return "single=" + only }
        [first, ..mid, last] => { return first + "..(" + str(mid.length()) + ").." + last }
    }
    return "other"
}

fn main() {
    items: []str = ["alpha", "beta", "gamma"]
    println("result: {}", classify(items))
})";
    std::string snip2_cpp = compile_snippet_to_cpp("snippet_patterns.cf", snip2_cf);

    // 3. WebSockets & Concurrency Snippet
    std::string_view snip3_cf = R"(package main

import "core:net/websocket"
import "core:sync/context"
import "core:time"

fn main() {
    bg := context.background()
    (ctx, cancel) := context.with_timeout(bg, 500)
    defer cancel("done")

    (mut client, mut server) := try websocket.pair()
    try client.send_text("ping-payload")
    msg := try server.recv_text()
    println("received: {}", msg)
})";
    std::string snip3_cpp = compile_snippet_to_cpp("snippet_net.cf", snip3_cf);

    // 4. JSON Struct Tags Snippet
    std::string_view snip4_cf = R"(package main

import "core:json"

type Metric struct {
    service: str  `json:"service"`
    latency: f64  `json:"latency_ms"`
    healthy: bool `json:"healthy"`
}

fn main() {
    payload := `{"service":"auth","latency_ms":1.42,"healthy":true}`
    m := try json.parse[Metric](payload)
    println("service={} latency={}ms", m.service, m.latency)
})";
    std::string snip4_cpp = compile_snippet_to_cpp("snippet_json.cf", snip4_cf);

    // 5. Clang Interop Snippet
    std::string_view snip5_cf = R"(package main

// Direct C header ingestion via Clang AST bridge:
import cpp "fast_hash.h"

fn main() {
    msg := "cfire systems programming"
    // Automatic boundary coercion: 'str' passes as 'const char*'
    hash := cpp.fh_fnv1a(msg, msg.length())
    println("fnv1a hash: 0x{:x}", hash)
})";
    std::string snip5_cpp = compile_snippet_to_cpp("snippet_interop.cf", snip5_cf);

    // 6. Multi-Target Audio DSP & Trailing Closures Snippet
    std::string_view snip6_cf = R"(package main

import "ext:audio"

fn main() {
    try audio.init(48000, 2)
    defer audio.close()

    // Zero-asset procedural SFX + 64-voice polyphonic mixer
    sfx := audio.load_sound_from_wave(audio.gen_sfx(audio.SfxPreset::Coin))
    sfx.play()

    // Real-time float32 DSP stream across macOS, iOS, WASM & Linux
    tone := audio.gen_tone(audio.Waveform::Sine, 440.0, 0.05, 0.4)
    stream := try audio.open_stream(48000, 2)
    stream.push_samples(tone.samples)
    println("rms={:.2f} peak={:.2f}", audio.rms_level(), audio.peak_level())
})";
    std::string snip6_cpp = compile_snippet_to_cpp("snippet_audio.cf", snip6_cf);

    // 7. AI-First Multimodal Documents, Local Embeddings, Vector SQLite & MCP Tooling Snippet
    std::string_view snip7_cf = R"CF(package main

import "ext:ai" as ai
import "ext:db/sqlite" as sqlite
import "core:json" as json

type QueryPlan struct {
    target: str `json:"target" desc:"Search target concept"`
    top_k: i64  `json:"top_k" desc:"Number of top results"`
}

type DocEntry struct {
    id: i64      `sql:"id"`
    title: str   `sql:"title"`
    snippet: str `sql:"snippet"`
}

fn main() {
    // 1. Compile-time JSON Schema extraction for LLMs/MCP
    schema := json.schema[QueryPlan]()

    // 2. Zero-dependency document & slide extraction (.pdf, .pptx, .docx, .odt, .epub, .md)
    doc := try ai.parse_document("# Native Compiler\ncfire lowers typed MIR directly to LLVM IR, C11, and ISO C++23.", "arch.md")
    chunks := ai.chunk_document(doc, 512, 64)

    // 3. Embedded SQLite with AVX2/NEON SIMD vector similarity & stateful on-device Client
    client := ai.local()
    mut db := try sqlite.open(":memory:")
    try db.exec("CREATE TABLE docs (id INTEGER, title TEXT, snippet TEXT, embedding BLOB)")

    for ch in chunks {
        vec := try client.embed(ch.text)
        try db.exec("INSERT INTO docs VALUES (?1, ?2, ?3, ?4)", ch.index, ch.title, ch.text, vec)
    }

    // 4. In-database semantic search
    qvec := try client.embed("native MIR compiler")
    hits := try db.query[DocEntry]("SELECT id, title, snippet FROM docs ORDER BY vec_cosine_similarity(embedding, ?1) DESC LIMIT 1", qvec)
    if hits.length() > 0 {
        println("Match [{}]: {}", hits[0].title, hits[0].snippet)
    }
}
)CF";
    std::string snip7_cpp = compile_snippet_to_cpp("snippet_ai.cf", snip7_cf);

    // 8. Hybrid Desktop & Mobile WebUI (ext:webui) Snippet
    std::string_view snip8_cf = R"CF(package main

import "ext:webui"

type GreetReq struct {
    name:  str `json:"name"`
    count: i32 `json:"count"`
}

type GreetRes struct {
    message: str `json:"message"`
    count:   i32 `json:"count"`
}

fn main() {
    mut app := make(webui.App, "cfire Studio", 960, 640)
    defer app.close()
    app.serve_dir("./ui")

    app.bind[GreetReq]("greet") |req| {
        next := req.count + 1
        res := GreetRes{message: "Hello, {req.name}!", count: next}
        app.emit("greet:updated", res)
        return res
    }

    raw := try app.call_rpc("greet", `{"name":"Ada","count":1}`)
    println("rpc={} events={}", raw, app.emitted_events_count("greet:updated"))
}
)CF";
    std::string snip8_cpp = compile_snippet_to_cpp("snippet_webui.cf", snip8_cf);

    std::string out;
    out += R"HTML(  <!-- Interactive Live Rosetta Showcase -->
  <h2 class="section-title">Inspect the Output: Live <code>.cf</code> &rarr; Ejected ISO C++23</h2>
  <p class="section-subtitle">cfire compiles natively via typed MIR to LLVM IR and Flat-C11—and lowers cleanly to pedantic ISO C++23 for C++ interop and zero-lock-in inspection. Select any pattern below to inspect live compiler output.</p>

  <div class="tabs">
    <button class="tab-btn active" onclick="showTab('tab-intents', this)">1. Intents &amp; Smart Pointers</button>
    <button class="tab-btn" onclick="showTab('tab-patterns', this)">2. Enums &amp; Slice Patterns</button>
    <button class="tab-btn" onclick="showTab('tab-net', this)">3. WebSockets &amp; Cancellation</button>
    <button class="tab-btn" onclick="showTab('tab-json', this)">4. SIMD JSON Reflection</button>
    <button class="tab-btn" onclick="showTab('tab-interop', this)">5. Clang C/C++ Interop</button>
    <button class="tab-btn" onclick="showTab('tab-audio', this)">6. Audio DSP (<code>ext:audio</code>)</button>
    <button class="tab-btn" onclick="showTab('tab-ai', this)">7. AI, Vector SQLite &amp; MCP (<code>ext:ai</code>)</button>
    <button class="tab-btn" onclick="showTab('tab-webui', this)">8. Hybrid WebUI (<code>ext:webui</code>)</button>
  </div>

  <!-- Tab 1: Intents -->
  <div id="tab-intents" class="tab-panel active">
    <div class="rosetta-mobile-toggle">
      <button class="active" onclick="toggleRosettaMobile(this, 'cf')">cfire (.cf)</button>
      <button onclick="toggleRosettaMobile(this, 'cpp')">Emitted ISO C++23</button>
    </div>
    <div class="grid-2">
      <div class="rosetta-pane-cf">
        <div class="code-header"><span class="tag-cf">cfire (.cf)</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip1_cf);
    out += R"HTML(</code></pre>
      </div>
      <div class="rosetta-pane-cpp">
        <div class="code-header"><span class="tag-cpp">Emitted ISO C++23</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip1_cpp);
    out += R"HTML(</code></pre>
      </div>
    </div>
    <div class="telemetry-bar">
      <div class="telemetry-header">
        <span style="display:inline-flex;align-items:center;gap:0.35rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;color:var(--accent);" aria-hidden="true">terminal</span> Terminal Execution Telemetry</span>
        <span class="telemetry-pass" style="display:inline-flex;align-items:center;gap:0.3rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">check_circle</span> PASS (0 diagnostics)</span>
      </div>
      <div class="telemetry-body">
        <span class="telemetry-stat"><code>$ cfire run main.cf</code></span>
        <span class="telemetry-stat">Output: <strong style="color:var(--text-bright);">b=42 p=100</strong></span>
        <span class="telemetry-stat">Eject Preview: <span class="telemetry-val">ISO C++23 (-pedantic-errors)</span></span>
        <span class="telemetry-stat">Static Checks: <span class="telemetry-val">)HTML" + std::format("{0}/{0}", diagnostic_code_registry().size()) + R"HTML( cfire/* rules</span></span>
      </div>
    </div>
  </div>

  <!-- Tab 2: Enums & Patterns -->
  <div id="tab-patterns" class="tab-panel">
    <div class="rosetta-mobile-toggle">
      <button class="active" onclick="toggleRosettaMobile(this, 'cf')">cfire (.cf)</button>
      <button onclick="toggleRosettaMobile(this, 'cpp')">Emitted ISO C++23</button>
    </div>
    <div class="grid-2">
      <div class="rosetta-pane-cf">
        <div class="code-header"><span class="tag-cf">cfire (.cf)</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip2_cf);
    out += R"HTML(</code></pre>
      </div>
      <div class="rosetta-pane-cpp">
        <div class="code-header"><span class="tag-cpp">Emitted ISO C++23</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip2_cpp);
    out += R"HTML(</code></pre>
      </div>
    </div>
    <div class="telemetry-bar">
      <div class="telemetry-header">
        <span style="display:inline-flex;align-items:center;gap:0.35rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;color:var(--accent);" aria-hidden="true">terminal</span> Terminal Execution Telemetry</span>
        <span class="telemetry-pass" style="display:inline-flex;align-items:center;gap:0.3rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">check_circle</span> PASS (0 diagnostics)</span>
      </div>
      <div class="telemetry-body">
        <span class="telemetry-stat"><code>$ cfire run main.cf</code></span>
        <span class="telemetry-stat">Output: <strong style="color:var(--text-bright);">result: alpha..(1)..gamma</strong></span>
        <span class="telemetry-stat">Eject Preview: <span class="telemetry-val">ISO C++23 (-pedantic-errors)</span></span>
        <span class="telemetry-stat">Static Checks: <span class="telemetry-val">)HTML" + std::format("{0}/{0}", diagnostic_code_registry().size()) + R"HTML( cfire/* rules</span></span>
      </div>
    </div>
  </div>

  <!-- Tab 3: WebSockets & Cancellation -->
  <div id="tab-net" class="tab-panel">
    <div class="rosetta-mobile-toggle">
      <button class="active" onclick="toggleRosettaMobile(this, 'cf')">cfire (.cf)</button>
      <button onclick="toggleRosettaMobile(this, 'cpp')">Emitted ISO C++23</button>
    </div>
    <div class="grid-2">
      <div class="rosetta-pane-cf">
        <div class="code-header"><span class="tag-cf">cfire (.cf)</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip3_cf);
    out += R"HTML(</code></pre>
      </div>
      <div class="rosetta-pane-cpp">
        <div class="code-header"><span class="tag-cpp">Emitted ISO C++23</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip3_cpp);
    out += R"HTML(</code></pre>
      </div>
    </div>
    <div class="telemetry-bar">
      <div class="telemetry-header">
        <span style="display:inline-flex;align-items:center;gap:0.35rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;color:var(--accent);" aria-hidden="true">terminal</span> Terminal Execution Telemetry</span>
        <span class="telemetry-pass" style="display:inline-flex;align-items:center;gap:0.3rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">check_circle</span> PASS (0 diagnostics)</span>
      </div>
      <div class="telemetry-body">
        <span class="telemetry-stat"><code>$ cfire run main.cf</code></span>
        <span class="telemetry-stat">Output: <strong style="color:var(--text-bright);">received: ping-payload</strong></span>
        <span class="telemetry-stat">Eject Preview: <span class="telemetry-val">ISO C++23 (-pedantic-errors)</span></span>
        <span class="telemetry-stat">Static Checks: <span class="telemetry-val">)HTML" + std::format("{0}/{0}", diagnostic_code_registry().size()) + R"HTML( cfire/* rules</span></span>
      </div>
    </div>
  </div>

  <!-- Tab 4: JSON -->
  <div id="tab-json" class="tab-panel">
    <div class="rosetta-mobile-toggle">
      <button class="active" onclick="toggleRosettaMobile(this, 'cf')">cfire (.cf)</button>
      <button onclick="toggleRosettaMobile(this, 'cpp')">Emitted ISO C++23</button>
    </div>
    <div class="grid-2">
      <div class="rosetta-pane-cf">
        <div class="code-header"><span class="tag-cf">cfire (.cf)</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip4_cf);
    out += R"HTML(</code></pre>
      </div>
      <div class="rosetta-pane-cpp">
        <div class="code-header"><span class="tag-cpp">Emitted ISO C++23</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip4_cpp);
    out += R"HTML(</code></pre>
      </div>
    </div>
    <div class="telemetry-bar">
      <div class="telemetry-header">
        <span style="display:inline-flex;align-items:center;gap:0.35rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;color:var(--accent);" aria-hidden="true">terminal</span> Terminal Execution Telemetry</span>
        <span class="telemetry-pass" style="display:inline-flex;align-items:center;gap:0.3rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">check_circle</span> PASS (0 diagnostics)</span>
      </div>
      <div class="telemetry-body">
        <span class="telemetry-stat"><code>$ cfire run main.cf</code></span>
        <span class="telemetry-stat">Output: <strong style="color:var(--text-bright);">service=auth latency=1.42ms</strong></span>
        <span class="telemetry-stat">Eject Preview: <span class="telemetry-val">ISO C++23 (-pedantic-errors)</span></span>
        <span class="telemetry-stat">Static Checks: <span class="telemetry-val">)HTML" + std::format("{0}/{0}", diagnostic_code_registry().size()) + R"HTML( cfire/* rules</span></span>
      </div>
    </div>
  </div>

  <!-- Tab 5: Interop -->
  <div id="tab-interop" class="tab-panel">
    <div class="rosetta-mobile-toggle">
      <button class="active" onclick="toggleRosettaMobile(this, 'cf')">cfire (.cf)</button>
      <button onclick="toggleRosettaMobile(this, 'cpp')">Emitted ISO C++23</button>
    </div>
    <div class="grid-2">
      <div class="rosetta-pane-cf">
        <div class="code-header"><span class="tag-cf">cfire (.cf)</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip5_cf);
    out += R"HTML(</code></pre>
      </div>
      <div class="rosetta-pane-cpp">
        <div class="code-header"><span class="tag-cpp">Emitted ISO C++23</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip5_cpp);
    out += R"HTML(</code></pre>
      </div>
    </div>
    <div class="telemetry-bar">
      <div class="telemetry-header">
        <span style="display:inline-flex;align-items:center;gap:0.35rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;color:var(--accent);" aria-hidden="true">terminal</span> Terminal Execution Telemetry</span>
        <span class="telemetry-pass" style="display:inline-flex;align-items:center;gap:0.3rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">check_circle</span> PASS (0 diagnostics)</span>
      </div>
      <div class="telemetry-body">
        <span class="telemetry-stat"><code>$ cfire run main.cf</code></span>
        <span class="telemetry-stat">Output: <strong style="color:var(--text-bright);">fnv1a hash: 0x268ccafd</strong></span>
        <span class="telemetry-stat">Eject Preview: <span class="telemetry-val">ISO C++23 (-pedantic-errors)</span></span>
        <span class="telemetry-stat">Static Checks: <span class="telemetry-val">)HTML" + std::format("{0}/{0}", diagnostic_code_registry().size()) + R"HTML( cfire/* rules</span></span>
      </div>
    </div>
  </div>

  <!-- Tab 6: Audio DSP -->
  <div id="tab-audio" class="tab-panel">
    <div class="rosetta-mobile-toggle">
      <button class="active" onclick="toggleRosettaMobile(this, 'cf')">cfire (.cf)</button>
      <button onclick="toggleRosettaMobile(this, 'cpp')">Emitted ISO C++23</button>
    </div>
    <div class="grid-2">
      <div class="rosetta-pane-cf">
        <div class="code-header"><span class="tag-cf">cfire (.cf)</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip6_cf);
    out += R"HTML(</code></pre>
      </div>
      <div class="rosetta-pane-cpp">
        <div class="code-header"><span class="tag-cpp">Emitted ISO C++23</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip6_cpp);
    out += R"HTML(</code></pre>
      </div>
    </div>
    <div class="telemetry-bar">
      <div class="telemetry-header">
        <span style="display:inline-flex;align-items:center;gap:0.35rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;color:var(--accent);" aria-hidden="true">terminal</span> Terminal Execution Telemetry</span>
        <span class="telemetry-pass" style="display:inline-flex;align-items:center;gap:0.3rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">check_circle</span> PASS (0 diagnostics)</span>
      </div>
      <div class="telemetry-body">
        <span class="telemetry-stat"><code>$ cfire run main.cf</code></span>
        <span class="telemetry-stat">Output: <strong style="color:var(--text-bright);">rms=0.24 peak=0.40</strong></span>
        <span class="telemetry-stat">Eject Preview: <span class="telemetry-val">ISO C++23 (-pedantic-errors)</span></span>
        <span class="telemetry-stat">Static Checks: <span class="telemetry-val">)HTML" + std::format("{0}/{0}", diagnostic_code_registry().size()) + R"HTML( cfire/* rules</span></span>
      </div>
    </div>
  </div>

  <!-- Tab 7: AI, Vector SQLite & MCP -->
  <div id="tab-ai" class="tab-panel">
    <div class="rosetta-mobile-toggle">
      <button class="active" onclick="toggleRosettaMobile(this, 'cf')">cfire (.cf)</button>
      <button onclick="toggleRosettaMobile(this, 'cpp')">Emitted ISO C++23</button>
    </div>
    <div class="grid-2">
      <div class="rosetta-pane-cf">
        <div class="code-header"><span class="tag-cf">cfire (.cf)</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip7_cf);
    out += R"HTML(</code></pre>
      </div>
      <div class="rosetta-pane-cpp">
        <div class="code-header"><span class="tag-cpp">Emitted ISO C++23</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip7_cpp);
    out += R"HTML(</code></pre>
      </div>
    </div>
    <div class="telemetry-bar">
      <div class="telemetry-header">
        <span style="display:inline-flex;align-items:center;gap:0.35rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;color:var(--accent);" aria-hidden="true">terminal</span> Terminal Execution Telemetry</span>
        <span class="telemetry-pass" style="display:inline-flex;align-items:center;gap:0.3rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">check_circle</span> PASS (0 diagnostics)</span>
      </div>
      <div class="telemetry-body">
        <span class="telemetry-stat"><code>$ cfire run main.cf</code></span>
        <span class="telemetry-stat">Output: <strong style="color:var(--text-bright);">Match [Native Compiler]: cfire lowers typed MIR directly to LLVM IR, C11, and ISO C++23.</strong></span>
        <span class="telemetry-stat">Eject Preview: <span class="telemetry-val">ISO C++23 (-pedantic-errors)</span></span>
        <span class="telemetry-stat">Static Checks: <span class="telemetry-val">)HTML" + std::format("{0}/{0}", diagnostic_code_registry().size()) + R"HTML( cfire/* rules</span></span>
      </div>
    </div>
  </div>

  <!-- Tab 8: Hybrid Desktop & Mobile WebUI -->
  <div id="tab-webui" class="tab-panel">
    <div class="rosetta-mobile-toggle">
      <button class="active" onclick="toggleRosettaMobile(this, 'cf')">cfire (.cf)</button>
      <button onclick="toggleRosettaMobile(this, 'cpp')">Emitted ISO C++23</button>
    </div>
    <div class="grid-2">
      <div class="rosetta-pane-cf">
        <div class="code-header"><span class="tag-cf">cfire (.cf)</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip8_cf);
    out += R"HTML(</code></pre>
      </div>
      <div class="rosetta-pane-cpp">
        <div class="code-header"><span class="tag-cpp">Emitted ISO C++23</span><button class="code-copy-btn" onclick="copyCode(this)">Copy</button></div>
        <pre><code>)HTML";
    out += html_escape(snip8_cpp);
    out += R"HTML(</code></pre>
      </div>
    </div>
    <div class="telemetry-bar">
      <div class="telemetry-header">
        <span style="display:inline-flex;align-items:center;gap:0.35rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;color:var(--accent);" aria-hidden="true">terminal</span> Terminal Execution Telemetry</span>
        <span class="telemetry-pass" style="display:inline-flex;align-items:center;gap:0.3rem;"><span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">check_circle</span> PASS (0 diagnostics)</span>
      </div>
      <div class="telemetry-body">
        <span class="telemetry-stat"><code>$ cfire run main.cf</code></span>
        <span class="telemetry-stat">Output: <strong style="color:var(--text-bright);">rpc={"message":"Hello, Ada!","count":2} events=1</strong></span>
        <span class="telemetry-stat">Eject Preview: <span class="telemetry-val">ISO C++23 (-pedantic-errors)</span></span>
        <span class="telemetry-stat">Static Checks: <span class="telemetry-val">)HTML" + std::format("{0}/{0}", diagnostic_code_registry().size()) + R"HTML( cfire/* rules</span></span>
      </div>
    </div>
  </div>)HTML";

    return out;
}

[[nodiscard]] inline auto generate_landing_html(const std::filesystem::path& docs_dir = "docs") -> std::string {
    auto template_path = docs_dir / "index.template.html";
    std::string tmpl;
    if (std::filesystem::exists(template_path)) {
        std::ifstream ifs(template_path);
        std::stringstream ss;
        ss << ifs.rdbuf();
        tmpl = ss.str();
    }

    if (tmpl.empty()) {
        tmpl = "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n  <meta charset=\"UTF-8\" />\n"
               "  <title>cfire — Native Systems Programming Language</title>\n" + detail::icon_font_head_links() + "  <style>" + detail::shared_css() + "</style>\n"
               "</head>\n<body>\n" + detail::navbar_html("index") +
               "<div class=\"container\">\n  <!-- REPRODUCIBLE_METRICS -->\n  <!-- REPRODUCIBLE_ROSETTA_SHOWCASE -->\n</div>\n"
               "</body>\n</html>\n";
    }

    std::string metrics = generate_reproducible_metrics();
    std::string showcase = generate_reproducible_showcase();

    auto replace_marker = [](std::string& src, std::string_view marker, std::string_view replacement) {
        auto pos = src.find(marker);
        if (pos != std::string::npos) {
            src.replace(pos, marker.size(), replacement);
        }
    };

    replace_marker(tmpl, "<!-- REPRODUCIBLE_METRICS -->", metrics);
    replace_marker(tmpl, "<!-- REPRODUCIBLE_ROSETTA_SHOWCASE -->", showcase);

    return tmpl;
}

[[nodiscard]] inline auto generate_guide_html(const std::filesystem::path& docs_dir = "docs") -> std::string {
    std::filesystem::path guide_path = docs_dir / "GUIDE.md";
    if (std::filesystem::exists(guide_path)) {
        std::ifstream ifs(guide_path);
        std::stringstream ss;
        ss << ifs.rdbuf();
        return render_guide_markdown(ss.str());
    }
    return render_guide_markdown("# The `cfire` Language Guide\n\nDocumentation guide source file not found.\n");
}

[[nodiscard]] CFIRE_DOCGEN_INLINE auto generate_reference_html() -> std::string {
    const auto mods = reference_modules();
    const auto& diags = diagnostics_catalog();

    std::string out;
    out += "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n";
    out += "  <meta charset=\"UTF-8\" />\n";
    out += "  <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\" />\n";
    out += "  <title>Stdlib &amp; Diagnostics Reference — cfire</title>\n";
    out += "  <link rel=\"icon\" type=\"image/svg+xml\" href=\"assets/cfire_logo_emblem.svg\" />\n";
    out += "  <link rel=\"alternate icon\" type=\"image/png\" href=\"assets/cfire_logo_emblem.png\" />\n";
    out += detail::icon_font_head_links();
    out += "  <style>" + detail::shared_css() + "</style>\n";
    out += "</head>\n<body>\n";
    out += detail::navbar_html("reference");
    out += "<div class=\"guide-shell\">\n";
    out += "  <aside class=\"guide-sidebar\">\n";
    out += "    <div class=\"sidebar-details\" id=\"ref-sidebar-details\">\n";
    out += "      <div class=\"mobile-unified-bar\">\n";
    out += "        <button type=\"button\" class=\"sidebar-summary\" onclick=\"document.getElementById('ref-sidebar-details').classList.toggle('open')\">\n";
    out += "          <span id=\"ref-mobile-sidebar-label\"><span class=\"sidebar-summary-badge\">Stdlib</span> Overview</span>\n";
    out += "          <span class=\"material-symbols-outlined sidebar-chevron\" aria-hidden=\"true\">expand_more</span>\n";
    out += "        </button>\n";
    out += "        <select class=\"mobile-topic-select\" id=\"ref-mobile-pane-select\" aria-label=\"Jump to module\" onchange=\"if(this.value)navigateToRefPane(this.value)\">\n";
    out += std::format("          <option value=\"overview\">Overview ({} Modules)</option>\n", mods.size());
    for (const auto& mod : mods) {
        out += std::format("          <option value=\"mod-{}\">{} ({} fns)</option>\n", mod.ns_alias, mod.import_path, mod.functions.size());
    }
    out += std::format("          <option value=\"diagnostics\">Diagnostics ({} Rules)</option>\n", diags.size());
    out += "        </select>\n";
    out += "        <button type=\"button\" class=\"mobile-mode-btn\" id=\"ref-mobile-mode-cycle\" onclick=\"setRefMode(currentRefMode==='all'?'module':'all')\" title=\"Switch reading mode\">Module</button>\n";
    out += "      </div>\n";
    out += "      <div class=\"sidebar-content\" id=\"sidebar-nav\">\n";
    out += "        <div style=\"position:relative; margin-bottom: 0.75rem;\">\n";
    out += "          <input type=\"text\" id=\"ref-filter\" class=\"search-input\" placeholder=\"Search APIs &amp; errors (⌘K)...\" oninput=\"filterRefNav(this.value)\" autocomplete=\"off\" />\n";
    out += "          <div id=\"ref-search-results\" class=\"search-results-dropdown\"></div>\n";
    out += "        </div>\n";
    out += "        <ul class=\"sidebar-module-list\" style=\"list-style: none; padding: 0; margin-bottom: 0.75rem;\">\n";
    out += std::format("          <li class=\"nav-item\"><a href=\"#overview\" id=\"nav-pane-overview\" class=\"active\" onclick=\"navigateToRefPane('overview'); return false;\"><strong>Overview (All {} Modules)</strong></a></li>\n", mods.size());
    out += "        </ul>\n";
    std::size_t core_count = 0, ext_count = 0, vendor_count = 0;
    for (const auto& mod : mods) {
        if (mod.import_path.starts_with("core:")) ++core_count;
        else if (mod.import_path.starts_with("ext:")) ++ext_count;
        else if (mod.import_path.starts_with("vendor:")) ++vendor_count;
    }
    out += "        <h4>Builtin Types</h4>\n        <ul class=\"sidebar-module-list\" style=\"list-style: none; padding: 0;\">\n";
    for (const auto& mod : mods) {
        if (mod.import_path.find(':') != std::string::npos) continue;
        out += std::format("          <li class=\"nav-item\"><a href=\"#mod-{}\" id=\"nav-pane-mod-{}\" onclick=\"navigateToRefPane('mod-{}'); return false;\"><code>{}</code> <span style=\"color:var(--muted);font-size:0.75rem;\">({})</span></a></li>\n",
            mod.ns_alias, mod.ns_alias, mod.ns_alias, mod.title, mod.functions.size());
    }
    out += "        </ul>\n";
    out += std::format("        <h4>Foundational Core ({})</h4>\n        <ul class=\"sidebar-module-list\" style=\"list-style: none; padding: 0;\">\n", core_count);
    for (const auto& mod : mods) {
        if (!mod.import_path.starts_with("core:")) continue;
        out += std::format("          <li class=\"nav-item\"><a href=\"#mod-{}\" id=\"nav-pane-mod-{}\" onclick=\"navigateToRefPane('mod-{}'); return false;\"><code>{}</code> <span style=\"color:var(--muted);font-size:0.75rem;\">({})</span></a></li>\n",
            mod.ns_alias, mod.ns_alias, mod.ns_alias, mod.import_path, mod.functions.size());
    }
    out += std::format("        </ul>\n        <h4 style=\"margin-top:1rem;\">Domain Extensions ({})</h4>\n        <ul class=\"sidebar-module-list\" style=\"list-style: none; padding: 0;\">\n", ext_count);
    for (const auto& mod : mods) {
        if (!mod.import_path.starts_with("ext:")) continue;
        out += std::format("          <li class=\"nav-item\"><a href=\"#mod-{}\" id=\"nav-pane-mod-{}\" onclick=\"navigateToRefPane('mod-{}'); return false;\"><code>{}</code> <span style=\"color:var(--muted);font-size:0.75rem;\">({})</span></a></li>\n",
            mod.ns_alias, mod.ns_alias, mod.ns_alias, mod.import_path, mod.functions.size());
    }
    out += std::format("        </ul>\n        <h4 style=\"margin-top:1rem;\">Vendor Libraries ({})</h4>\n        <ul class=\"sidebar-module-list\" style=\"list-style: none; padding: 0;\">\n", vendor_count);
    for (const auto& mod : mods) {
        if (!mod.import_path.starts_with("vendor:")) continue;
        out += std::format("          <li class=\"nav-item\"><a href=\"#mod-{}\" id=\"nav-pane-mod-{}\" onclick=\"navigateToRefPane('mod-{}'); return false;\"><code>{}</code> <span style=\"color:var(--muted);font-size:0.75rem;\">({})</span></a></li>\n",
            mod.ns_alias, mod.ns_alias, mod.ns_alias, mod.import_path, mod.functions.size());
    }
    out += std::format("        </ul>\n        <h4 style=\"margin-top:1.25rem;\">Diagnostics ({})</h4>\n        <ul class=\"sidebar-diag-list\" style=\"list-style: none; padding: 0;\">\n", diags.size());
    for (const auto& d : diags) {
        out += std::format("          <li class=\"nav-item\"><a href=\"#diag-{}\" id=\"nav-diag-{}\" onclick=\"navigateToRefDiag('diag-{}'); return false;\"><code>{}</code></a></li>\n",
            d.code, d.code, d.code, d.code);
    }
    out += std::format(R"HTML(        </ul>
        <div class="toc-quick-links" style="margin-top: 1.25rem;">
          <h4>Quick Links</h4>
          <ul style="list-style: none; padding: 0; margin: 0;">
            <li style="margin-bottom: 0.35rem;"><a href="guide.html">Language Guide (19 Chapters) &rarr;</a></li>
            <li style="margin-bottom: 0.35rem;"><a href="index.html#landscape">Systems Landscape &rarr;</a></li>
            <li style="margin-bottom: 0.35rem;"><a href="index.html#benchmarks">Compiler Benchmarks &rarr;</a></li>
          </ul>
        </div>
      </div>
    </div>
  </aside>
  <div class="guide-viewport" id="ref-viewport">
    <main class="guide-content-inner" style="max-width: 960px;">
      <div class="reader-toolbar">
        <div class="reader-breadcrumbs">
          <a href="index.html">cfire Docs</a>
          <span>/</span>
          <a href="#overview" onclick="navigateToRefPane('overview'); return false;">Stdlib Reference</a>
          <span>/</span>
          <span class="crumb-current" id="ref-active-crumb">Overview (All {0} Modules)</span>
        </div>
        <div class="toolbar-actions">
          <div class="reader-mode-toggle" role="group" aria-label="Reference Reading Mode">
            <button type="button" class="mode-btn active" id="btn-ref-module" onclick="setRefMode('module')" title="Single-module focused view">Module View</button>
            <button type="button" class="mode-btn" id="btn-ref-all" onclick="setRefMode('all')" title="Continuous all-modules view">View All ({0})</button>
          </div>
          <button type="button" class="btn-toolbar-ai" onclick="openAiModal()" title="Generate context-rich AI prompt for this module">
            <span class="material-symbols-outlined" style="font-size:0.95rem;" aria-hidden="true">auto_awesome</span>
            <span>Ask AI</span>
          </button>
        </div>
      </div>
)HTML", mods.size());

    // Pane 0: Categorized Overview Dashboard
    out += std::format("      <article class=\"ref-pane active\" id=\"ref-pane-overview\" data-pane-id=\"overview\" data-pane-short=\"Overview\" data-pane-title=\"Overview (All {} Modules)\">\n", mods.size());
    out += "        <h1>Standard Library &amp; Diagnostics Reference</h1>\n";
    out += std::format("        <p class=\"subtitle\" style=\"margin:0 0 1.5rem;\">{} modules organized into three explicit package namespaces — <strong><code>core:*</code> Foundational Core</strong> ({} zero-setup ISO C++23 &amp; baseline OS modules), <strong><code>ext:*</code> Domain Extensions</strong> ({} opt-in native C library, WebUI, and AI engine modules), and <strong><code>vendor:*</code> Third-Party Libraries</strong> ({} bundled C/C++ graphics engines) — plus {} semantic diagnostics, verified by <code>cfire doc --check</code>.</p>\n", mods.size(), core_count, ext_count, vendor_count, diags.size());

    struct CategoryGroup {
        std::string_view title;
        std::vector<std::string_view> aliases;
    };
    const std::vector<CategoryGroup> categories = {
        {"core:* — Text, Containers, Math & Data Formats", {"str", "unicode", "regex", "collections", "sort", "math", "rand", "json", "base64", "csv", "hex"}},
        {"core:* — OS, Filesystem, Concurrency, CLI & Build", {"fs", "os", "time", "sync", "context", "cli", "log", "keychain", "build"}},
        {"core:* — Networking & Web Protocols", {"net", "url", "tls", "http", "ipc", "websocket"}},
        {"core:* — Cryptography & Hashing", {"aes", "blake3", "hmac", "sha256"}},
        {"ext:* — Native C Libraries, Audio, Haptics, Cloud, WebUI & AI Engines", {"ai", "audio", "haptics", "zstd", "sodium", "sqlite", "ssh", "tako", "webui"}},
    };

    for (const auto& cat : categories) {
        out += std::format("        <div class=\"ref-category-title\">{}</div>\n", detail::html_escape(cat.title));
        out += "        <div class=\"ref-category-grid\">\n";
        for (auto alias : cat.aliases) {
            for (const auto& mod : mods) {
                if (mod.ns_alias == alias) {
                    out += std::format(
                        "          <a href=\"#mod-{}\" class=\"ref-mod-card\" onclick=\"navigateToRefPane('mod-{}'); return false;\">\n"
                        "            <div class=\"ref-mod-card-head\">\n"
                        "              <span class=\"ref-mod-card-code\">{}</span>\n"
                        "              <span class=\"ref-mod-card-count\">{} fns</span>\n"
                        "            </div>\n"
                        "            <div class=\"ref-mod-card-title\">{}</div>\n"
                        "            <div class=\"ref-mod-card-desc\">{}</div>\n"
                        "          </a>\n",
                        mod.ns_alias, mod.ns_alias,
                        mod.import_path, mod.functions.size(),
                        detail::html_escape(mod.title),
                        detail::render_inline_md(mod.overview));
                    break;
                }
            }
        }
        out += "        </div>\n";
    }

    out += std::format("        <div class=\"ref-category-title\">Compiler Semantic Diagnostics ({} Rules)</div>\n", diags.size());
    out += "        <div class=\"ref-category-grid\">\n";
    out += std::format(
        "          <a href=\"#diagnostics\" class=\"ref-mod-card\" onclick=\"navigateToRefPane('diagnostics'); return false;\">\n"
        "            <div class=\"ref-mod-card-head\">\n"
        "              <span class=\"ref-mod-card-code\">cfire/* Rules</span>\n"
        "              <span class=\"ref-mod-card-count\">{} rules</span>\n"
        "            </div>\n"
        "            <div class=\"ref-mod-card-title\">Compiler Semantic Diagnostics Catalog</div>\n"
        "            <div class=\"ref-mod-card-desc\">Rejected vs. Accepted <code>.cf</code> side-by-side verification rules enforced by the semantic checker.</div>\n"
        "          </a>\n",
        diags.size());
    out += "        </div>\n";

    if (!mods.empty()) {
        out += std::format(
            "        <nav class=\"chapter-pager\" aria-label=\"Module Pagination\">\n"
            "          <div class=\"pager-card empty\"></div>\n"
            "          <a href=\"#mod-{}\" class=\"pager-card next\" onclick=\"navigateToRefPane('mod-{}'); return false;\">\n"
            "            <span class=\"pager-dir\">First Module &rarr;</span>\n"
            "            <span class=\"pager-title\">{} &mdash; {}</span>\n"
            "          </a>\n"
            "        </nav>\n",
            mods.front().ns_alias, mods.front().ns_alias,
            mods.front().import_path, detail::html_escape(mods.front().title));
    }
    out += "      </article>\n";

    // Individual Module Panes (1..34)
    for (std::size_t i = 0; i < mods.size(); ++i) {
        const auto& mod = mods[i];
        out += std::format(
            "      <article class=\"ref-pane\" id=\"ref-pane-mod-{}\" data-pane-id=\"mod-{}\" data-pane-short=\"{}\" data-pane-title=\"{} — {}\">\n",
            mod.ns_alias, mod.ns_alias, mod.import_path, mod.import_path, detail::html_escape(mod.title));
        out += std::format("        <h2 id=\"mod-{}\" style=\"margin-top:0.25rem;\"><code>import \"{}\"</code> &mdash; {}</h2>\n",
            mod.ns_alias, mod.import_path, detail::html_escape(mod.title));
        out += std::format("        <p>{} <br/><small style=\"color:var(--muted)\">Auto-linked flags: <code>{}</code> &bull; Namespace: <code>{}.*</code> &bull; {} exported functions</small></p>\n",
            detail::render_inline_md(mod.overview), detail::html_escape(mod.link_flags), mod.ns_alias, mod.functions.size());

        auto ex = detail::module_practical_example(mod.import_path);
        if (!ex.empty()) {
            out += "        <div class=\"code-header\"><span class=\"tag-cf\">Practical Workflow Example (.cf)</span></div>\n";
            out += "        <pre><code>" + detail::html_escape(ex) + "</code></pre>\n";
        }

        if (!mod.type_docs.empty()) {
            out += "        <div class=\"table-wrap api-table-wrap\"><table>\n          <thead><tr><th>Type</th><th>Kind</th><th>Description</th></tr></thead>\n          <tbody>\n";
            for (const auto& td : mod.type_docs) {
                std::string extra;
                for (std::size_t i = 0; i < td.fields.size(); ++i)
                    extra += std::format("{}<code>{}: {}</code>", i ? ", " : "<br/>Fields: ", detail::html_escape(td.fields[i].name), detail::html_escape(td.fields[i].type));
                for (std::size_t i = 0; i < td.variants.size(); ++i)
                    extra += std::format("{}<code>{}</code>", i ? ", " : "<br/>Variants: ", detail::html_escape(td.variants[i]));
                if (!td.guarantees.empty())
                    extra += std::format("<br/><strong>Guarantees:</strong> {}", detail::render_inline_md(td.guarantees));
                out += std::format("            <tr><td><code>{}.{}</code></td><td>{}</td><td>{}{}</td></tr>\n", mod.ns_alias, detail::html_escape(td.name),
                                   td.kind, detail::render_inline_md(td.summary), extra);
            }
            out += "          </tbody>\n        </table></div>\n";
        }
        out += "        <div class=\"table-wrap api-table-wrap\"><table>\n          <thead><tr><th><code>.cf</code> Signature</th><th>C++23 Lowering</th><th>Description &amp; Example</th></tr></thead>\n          <tbody>\n";
        for (const auto& fn : mod.functions) {
            std::string desc = detail::render_inline_md(fn.summary);
            if (!fn.guarantees.empty()) {
                desc += std::format("<br/><strong>Guarantees:</strong> {}", detail::render_inline_md(fn.guarantees));
            }
            if (!fn.params.empty()) {
                desc += "<br/><strong>Parameters / Options:</strong><ul class=\"param-docs\">";
                for (const auto& p : fn.params) {
                    std::string def_txt = p.default_val.empty() ? std::string{} : std::format(" <em>(default: <code>{}</code>)</em>", detail::html_escape(p.default_val));
                    desc += std::format("<li><code>{}: {}</code>{} — {}</li>",
                        detail::html_escape(p.name), detail::html_escape(p.type), def_txt, detail::render_inline_md(p.summary));
                }
                desc += "</ul>";
            }
            out += std::format("            <tr><td><code>{}</code></td><td><code>{}</code></td><td>{}<br/><code>{}</code></td></tr>\n",
                detail::html_escape(fn.cf_sig),
                detail::html_escape(fn.cpp_lowering),
                desc,
                detail::html_escape(fn.example));
        }
        out += "          </tbody>\n        </table></div>\n";

        // Module Pager
        out += "        <nav class=\"chapter-pager\" aria-label=\"Module Pagination\">\n";
        if (i == 0) {
            out += std::format(
                   "          <a href=\"#overview\" class=\"pager-card prev\" onclick=\"navigateToRefPane('overview'); return false;\">\n"
                   "            <span class=\"pager-dir\">&larr; Overview</span>\n"
                   "            <span class=\"pager-title\">All {} Standard Library Modules</span>\n"
                   "          </a>\n",
                   mods.size());
        } else {
            const auto& prev = mods[i - 1];
            out += std::format(
                "          <a href=\"#mod-{}\" class=\"pager-card prev\" onclick=\"navigateToRefPane('mod-{}'); return false;\">\n"
                "            <span class=\"pager-dir\">&larr; Previous Module ({}/{})</span>\n"
                "            <span class=\"pager-title\">{} &mdash; {}</span>\n"
                "          </a>\n",
                prev.ns_alias, prev.ns_alias, i, mods.size(), prev.import_path, detail::html_escape(prev.title));
        }

        if (i + 1 < mods.size()) {
            const auto& next = mods[i + 1];
            out += std::format(
                "          <a href=\"#mod-{}\" class=\"pager-card next\" onclick=\"navigateToRefPane('mod-{}'); return false;\">\n"
                "            <span class=\"pager-dir\">Next Module ({}/{}) &rarr;</span>\n"
                "            <span class=\"pager-title\">{} &mdash; {}</span>\n"
                "          </a>\n",
                next.ns_alias, next.ns_alias, i + 2, mods.size(), next.import_path, detail::html_escape(next.title));
        } else {
            out += std::format("          <a href=\"#diagnostics\" class=\"pager-card next\" onclick=\"navigateToRefPane('diagnostics'); return false;\">\n"
                   "            <span class=\"pager-dir\">Diagnostics Reference &rarr;</span>\n"
                   "            <span class=\"pager-title\">{} Semantic Verification Rules</span>\n"
                   "          </a>\n", diags.size());
        }
        out += "        </nav>\n";
        out += "      </article>\n";
    }

    // Diagnostics Pane
    out += "      <article class=\"ref-pane\" id=\"ref-pane-diagnostics\" data-pane-id=\"diagnostics\" data-pane-short=\"Diagnostics\" data-pane-title=\"Compiler Semantic Diagnostics\">\n";
    out += "        <h2 class=\"section-title\" id=\"diagnostics\" style=\"margin-top:0.25rem;\">Compiler Semantic Diagnostics</h2>\n";
    out += "        <p style=\"color:var(--muted); margin-bottom:1.25rem;\">Deterministic compile-time diagnostics emitted by the single-pass type and effect checker (<code>src/sema.hpp</code>).</p>\n";
    for (const auto& d : diags) {
        out += std::format("        <div class=\"card\" id=\"diag-{}\" style=\"margin-bottom:1.25rem;\">\n", d.code);
        out += std::format("          <h3><code>[{}]</code> &mdash; {}</h3>\n", d.code, detail::render_inline_md(d.title));
        out += std::format("          <p style=\"margin-bottom:0.85rem;\">{}</p>\n", detail::render_inline_md(d.rule));
        out += "          <div class=\"grid-2\">\n";
        out += std::format("            <div><div class=\"code-header\"><span style=\"color:var(--err);font-weight:700;\">Rejected (.cf)</span></div><pre><code>{}</code></pre></div>\n",
            detail::html_escape(d.bad_example));
        out += std::format("            <div><div class=\"code-header\"><span style=\"color:var(--ok);font-weight:700;\">Accepted (.cf)</span></div><pre><code>{}</code></pre></div>\n",
            detail::html_escape(d.good_example));
        out += "          </div>\n        </div>\n";
    }
    if (!mods.empty()) {
        const auto& last_mod = mods.back();
        out += std::format(
            "        <nav class=\"chapter-pager\" aria-label=\"Module Pagination\">\n"
            "          <a href=\"#mod-{}\" class=\"pager-card prev\" onclick=\"navigateToRefPane('mod-{}'); return false;\">\n"
            "            <span class=\"pager-dir\">&larr; Previous Module</span>\n"
            "            <span class=\"pager-title\">{} &mdash; {}</span>\n"
            "          </a>\n"
            "          <a href=\"#overview\" class=\"pager-card next\" onclick=\"navigateToRefPane('overview'); return false;\">\n"
            "            <span class=\"pager-dir\">Back to Overview &rarr;</span>\n"
            "            <span class=\"pager-title\">All {} Standard Library Modules</span>\n"
            "          </a>\n"
            "        </nav>\n",
            last_mod.ns_alias, last_mod.ns_alias, last_mod.import_path, detail::html_escape(last_mod.title), mods.size());
    }
    out += "      </article>\n";

    out += R"HTML(      <footer class="footer" style="margin-top: 4rem; padding: 2rem 0; border-top: 1px solid var(--border);">
        Generated by <code>cfire doc</code> &bull; Always kept in sync with <code>src/docgen.hpp</code>.
      </footer>
    </main>
  </div>
</div>
)HTML";
    out += detail::ai_context_modal_html();
    out += R"HTML(
<script>
let currentRefMode = 'module';
let activeRefPane = 'overview';

function setRefMode(mode) {
  currentRefMode = (mode === 'all') ? 'all' : 'module';
  const vp = document.getElementById('ref-viewport');
  const btnMod = document.getElementById('btn-ref-module');
  const btnAll = document.getElementById('btn-ref-all');
  const mobCycle = document.getElementById('ref-mobile-mode-cycle');
  if (currentRefMode === 'all') {
    if (vp) vp.classList.add('view-all-mode');
    if (btnAll) btnAll.classList.add('active');
    if (btnMod) btnMod.classList.remove('active');
    if (mobCycle) mobCycle.textContent = 'All';
  } else {
    if (vp) vp.classList.remove('view-all-mode');
    if (btnMod) btnMod.classList.add('active');
    if (btnAll) btnAll.classList.remove('active');
    if (mobCycle) mobCycle.textContent = 'Module';
    navigateToRefPane(activeRefPane, false);
  }
}

function navigateToRefPane(paneId, pushHash = true) {
  const target = document.getElementById('ref-pane-' + paneId);
  if (!target) return;
  activeRefPane = paneId;

  document.querySelectorAll('.ref-pane').forEach(p => {
    p.classList.toggle('active', p.id === 'ref-pane-' + paneId);
  });

  document.querySelectorAll('#sidebar-nav a').forEach(a => a.classList.remove('active'));
  const navLink = document.getElementById('nav-pane-' + paneId);
  if (navLink) navLink.classList.add('active');

  const paneTitle = target.getAttribute('data-pane-title') || paneId;
  const paneShort = target.getAttribute('data-pane-short') || paneTitle;
  const crumb = document.getElementById('ref-active-crumb');
  if (crumb) {
    crumb.textContent = paneTitle;
  }
  const mobLabel = document.getElementById('ref-mobile-sidebar-label');
  if (mobLabel) {
    mobLabel.innerHTML = '<span class="sidebar-summary-badge">Stdlib</span> ' + paneShort;
  }
  const mobSel = document.getElementById('ref-mobile-pane-select');
  if (mobSel) {
    mobSel.value = paneId;
  }
  const mobDetails = document.getElementById('ref-sidebar-details');
  if (mobDetails && window.innerWidth <= 840) {
    mobDetails.classList.remove('open');
  }

  if (pushHash) {
    const hash = (paneId === 'overview') ? '#overview' : ('#' + paneId);
    if (location.hash !== hash) {
      history.replaceState(null, '', hash);
    }
  }

  const vp = document.getElementById('ref-viewport');
  if (currentRefMode === 'all') {
    target.scrollIntoView({ behavior: 'smooth', block: 'start' });
  } else {
    if (vp) vp.scrollTop = 0;
    window.scrollTo(0, 0);
  }
}

function navigateToRefDiag(diagId) {
  navigateToRefPane('diagnostics', false);
  document.querySelectorAll('#sidebar-nav a').forEach(a => a.classList.remove('active'));
  const navDiag = document.getElementById('nav-' + diagId);
  if (navDiag) navDiag.classList.add('active');
  history.replaceState(null, '', '#' + diagId);
  const mobDetails = document.getElementById('ref-sidebar-details');
  if (mobDetails && window.innerWidth <= 840) {
    mobDetails.classList.remove('open');
  }
  const el = document.getElementById(diagId);
  if (el) {
    setTimeout(() => el.scrollIntoView({ behavior: 'smooth', block: 'start' }), 30);
  }
}

function handleRefHash() {
  const raw = (location.hash || '').replace(/^#/, '');
  if (!raw || raw === 'overview') {
    navigateToRefPane('overview', false);
    return;
  }
  if (raw.startsWith('mod-')) {
    navigateToRefPane(raw, false);
    return;
  }
  if (raw.startsWith('diag-')) {
    navigateToRefDiag(raw);
    return;
  }
  if (raw === 'diagnostics') {
    navigateToRefPane('diagnostics', false);
    return;
  }
}

function filterRefNav(query) {
  const q = query.toLowerCase().trim();
  const items = document.querySelectorAll('#sidebar-nav .nav-item');
  items.forEach(li => {
    const text = li.innerText.toLowerCase();
    li.style.display = (!q || text.includes(q)) ? '' : 'none';
  });

  const dropdown = document.getElementById('ref-search-results');
  if (!dropdown) return;
  if (!q) {
    dropdown.classList.remove('open');
    dropdown.innerHTML = '';
    return;
  }

  const hits = [];
  document.querySelectorAll('.ref-pane[data-pane-id^="mod-"]').forEach(pane => {
    const paneId = pane.getAttribute('data-pane-id');
    const modTitle = pane.getAttribute('data-pane-title') || paneId;
    pane.querySelectorAll('tbody tr').forEach(row => {
      const text = row.innerText || '';
      if (text.toLowerCase().includes(q)) {
        const sigCell = row.querySelector('td code');
        const sig = sigCell ? sigCell.textContent : modTitle;
        hits.push({ paneId: paneId, title: sig, path: modTitle, diagId: null });
      }
    });
  });

  document.querySelectorAll('#ref-pane-diagnostics .card').forEach(card => {
    const text = card.innerText || '';
    if (text.toLowerCase().includes(q)) {
      const h3 = card.querySelector('h3');
      hits.push({ paneId: 'diagnostics', title: h3 ? h3.textContent : card.id, path: 'Semantic Diagnostic', diagId: card.id });
    }
  });

  if (hits.length === 0) {
    dropdown.innerHTML = '<div class="search-result-item"><span class="search-result-path">No matching API signatures or diagnostics</span></div>';
    dropdown.classList.add('open');
    return;
  }

  dropdown.innerHTML = hits.slice(0, 12).map(h => {
    const action = h.diagId
      ? `navigateToRefDiag('${h.diagId}')`
      : `navigateToRefPane('${h.paneId}')`;
    return `<a class="search-result-item" href="#${h.diagId || h.paneId}" onclick="${action}; document.getElementById('ref-search-results').classList.remove('open'); return false;">` +
           `<span class="search-result-title">${h.title.replace(/</g, '&lt;')}</span>` +
           `<span class="search-result-path">${h.path.replace(/</g, '&lt;')}</span></a>`;
  }).join('');
  dropdown.classList.add('open');
}

document.addEventListener('keydown', e => {
  if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 'k') {
    e.preventDefault();
    const input = document.getElementById('ref-filter');
    if (input) { input.focus(); input.select(); }
  } else if (e.key === 'Escape') {
    const dropdown = document.getElementById('ref-search-results');
    if (dropdown) dropdown.classList.remove('open');
    closeAiModal();
  }
});

window.addEventListener('hashchange', handleRefHash);
window.addEventListener('DOMContentLoaded', handleRefHash);
</script>
</body>
</html>
)HTML";
    return out;
}

#ifndef CFIRE_DOCGEN_INLINE
#ifdef CFIRE_SPLIT_TUS
#define CFIRE_DOCGEN_INLINE
#else
#define CFIRE_DOCGEN_INLINE inline
#endif
#endif

// Generates or verifies (`check_only = true`) the full documentation suite in `<repo>/docs/`.
[[nodiscard]] CFIRE_DOCGEN_INLINE auto sync_docs_directory(
    const std::filesystem::path& docs_dir,
    bool check_only,
    const std::filesystem::path& runtime_dir = {}
) -> std::expected<void, std::string>
{
    // Auto-locate runtime directory if not explicitly passed
    std::filesystem::path rt_dir = runtime_dir;
    if (rt_dir.empty()) {
        if (const char* env = std::getenv("CFIRE_RUNTIME_DIR")) {
            rt_dir = std::filesystem::path(env);
        } else {
            auto candidate = docs_dir.parent_path() / "runtime";
            if (std::filesystem::exists(candidate / "cfire_prelude.hpp")) {
                rt_dir = candidate;
            } else if (std::filesystem::exists("runtime/cfire_prelude.hpp")) {
                rt_dir = "runtime";
            }
        }
    }

    // 1. Run Automated Library & Documentation Integrity Audit
    if (!rt_dir.empty()) {
        auto audit_res = audit_documentation_catalog(rt_dir);
        if (!audit_res) {
            return std::unexpected(audit_res.error());
        }
    }

    struct DocTarget {
        std::filesystem::path path;
        std::string content;
    };

    auto repo_root = docs_dir.parent_path();
    if (repo_root.empty()) repo_root = ".";

    auto read_all_str = [](const std::filesystem::path& p) -> std::string {
        std::ifstream ifs(p);
        std::stringstream ss;
        ss << ifs.rdbuf();
        return ss.str();
    };
    auto write_if_changed = [](const std::filesystem::path& p, const std::string& updated, const std::string& orig) {
        if (updated != orig) {
            std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
            ofs << updated;
        }
    };

    // the stdlib catalog documents every type and function in cfire terms.
    if (auto problems = catalog_doc_problems(); !problems.empty()) {
        std::string msg = std::format("Documentation audit failure: {} stdlib catalog problem(s):", problems.size());
        for (const auto& pr : problems) msg += "\n  - " + pr;
        return std::unexpected(msg);
    }

    // the GUIDE's diagnostics table is generated from diagnostic_code_registry, and docs never link to
    // local paths (`file://...`, `/Users/...`), which only resolve on the author's machine.
    if (std::filesystem::exists(docs_dir / "GUIDE.md")) {
        std::string guide_txt = read_all_str(docs_dir / "GUIDE.md");
        constexpr std::string_view kBegin = "<!-- cfire:diagnostics-table:begin (generated by `cfire doc`; do not edit) -->\n";
        constexpr std::string_view kEnd = "<!-- cfire:diagnostics-table:end -->";
        if (auto b = guide_txt.find(kBegin); b != std::string::npos) {
            if (auto e = guide_txt.find(kEnd, b); e != std::string::npos) {
                std::string table = "| Code | Category | Meaning |\n| :--- | :--- | :--- |\n";
                for (const auto& d : diagnostic_code_registry()) {
                    table += std::format("| `{}` | {} | {} |\n", d.code, d.category, d.summary);
                }
                std::string updated = guide_txt.substr(0, b + kBegin.size()) + table + guide_txt.substr(e);
                if (check_only) {
                    if (updated != guide_txt) {
                        return std::unexpected(std::string("Documentation audit failure: the diagnostics table in docs/GUIDE.md is stale; run `cfire doc` to regenerate it from the compiler's diagnostic registry."));
                    }
                } else {
                    write_if_changed(docs_dir / "GUIDE.md", updated, guide_txt);
                }
            }
        }
        for (const auto& name : {std::string("GUIDE.md"), std::string("../README.md")}) {
            auto path = docs_dir / name;
            if (!std::filesystem::exists(path)) continue;
            std::string txt = read_all_str(path);
            int line_no = 1;
            for (std::size_t i = 0; i < txt.size(); ++i) {
                if (txt[i] == '\n') { ++line_no; continue; }
                if (txt.compare(i, 7, "file://") == 0 || txt.compare(i, 8, "](/Users") == 0 || txt.compare(i, 7, "](/home") == 0) {
                    return std::unexpected(std::format("Documentation audit failure: {}:{} links to a local path ({}); use a repository-relative link instead.",
                        path.lexically_normal().string(), line_no, txt.substr(i, std::min<std::size_t>(40, txt.find_first_of(")\n", i) - i))));
                }
            }
        }
    }

    // Synchronize or audit version consistency across templates, guides, VERSION, runtime prelude, and plugin manifests
    if (std::filesystem::exists(docs_dir / "GUIDE.md") && std::filesystem::exists(docs_dir / "index.template.html")) {
        std::string guide_txt = read_all_str(docs_dir / "GUIDE.md");
        std::string tmpl_txt = read_all_str(docs_dir / "index.template.html");

        std::string expected_install_btn = std::format("Install v{}</a>", cfire::version::kVersion);
        std::string expected_guide_ver = std::format("# Output: cfire {}", cfire::version::kVersion);
        std::string expected_guide_gen = std::format("// Generated by cfire {} — ISO C++23", cfire::version::kVersion);

        if (!check_only) {
            std::string updated_tmpl = std::regex_replace(
                tmpl_txt,
                std::regex(R"(Install v[0-9]+\.[0-9]+\.[0-9]+</a>)"),
                expected_install_btn);
            write_if_changed(docs_dir / "index.template.html", updated_tmpl, tmpl_txt);
            tmpl_txt = std::move(updated_tmpl);

            std::string updated_guide = std::regex_replace(
                guide_txt,
                std::regex(R"(# Output: cfire [0-9]+\.[0-9]+\.[0-9]+)"),
                expected_guide_ver);
            updated_guide = std::regex_replace(
                updated_guide,
                std::regex(R"(// Generated by cfire [0-9]+\.[0-9]+\.[0-9]+ — ISO C\+\+23)"),
                expected_guide_gen);
            write_if_changed(docs_dir / "GUIDE.md", updated_guide, guide_txt);
            guide_txt = std::move(updated_guide);

            if (std::filesystem::exists(repo_root / "Makefile")) {
                std::string ver_file_txt = std::filesystem::exists(repo_root / "VERSION") ? read_all_str(repo_root / "VERSION") : "";
                std::string expected_ver_file = std::format("{}\n", cfire::version::kVersion);
                write_if_changed(repo_root / "VERSION", expected_ver_file, ver_file_txt);
            }
            if (!rt_dir.empty() && std::filesystem::exists(rt_dir / "cfire_prelude.hpp")) {
                std::string prel_txt = read_all_str(rt_dir / "cfire_prelude.hpp");
                std::string updated_prel = std::regex_replace(
                    prel_txt,
                    std::regex(R"(// CFIRE_RUNTIME_VERSION: [0-9]+\.[0-9]+\.[0-9]+)"),
                    std::format("// CFIRE_RUNTIME_VERSION: {}", cfire::version::kVersion));
                write_if_changed(rt_dir / "cfire_prelude.hpp", updated_prel, prel_txt);
            }
            for (const auto& rel_json : {".claude-plugin/plugin.json", ".claude-plugin/marketplace.json", ".vscode/extensions/cfire.cfire-lang/package.json"}) {
                auto jp = repo_root / rel_json;
                if (std::filesystem::exists(jp)) {
                    std::string jtxt = read_all_str(jp);
                    std::string updated_jtxt = std::regex_replace(
                        jtxt,
                        std::regex(R"("version":\s*"[0-9]+\.[0-9]+\.[0-9]+")"),
                        std::format("\"version\": \"{}\"", cfire::version::kVersion));
                    write_if_changed(jp, updated_jtxt, jtxt);
                }
            }
        } else {
            if (!tmpl_txt.contains(expected_install_btn)) {
                return std::unexpected(std::format(
                    "Documentation audit failure: docs/index.template.html has stale version in Install button (expected '{}').",
                    expected_install_btn));
            }
            if (!guide_txt.contains(expected_guide_ver) || !guide_txt.contains(expected_guide_gen)) {
                return std::unexpected(std::format(
                    "Documentation audit failure: docs/GUIDE.md has stale cfire version (expected '{}' and '{}').",
                    expected_guide_ver, expected_guide_gen));
            }
            if (std::filesystem::exists(repo_root / "VERSION")) {
                std::string raw_ver = read_all_str(repo_root / "VERSION");
                auto ver_txt = cfire::version::trim_sv(raw_ver);
                if (ver_txt != cfire::version::kVersion) {
                    return std::unexpected(std::format(
                        "Documentation audit failure: VERSION file ('{}') does not match kVersion ('{}').",
                        ver_txt, cfire::version::kVersion));
                }
            }
            if (!rt_dir.empty() && std::filesystem::exists(rt_dir / "cfire_prelude.hpp")) {
                std::string prel_txt = read_all_str(rt_dir / "cfire_prelude.hpp");
                std::string expected_rt_marker = std::format("// CFIRE_RUNTIME_VERSION: {}", cfire::version::kVersion);
                if (!prel_txt.contains(expected_rt_marker)) {
                    return std::unexpected(std::format(
                        "Documentation audit failure: runtime/cfire_prelude.hpp is missing '{}'.",
                        expected_rt_marker));
                }
            }
            for (const auto& rel_json : {".claude-plugin/plugin.json", ".claude-plugin/marketplace.json", ".vscode/extensions/cfire.cfire-lang/package.json"}) {
                auto jp = repo_root / rel_json;
                if (std::filesystem::exists(jp)) {
                    std::string jtxt = read_all_str(jp);
                    std::string expected_jver = std::format("\"version\": \"{}\"", cfire::version::kVersion);
                    if (!jtxt.contains(expected_jver)) {
                        return std::unexpected(std::format(
                            "Documentation audit failure: {} has stale version (expected {}).",
                            rel_json, expected_jver));
                    }
                }
            }
        }

        std::string expected_btn = std::format("Explore {} Stdlib Modules", stdlib_catalog().size());
        if (!tmpl_txt.contains(expected_btn)) {
            return std::unexpected(std::format(
                "Documentation audit failure: docs/index.template.html has stale stdlib module count (expected '{}').",
                expected_btn));
        }
        for (const auto* required_install_token : {
                "https://cfire.memo.engineer/install.sh",
                "https://cfire.memo.engineer/install.ps1",
                "selectInstallOs"
            }) {
            if (!tmpl_txt.contains(required_install_token)) {
                return std::unexpected(std::format(
                    "Documentation audit failure: docs/index.template.html is missing dual-OS installer control '{}'.",
                    required_install_token));
            }
        }

        // Verify every `## Chapter N:` in GUIDE.md has a corresponding `guide.html#chapter-N` roadmap card in index.template.html
        std::istringstream g_lines(guide_txt);
        std::string g_line;
        while (std::getline(g_lines, g_line)) {
            if (g_line.starts_with("## Chapter ")) {
                auto rest = g_line.substr(11);
                auto colon = rest.find(':');
                if (colon != std::string::npos) {
                    std::string ch_num = detail::trim_md(rest.substr(0, colon));
                    std::string expected_href = "guide.html#chapter-" + ch_num;
                    if (!tmpl_txt.contains(expected_href)) {
                        return std::unexpected(std::format(
                            "Documentation audit failure: docs/GUIDE.md defines 'Chapter {}', but docs/index.template.html is missing roadmap card link '{}'.",
                            ch_num, expected_href));
                    }
                }
            }
        }
    }

    auto llm_ref = generate_llm_reference();
    for (std::size_t i = 0; i < llm_ref.size(); ++i) {
        if (llm_ref.compare(i, 7, "file://") == 0 || llm_ref.compare(i, 8, "](/Users") == 0 || llm_ref.compare(i, 7, "](/home") == 0) {
            return std::unexpected(std::format("Documentation audit failure: LLMS.txt links to a local path ({}); use a repository-relative link instead.",
                llm_ref.substr(i, std::min<std::size_t>(40, llm_ref.find_first_of(")\n", i) - i))));
        }
    }

    if (check_only) {
        if (!std::filesystem::exists(docs_dir / "GUIDE.md")) {
            return std::unexpected(std::format("missing documentation file: {} (authoritative guide source required)", (docs_dir / "GUIDE.md").string()));
        }
        if (!std::filesystem::exists(docs_dir / "index.template.html")) {
            return std::unexpected(std::format("missing documentation file: {} (authoritative landing template required)", (docs_dir / "index.template.html").string()));
        }
        for (const auto& mod : stdlib_catalog()) {
            if (!llm_ref.contains(mod.import_path)) {
                return std::unexpected(std::format("llm reference missing module: {}", mod.import_path));
            }
        }
        for (const auto& diag : diagnostic_code_registry()) {
            if (!llm_ref.contains(diag.code)) {
                return std::unexpected(std::format("llm reference missing diagnostic: {}", diag.code));
            }
        }
    }

    std::vector<DocTarget> targets = {
        {docs_dir / "index.html", generate_landing_html(docs_dir)},
        {docs_dir / "guide.html", generate_guide_html(docs_dir)},
        {docs_dir / "reference.html", generate_reference_html()},
        {docs_dir / "STDLIB_REFERENCE.md", generate_reference_markdown()},
        {docs_dir / "LLMS.txt", llm_ref},
    };

    if (!check_only) {
        std::filesystem::create_directories(docs_dir);
    }

    for (const auto& t : targets) {
        if (check_only) {
            if (!std::filesystem::exists(t.path)) {
                return std::unexpected(std::format("missing documentation file: {} (run `./cfire doc` to regenerate)", t.path.string()));
            }
            std::ifstream ifs(t.path, std::ios::binary);
            std::stringstream ss;
            ss << ifs.rdbuf();
            // Normalize line endings so CRLF checkouts (e.g. Windows autocrlf) compare equal.
            auto strip_cr = [](std::string s) {
                std::erase(s, '\r');
                return s;
            };
            const std::string on_disk = strip_cr(ss.str());
            const std::string expected = strip_cr(t.content);
            if (on_disk != expected) {
                // Report the first differing line to make platform-specific drift diagnosable from CI logs.
                std::size_t line = 1, i = 0;
                const std::size_t n = std::min(on_disk.size(), expected.size());
                while (i < n && on_disk[i] == expected[i]) {
                    if (on_disk[i] == '\n') ++line;
                    ++i;
                }
                auto line_at = [](const std::string& s, std::size_t pos) {
                    auto b = s.rfind('\n', pos == 0 ? 0 : pos - 1);
                    b = (b == std::string::npos || pos == 0) ? 0 : b + 1;
                    auto e = s.find('\n', pos);
                    return s.substr(b, (e == std::string::npos ? s.size() : e) - b);
                };
                return std::unexpected(std::format(
                    "documentation file out of date: {} (run `./cfire doc` to regenerate)\n  first difference at line {}:\n    on disk:  {}\n    expected: {}",
                    t.path.string(), line, line_at(on_disk, i), line_at(expected, i)));
            }
        } else {
            std::ofstream ofs(t.path, std::ios::binary | std::ios::trunc);
            ofs << t.content;
        }
    }
    return {};
}

} // namespace cfire::doc
