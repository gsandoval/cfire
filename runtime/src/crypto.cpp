// runtime/src/crypto.cpp — core:crypto C-ABI Implementation (libcfire_crypto.a)

#include "../abi/cfire_crypto_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../detail/cfire_encoding_util.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#include <CommonCrypto/CommonHMAC.h>
#endif

namespace {

inline constexpr std::uint32_t kSha256K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

[[nodiscard]] constexpr auto rotr32(std::uint32_t x, std::uint32_t n) noexcept -> std::uint32_t {
    return (x >> n) | (x << (32 - n));
}

[[maybe_unused]] void sha256_transform(std::uint32_t state[8], const std::uint8_t block[64]) noexcept {
    std::uint32_t w[64];
    for (std::size_t i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
               (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
               (static_cast<std::uint32_t>(block[i * 4 + 3]));
    }
    for (std::size_t i = 16; i < 64; ++i) {
        std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    std::uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (std::size_t i = 0; i < 64; ++i) {
        std::uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        std::uint32_t ch = (e & f) ^ ((~e) & g);
        std::uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
        std::uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        std::uint32_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

[[nodiscard]] auto sha256_vec(std::span<const std::uint8_t> data) -> std::vector<std::uint8_t> {
#ifdef __APPLE__
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.data(), static_cast<CC_LONG>(data.size()), digest);
    return std::vector<std::uint8_t>(digest, digest + CC_SHA256_DIGEST_LENGTH);
#else
    std::uint32_t state[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
    };
    std::uint64_t total_bits = data.size() * 8;
    std::size_t offset = 0;
    while (offset + 64 <= data.size()) {
        sha256_transform(state, data.data() + offset);
        offset += 64;
    }
    std::uint8_t block[64] = {0};
    std::size_t rem = data.size() - offset;
    if (rem > 0) std::memcpy(block, data.data() + offset, rem);
    block[rem] = 0x80;
    if (rem >= 56) {
        sha256_transform(state, block);
        std::memset(block, 0, 64);
    }
    for (std::size_t i = 0; i < 8; ++i) {
        block[63 - i] = static_cast<std::uint8_t>((total_bits >> (i * 8)) & 0xFF);
    }
    sha256_transform(state, block);
    std::vector<std::uint8_t> out(32);
    for (std::size_t i = 0; i < 8; ++i) {
        out[i * 4]     = static_cast<std::uint8_t>((state[i] >> 24) & 0xFF);
        out[i * 4 + 1] = static_cast<std::uint8_t>((state[i] >> 16) & 0xFF);
        out[i * 4 + 2] = static_cast<std::uint8_t>((state[i] >> 8) & 0xFF);
        out[i * 4 + 3] = static_cast<std::uint8_t>(state[i] & 0xFF);
    }
    return out;
#endif
}

[[nodiscard]] auto hmac_sha256_vec(std::span<const std::uint8_t> key, std::span<const std::uint8_t> data) -> std::vector<std::uint8_t> {
#ifdef __APPLE__
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CCHmac(kCCHmacAlgSHA256, key.data(), key.size(), data.data(), data.size(), digest);
    return std::vector<std::uint8_t>(digest, digest + CC_SHA256_DIGEST_LENGTH);
#else
    std::uint8_t k0[64] = {0};
    if (key.size() > 64) {
        auto hk = sha256_vec(key);
        std::memcpy(k0, hk.data(), hk.size());
    } else if (!key.empty()) {
        std::memcpy(k0, key.data(), key.size());
    }
    std::uint8_t ipad[64], opad[64];
    for (std::size_t i = 0; i < 64; ++i) {
        ipad[i] = k0[i] ^ 0x36;
        opad[i] = k0[i] ^ 0x5c;
    }
    std::vector<std::uint8_t> inner_data;
    inner_data.reserve(64 + data.size());
    inner_data.insert(inner_data.end(), ipad, ipad + 64);
    inner_data.insert(inner_data.end(), data.begin(), data.end());
    auto inner_hash = sha256_vec(inner_data);
    std::vector<std::uint8_t> outer_data;
    outer_data.reserve(64 + inner_hash.size());
    outer_data.insert(outer_data.end(), opad, opad + 64);
    outer_data.insert(outer_data.end(), inner_hash.begin(), inner_hash.end());
    return sha256_vec(outer_data);
#endif
}

inline constexpr std::uint8_t kSBox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16
};

inline constexpr std::uint32_t kRcon[10] = {
    0x01000000, 0x02000000, 0x04000000, 0x08000000, 0x10000000,
    0x20000000, 0x40000000, 0x80000000, 0x1B000000, 0x36000000
};

void aes256_key_expansion(const std::uint8_t key[32], std::uint32_t w[60]) {
    for (int i = 0; i < 8; ++i) {
        w[i] = (static_cast<std::uint32_t>(key[4 * i]) << 24) |
               (static_cast<std::uint32_t>(key[4 * i + 1]) << 16) |
               (static_cast<std::uint32_t>(key[4 * i + 2]) << 8) |
               (static_cast<std::uint32_t>(key[4 * i + 3]));
    }
    for (int i = 8; i < 60; ++i) {
        std::uint32_t temp = w[i - 1];
        if (i % 8 == 0) {
            temp = (temp << 8) | (temp >> 24);
            temp = (static_cast<std::uint32_t>(kSBox[(temp >> 24) & 0xFF]) << 24) |
                   (static_cast<std::uint32_t>(kSBox[(temp >> 16) & 0xFF]) << 16) |
                   (static_cast<std::uint32_t>(kSBox[(temp >> 8) & 0xFF]) << 8) |
                   (static_cast<std::uint32_t>(kSBox[temp & 0xFF]));
            temp ^= kRcon[(i / 8) - 1];
        } else if (i % 8 == 4) {
            temp = (static_cast<std::uint32_t>(kSBox[(temp >> 24) & 0xFF]) << 24) |
                   (static_cast<std::uint32_t>(kSBox[(temp >> 16) & 0xFF]) << 16) |
                   (static_cast<std::uint32_t>(kSBox[(temp >> 8) & 0xFF]) << 8) |
                   (static_cast<std::uint32_t>(kSBox[temp & 0xFF]));
        }
        w[i] = w[i - 8] ^ temp;
    }
}

auto gmul(std::uint8_t a, std::uint8_t b) -> std::uint8_t {
    std::uint8_t p = 0;
    for (int counter = 0; counter < 8; ++counter) {
        if (b & 1) p ^= a;
        std::uint8_t hi_bit_set = a & 0x80;
        a <<= 1;
        if (hi_bit_set) a ^= 0x1b;
        b >>= 1;
    }
    return p;
}

void aes256_encrypt_block(const std::uint32_t w[60], const std::uint8_t in[16], std::uint8_t out[16]) {
    std::uint8_t state[4][4];
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            state[r][c] = in[r + 4 * c];
        }
    }
    for (int c = 0; c < 4; ++c) {
        std::uint32_t word = w[c];
        state[0][c] ^= (word >> 24) & 0xFF;
        state[1][c] ^= (word >> 16) & 0xFF;
        state[2][c] ^= (word >> 8) & 0xFF;
        state[3][c] ^= word & 0xFF;
    }
    for (int round = 1; round <= 14; ++round) {
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                state[r][c] = kSBox[state[r][c]];
            }
        }
        std::uint8_t t;
        t = state[1][0]; state[1][0] = state[1][1]; state[1][1] = state[1][2]; state[1][2] = state[1][3]; state[1][3] = t;
        t = state[2][0]; state[2][0] = state[2][2]; state[2][2] = t;
        t = state[2][1]; state[2][1] = state[2][3]; state[2][3] = t;
        t = state[3][3]; state[3][3] = state[3][2]; state[3][2] = state[3][1]; state[3][1] = state[3][0]; state[3][0] = t;

        if (round < 14) {
            for (int c = 0; c < 4; ++c) {
                std::uint8_t a0 = state[0][c], a1 = state[1][c], a2 = state[2][c], a3 = state[3][c];
                state[0][c] = gmul(2, a0) ^ gmul(3, a1) ^ a2 ^ a3;
                state[1][c] = a0 ^ gmul(2, a1) ^ gmul(3, a2) ^ a3;
                state[2][c] = a0 ^ a1 ^ gmul(2, a2) ^ gmul(3, a3);
                state[3][c] = gmul(3, a0) ^ a1 ^ a2 ^ gmul(2, a3);
            }
        }
        for (int c = 0; c < 4; ++c) {
            std::uint32_t word = w[round * 4 + c];
            state[0][c] ^= (word >> 24) & 0xFF;
            state[1][c] ^= (word >> 16) & 0xFF;
            state[2][c] ^= (word >> 8) & 0xFF;
            state[3][c] ^= word & 0xFF;
        }
    }
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            out[r + 4 * c] = state[r][c];
        }
    }
}

void inc_counter(std::uint8_t counter[16]) {
    for (int i = 15; i >= 12; --i) {
        if (++counter[i] != 0) break;
    }
}

void ghash_mult(std::uint8_t x[16], const std::uint8_t y[16]) {
    std::uint8_t v[16];
    std::memcpy(v, y, 16);
    std::uint8_t z[16] = {0};
    for (int i = 0; i < 128; ++i) {
        if ((x[i / 8] >> (7 - (i % 8))) & 1) {
            for (int j = 0; j < 16; ++j) z[j] ^= v[j];
        }
        bool lsb = v[15] & 1;
        for (int j = 15; j > 0; --j) {
            v[j] = (v[j] >> 1) | ((v[j - 1] & 1) << 7);
        }
        v[0] >>= 1;
        if (lsb) v[0] ^= 0xe1;
    }
    std::memcpy(x, z, 16);
}

void compute_ghash_tag(
    const std::uint8_t h[16],
    const std::uint8_t j0[16],
    const std::uint32_t w[60],
    const std::uint8_t* aad, std::size_t aad_len,
    const std::uint8_t* ct, std::size_t ct_len,
    std::uint8_t tag[16]
) {
    std::uint8_t s[16] = {0};
    if (aad && aad_len > 0) {
        for (std::size_t i = 0; i < aad_len; i += 16) {
            std::uint8_t blk[16] = {0};
            std::size_t n = std::min<std::size_t>(16, aad_len - i);
            std::memcpy(blk, aad + i, n);
            for (int k = 0; k < 16; ++k) s[k] ^= blk[k];
            ghash_mult(s, h);
        }
    }
    if (ct && ct_len > 0) {
        for (std::size_t i = 0; i < ct_len; i += 16) {
            std::uint8_t blk[16] = {0};
            std::size_t n = std::min<std::size_t>(16, ct_len - i);
            std::memcpy(blk, ct + i, n);
            for (int k = 0; k < 16; ++k) s[k] ^= blk[k];
            ghash_mult(s, h);
        }
    }
    std::uint8_t len_blk[16] = {0};
    std::uint64_t aad_bits = static_cast<std::uint64_t>(aad_len) * 8;
    std::uint64_t ct_bits = static_cast<std::uint64_t>(ct_len) * 8;
    for (int k = 0; k < 8; ++k) len_blk[7 - k] = static_cast<std::uint8_t>((aad_bits >> (k * 8)) & 0xFF);
    for (int k = 0; k < 8; ++k) len_blk[15 - k] = static_cast<std::uint8_t>((ct_bits >> (k * 8)) & 0xFF);
    for (int k = 0; k < 16; ++k) s[k] ^= len_blk[k];
    ghash_mult(s, h);

    std::uint8_t ej0[16];
    aes256_encrypt_block(w, j0, ej0);
    for (int i = 0; i < 16; ++i) tag[i] = s[i] ^ ej0[i];
}

auto as_span(cfire_bytes_view v) noexcept -> std::span<const std::uint8_t> {
    return (v.ptr && v.len > 0) ? std::span<const std::uint8_t>(v.ptr, v.len) : std::span<const std::uint8_t>{};
}

} // namespace

extern "C" {

cfire_owned_bytes cfire_sha256_hash_bytes(cfire_bytes_view data) {
    auto vec = sha256_vec(as_span(data));
    return cfire_owned_bytes_copy(vec.data(), vec.size());
}

cfire_owned_str cfire_sha256_hash_hex(cfire_bytes_view data) {
    auto vec = sha256_vec(as_span(data));
    std::string hex = cfire::detail::bytes_to_hex(vec);
    return cfire_owned_str_copy(hex.data(), hex.size());
}

cfire_status_t cfire_sha256_hash_file_hex(
    cfire_str_view path,
    cfire_owned_str* out_hex,
    cfire_error* out_err
) {
    if (!out_hex) return 1;
    *out_hex = cfire_owned_str{nullptr, 0, 0};
    std::filesystem::path file_path(cfire::abi::to_sv(path));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file_path, ec)) {
        if (out_err) {
            std::string msg = std::format("path '{}' is not a regular file", file_path.string());
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs) {
        if (out_err) {
            std::string msg = std::format("failed to open file '{}' for hashing", file_path.string());
            *out_err = cfire_error_make(1, cfire::abi::view(msg));
        }
        return 1;
    }
#ifdef __APPLE__
    CC_SHA256_CTX ctx;
    CC_SHA256_Init(&ctx);
    char buf[65536];
    while (ifs.good()) {
        ifs.read(buf, sizeof(buf));
        auto bytes_read = ifs.gcount();
        if (bytes_read > 0) {
            CC_SHA256_Update(&ctx, buf, static_cast<CC_LONG>(bytes_read));
        }
    }
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Final(digest, &ctx);
    std::string hex = cfire::detail::bytes_to_hex(std::span<const unsigned char>(digest, CC_SHA256_DIGEST_LENGTH));
#else
    std::string all_data((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    auto vec = sha256_vec(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(all_data.data()), all_data.size()));
    std::string hex = cfire::detail::bytes_to_hex(vec);
#endif
    *out_hex = cfire_owned_str_copy(hex.data(), hex.size());
    return CFIRE_OK;
}

cfire_owned_bytes cfire_crypto_random_bytes(size_t n) {
    if (n == 0) return cfire_owned_bytes{nullptr, 0, 0};
    cfire_owned_bytes out = cfire_owned_bytes_alloc(n);
    if (!out.ptr) return out;
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__)
    ::arc4random_buf(out.ptr, n);
#elif defined(_WIN32)
    std::random_device rd;
    for (std::size_t i = 0; i < n; i += sizeof(unsigned int)) {
        unsigned int v = rd();
        std::size_t chunk = std::min<std::size_t>(sizeof(unsigned int), n - i);
        std::memcpy(out.ptr + i, &v, chunk);
    }
#else
    std::ifstream urand("/dev/urandom", std::ios::binary);
    if (urand) {
        urand.read(reinterpret_cast<char*>(out.ptr), static_cast<std::streamsize>(n));
    }
#endif
    return out;
}

cfire_owned_str cfire_crypto_random_hex(size_t n) {
    cfire_owned_bytes b = cfire_crypto_random_bytes(n);
    std::string hex = cfire::detail::bytes_to_hex(std::span<const std::uint8_t>(b.ptr, b.len));
    cfire_owned_bytes_free(&b);
    return cfire_owned_str_copy(hex.data(), hex.size());
}

cfire_owned_bytes cfire_hmac_sha256_bytes(cfire_bytes_view key, cfire_bytes_view data) {
    auto vec = hmac_sha256_vec(as_span(key), as_span(data));
    return cfire_owned_bytes_copy(vec.data(), vec.size());
}

cfire_owned_str cfire_hmac_sha256_hex(cfire_bytes_view key, cfire_bytes_view data) {
    auto vec = hmac_sha256_vec(as_span(key), as_span(data));
    std::string hex = cfire::detail::bytes_to_hex(vec);
    return cfire_owned_str_copy(hex.data(), hex.size());
}

cfire_owned_bytes cfire_hkdf_sha256(
    cfire_bytes_view ikm,
    cfire_bytes_view salt,
    cfire_bytes_view info,
    size_t length
) {
    if (length == 0) return cfire_owned_bytes{nullptr, 0, 0};
    constexpr std::size_t kHashLen = 32;
    const std::size_t max_len = 255 * kHashLen;
    if (length > max_len) length = max_len;

    std::vector<std::uint8_t> zero_salt;
    std::span<const std::uint8_t> actual_salt = as_span(salt);
    if (actual_salt.empty()) {
        zero_salt.assign(kHashLen, std::uint8_t{0});
        actual_salt = zero_salt;
    }
    auto prk = hmac_sha256_vec(actual_salt, as_span(ikm));
    const std::size_t n_blocks = (length + kHashLen - 1) / kHashLen;
    const auto info_sp = as_span(info);

    std::vector<std::uint8_t> okm;
    okm.reserve(n_blocks * kHashLen);
    std::vector<std::uint8_t> prev_t;
    for (std::size_t i = 1; i <= n_blocks; ++i) {
        std::vector<std::uint8_t> msg;
        msg.reserve(prev_t.size() + info_sp.size() + 1);
        msg.insert(msg.end(), prev_t.begin(), prev_t.end());
        msg.insert(msg.end(), info_sp.begin(), info_sp.end());
        msg.push_back(static_cast<std::uint8_t>(i & 0xFF));
        prev_t = hmac_sha256_vec(prk, msg);
        okm.insert(okm.end(), prev_t.begin(), prev_t.end());
    }
    okm.resize(length);
    return cfire_owned_bytes_copy(okm.data(), okm.size());
}

cfire_owned_bytes cfire_pbkdf2_sha256(
    cfire_bytes_view password,
    cfire_bytes_view salt,
    uint32_t iterations,
    size_t key_len
) {
    if (key_len == 0) return cfire_owned_bytes{nullptr, 0, 0};
    if (iterations == 0) iterations = 1;
    constexpr std::size_t kHashLen = 32;
    const std::size_t blocks = (key_len + kHashLen - 1) / kHashLen;
    const auto pw_sp = as_span(password);
    const auto salt_sp = as_span(salt);

    std::vector<std::uint8_t> dk;
    dk.reserve(blocks * kHashLen);
    for (std::size_t b = 1; b <= blocks; ++b) {
        std::vector<std::uint8_t> salt_block(salt_sp.begin(), salt_sp.end());
        salt_block.push_back(static_cast<std::uint8_t>((b >> 24) & 0xFF));
        salt_block.push_back(static_cast<std::uint8_t>((b >> 16) & 0xFF));
        salt_block.push_back(static_cast<std::uint8_t>((b >> 8) & 0xFF));
        salt_block.push_back(static_cast<std::uint8_t>(b & 0xFF));
        auto u = hmac_sha256_vec(pw_sp, salt_block);
        auto t = u;
        for (std::uint32_t iter = 2; iter <= iterations; ++iter) {
            u = hmac_sha256_vec(pw_sp, u);
            for (std::size_t k = 0; k < kHashLen; ++k) {
                t[k] ^= u[k];
            }
        }
        dk.insert(dk.end(), t.begin(), t.end());
    }
    dk.resize(key_len);
    return cfire_owned_bytes_copy(dk.data(), dk.size());
}

cfire_status_t cfire_aes256_encrypt_ctr(
    cfire_bytes_view key,
    cfire_bytes_view iv,
    cfire_bytes_view plaintext,
    cfire_owned_bytes* out_ct,
    cfire_error* out_err
) {
    if (!out_ct) return 1;
    *out_ct = cfire_owned_bytes{nullptr, 0, 0};
    if (key.len != 32 || !key.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"AES-256 requires a 32-byte (256-bit) key", 42});
        return 1;
    }
    if (iv.len != 16 || !iv.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"AES-CTR requires a 16-byte initialization vector", 48});
        return 1;
    }
    std::uint32_t w[60];
    aes256_key_expansion(key.ptr, w);
    std::uint8_t ctr[16];
    std::memcpy(ctr, iv.ptr, 16);

    cfire_owned_bytes out = cfire_owned_bytes_alloc(plaintext.len);
    for (std::size_t i = 0; i < plaintext.len; i += 16) {
        std::uint8_t ks[16];
        aes256_encrypt_block(w, ctr, ks);
        inc_counter(ctr);
        std::size_t n = std::min<std::size_t>(16, plaintext.len - i);
        for (std::size_t j = 0; j < n; ++j) {
            out.ptr[i + j] = plaintext.ptr[i + j] ^ ks[j];
        }
    }
    *out_ct = out;
    return CFIRE_OK;
}

cfire_status_t cfire_aes256_encrypt_gcm(
    cfire_bytes_view key,
    cfire_bytes_view nonce,
    cfire_bytes_view plaintext,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_ct,
    cfire_owned_bytes* out_tag,
    cfire_error* out_err
) {
    if (!out_ct || !out_tag) return 1;
    *out_ct = cfire_owned_bytes{nullptr, 0, 0};
    *out_tag = cfire_owned_bytes{nullptr, 0, 0};
    if (key.len != 32 || !key.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"AES-256 requires a 32-byte (256-bit) key", 42});
        return 1;
    }
    if (nonce.len != 12 || !nonce.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"AES-GCM requires a 12-byte (96-bit) nonce", 41});
        return 1;
    }

    std::uint32_t w[60];
    aes256_key_expansion(key.ptr, w);
    std::uint8_t h[16] = {0};
    std::uint8_t zero[16] = {0};
    aes256_encrypt_block(w, zero, h);

    std::uint8_t j0[16] = {0};
    std::memcpy(j0, nonce.ptr, 12);
    j0[15] = 1;

    std::uint8_t ctr[16];
    std::memcpy(ctr, j0, 16);
    inc_counter(ctr);

    cfire_owned_bytes ct = cfire_owned_bytes_alloc(plaintext.len);
    for (std::size_t i = 0; i < plaintext.len; i += 16) {
        std::uint8_t ks[16];
        aes256_encrypt_block(w, ctr, ks);
        inc_counter(ctr);
        std::size_t n = std::min<std::size_t>(16, plaintext.len - i);
        for (std::size_t j = 0; j < n; ++j) {
            ct.ptr[i + j] = plaintext.ptr[i + j] ^ ks[j];
        }
    }
    cfire_owned_bytes tag = cfire_owned_bytes_alloc(16);
    compute_ghash_tag(h, j0, w, aad.ptr, aad.len, ct.ptr, ct.len, tag.ptr);
    *out_ct = ct;
    *out_tag = tag;
    return CFIRE_OK;
}

cfire_status_t cfire_aes256_decrypt_gcm(
    cfire_bytes_view key,
    cfire_bytes_view nonce,
    cfire_bytes_view ciphertext,
    cfire_bytes_view tag,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_pt,
    cfire_error* out_err
) {
    if (!out_pt) return 1;
    *out_pt = cfire_owned_bytes{nullptr, 0, 0};
    if (key.len != 32 || !key.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"AES-256 requires a 32-byte (256-bit) key", 42});
        return 1;
    }
    if (nonce.len != 12 || !nonce.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"AES-GCM requires a 12-byte (96-bit) nonce", 41});
        return 1;
    }
    if (tag.len != 16 || !tag.ptr) {
        if (out_err) *out_err = cfire_error_make(1, cfire_str_view{"AES-GCM authentication tag must be 16 bytes", 43});
        return 1;
    }

    std::uint32_t w[60];
    aes256_key_expansion(key.ptr, w);
    std::uint8_t h[16] = {0};
    std::uint8_t zero[16] = {0};
    aes256_encrypt_block(w, zero, h);

    std::uint8_t j0[16] = {0};
    std::memcpy(j0, nonce.ptr, 12);
    j0[15] = 1;

    std::uint8_t expected_tag[16];
    compute_ghash_tag(h, j0, w, aad.ptr, aad.len, ciphertext.ptr, ciphertext.len, expected_tag);
    if (!cfire_ct_memeq(tag.ptr, expected_tag, 16)) {
        if (out_err) {
            *out_err = cfire_error_make(1, cfire_str_view{"AES-GCM authentication failure: tag mismatch or corrupted ciphertext", 66});
        }
        return 1;
    }

    std::uint8_t ctr[16];
    std::memcpy(ctr, j0, 16);
    inc_counter(ctr);

    cfire_owned_bytes pt = cfire_owned_bytes_alloc(ciphertext.len);
    for (std::size_t i = 0; i < ciphertext.len; i += 16) {
        std::uint8_t ks[16];
        aes256_encrypt_block(w, ctr, ks);
        inc_counter(ctr);
        std::size_t n = std::min<std::size_t>(16, ciphertext.len - i);
        for (std::size_t j = 0; j < n; ++j) {
            pt.ptr[i + j] = ciphertext.ptr[i + j] ^ ks[j];
        }
    }
    *out_pt = pt;
    return CFIRE_OK;
}

cfire_status_t cfire_aes256_encrypt_packet(
    cfire_bytes_view key,
    cfire_bytes_view plaintext,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_packet,
    cfire_error* out_err
) {
    if (!out_packet) return 1;
    *out_packet = cfire_owned_bytes{nullptr, 0, 0};
    cfire_owned_bytes nonce = cfire_crypto_random_bytes(12);
    cfire_owned_bytes ct{};
    cfire_owned_bytes tag{};
    cfire_status_t st = cfire_aes256_encrypt_gcm(
        key, cfire_bytes_view{nonce.ptr, nonce.len}, plaintext, aad, &ct, &tag, out_err);
    if (st != CFIRE_OK) {
        cfire_owned_bytes_free(&nonce);
        cfire_owned_bytes_free(&ct);
        cfire_owned_bytes_free(&tag);
        return st;
    }
    cfire_owned_bytes packet = cfire_owned_bytes_alloc(12 + ct.len + 16);
    std::memcpy(packet.ptr, nonce.ptr, 12);
    if (ct.len > 0 && ct.ptr) {
        std::memcpy(packet.ptr + 12, ct.ptr, ct.len);
    }
    std::memcpy(packet.ptr + 12 + ct.len, tag.ptr, 16);
    cfire_owned_bytes_free(&nonce);
    cfire_owned_bytes_free(&ct);
    cfire_owned_bytes_free(&tag);
    *out_packet = packet;
    return CFIRE_OK;
}

cfire_status_t cfire_aes256_decrypt_packet(
    cfire_bytes_view key,
    cfire_bytes_view packet,
    cfire_bytes_view aad,
    cfire_owned_bytes* out_pt,
    cfire_error* out_err
) {
    if (!out_pt) return 1;
    *out_pt = cfire_owned_bytes{nullptr, 0, 0};
    if (packet.len < 28 || !packet.ptr) {
        if (out_err) {
            *out_err = cfire_error_make(1, cfire_str_view{"AES-GCM packet too short (expected >= 28 bytes for 12B nonce + 16B tag)", 71});
        }
        return 1;
    }
    cfire_bytes_view nonce{packet.ptr, 12};
    cfire_bytes_view ct{packet.ptr + 12, packet.len - 28};
    cfire_bytes_view tag{packet.ptr + packet.len - 16, 16};
    return cfire_aes256_decrypt_gcm(key, nonce, ct, tag, aad, out_pt, out_err);
}

} // extern "C"
