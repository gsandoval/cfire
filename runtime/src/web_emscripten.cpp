// runtime/src/web_emscripten.cpp — Emscripten Browser Host Shims (libcfire_web_emscripten.a)

#include "../cfire_web_host.h"

#if defined(__EMSCRIPTEN__) || defined(PLATFORM_WEB)
#include <emscripten.h>

extern "C" {

int32_t cfire_web_platform_share_supported(void) {
    return EM_ASM_INT({
        return (typeof navigator !== 'undefined' && typeof navigator.share === 'function') ? 1 : 0;
    });
}

int32_t cfire_web_platform_download_blob(const uint8_t* ptr, size_t len, const char* filename) {
    return EM_ASM_INT({
        if (typeof document === 'undefined' || !document.body) return 0;
        var ptr = $0;
        var len = $1;
        var name = UTF8ToString($2);
        var copy = new Uint8Array(HEAPU8.subarray(ptr, ptr + len));
        var blob = new Blob([copy], { type: 'application/octet-stream' });
        var url = URL.createObjectURL(blob);
        var a = document.createElement('a');
        a.href = url;
        a.download = name || 'download.bin';
        a.style.display = 'none';
        document.body.appendChild(a);
        a.click();
        document.body.removeChild(a);
        setTimeout(function() { URL.revokeObjectURL(url); }, 1000);
        return 1;
    }, ptr, static_cast<int>(len), filename ? filename : "download.bin");
}

int32_t cfire_web_platform_share_text(const char* text, const char* title) {
    return EM_ASM_INT({
        var text = UTF8ToString($0);
        var title = UTF8ToString($1);
        if (typeof navigator !== 'undefined') {
            if (typeof navigator.share === 'function') {
                try { navigator.share({ title: title, text: text }); return 1; } catch (_) {}
            }
            if (navigator.clipboard && typeof navigator.clipboard.writeText === 'function') {
                try { navigator.clipboard.writeText(text); return 1; } catch (_) {}
            }
        }
        return 0;
    }, text ? text : "", title ? title : "");
}

void cfire_web_audio_init(int32_t sample_rate) {
    EM_ASM({
        if (typeof window !== 'undefined' && !window.__cfire_audio_ctx) {
            var AudioCtx = window.AudioContext || window.webkitAudioContext;
            if (AudioCtx) {
                var ctx = new AudioCtx({ sampleRate: $0 });
                window.__cfire_audio_ctx = ctx;
                window.__cfire_next_time = 0;
                var unlock = function() {
                    if (ctx.state === 'suspended') ctx.resume();
                };
                window.addEventListener('pointerdown', unlock, { passive: true });
                window.addEventListener('touchstart', unlock, { passive: true });
                window.addEventListener('keydown', unlock, { passive: true });
                window.__cfire_audio_push = function(ptr, frames, sr) {
                    if (ctx.state === 'suspended') return;
                    var buf = ctx.createBuffer(2, frames, sr);
                    var l = buf.getChannelData(0);
                    var r = buf.getChannelData(1);
                    var base = ptr >> 2;
                    for (var i = 0; i < frames; ++i) {
                        l[i] = HEAPF32[base + i * 2];
                        r[i] = HEAPF32[base + i * 2 + 1];
                    }
                    var src = ctx.createBufferSource();
                    src.buffer = buf;
                    src.connect(ctx.destination);
                    var now = ctx.currentTime;
                    if (window.__cfire_next_time < now) window.__cfire_next_time = now + 0.015;
                    src.start(window.__cfire_next_time);
                    window.__cfire_next_time += frames / sr;
                };
            }
        }
    }, sample_rate);
}

void cfire_web_audio_push(const float* samples, int32_t frames, int32_t sample_rate) {
    EM_ASM({
        if (typeof window !== 'undefined' && window.__cfire_audio_push) {
            window.__cfire_audio_push($0, $1, $2);
        }
    }, samples, frames, sample_rate);
}

char* cfire_web_http_xhr_sync(
    const char* method,
    const char* url,
    const char* body,
    const char* content_type,
    const char* extra_headers_packed
) {
    return reinterpret_cast<char*>(EM_ASM_PTR({
        try {
            var method = UTF8ToString($0);
            var url = UTF8ToString($1);
            var body = UTF8ToString($2);
            var contentType = UTF8ToString($3);
            var extraHeaders = UTF8ToString($4);
            var xhr = new XMLHttpRequest();
            xhr.open(method, url, false);
            if (contentType && contentType.length > 0) {
                xhr.setRequestHeader("Content-Type", contentType);
            }
            if (extraHeaders && extraHeaders.length > 0) {
                var lines = extraHeaders.split("\n");
                for (var i = 0; i < lines.length; i++) {
                    var idx = lines[i].indexOf(":");
                    if (idx > 0) {
                        var hk = lines[i].substring(0, idx).trim();
                        var hv = lines[i].substring(idx + 1).trim();
                        if (hk.length > 0) xhr.setRequestHeader(hk, hv);
                    }
                }
            }
            if (body && body.length > 0) {
                xhr.send(body);
            } else {
                xhr.send(null);
            }
            if (xhr.status === 0) return 0;
            var combined = String(xhr.status) + "\n" + (xhr.responseText || "");
            var len = lengthBytesUTF8(combined) + 1;
            var buf = _malloc(len);
            stringToUTF8(combined, buf, len);
            return buf;
        } catch (e) {
            return 0;
        }
    }, method ? method : "GET", url ? url : "", body ? body : "",
       content_type ? content_type : "", extra_headers_packed ? extra_headers_packed : ""));
}

int32_t cfire_web_surface_webgl2_supported(void) {
    return EM_ASM_INT({
        if (typeof document === 'undefined') return 0;
        var c = document.getElementById('canvas');
        if (!c || !c.getContext) return 0;
        return c.getContext('webgl2') ? 1 : 0;
    });
}

} // extern "C"

#else

extern "C" {
int32_t cfire_web_platform_share_supported(void) { return 0; }
int32_t cfire_web_platform_download_blob(const uint8_t*, size_t, const char*) { return 0; }
int32_t cfire_web_platform_share_text(const char*, const char*) { return 0; }
void cfire_web_audio_init(int32_t) {}
void cfire_web_audio_push(const float*, int32_t, int32_t) {}
char* cfire_web_http_xhr_sync(const char*, const char*, const char*, const char*, const char*) { return nullptr; }
int32_t cfire_web_surface_webgl2_supported(void) { return 0; }
} // extern "C"

#endif
