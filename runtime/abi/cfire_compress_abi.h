#pragma once
// runtime/abi/cfire_compress_abi.h — Pure C11 ABI Contract for ext:compress/zstd (libcfire_compress.a)

#ifndef CFIRE_COMPRESS_ABI_H
#define CFIRE_COMPRESS_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

cfire_status_t cfire_zstd_compress(
    cfire_bytes_view src,
    int32_t level,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err);

cfire_status_t cfire_zstd_decompress(
    cfire_bytes_view src,
    size_t max_output_bytes,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_COMPRESS_ABI_H
