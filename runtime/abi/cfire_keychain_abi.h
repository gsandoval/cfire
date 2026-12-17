#pragma once
// runtime/abi/cfire_keychain_abi.h — C11/C++23 ABI for core:keychain (libcfire_keychain.a)

#ifndef CFIRE_KEYCHAIN_ABI_H
#define CFIRE_KEYCHAIN_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

cfire_status_t cfire_keychain_set(
    cfire_str_view service,
    cfire_str_view account,
    cfire_bytes_view secret,
    cfire_error* out_err
);

cfire_status_t cfire_keychain_get(
    cfire_str_view service,
    cfire_str_view account,
    cfire_owned_str* out_secret,
    cfire_error* out_err
);

cfire_status_t cfire_keychain_delete_password(
    cfire_str_view service,
    cfire_str_view account,
    cfire_error* out_err
);

cfire_status_t cfire_keychain_authenticate_biometric(
    cfire_str_view reason,
    bool allow_passcode,
    bool* out_ok,
    cfire_error* out_err
);

void cfire_keychain_set_mock_biometric(cfire_str_view mode);
void cfire_keychain_clear_mock_biometric(void);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_KEYCHAIN_ABI_H
