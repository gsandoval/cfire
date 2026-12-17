// runtime/src/sodium.cpp — ext:crypto/sodium C-ABI Implementation (libcfire_sodium.a)

#include "../abi/cfire_sodium_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>

#if (defined(CFIRE_HAS_LIBSODIUM) || defined(CFIRE_USE_SODIUM)) && __has_include(<sodium.h>)
#include <sodium.h>
#define CFIRE_SODIUM_NATIVE_IMPL 1
#endif

extern "C" {

int32_t cfire_sodium_warmup(void) {
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    static const int rc = ::sodium_init();
    return rc;
#else
    return -1;
#endif
}

cfire_owned_bytes cfire_sodium_random_bytes(size_t n) {
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    (void)cfire_sodium_warmup();
    if (n == 0) return cfire_owned_bytes{nullptr, 0, 0};
    cfire_owned_bytes out = cfire_owned_bytes_alloc(n);
    if (out.ptr) {
        ::randombytes_buf(out.ptr, n);
    }
    return out;
#else
    (void)n;
    return cfire_owned_bytes{nullptr, 0, 0};
#endif
}

void cfire_sodium_memzero(uint8_t* ptr, size_t len) {
    if (!ptr || len == 0) return;
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    ::sodium_memzero(ptr, len);
#else
    volatile uint8_t* p = ptr;
    for (size_t i = 0; i < len; ++i) p[i] = 0;
#endif
}

cfire_status_t cfire_sodium_blake2b(
    cfire_bytes_view data,
    size_t out_len,
    cfire_bytes_view key,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    (void)cfire_sodium_warmup();
    if (out_len < crypto_generichash_BYTES_MIN || out_len > crypto_generichash_BYTES_MAX) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"sodium.blake2b out_len must be between 16 and 64 bytes", 54});
        return 1;
    }
    if (key.len > 0 && (key.len < crypto_generichash_KEYBYTES_MIN || key.len > crypto_generichash_KEYBYTES_MAX)) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"sodium.blake2b key must be empty or between 16 and 64 bytes", 59});
        return 1;
    }
    cfire_owned_bytes out = cfire_owned_bytes_alloc(out_len);
    if (::crypto_generichash(
            out.ptr, out_len,
            data.ptr, data.len,
            key.len == 0 ? nullptr : key.ptr, key.len) != 0) {
        cfire_owned_bytes_free(&out);
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"libsodium crypto_generichash (BLAKE2b) failed", 45});
        return 1;
    }
    *out_bytes = out;
    return CFIRE_OK;
#else
    (void)data; (void)out_len; (void)key;
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"ext:crypto/sodium unavailable (libsodium not compiled)", 52});
    return 1;
#endif
}

cfire_status_t cfire_sodium_derive_subkey(
    cfire_bytes_view master_key,
    uint64_t subkey_id,
    cfire_str_view context,
    size_t out_len,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    (void)cfire_sodium_warmup();
    if (master_key.len != crypto_kdf_KEYBYTES || !master_key.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"sodium.derive_subkey requires a 32-byte master key", 50});
        return 1;
    }
    if (out_len < crypto_kdf_BYTES_MIN || out_len > crypto_kdf_BYTES_MAX) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"sodium.derive_subkey out_len must be between 16 and 64 bytes", 60});
        return 1;
    }
    char ctx_buf[crypto_kdf_CONTEXTBYTES]{};
    if (context.ptr && context.len > 0) {
        std::memcpy(ctx_buf, context.ptr, std::min<std::size_t>(context.len, crypto_kdf_CONTEXTBYTES));
    }
    cfire_owned_bytes subkey = cfire_owned_bytes_alloc(out_len);
    if (::crypto_kdf_derive_from_key(subkey.ptr, out_len, subkey_id, ctx_buf, master_key.ptr) != 0) {
        cfire_owned_bytes_free(&subkey);
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"libsodium crypto_kdf_derive_from_key failed", 43});
        return 1;
    }
    *out_bytes = subkey;
    return CFIRE_OK;
#else
    (void)master_key; (void)subkey_id; (void)context; (void)out_len;
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"ext:crypto/sodium unavailable (libsodium not compiled)", 52});
    return 1;
#endif
}

cfire_status_t cfire_sodium_argon2id(
    cfire_bytes_view password,
    cfire_bytes_view salt,
    size_t out_len,
    uint64_t opslimit,
    size_t memlimit,
    cfire_owned_bytes* out_bytes,
    cfire_error* out_err
) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    (void)cfire_sodium_warmup();
    if (salt.len < crypto_pwhash_SALTBYTES || !salt.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"sodium.argon2id requires at least a 16-byte salt", 48});
        return 1;
    }
    if (out_len < crypto_pwhash_BYTES_MIN || out_len > 1024 || out_len > crypto_pwhash_BYTES_MAX) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"sodium.argon2id out_len must be between 16 and 1024 bytes", 57});
        return 1;
    }
    if (opslimit < crypto_pwhash_OPSLIMIT_MIN || opslimit > crypto_pwhash_OPSLIMIT_MAX) {
        if (out_err) {
            std::string msg = std::format("sodium.argon2id opslimit {} out of range [{}, {}]",
                opslimit, crypto_pwhash_OPSLIMIT_MIN, crypto_pwhash_OPSLIMIT_MAX);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    if (memlimit < crypto_pwhash_MEMLIMIT_MIN || memlimit > crypto_pwhash_MEMLIMIT_MAX) {
        if (out_err) {
            std::string msg = std::format("sodium.argon2id memlimit {} bytes out of range [{}, {}]",
                memlimit, crypto_pwhash_MEMLIMIT_MIN, crypto_pwhash_MEMLIMIT_MAX);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    cfire_owned_bytes out = cfire_owned_bytes_alloc(out_len);
    const char* pw_ptr = password.ptr ? reinterpret_cast<const char*>(password.ptr) : "";
    if (::crypto_pwhash(
            out.ptr, static_cast<unsigned long long>(out_len),
            pw_ptr, static_cast<unsigned long long>(password.len),
            salt.ptr, static_cast<unsigned long long>(opslimit),
            memlimit, crypto_pwhash_ALG_ARGON2ID13) != 0) {
        cfire_owned_bytes_free(&out);
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"libsodium crypto_pwhash (Argon2id) failed", 41});
        return 1;
    }
    *out_bytes = out;
    return CFIRE_OK;
#else
    (void)password; (void)salt; (void)out_len; (void)opslimit; (void)memlimit;
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"ext:crypto/sodium unavailable (libsodium not compiled)", 52});
    return 1;
#endif
}

cfire_status_t cfire_sodium_argon2id_str(
    cfire_str_view password,
    uint64_t opslimit,
    size_t memlimit,
    cfire_owned_str* out_str,
    cfire_error* out_err
) {
    if (!out_str) return 1;
    *out_str = cfire_owned_str{nullptr, 0, 0};
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    (void)cfire_sodium_warmup();
    if (opslimit < crypto_pwhash_OPSLIMIT_MIN || opslimit > crypto_pwhash_OPSLIMIT_MAX) {
        if (out_err) {
            std::string msg = std::format("sodium.argon2id_str opslimit {} out of range [{}, {}]",
                opslimit, crypto_pwhash_OPSLIMIT_MIN, crypto_pwhash_OPSLIMIT_MAX);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    if (memlimit < crypto_pwhash_MEMLIMIT_MIN || memlimit > crypto_pwhash_MEMLIMIT_MAX) {
        if (out_err) {
            std::string msg = std::format("sodium.argon2id_str memlimit {} bytes out of range [{}, {}]",
                memlimit, crypto_pwhash_MEMLIMIT_MIN, crypto_pwhash_MEMLIMIT_MAX);
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    char out[crypto_pwhash_STRBYTES]{};
    const char* pw_ptr = password.ptr ? password.ptr : "";
    if (::crypto_pwhash_str(out, pw_ptr, password.len,
                            static_cast<unsigned long long>(opslimit), memlimit) != 0) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"libsodium crypto_pwhash_str failed", 34});
        return 1;
    }
    *out_str = cfire_owned_str_copy(out, std::strlen(out));
    return CFIRE_OK;
#else
    (void)password; (void)opslimit; (void)memlimit;
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"ext:crypto/sodium unavailable (libsodium not compiled)", 52});
    return 1;
#endif
}

int32_t cfire_sodium_argon2id_verify(cfire_str_view encoded, cfire_str_view password) {
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    (void)cfire_sodium_warmup();
    std::string enc_c(cfire::abi::to_sv(encoded));
    const char* pw_ptr = password.ptr ? password.ptr : "";
    return ::crypto_pwhash_str_verify(enc_c.c_str(), pw_ptr, password.len) == 0 ? 1 : 0;
#else
    (void)encoded; (void)password;
    return 0;
#endif
}

cfire_status_t cfire_sodium_xchacha_encrypt(
    cfire_bytes_view key,
    cfire_bytes_view plaintext,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_packet,
    cfire_error* out_err
) {
    if (!out_packet) return 1;
    *out_packet = cfire_owned_bytes{nullptr, 0, 0};
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    (void)cfire_sodium_warmup();
    if (key.len != 32 || !key.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"xchacha20poly1305 requires a 32-byte key", 40});
        return 1;
    }
    uint8_t nonce[24];
    ::randombytes_buf(nonce, 24);
    cfire_owned_bytes packet = cfire_owned_bytes_alloc(24 + plaintext.len + crypto_aead_xchacha20poly1305_ietf_ABYTES);
    std::memcpy(packet.ptr, nonce, 24);
    unsigned long long clen = 0;
    ::crypto_aead_xchacha20poly1305_ietf_encrypt(
        packet.ptr + 24, &clen,
        plaintext.ptr, plaintext.len,
        aad.len == 0 ? nullptr : aad.ptr, aad.len,
        nullptr, nonce, key.ptr);
    packet.len = 24 + static_cast<std::size_t>(clen);
    *out_packet = packet;
    return CFIRE_OK;
#else
    (void)key; (void)plaintext; (void)aad;
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"ext:crypto/sodium unavailable (libsodium not compiled)", 52});
    return 1;
#endif
}

cfire_status_t cfire_sodium_xchacha_decrypt(
    cfire_bytes_view key,
    cfire_bytes_view packet,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_pt,
    cfire_error* out_err
) {
    if (!out_pt) return 1;
    *out_pt = cfire_owned_bytes{nullptr, 0, 0};
#ifdef CFIRE_SODIUM_NATIVE_IMPL
    (void)cfire_sodium_warmup();
    if (key.len != 32 || !key.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"xchacha20poly1305 requires a 32-byte key", 40});
        return 1;
    }
    if (packet.len < 40 || !packet.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"xchacha20poly1305 packet too short (expected >= 40 bytes for 24B nonce + 16B tag)", 78});
        return 1;
    }
    const std::size_t pt_len = packet.len - 40;
    cfire_owned_bytes plaintext = cfire_owned_bytes_alloc(pt_len);
    unsigned long long mlen = 0;
    if (::crypto_aead_xchacha20poly1305_ietf_decrypt(
            plaintext.ptr, &mlen,
            nullptr,
            packet.ptr + 24, packet.len - 24,
            aad.len == 0 ? nullptr : aad.ptr, aad.len,
            packet.ptr, key.ptr) != 0) {
        cfire_owned_bytes_free(&plaintext);
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"xchacha20poly1305 authentication failed: invalid key or tampered ciphertext", 73});
        return 1;
    }
    plaintext.len = static_cast<std::size_t>(mlen);
    *out_pt = plaintext;
    return CFIRE_OK;
#else
    (void)key; (void)packet; (void)aad;
    if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"ext:crypto/sodium unavailable (libsodium not compiled)", 52});
    return 1;
#endif
}

} // extern "C"
