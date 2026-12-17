#pragma once
// runtime/core/crypto.hpp — Thin C++23 Wrapper for core:crypto (libcfire_crypto.a)

#include "../cfire_prelude.hpp"
#include "../detail/cfire_encoding_util.hpp"
#include "../abi/cfire_crypto_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cfire::sha256 {

[[nodiscard]] inline auto hash_bytes(std::span<const std::uint8_t> data) -> std::vector<std::uint8_t> {
    cfire_owned_bytes b = cfire_sha256_hash_bytes(cfire::abi::bytes_view(data));
    return cfire::abi::take_bytes(b);
}

[[nodiscard]] inline auto hash_bytes(std::string_view sv) -> std::vector<std::uint8_t> {
    return hash_bytes(cfire::to_bytes(sv));
}

[[nodiscard]] inline auto hash_hex(std::span<const std::uint8_t> data) -> std::string {
    cfire_owned_str s = cfire_sha256_hash_hex(cfire::abi::bytes_view(data));
    return cfire::abi::take_str(s);
}

[[nodiscard]] inline auto hash_hex(std::string_view sv) -> std::string {
    return hash_hex(cfire::to_bytes(sv));
}

[[nodiscard]] inline auto hash_file_hex(const std::filesystem::path& file_path) -> std::expected<std::string, std::string> {
#if defined(_WIN32)
    auto u8 = file_path.u8string();
    std::string p_str(reinterpret_cast<const char*>(u8.data()), u8.size());
#else
    std::string p_str = file_path.string();
#endif
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_sha256_hash_file_hex(cfire::abi::view(p_str), &out, &err) != CFIRE_OK) {
        std::string msg = cfire::abi::take_str(err.message);
        cfire_error_free(&err);
        return std::unexpected(std::move(msg));
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto random_bytes(std::size_t n) -> std::vector<std::uint8_t> {
    cfire_owned_bytes b = cfire_crypto_random_bytes(n);
    return cfire::abi::take_bytes(b);
}

[[nodiscard]] inline auto random_hex(std::size_t n = 32) -> std::string {
    cfire_owned_str s = cfire_crypto_random_hex(n);
    return cfire::abi::take_str(s);
}

} // namespace cfire::sha256

namespace cfire::hmac {

[[nodiscard]] inline auto sha256_bytes(std::span<const std::uint8_t> key, std::span<const std::uint8_t> data)
    -> std::vector<std::uint8_t>
{
    cfire_owned_bytes b = cfire_hmac_sha256_bytes(cfire::abi::bytes_view(key), cfire::abi::bytes_view(data));
    return cfire::abi::take_bytes(b);
}

[[nodiscard]] inline auto sha256_hex(std::span<const std::uint8_t> key, std::span<const std::uint8_t> data) -> std::string {
    cfire_owned_str s = cfire_hmac_sha256_hex(cfire::abi::bytes_view(key), cfire::abi::bytes_view(data));
    return cfire::abi::take_str(s);
}

[[nodiscard]] inline auto sha256_hex(std::string_view key, std::string_view data) -> std::string {
    return sha256_hex(cfire::to_bytes(key), cfire::to_bytes(data));
}

[[nodiscard]] inline auto equal(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b) noexcept -> bool {
    if (a.size() != b.size()) return false;
    return cfire_ct_memeq(a.data(), b.data(), a.size()) != 0;
}

[[nodiscard]] inline auto equal(std::string_view a, std::string_view b) noexcept -> bool {
    if (a.size() != b.size()) return false;
    return cfire_ct_memeq(
        reinterpret_cast<const std::uint8_t*>(a.data()),
        reinterpret_cast<const std::uint8_t*>(b.data()),
        a.size()) != 0;
}

[[nodiscard]] inline auto verify(std::string_view key, std::string_view data, std::string_view mac) -> bool {
    return equal(sha256_hex(key, data), mac);
}

[[nodiscard]] inline auto hkdf_sha256(
    std::span<const std::uint8_t> ikm,
    std::span<const std::uint8_t> salt = {},
    std::span<const std::uint8_t> info = {},
    std::size_t length = 32
) -> std::vector<std::uint8_t> {
    cfire_owned_bytes b = cfire_hkdf_sha256(
        cfire::abi::bytes_view(ikm),
        cfire::abi::bytes_view(salt),
        cfire::abi::bytes_view(info),
        length);
    return cfire::abi::take_bytes(b);
}

[[nodiscard]] inline auto hkdf_sha256(
    std::string_view ikm,
    std::string_view salt = "",
    std::string_view info = "",
    std::size_t length = 32
) -> std::vector<std::uint8_t> {
    return hkdf_sha256(cfire::to_bytes(ikm), cfire::to_bytes(salt), cfire::to_bytes(info), length);
}

[[nodiscard]] inline auto hkdf_sha256_hex(
    std::string_view ikm,
    std::string_view salt = "",
    std::string_view info = "",
    std::size_t length = 32
) -> std::string {
    return cfire::detail::bytes_to_hex(hkdf_sha256(ikm, salt, info, length));
}

[[nodiscard]] inline auto pbkdf2_sha256(
    std::span<const std::uint8_t> password,
    std::span<const std::uint8_t> salt,
    std::uint32_t iterations = 600000,
    std::size_t key_len = 32
) -> std::vector<std::uint8_t> {
    cfire_owned_bytes b = cfire_pbkdf2_sha256(
        cfire::abi::bytes_view(password),
        cfire::abi::bytes_view(salt),
        iterations,
        key_len);
    return cfire::abi::take_bytes(b);
}

[[nodiscard]] inline auto pbkdf2_sha256(
    std::string_view password,
    std::string_view salt,
    std::uint32_t iterations = 600000,
    std::size_t key_len = 32
) -> std::vector<std::uint8_t> {
    return pbkdf2_sha256(cfire::to_bytes(password), cfire::to_bytes(salt), iterations, key_len);
}

} // namespace cfire::hmac

namespace cfire::blake3 {
[[nodiscard]] inline auto hash_hex(std::span<const std::uint8_t> data) -> std::string {
    return cfire::sha256::hash_hex(data);
}
[[nodiscard]] inline auto hash_hex(std::string_view sv) -> std::string {
    return cfire::sha256::hash_hex(sv);
}
} // namespace cfire::blake3

namespace cfire::aes {

struct GcmResult {
    std::vector<std::uint8_t> ciphertext;
    std::vector<std::uint8_t> tag;
};

[[nodiscard]] inline auto encrypt_ctr(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> iv,
    std::span<const std::uint8_t> plaintext
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_aes256_encrypt_ctr(
            cfire::abi::bytes_view(key),
            cfire::abi::bytes_view(iv),
            cfire::abi::bytes_view(plaintext),
            &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto decrypt_ctr(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> iv,
    std::span<const std::uint8_t> ciphertext
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return encrypt_ctr(key, iv, ciphertext);
}

[[nodiscard]] inline auto encrypt_ctr(
    std::string_view key,
    std::string_view iv,
    std::string_view plaintext
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return encrypt_ctr(cfire::to_bytes(key), cfire::to_bytes(iv), cfire::to_bytes(plaintext));
}

[[nodiscard]] inline auto decrypt_ctr(
    std::string_view key,
    std::string_view iv,
    std::span<const std::uint8_t> ciphertext
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return decrypt_ctr(cfire::to_bytes(key), cfire::to_bytes(iv), ciphertext);
}

[[nodiscard]] inline auto encrypt_gcm(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> nonce,
    std::span<const std::uint8_t> plaintext,
    std::span<const std::uint8_t> aad = {}
) -> std::expected<GcmResult, cfire::Error> {
    cfire_owned_bytes ct{};
    cfire_owned_bytes tag{};
    cfire_error err{};
    if (cfire_aes256_encrypt_gcm(
            cfire::abi::bytes_view(key),
            cfire::abi::bytes_view(nonce),
            cfire::abi::bytes_view(plaintext),
            cfire::abi::bytes_view(aad),
            &ct, &tag, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return GcmResult{cfire::abi::take_bytes(ct), cfire::abi::take_bytes(tag)};
}

[[nodiscard]] inline auto decrypt_gcm(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> nonce,
    std::span<const std::uint8_t> ciphertext,
    std::span<const std::uint8_t> tag,
    std::span<const std::uint8_t> aad = {}
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes pt{};
    cfire_error err{};
    if (cfire_aes256_decrypt_gcm(
            cfire::abi::bytes_view(key),
            cfire::abi::bytes_view(nonce),
            cfire::abi::bytes_view(ciphertext),
            cfire::abi::bytes_view(tag),
            cfire::abi::bytes_view(aad),
            &pt, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(pt);
}

[[nodiscard]] inline auto encrypt_gcm(
    std::string_view key,
    std::string_view nonce,
    std::string_view plaintext,
    std::string_view aad = ""
) -> std::expected<GcmResult, cfire::Error> {
    return encrypt_gcm(cfire::to_bytes(key), cfire::to_bytes(nonce), cfire::to_bytes(plaintext), cfire::to_bytes(aad));
}

[[nodiscard]] inline auto decrypt_gcm(
    std::string_view key,
    std::string_view nonce,
    std::span<const std::uint8_t> ciphertext,
    std::span<const std::uint8_t> tag,
    std::string_view aad = ""
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return decrypt_gcm(cfire::to_bytes(key), cfire::to_bytes(nonce), ciphertext, tag, cfire::to_bytes(aad));
}

[[nodiscard]] inline auto decrypt_gcm_str(
    std::string_view key,
    std::string_view nonce,
    std::span<const std::uint8_t> ciphertext,
    std::span<const std::uint8_t> tag,
    std::string_view aad = ""
) -> std::expected<std::string, cfire::Error> {
    auto res = decrypt_gcm(key, nonce, ciphertext, tag, aad);
    if (!res) return std::unexpected(res.error());
    return std::string(reinterpret_cast<const char*>(res->data()), res->size());
}

[[nodiscard]] inline auto decrypt_gcm(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> nonce,
    const GcmResult& result,
    std::span<const std::uint8_t> aad = {}
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return decrypt_gcm(key, nonce, result.ciphertext, result.tag, aad);
}

[[nodiscard]] inline auto generate_key() -> std::vector<std::uint8_t> {
    return cfire::sha256::random_bytes(32);
}

[[nodiscard]] inline auto encrypt(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> plaintext,
    std::span<const std::uint8_t> aad = {}
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes pkt{};
    cfire_error err{};
    if (cfire_aes256_encrypt_packet(
            cfire::abi::bytes_view(key),
            cfire::abi::bytes_view(plaintext),
            cfire::abi::bytes_view(aad),
            &pkt, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(pkt);
}

[[nodiscard]] inline auto encrypt(
    std::span<const std::uint8_t> key,
    std::string_view plaintext,
    std::string_view aad = ""
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    return encrypt(key, cfire::to_bytes(plaintext), cfire::to_bytes(aad));
}

[[nodiscard]] inline auto decrypt(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> packet,
    std::span<const std::uint8_t> aad = {}
) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
    cfire_owned_bytes pt{};
    cfire_error err{};
    if (cfire_aes256_decrypt_packet(
            cfire::abi::bytes_view(key),
            cfire::abi::bytes_view(packet),
            cfire::abi::bytes_view(aad),
            &pt, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(pt);
}

} // namespace cfire::aes
