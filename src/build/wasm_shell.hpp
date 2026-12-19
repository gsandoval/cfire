#pragma once
// src/build/wasm_shell.hpp — WebAssembly HTML Shell Templates & Emscripten Discovery

#include "toolchain_layout.hpp"

namespace cfire::build {

// --- WebAssembly & HTML Shell Templates ---

inline constexpr std::string_view kCanvasShellHtml = R"HTML(<!DOCTYPE html>
<html lang="en-us">
  <head>
    <meta charset="utf-8">
    <meta http-equiv="Content-Type" content="text/html; charset=utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>cfire Web Application</title>
    <style>
      html, body {
        width: 100%;
        height: 100%;
        margin: 0;
        padding: 0;
        overflow: hidden;
        background-color: #121214;
        font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
        color: #e0e0e0;
      }
      #canvas {
        width: 100vw;
        height: 100vh;
        display: block;
        outline: none;
        background-color: #121214;
      }
      #status {
        position: absolute;
        top: 50%;
        left: 50%;
        transform: translate(-50%, -50%);
        font-size: 14px;
        color: #888;
        text-align: center;
        pointer-events: none;
      }
      .spinner {
        height: 28px;
        width: 28px;
        margin: 10px auto;
        border: 3px solid rgba(255,255,255,0.1);
        border-top-color: #6366f1;
        border-radius: 50%;
        animation: spin 0.8s linear infinite;
      }
      @keyframes spin { to { transform: rotate(360deg); } }
    </style>
  </head>
  <body>
    <canvas id="canvas" oncontextmenu="event.preventDefault()" tabindex="-1"></canvas>
    <div id="status"><div class="spinner"></div>Loading WebAssembly...</div>
    <script type="text/javascript">
      var statusElement = document.getElementById('status');
      var canvas = document.getElementById('canvas');

      function syncGlfwState() {
        if (typeof GLFW !== 'undefined' && GLFW.active && canvas) {
          GLFW.active.width = canvas.width;
          GLFW.active.height = canvas.height;
        }
      }

      var Module = {
        preRun: [],
        postRun: [function() {
          if (statusElement) statusElement.style.display = 'none';
          syncGlfwState();
          if (typeof GLFW !== 'undefined' && GLFW.calculateMouseCoords) {
            var origCalc = GLFW.calculateMouseCoords;
            GLFW.calculateMouseCoords = function(pageX, pageY) {
              syncGlfwState();
              return origCalc.call(this, pageX, pageY);
            };
          }
          window.addEventListener('resize', syncGlfwState);
        }],
        print: function(text) {
          console.log(text);
        },
        printErr: function(text) {
          console.error(text);
        },
        canvas: canvas,
        setStatus: function(text) {
          if (!text) {
            if (statusElement) statusElement.style.display = 'none';
          } else {
            if (statusElement) statusElement.innerText = text;
          }
        },
        totalDependencies: 0,
        monitorRunDependencies: function(left) {
          this.totalDependencies = Math.max(this.totalDependencies, left);
          Module.setStatus(left ? 'Preparing... (' + (this.totalDependencies-left) + '/' + this.totalDependencies + ')' : 'All downloads complete.');
        }
      };
      window.cfireStageFile = function(name, uint8Array) {
        if (typeof FS !== 'undefined' && FS.writeFile) {
          var clean = String(name || 'dropped.bin').replace(/[^a-zA-Z0-9._-]/g, '_');
          try { FS.mkdir('/tmp'); } catch (e) {}
          FS.writeFile('/' + clean, uint8Array);
          FS.writeFile('/tmp/' + clean, uint8Array);
          window.dispatchEvent(new CustomEvent('cfire-file-staged', { detail: { name: clean, path: '/' + clean } }));
        }
      };
      window.addEventListener('dragover', function(e) { e.preventDefault(); });
      window.addEventListener('drop', function(e) {
        e.preventDefault();
        if (!e.dataTransfer || !e.dataTransfer.files) return;
        Array.from(e.dataTransfer.files).forEach(function(file) {
          file.arrayBuffer().then(function(buf) {
            window.cfireStageFile(file.name, new Uint8Array(buf));
          });
        });
      });
      window.onerror = function() {
        Module.setStatus('Exception thrown, see JavaScript console');
      };
    </script>
    {{{ SCRIPT }}}
  </body>
</html>
)HTML";

inline constexpr std::string_view kConsoleShellHtml = R"HTML(<!DOCTYPE html>
<html lang="en-us">
  <head>
    <meta charset="utf-8">
    <title>cfire WebAssembly Console</title>
    <style>
      body {
        margin: 0;
        padding: 20px;
        background-color: #1e1e24;
        color: #f0f0f0;
        font-family: ui-monospace, Menlo, Monaco, "Cascadia Mono", monospace;
      }
      #output {
        width: 100%;
        height: 80vh;
        background: #111;
        color: #0f0;
        border: 1px solid #333;
        border-radius: 6px;
        padding: 12px;
        box-sizing: border-box;
        font-family: inherit;
        font-size: 14px;
        overflow-y: auto;
        white-space: pre-wrap;
      }
    </style>
  </head>
  <body>
    <h3>cfire WebAssembly Console</h3>
    <pre id="output"></pre>
    <script type="text/javascript">
      var out = document.getElementById('output');
      var Module = {
        print: function(text) {
          if (out) { out.textContent += text + "\n"; out.scrollTop = out.scrollHeight; }
          console.log(text);
        },
        printErr: function(text) {
          if (out) { out.textContent += "[err] " + text + "\n"; out.scrollTop = out.scrollHeight; }
          console.error(text);
        }
      };
      window.cfireStageFile = function(name, uint8Array) {
        if (typeof FS !== 'undefined' && FS.writeFile) {
          var clean = String(name || 'dropped.bin').replace(/[^a-zA-Z0-9._-]/g, '_');
          try { FS.mkdir('/tmp'); } catch (e) {}
          FS.writeFile('/' + clean, uint8Array);
          FS.writeFile('/tmp/' + clean, uint8Array);
          if (out) { out.textContent += "[fs] staged /" + clean + " (" + uint8Array.byteLength + " bytes)\n"; out.scrollTop = out.scrollHeight; }
          window.dispatchEvent(new CustomEvent('cfire-file-staged', { detail: { name: clean, path: '/' + clean } }));
        }
      };
      window.addEventListener('dragover', function(e) { e.preventDefault(); });
      window.addEventListener('drop', function(e) {
        e.preventDefault();
        if (!e.dataTransfer || !e.dataTransfer.files) return;
        Array.from(e.dataTransfer.files).forEach(function(file) {
          file.arrayBuffer().then(function(buf) {
            window.cfireStageFile(file.name, new Uint8Array(buf));
          });
        });
      });
    </script>
    {{{ SCRIPT }}}
  </body>
</html>
)HTML";

[[nodiscard]] inline auto resolve_emscripten_compiler() -> std::expected<std::string, std::string> {
    if (std::getenv("EM_CACHE") == nullptr) {
        std::error_code ec;
        auto tmp_cache = cfire::detail::user_cache_dir("emscripten");  // not a shared /tmp path
        if (tmp_cache.empty()) {
            static cfire::detail::SecureTempDir em_fallback("cfire_emscripten_cache");
            tmp_cache = em_fallback.path();
        }
        std::filesystem::create_directories(tmp_cache, ec);
        if (!ec) {
            auto canon_cache = std::filesystem::canonical(tmp_cache, ec);
            cfire::build::set_process_env("EM_CACHE", (!ec ? canon_cache : tmp_cache).string());
        } else if (const char* home = std::getenv("HOME")) {
            auto cache_dir = std::filesystem::path(home) / ".emscripten_cache";
            cfire::build::set_process_env("EM_CACHE", cache_dir.string());
        }
    }
    auto resolved = resolve_emscripten_compiler_detailed();
    if (!resolved.command.empty()) {
        return resolved.command;
    }
    return std::unexpected(
        "em++ (Emscripten compiler) not found in PATH or EMSDK.\n"
        "To compile for WebAssembly (--target=wasm), please install the Emscripten SDK:\n"
        "  git clone https://github.com/emscripten-core/emsdk.git ~/.emsdk\n"
        "  ~/.emsdk/emsdk install latest && ~/.emsdk/emsdk activate latest\n"
        "  source ~/.emsdk/emsdk_env.sh"
    );
}

// --- Standalone wasm32-unknown-unknown (Zero Emscripten) ---

struct StandaloneWasmTools {
    std::string clang;
    std::string wasm_ld;
};

[[nodiscard]] inline auto resolve_standalone_wasm_tools() -> std::expected<StandaloneWasmTools, std::string> {
    std::error_code ec;
    auto is_exec_file = [&](const std::filesystem::path& p) -> bool {
        return !p.empty() && std::filesystem::is_regular_file(p, ec) && !ec;
    };
    auto find_in_path = [&](const char* name) -> std::string {
        const char* path_env = std::getenv("PATH");
        if (!path_env) return {};
        std::string_view sv(path_env);
        while (!sv.empty()) {
            auto sep = sv.find(':');
            std::string_view dir = (sep == std::string_view::npos) ? sv : sv.substr(0, sep);
            if (!dir.empty()) {
                std::filesystem::path cand = std::filesystem::path(dir) / name;
                ec.clear();
                if (is_exec_file(cand)) return cand.string();
            }
            if (sep == std::string_view::npos) break;
            sv.remove_prefix(sep + 1);
        }
        return {};
    };
    const std::string_view kDirs[] = {
        "/opt/homebrew/opt/llvm/bin",
        "/usr/local/opt/llvm/bin",
        "/opt/homebrew/opt/emscripten/libexec/llvm/bin",
        "/usr/local/opt/emscripten/libexec/llvm/bin",
        "/usr/bin",
    };
    std::string ld_bin;
    if (const char* env_ld = std::getenv("CFIRE_WASM_LD"); env_ld && env_ld[0] != '\0') {
        ec.clear();
        if (is_exec_file(env_ld)) ld_bin = env_ld;
    }
    if (ld_bin.empty()) {
        for (std::string_view d : kDirs) {
            std::filesystem::path cand = std::filesystem::path(d) / "wasm-ld";
            ec.clear();
            if (is_exec_file(cand)) { ld_bin = cand.string(); break; }
        }
    }
    if (ld_bin.empty()) ld_bin = find_in_path("wasm-ld");

    std::string cc_bin;
    if (const char* env_cc = std::getenv("CFIRE_WASM_CLANG"); env_cc && env_cc[0] != '\0') {
        ec.clear();
        if (is_exec_file(env_cc)) cc_bin = env_cc;
    }
    if (cc_bin.empty() && !ld_bin.empty()) {
        // Prefer the clang paired with the discovered wasm-ld.
        std::filesystem::path sib = std::filesystem::path(ld_bin).parent_path() / "clang";
        ec.clear();
        if (is_exec_file(sib)) cc_bin = sib.string();
    }
    if (cc_bin.empty()) {
        for (std::string_view d : kDirs) {
            std::filesystem::path cand = std::filesystem::path(d) / "clang";
            ec.clear();
            if (is_exec_file(cand)) { cc_bin = cand.string(); break; }
        }
    }
    if (cc_bin.empty()) cc_bin = find_in_path("clang");

    if (cc_bin.empty() || ld_bin.empty()) {
        return std::unexpected(
            "standalone wasm32 toolchain requires 'clang' (with wasm32 target) and 'wasm-ld'.\n"
            "Install LLVM (e.g. 'brew install llvm' or 'apt install clang lld') or set CFIRE_WASM_CLANG / CFIRE_WASM_LD."
        );
    }
    return StandaloneWasmTools{std::move(cc_bin), std::move(ld_bin)};
}

inline constexpr std::string_view kStandaloneWasmHostMjs = R"JS(// Minimal standalone host for cfire --target=wasm32-unknown-unknown (zero Emscripten)
export async function runWasm(bytes, { onWrite, onEprint } = {}) {
  const dec = new TextDecoder();
  let mem = null;
  const write = onWrite || ((s) => process.stdout.write(s));
  const eprint = onEprint || ((s) => process.stderr.write(s));
  const readStr = (ptr, len) => dec.decode(new Uint8Array(mem.buffer, ptr >>> 0, len >>> 0));
  const imports = {
    cfire: {
      write(ptr, len) { write(readStr(ptr, len)); },
      eprint(ptr, len) { eprint(readStr(ptr, len)); },
      trap(ptr, len) { throw new Error("cfire wasm trap: " + readStr(ptr, len)); },
      clock_ns() { return BigInt(Math.floor(performance.now() * 1e6)); },
    },
  };
  const { instance } = await WebAssembly.instantiate(bytes, imports);
  mem = instance.exports.memory;
  const rc = instance.exports._start();
  return { exitCode: rc, exports: instance.exports };
}
)JS";


} // namespace cfire::build
