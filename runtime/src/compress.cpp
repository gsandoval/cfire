// runtime/src/compress.cpp — ext:compress/zstd C-ABI Implementation (libcfire_compress.a)

#include "../abi/cfire_compress_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <cstdint>
#include <cstring>
#include <format>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#include <compression.h>
#endif
#endif

#if defined(CFIRE_USE_ZSTD) && !CFIRE_TARGET_IOS && !defined(PLATFORM_WEB) && !defined(__EMSCRIPTEN__)
#include <zstd.h>
#endif

extern "C" {

cfire_status_t cfire_zstd_compress(
    cfire_bytes_view src,
    int32_t level,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};

#ifndef CFIRE_USE_ZSTD
    (void)src;
    (void)level;
    if (out_err) {
        *out_err = cfire_error_make(1, cfire_str_view{"zstd compression not enabled (missing CFIRE_USE_ZSTD)", 51});
    }
    return 1;
#elif CFIRE_TARGET_IOS
    (void)level;
    const std::uint64_t orig_len = static_cast<std::uint64_t>(src.len);
    const std::size_t cap = src.len + 64 + (src.len / 8);
    cfire_owned_bytes out = cfire_owned_bytes_alloc(12 + cap);
    if (!out.ptr && (12 + cap) > 0) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd compress allocation failed", 31});
        return 1;
    }
    const char magic[4] = {'C', 'F', 'Z', '1'};
    std::memcpy(out.ptr, magic, 4);
    std::memcpy(out.ptr + 4, &orig_len, 8);
    if (orig_len == 0) {
        out.len = 12;
        *out_bytes = out;
        return CFIRE_OK;
    }
    const std::size_t written = compression_encode_buffer(
        out.ptr + 12, cap,
        src.ptr, src.len,
        nullptr, COMPRESSION_LZFSE);
    if (written == 0) {
        std::memcpy(out.ptr + 12, src.ptr, src.len);
        out.ptr[3] = static_cast<std::uint8_t>('0');
        out.len = 12 + src.len;
        *out_bytes = out;
        return CFIRE_OK;
    }
    out.len = 12 + written;
    *out_bytes = out;
    return CFIRE_OK;
#elif defined(PLATFORM_WEB) || defined(__EMSCRIPTEN__)
    (void)level;
    (void)out_err;
    *out_bytes = cfire_owned_bytes_copy(src.ptr, src.len);
    return CFIRE_OK;
#else
    const std::size_t bound = ZSTD_compressBound(src.len);
    cfire_owned_bytes out = cfire_owned_bytes_alloc(bound);
    if (!out.ptr && bound > 0) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd compress allocation failed", 31});
        return 1;
    }
    const std::size_t written = ZSTD_compress(out.ptr, bound, src.ptr, src.len, level);
    if (ZSTD_isError(written)) {
        cfire_owned_bytes_free(&out);
        if (out_err) {
            std::string msg = std::format("zstd compress error: {}", ZSTD_getErrorName(written));
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    out.len = written;
    *out_bytes = out;
    return CFIRE_OK;
#endif
}

cfire_status_t cfire_zstd_decompress(
    cfire_bytes_view src,
    size_t max_output_bytes,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};

#ifndef CFIRE_USE_ZSTD
    (void)src;
    (void)max_output_bytes;
    if (out_err) {
        *out_err = cfire_error_make(1, cfire_str_view{"zstd decompression not enabled (missing CFIRE_USE_ZSTD)", 53});
    }
    return 1;
#elif CFIRE_TARGET_IOS
    if (src.len < 12 || !src.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd invalid or truncated frame header", 38});
        return 1;
    }
    char magic[4]{};
    std::memcpy(magic, src.ptr, 4);
    if (magic[0] != 'C' || magic[1] != 'F' || magic[2] != 'Z' || (magic[3] != '1' && magic[3] != '0')) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd unknown or invalid frame content size", 42});
        return 1;
    }
    std::uint64_t content_size = 0;
    std::memcpy(&content_size, src.ptr + 4, 8);
    if (content_size > max_output_bytes) {
        if (out_err) {
            std::string msg = std::format("zstd frame content size {} exceeds maximum allowed limit {}", content_size, max_output_bytes);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    cfire_owned_bytes out = cfire_owned_bytes_alloc(static_cast<std::size_t>(content_size));
    if (content_size == 0) {
        *out_bytes = out;
        return CFIRE_OK;
    }
    if (!out.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd decompress allocation failed", 33});
        return 1;
    }
    if (magic[3] == '0') {
        if (src.len - 12 != content_size) {
            cfire_owned_bytes_free(&out);
            if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd raw frame size mismatch", 28});
            return 1;
        }
        std::memcpy(out.ptr, src.ptr + 12, static_cast<std::size_t>(content_size));
        *out_bytes = out;
        return CFIRE_OK;
    }
    const std::size_t decoded = compression_decode_buffer(
        out.ptr, out.len,
        src.ptr + 12, src.len - 12,
        nullptr, COMPRESSION_LZFSE);
    if (decoded != out.len) {
        cfire_owned_bytes_free(&out);
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd decompress error", 21});
        return 1;
    }
    *out_bytes = out;
    return CFIRE_OK;
#elif defined(PLATFORM_WEB) || defined(__EMSCRIPTEN__)
    (void)max_output_bytes;
    (void)out_err;
    *out_bytes = cfire_owned_bytes_copy(src.ptr, src.len);
    return CFIRE_OK;
#else
    unsigned long long content_size = ZSTD_getFrameContentSize(src.ptr, src.len);
    if (content_size == ZSTD_CONTENTSIZE_ERROR || content_size == ZSTD_CONTENTSIZE_UNKNOWN) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd unknown or invalid frame content size", 42});
        return 1;
    }
    if (content_size > max_output_bytes) {
        if (out_err) {
            std::string msg = std::format("zstd frame content size {} exceeds maximum allowed limit {}", content_size, max_output_bytes);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    cfire_owned_bytes out = cfire_owned_bytes_alloc(static_cast<std::size_t>(content_size));
    if (content_size > 0 && !out.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"zstd decompress allocation failed", 33});
        return 1;
    }
    const std::size_t decoded = ZSTD_decompress(out.ptr, out.len, src.ptr, src.len);
    if (ZSTD_isError(decoded)) {
        cfire_owned_bytes_free(&out);
        if (out_err) {
            std::string msg = std::format("zstd decompress error: {}", ZSTD_getErrorName(decoded));
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    out.len = decoded;
    *out_bytes = out;
    return CFIRE_OK;
#endif
}

} // extern "C"
