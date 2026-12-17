#pragma once
// runtime/abi/cfire_sodium_abi.h — Pure C11 ABI Contract for ext:crypto/sodium (libcfire_sodium.a)

#ifndef CFIRE_SODIUM_ABI_H
#define CFIRE_SODIUM_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t cfire_sodium_warmup(void);
cfire_owned_bytes cfire_sodium_random_bytes(size_t n);
void cfire_sodium_memzero(uint8_t* ptr, size_t len);

cfire_status_t cfire_sodium_blake2b(
    cfire_bytes_view data,
    size_t out_len,
    cfire_bytes_view key,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err);

cfire_status_t cfire_sodium_derive_subkey(
    cfire_bytes_view master_key,
    uint64_t subkey_id,
    cfire_str_view context,
    size_t out_len,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err);

cfire_status_t cfire_sodium_argon2id(
    cfire_bytes_view password,
    cfire_bytes_view salt,
    size_t out_len,
    uint64_t opslimit,
    size_t memlimit,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err);

cfire_status_t cfire_sodium_argon2id_str(
    cfire_str_view password,
    uint64_t opslimit,
    size_t memlimit,
    cfire_owned_str* out_str,
    cfire_error* out_err);

int32_t cfire_sodium_argon2id_verify(
    cfire_str_view encoded,
    cfire_str_view password);

cfire_status_t cfire_sodium_xchacha_encrypt(
    cfire_bytes_view key,
    cfire_bytes_view plaintext,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_packet,
    cfire_error* out_err);

cfire_status_t cfire_sodium_xchacha_decrypt(
    cfire_bytes_view key,
    cfire_bytes_view packet,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_pt,
    cfire_error* out_err);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_SODIUM_ABI_H
