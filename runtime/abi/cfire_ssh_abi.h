#pragma once
// runtime/abi/cfire_ssh_abi.h — C11/C++23 ABI for ext:net/ssh (libcfire_ssh.a)

#ifndef CFIRE_SSH_ABI_H
#define CFIRE_SSH_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

void cfire_ssh_set_mock_enabled(bool enabled);
bool cfire_ssh_get_mock_enabled(void);
bool cfire_ssh_is_mock_mode(void);

// Channel
void cfire_ssh_channel_retain(cfire_ssh_channel_t ch);
void cfire_ssh_channel_release(cfire_ssh_channel_t ch);
cfire_status_t cfire_ssh_channel_read_text(
    cfire_ssh_channel_t ch,
    size_t max_bytes,
    cfire_owned_str* out_text,
    cfire_error* out_err
);
cfire_status_t cfire_ssh_channel_write_text(
    cfire_ssh_channel_t ch,
    cfire_bytes_view data,
    size_t* out_written,
    cfire_error* out_err
);
cfire_status_t cfire_ssh_channel_resize_pty(
    cfire_ssh_channel_t ch,
    int32_t cols,
    int32_t rows,
    cfire_error* out_err
);
bool cfire_ssh_channel_is_eof(cfire_ssh_channel_t ch);
void cfire_ssh_channel_close(cfire_ssh_channel_t ch);

// Session
void cfire_ssh_session_retain(cfire_ssh_session_t sess);
void cfire_ssh_session_release(cfire_ssh_session_t sess);

cfire_status_t cfire_ssh_dial(
    cfire_str_view host,
    uint16_t port,
    cfire_str_view user,
    int64_t timeout_ms,
    cfire_ssh_session_t* out_sess,
    cfire_error* out_err
);

bool cfire_ssh_session_is_connected(cfire_ssh_session_t sess);
cfire_owned_str cfire_ssh_session_host_fingerprint(cfire_ssh_session_t sess);
bool cfire_ssh_session_is_known_host(cfire_ssh_session_t sess);
cfire_status_t cfire_ssh_session_write_known_host(cfire_ssh_session_t sess, cfire_error* out_err);

cfire_status_t cfire_ssh_session_auth_publickey_mem(
    cfire_ssh_session_t sess,
    cfire_str_view private_key_pem,
    cfire_str_view passphrase,
    cfire_error* out_err
);
cfire_status_t cfire_ssh_session_auth_publickey_file(
    cfire_ssh_session_t sess,
    cfire_str_view private_key_path,
    cfire_str_view passphrase,
    cfire_error* out_err
);
cfire_status_t cfire_ssh_session_auth_password(
    cfire_ssh_session_t sess,
    cfire_str_view password,
    cfire_error* out_err
);
cfire_status_t cfire_ssh_session_auth_agent(
    cfire_ssh_session_t sess,
    cfire_error* out_err
);

cfire_status_t cfire_ssh_session_exec(
    cfire_ssh_session_t sess,
    cfire_str_view command,
    int32_t* out_exit_code,
    cfire_owned_str* out_stdout,
    cfire_owned_str* out_stderr,
    cfire_error* out_err
);

cfire_status_t cfire_ssh_session_open_pty(
    cfire_ssh_session_t sess,
    cfire_str_view term,
    int32_t cols,
    int32_t rows,
    cfire_ssh_channel_t* out_ch,
    cfire_error* out_err
);

cfire_status_t cfire_ssh_session_open_forward(
    cfire_ssh_session_t sess,
    cfire_str_view remote_host,
    uint16_t remote_port,
    cfire_str_view source_host,
    uint16_t local_port,
    cfire_ssh_channel_t* out_ch,
    cfire_error* out_err
);

cfire_status_t cfire_ssh_session_sftp_write(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    cfire_bytes_view data,
    uint32_t mode,
    cfire_error* out_err
);

cfire_status_t cfire_ssh_session_sftp_read(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    cfire_owned_str* out_data,
    cfire_error* out_err
);

cfire_status_t cfire_ssh_session_sftp_list_dir_packed(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    cfire_owned_bytes* out_packed,
    cfire_error* out_err
);

cfire_status_t cfire_ssh_session_sftp_mkdir(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    uint32_t mode,
    cfire_error* out_err
);

cfire_status_t cfire_ssh_session_sftp_remove(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    cfire_error* out_err
);

void cfire_ssh_session_close(cfire_ssh_session_t sess);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_SSH_ABI_H
