#pragma once
// runtime/abi/cfire_os_abi.h — C11/C++23 ABI for core:os (libcfire_os.a)

#ifndef CFIRE_OS_ABI_H
#define CFIRE_OS_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cfire_raw_term_s* cfire_raw_term_t;
typedef void (*cfire_signal_cb)(int32_t sig, void* userdata);
typedef void (*cfire_signal_drop)(void* userdata);

bool cfire_os_getenv(cfire_str_view key, cfire_owned_str* out_val);
void cfire_os_setenv(cfire_str_view key, cfire_str_view val);
cfire_owned_str cfire_os_cwd(void);
cfire_str_view cfire_os_name(void);
cfire_str_view cfire_os_arch(void);
cfire_status_t cfire_os_chdir(cfire_str_view path, cfire_error* out_err);
cfire_owned_str cfire_os_preferred_languages_packed(void);
int64_t cfire_os_getpid(void);

cfire_status_t cfire_os_exec(cfire_str_view cmd, cfire_owned_str* out_str, cfire_error* out_err);
bool cfire_os_is_tty(int32_t fd);
cfire_status_t cfire_os_pipe(int32_t out_fds[2], cfire_error* out_err);

cfire_status_t cfire_os_command(
    cfire_str_view binary,
    const cfire_str_view* args,
    size_t argc,
    cfire_str_view cwd,
    int64_t timeout_ms,
    int32_t* out_exit_code,
    cfire_owned_str* out_stdout,
    cfire_owned_str* out_stderr,
    cfire_error* out_err
);

void cfire_os_term_size(int32_t fd, int32_t* out_cols, int32_t* out_rows);
cfire_status_t cfire_os_make_raw(int32_t fd, cfire_raw_term_t* out_term, cfire_error* out_err);
void cfire_raw_term_restore(cfire_raw_term_t term);
void cfire_raw_term_free(cfire_raw_term_t term);

void cfire_os_on_signal(int32_t sig, cfire_signal_cb cb, void* userdata, cfire_signal_drop drop);

cfire_status_t cfire_os_data_dir(cfire_str_view app, cfire_owned_str* out_path, cfire_error* out_err);
cfire_status_t cfire_os_cache_dir(cfire_str_view app, cfire_owned_str* out_path, cfire_error* out_err);
cfire_status_t cfire_os_documents_dir(cfire_owned_str* out_path, cfire_error* out_err);
cfire_status_t cfire_os_resource_dir(cfire_owned_str* out_path, cfire_error* out_err);
cfire_status_t cfire_os_open_url(cfire_str_view url, cfire_error* out_err);

// Test hooks for headless open_url verification
cfire_owned_str cfire_os_test_last_opened_url(void);
void cfire_os_test_clear_last_opened_url(void);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_OS_ABI_H
