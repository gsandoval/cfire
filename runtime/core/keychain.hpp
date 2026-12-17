#pragma once
// runtime/core/keychain.hpp — Thin C++23 Wrapper for core:keychain (libcfire_keychain.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_keychain_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "os.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace cfire::keychain {

namespace detail {

inline void set_mock_biometric(std::string_view mode) {
    cfire_keychain_set_mock_biometric(cfire::abi::view(mode));
}

inline void clear_mock_biometric() {
    cfire_keychain_clear_mock_biometric();
}

} // namespace detail

[[nodiscard]] inline auto set(
    std::string_view service,
    std::string_view account,
    std::string_view secret
) -> std::expected<void, cfire::Error> {
    cfire_error err{};
    cfire_bytes_view bv{
        reinterpret_cast<const std::uint8_t*>(secret.data()),
        secret.size(),
    };
    if (cfire_keychain_set(cfire::abi::view(service), cfire::abi::view(account), bv, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto set(
    std::string_view service,
    std::string_view account,
    std::span<const std::uint8_t> secret
) -> std::expected<void, cfire::Error> {
    cfire_error err{};
    if (cfire_keychain_set(
            cfire::abi::view(service),
            cfire::abi::view(account),
            cfire::abi::bytes_view(secret),
            &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto get(
    std::string_view service,
    std::string_view account
) -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_keychain_get(cfire::abi::view(service), cfire::abi::view(account), &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto delete_password(
    std::string_view service,
    std::string_view account
) -> std::expected<void, cfire::Error> {
    cfire_error err{};
    if (cfire_keychain_delete_password(cfire::abi::view(service), cfire::abi::view(account), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto remove(
    std::string_view service,
    std::string_view account
) -> std::expected<void, cfire::Error> {
    return delete_password(service, account);
}

[[nodiscard]] inline auto authenticate_biometric(
    std::string_view reason,
    bool allow_passcode = true
) -> std::expected<bool, cfire::Error> {
    bool ok = false;
    cfire_error err{};
    if (cfire_keychain_authenticate_biometric(cfire::abi::view(reason), allow_passcode, &ok, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return ok;
}

} // namespace cfire::keychain
