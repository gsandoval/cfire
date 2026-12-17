#pragma once
// runtime/core/sodium.hpp — Thin C++23 Wrapper for ext:crypto/sodium (libcfire_sodium.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_sodium_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "crypto.hpp"
#include "encoding.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(CFIRE_HAS_LIBSODIUM) || defined(CFIRE_USE_SODIUM)
#define CFIRE_SODIUM_NATIVE 1
#endif

#ifdef CFIRE_SODIUM_NATIVE
namespace cfire::sodium {

namespace detail {

inline void ensure_init() noexcept {
    (void)cfire_sodium_warmup();
}

} // namespace detail

[[nodiscard]] inline auto random_bytes(std::size_t n) -> std::vector<std::uint8_t> {
    cfire_owned_bytes b = cfire_sodium_random_bytes(n);
    return cfire::abi::take_bytes(b);
}

inline void memzero(std::span<std::uint8_t> buf) noexcept {
    cfire_sodium_memzero(buf.data(), buf.size());
}

inline void memzero(std::string& s) noexcept {
    if (s.empty()) return;
    memzero(std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(s.data()), s.size()));
}

[[nodiscard]] inline auto blake2b(
    std::span<const std::uint8_t> data,
    std::size_t out_len = 32,
    std::span<const std::uint8_t> key = {}
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_sodium_blake2b(
            cfire::abi::bytes_view(data),
            out_len,
            cfire::abi::bytes_view(key),
            &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto blake2b(
    std::string_view data,
    std::size_t out_len = 32,
    std::span<const std::uint8_t> key = {}
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return blake2b(cfire::to_bytes(data), out_len, key);
}

[[nodiscard]] inline auto derive_subkey(
    std::span<const std::uint8_t> master_key,
    std::uint64_t subkey_id,
    std::string_view context,
    std::size_t out_len = 32
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_sodium_derive_subkey(
            cfire::abi::bytes_view(master_key),
            subkey_id,
            cfire::abi::view(context),
            out_len,
            &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

// Defaults match crypto_pwhash_OPSLIMIT_INTERACTIVE (2) and crypto_pwhash_MEMLIMIT_INTERACTIVE (67108864)
[[nodiscard]] inline auto argon2id(
    std::span<const std::uint8_t> password,
    std::span<const std::uint8_t> salt,
    std::size_t out_len = 32,
    std::uint64_t opslimit = 2ULL,
    std::size_t memlimit = 67108864ULL
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_sodium_argon2id(
            cfire::abi::bytes_view(password),
            cfire::abi::bytes_view(salt),
            out_len, opslimit, memlimit, &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto argon2id(
    std::string_view password,
    std::span<const std::uint8_t> salt,
    std::size_t out_len = 32,
    std::uint64_t opslimit = 2ULL,
    std::size_t memlimit = 67108864ULL
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return argon2id(cfire::to_bytes(password), salt, out_len, opslimit, memlimit);
}

[[nodiscard]] inline auto argon2id(
    std::string_view password,
    std::string_view salt,
    std::size_t out_len = 32,
    std::uint64_t opslimit = 2ULL,
    std::size_t memlimit = 67108864ULL
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return argon2id(cfire::to_bytes(password), cfire::to_bytes(salt), out_len, opslimit, memlimit);
}

[[nodiscard]] inline auto argon2id_str(
    std::string_view password,
    std::uint64_t opslimit = 2ULL,
    std::size_t memlimit = 67108864ULL
) -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_sodium_argon2id_str(cfire::abi::view(password), opslimit, memlimit, &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto argon2id_verify(std::string_view encoded, std::string_view password) -> bool {
    return cfire_sodium_argon2id_verify(cfire::abi::view(encoded), cfire::abi::view(password)) != 0;
}

[[nodiscard]] inline auto xchacha20poly1305_encrypt(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> plaintext,
    std::span<const std::uint8_t> aad = {}
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_sodium_xchacha_encrypt(
            cfire::abi::bytes_view(key),
            cfire::abi::bytes_view(plaintext),
            cfire::abi::bytes_view(aad),
            &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto xchacha20poly1305_encrypt(
    std::span<const std::uint8_t> key,
    std::string_view plaintext,
    std::string_view aad = ""
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return xchacha20poly1305_encrypt(key, cfire::to_bytes(plaintext), cfire::to_bytes(aad));
}

[[nodiscard]] inline auto xchacha20poly1305_decrypt(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> packet,
    std::span<const std::uint8_t> aad = {}
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_sodium_xchacha_decrypt(
            cfire::abi::bytes_view(key),
            cfire::abi::bytes_view(packet),
            cfire::abi::bytes_view(aad),
            &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

} // namespace cfire::sodium
#endif
