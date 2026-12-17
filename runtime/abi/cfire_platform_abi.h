#pragma once
// runtime/abi/cfire_platform_abi.h — Pure C11 ABI Contract for ext:platform (libcfire_platform.a)

#ifndef CFIRE_PLATFORM_ABI_H
#define CFIRE_PLATFORM_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t        cfire_platform_is_share_supported(void);
cfire_status_t cfire_platform_share_file(cfire_str_view path, cfire_str_view title, cfire_error* out_err);
cfire_status_t cfire_platform_share_text(cfire_str_view text, cfire_str_view title, cfire_error* out_err);
cfire_status_t cfire_platform_reveal_file(cfire_str_view path, cfire_error* out_err);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_PLATFORM_ABI_H
