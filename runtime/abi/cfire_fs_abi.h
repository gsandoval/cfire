#pragma once
// runtime/abi/cfire_fs_abi.h — Pure C11 ABI Contract for core:fs (libcfire_fs.a)

#ifndef CFIRE_FS_ABI_H
#define CFIRE_FS_ABI_H

#include "../cfire_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CFIRE_FS_STAT_INFO_DEFINED
#define CFIRE_FS_STAT_INFO_DEFINED 1
typedef struct cfire_fs_stat_info {
    uint64_t size;
    int64_t  mtime_ms;
    uint32_t mode;
    uint8_t  is_dir;
    uint8_t  is_symlink;
    uint8_t  _pad[2];
} cfire_fs_stat_info;
#endif

cfire_owned_str cfire_fs_resolve_path(cfire_str_view path, int32_t for_write);
int32_t         cfire_fs_exists(cfire_str_view path);
int32_t         cfire_fs_is_dir(cfire_str_view path);
int32_t         cfire_fs_is_file(cfire_str_view path);
cfire_status_t  cfire_fs_mkdir_all(cfire_str_view path, cfire_error* out_err);
cfire_status_t  cfire_fs_remove(cfire_str_view path, cfire_error* out_err);
cfire_status_t  cfire_fs_rename(cfire_str_view from_path, cfire_str_view to_path, cfire_error* out_err);
cfire_status_t  cfire_fs_mkdtemp(cfire_str_view prefix, cfire_owned_str* out_path, cfire_error* out_err);
cfire_status_t  cfire_fs_copy_file(cfire_str_view from_path, cfire_str_view to_path, cfire_error* out_err);
cfire_status_t  cfire_fs_file_size(cfire_str_view path, uint64_t* out_size, cfire_error* out_err);
cfire_status_t  cfire_fs_list_dir(cfire_str_view path, cfire_owned_str** out_items, size_t* out_count, cfire_error* out_err);
void            cfire_fs_str_list_free(cfire_owned_str* items, size_t count);
cfire_status_t  cfire_fs_read_bytes(cfire_str_view path, cfire_owned_bytes* out_bytes, cfire_error* out_err);
cfire_status_t  cfire_fs_read_text(cfire_str_view path, cfire_owned_str* out_str, cfire_error* out_err);
cfire_status_t  cfire_fs_write_bytes(cfire_str_view path, cfire_bytes_view data, cfire_error* out_err);
cfire_status_t  cfire_fs_append_bytes(cfire_str_view path, cfire_bytes_view data, cfire_error* out_err);
cfire_status_t  cfire_fs_write_atomic(cfire_str_view path, cfire_bytes_view data, cfire_error* out_err);
cfire_status_t  cfire_fs_stat(cfire_str_view path, cfire_fs_stat_info* out_info, cfire_error* out_err);
cfire_status_t  cfire_fs_realpath(cfire_str_view path, cfire_owned_str* out_path, cfire_error* out_err);

// Open file descriptor ops
cfire_status_t cfire_fs_open(cfire_str_view path, int32_t mode, int32_t* out_fd, cfire_error* out_err);
cfire_status_t cfire_fs_create_new(cfire_str_view path, uint32_t mode, int32_t* out_fd, cfire_error* out_err);
void           cfire_fs_fd_close(int32_t fd);
int32_t        cfire_fs_fd_is_tty(int32_t fd);
int32_t        cfire_fs_fd_poll(int32_t fd, int64_t timeout_ms);
int32_t        cfire_fs_fd_is_seekable(int32_t fd);
cfire_status_t cfire_fs_fd_read(int32_t fd, uint8_t* dst, size_t cap, size_t* out_read, cfire_error* out_err);
cfire_status_t cfire_fs_fd_read_exact(int32_t fd, size_t n, cfire_owned_bytes* out_bytes, cfire_error* out_err);
cfire_status_t cfire_fs_fd_read_all_bounded(int32_t fd, size_t max_bytes, cfire_owned_bytes* out_bytes, cfire_error* out_err);
cfire_status_t cfire_fs_fd_read_until(int32_t fd, uint8_t delim, size_t max_bytes, cfire_owned_bytes* out_bytes, cfire_error* out_err);
int32_t        cfire_fs_fd_read_line(int32_t fd, size_t max_bytes, cfire_owned_str* out_line);
cfire_status_t cfire_fs_fd_write_all(int32_t fd, cfire_bytes_view data, size_t* out_written, cfire_error* out_err);
cfire_status_t cfire_fs_fd_seek(int32_t fd, int64_t offset, int32_t whence, int64_t* out_pos, cfire_error* out_err);
cfire_status_t cfire_fs_fd_flush(int32_t fd, cfire_error* out_err);
cfire_status_t cfire_fs_fd_sync(int32_t fd, cfire_error* out_err);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CFIRE_FS_ABI_H
