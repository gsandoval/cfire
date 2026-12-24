#pragma once
// runtime/abi/cfire_sqlite_abi.h — C11/C++23 ABI for ext:db/sqlite (libcfire_sqlite.a)

#ifndef CFIRE_SQLITE_ABI_H
#define CFIRE_SQLITE_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t cfire_sqlite_warmup(void);

cfire_status_t cfire_sqlite_open(cfire_str_view path, void** out_db, cfire_error* out_err);
cfire_status_t cfire_sqlite_open_encrypted(
    cfire_str_view path,
    cfire_bytes_view key,
    bool is_hex_key,
    void** out_db,
    cfire_error* out_err
);
void cfire_sqlite_close(void* db);

cfire_status_t cfire_sqlite_exec_raw(void* db, cfire_str_view sql, cfire_error* out_err);
cfire_status_t cfire_sqlite_exec_script(void* db, cfire_str_view sql, cfire_error* out_err);
cfire_status_t cfire_sqlite_prepare(void* db, cfire_str_view sql, void** out_stmt, cfire_error* out_err);
void cfire_sqlite_finalize(void* stmt);

void cfire_sqlite_bind_text(void* stmt, int32_t idx, cfire_str_view val);
void cfire_sqlite_bind_i32(void* stmt, int32_t idx, int32_t val);
void cfire_sqlite_bind_i64(void* stmt, int32_t idx, int64_t val);
void cfire_sqlite_bind_f64(void* stmt, int32_t idx, double val);
void cfire_sqlite_bind_blob(void* stmt, int32_t idx, cfire_bytes_view val);

// out_code: 0 = DONE, 1 = ROW, -1 = ERROR
cfire_status_t cfire_sqlite_step(void* db, void* stmt, int32_t* out_code, cfire_error* out_err);

bool cfire_sqlite_column_is_null(void* stmt, int32_t col);
cfire_owned_str cfire_sqlite_column_str(void* stmt, int32_t col);
cfire_owned_str cfire_sqlite_column_text_len(void* stmt, int32_t col);
int64_t cfire_sqlite_column_i64(void* stmt, int32_t col);
int32_t cfire_sqlite_column_i32(void* stmt, int32_t col);
double cfire_sqlite_column_f64(void* stmt, int32_t col);
cfire_owned_bytes cfire_sqlite_column_bytes(void* stmt, int32_t col);

cfire_status_t cfire_sqlite_load_extension(
    void* db,
    cfire_str_view path,
    cfire_str_view entry_point,
    cfire_error* out_err
);
bool cfire_sqlite_has_cipher_support(void* db);
cfire_status_t cfire_sqlite_apply_key(
    void* db,
    cfire_bytes_view key,
    bool is_hex_key,
    bool is_rekey,
    cfire_error* out_err
);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_SQLITE_ABI_H
