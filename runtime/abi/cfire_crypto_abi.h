#pragma once
// runtime/abi/cfire_crypto_abi.h — Pure C11 ABI Contract for core:crypto (libcfire_crypto.a)

#ifndef CFIRE_CRYPTO_ABI_H
#define CFIRE_CRYPTO_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

cfire_owned_bytes cfire_sha256_hash_bytes(cfire_bytes_view data);
cfire_owned_str   cfire_sha256_hash_hex(cfire_bytes_view data);
cfire_status_t    cfire_sha256_hash_file_hex(
    cfire_str_view path,
    cfire_owned_str* out_hex,
    cfire_error* out_err);

cfire_owned_bytes cfire_crypto_random_bytes(size_t n);
cfire_owned_str   cfire_crypto_random_hex(size_t n);

cfire_owned_bytes cfire_hmac_sha256_bytes(cfire_bytes_view key, cfire_bytes_view data);
cfire_owned_str   cfire_hmac_sha256_hex(cfire_bytes_view key, cfire_bytes_view data);

cfire_owned_bytes cfire_hkdf_sha256(
    cfire_bytes_view ikm,
    cfire_bytes_view salt,
    cfire_bytes_view info,
    size_t length);

cfire_owned_bytes cfire_pbkdf2_sha256(
    cfire_bytes_view password,
    cfire_bytes_view salt,
    uint32_t iterations,
    size_t key_len);

cfire_status_t cfire_aes256_encrypt_ctr(
    cfire_bytes_view key,
    cfire_bytes_view iv,
    cfire_bytes_view plaintext,
    cfire_owned_bytes* out_ct,
    cfire_error* out_err);

cfire_status_t cfire_aes256_encrypt_gcm(
    cfire_bytes_view key,
    cfire_bytes_view nonce,
    cfire_bytes_view plaintext,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_ct,
    cfire_owned_bytes* out_tag,
    cfire_error* out_err);

cfire_status_t cfire_aes256_decrypt_gcm(
    cfire_bytes_view key,
    cfire_bytes_view nonce,
    cfire_bytes_view ciphertext,
    cfire_bytes_view tag,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_pt,
    cfire_error* out_err);

cfire_status_t cfire_aes256_encrypt_packet(
    cfire_bytes_view key,
    cfire_bytes_view plaintext,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_packet,
    cfire_error* out_err);

cfire_status_t cfire_aes256_decrypt_packet(
    cfire_bytes_view key,
    cfire_bytes_view packet,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_pt,
    cfire_error* out_err);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_CRYPTO_ABI_H
