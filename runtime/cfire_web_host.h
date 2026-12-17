#pragma once
// runtime/cfire_web_host.h — Emscripten Browser Host C-ABI Contract (libcfire_web_emscripten.a)

#ifndef CFIRE_WEB_HOST_H
#define CFIRE_WEB_HOST_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Platform sharing / download host shims
int32_t cfire_web_platform_share_supported(void);
int32_t cfire_web_platform_download_blob(const uint8_t* ptr, size_t len, const char* filename);
int32_t cfire_web_platform_share_text(const char* text, const char* title);

// Audio host shims
void    cfire_web_audio_init(int32_t sample_rate);
void    cfire_web_audio_push(const float* samples, int32_t frames, int32_t sample_rate);

// Synchronous XHR fetch host shim (caller must std::free the returned buffer)
char*   cfire_web_http_xhr_sync(const char* method,
                                const char* url,
                                const char* body,
                                const char* content_type,
                                const char* extra_headers_packed);

// WebGL2 surface capability probe
int32_t cfire_web_surface_webgl2_supported(void);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_WEB_HOST_H
