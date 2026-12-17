#pragma once
// runtime/abi/cfire_net_url_abi.h — C11 ABI for core:net/url (libcfire_net_url.a)

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_url_parts {
    cfire_owned_str scheme;
    cfire_owned_str host;
    uint16_t port;
    cfire_owned_str path;
    cfire_owned_str query;
    cfire_owned_str fragment;
    // Packed query params: [u32 count][u32 klen, key..., u32 vlen, val...]...
    cfire_owned_bytes packed_query_params;
} cfire_url_parts;

void cfire_url_parts_free(cfire_url_parts* parts);

void cfire_url_encode(const char* s, size_t len, cfire_owned_str* out);
void cfire_url_decode(const char* s, size_t len, cfire_owned_str* out);

// Returns 1 on success, 0 on error (filling out_err).
int cfire_url_parse(
    const char* raw,
    size_t len,
    cfire_url_parts* out,
    cfire_error* out_err
);

#ifdef __cplusplus
} // extern "C"
#endif
