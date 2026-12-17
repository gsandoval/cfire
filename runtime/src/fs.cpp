// runtime/src/fs.cpp — core:fs C-ABI Implementation (libcfire_fs.a)

#include "../abi/cfire_fs_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../detail/cfire_fd.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
extern "C" int _NSGetExecutablePath(char* buf, std::uint32_t* bufsize);
#endif
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

inline constexpr std::int32_t kErrExists = 17;
inline constexpr std::int32_t kErrNotFound = 2;
inline constexpr std::int32_t kErrPermission = 13;

[[nodiscard]] auto classify_errno(int e) noexcept -> int32_t {
    if (e == EEXIST) return kErrExists;
    if (e == ENOENT || e == ENOTDIR) return kErrNotFound;
    if (e == EACCES || e == EPERM) return kErrPermission;
    return static_cast<int32_t>(e);
}

[[nodiscard]] auto classify_error_code(const std::error_code& ec) noexcept -> int32_t {
    if (ec == std::errc::file_exists) return kErrExists;
    if (ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory) return kErrNotFound;
    if (ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted) return kErrPermission;
    return static_cast<int32_t>(ec.value());
}

#if defined(_WIN32)
[[nodiscard]] auto classify_win32_error(DWORD err) noexcept -> int32_t {
    if (err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS) return kErrExists;
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND || err == ERROR_BAD_NETPATH) return kErrNotFound;
    if (err == ERROR_ACCESS_DENIED || err == ERROR_PRIVILEGE_NOT_HELD || err == ERROR_SHARING_VIOLATION) return kErrPermission;
    return static_cast<int32_t>(err);
}
#endif

template <typename St>
[[nodiscard]] auto stat_mtime_ms(const St& st) noexcept -> std::int64_t {
    if constexpr (requires { st.st_mtimespec.tv_sec; st.st_mtimespec.tv_nsec; }) {
        return static_cast<std::int64_t>(st.st_mtimespec.tv_sec) * 1000LL +
               static_cast<std::int64_t>(st.st_mtimespec.tv_nsec) / 1'000'000LL;
    } else if constexpr (requires { st.st_mtim.tv_sec; st.st_mtim.tv_nsec; }) {
        return static_cast<std::int64_t>(st.st_mtim.tv_sec) * 1000LL +
               static_cast<std::int64_t>(st.st_mtim.tv_nsec) / 1'000'000LL;
    } else {
        return static_cast<std::int64_t>(st.st_mtime) * 1000LL;
    }
}

[[nodiscard]] auto resolve_path_cpp(const std::filesystem::path& p, bool for_write = false) noexcept -> std::filesystem::path {
#if CFIRE_TARGET_IOS
    if (p.is_relative() && !p.empty() && p.string() != ":memory:") {
        std::error_code ec;
        if (!for_write && std::filesystem::exists(p, ec)) {
            return p;
        }
        if (const char* home = std::getenv("HOME")) {
            auto docs = std::filesystem::path(home) / "Documents";
            std::filesystem::create_directories(docs, ec);
            auto candidate = docs / p;
            if (for_write) {
                if (candidate.has_parent_path()) {
                    std::filesystem::create_directories(candidate.parent_path(), ec);
                }
                return candidate;
            }
            if (std::filesystem::exists(candidate, ec)) {
                return candidate;
            }
        }
        if (!for_write) {
            char exec_buf[2048];
            std::uint32_t exec_sz = sizeof(exec_buf);
            if (::_NSGetExecutablePath(exec_buf, &exec_sz) == 0) {
                auto bundle_dir = std::filesystem::path(exec_buf).parent_path();
                if (std::filesystem::exists(bundle_dir / p, ec)) {
                    return bundle_dir / p;
                }
            }
            if (const char* tmp_env = std::getenv("TMPDIR")) {
                auto tmp_cand = std::filesystem::path(tmp_env) / p;
                if (std::filesystem::exists(tmp_cand, ec)) {
                    return tmp_cand;
                }
            }
        }
    }
#else
    (void)for_write;
#endif
    return p;
}

auto make_path(cfire_str_view sv) -> std::filesystem::path {
    auto s = cfire::abi::to_sv(sv);
#if defined(_WIN32)
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
#else
    return std::filesystem::path(s);
#endif
}

auto path_to_utf8(const std::filesystem::path& p) -> std::string {
#if defined(_WIN32)
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
#else
    return p.string();
#endif
}

void set_fs_err(cfire_error* out_err, const std::string& msg, int32_t code = 1) {
    if (!out_err) return;
    *out_err = cfire_error_make(code == 0 ? 1 : code, cfire::abi::view(msg));
}

} // namespace

extern "C" {

cfire_owned_str cfire_fs_resolve_path(cfire_str_view path, int32_t for_write) {
    std::string res = path_to_utf8(resolve_path_cpp(make_path(path), for_write != 0));
    return cfire_owned_str_copy(res.data(), res.size());
}

int32_t cfire_fs_exists(cfire_str_view path) {
    std::error_code ec;
    auto resolved = resolve_path_cpp(make_path(path), false);
    if (std::filesystem::exists(resolved, ec)) return 1;
#if defined(_WIN32)
    if (ec) {
        std::error_code ec2;
        return std::filesystem::exists(std::filesystem::symlink_status(resolved, ec2)) ? 1 : 0;
    }
#endif
    return 0;
}

int32_t cfire_fs_is_dir(cfire_str_view path) {
    std::error_code ec;
    return std::filesystem::is_directory(resolve_path_cpp(make_path(path), false), ec) ? 1 : 0;
}

int32_t cfire_fs_is_file(cfire_str_view path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(resolve_path_cpp(make_path(path), false), ec) ? 1 : 0;
}

cfire_status_t cfire_fs_mkdir_all(cfire_str_view path, cfire_error* out_err) {
    auto p = make_path(path);
    std::error_code ec;
    std::filesystem::create_directories(resolve_path_cpp(p, true), ec);
    if (ec) {
        set_fs_err(out_err, std::format("mkdir_all failed for {}: {}", path_to_utf8(p), ec.message()), classify_error_code(ec));
        return classify_error_code(ec);
    }
    return CFIRE_OK;
}

cfire_status_t cfire_fs_remove(cfire_str_view path, cfire_error* out_err) {
    auto p = make_path(path);
    std::error_code ec;
    std::filesystem::remove_all(resolve_path_cpp(p, true), ec);
    if (ec) {
        set_fs_err(out_err, std::format("remove failed for {}: {}", path_to_utf8(p), ec.message()), classify_error_code(ec));
        return classify_error_code(ec);
    }
    return CFIRE_OK;
}

cfire_status_t cfire_fs_rename(cfire_str_view from_path, cfire_str_view to_path, cfire_error* out_err) {
    auto from = make_path(from_path);
    auto to = make_path(to_path);
    auto src = resolve_path_cpp(from, false);
    auto dst = resolve_path_cpp(to, true);
#if defined(_WIN32)
    if (!::MoveFileExW(src.wstring().c_str(), dst.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD err = ::GetLastError();
        int32_t code = classify_win32_error(err);
        set_fs_err(out_err, std::format("rename failed from {} to {}: win32 error {}", path_to_utf8(from), path_to_utf8(to), err), code);
        return code;
    }
    return CFIRE_OK;
#else
    std::error_code ec;
    std::filesystem::rename(src, dst, ec);
    if (ec) {
        int32_t code = classify_error_code(ec);
        set_fs_err(out_err, std::format("rename failed from {} to {}: {}", path_to_utf8(from), path_to_utf8(to), ec.message()), code);
        return code;
    }
    return CFIRE_OK;
#endif
}

cfire_status_t cfire_fs_mkdtemp(cfire_str_view prefix_sv, cfire_owned_str* out_path, cfire_error* out_err) {
    if (!out_path) return 1;
    *out_path = cfire_owned_str{nullptr, 0, 0};
    std::string_view prefix = cfire::abi::to_sv(prefix_sv);
    if (prefix.contains('/') || prefix.contains('\\') || prefix.contains("..")) {
        set_fs_err(out_err, "fs.mkdtemp prefix must not contain path separators or '..'");
        return 1;
    }
    for (char c : prefix) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (uc < 0x20 || uc == 0x7f) {
            set_fs_err(out_err, "fs.mkdtemp prefix must not contain control characters");
            return 1;
        }
    }
    std::error_code ec;
    auto base = std::filesystem::temp_directory_path(ec);
    if (ec) {
        int32_t code = classify_error_code(ec);
        set_fs_err(out_err, std::format("fs.mkdtemp failed: {}", ec.message()), code);
        return code;
    }
#if defined(_WIN32)
    static constexpr const wchar_t kChars[] = L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::random_device rd;
    std::mt19937_64 rng(rd());
    std::wstring wprefix;
    if (!prefix.empty()) {
        int len = ::MultiByteToWideChar(CP_UTF8, 0, prefix.data(), static_cast<int>(prefix.size()), nullptr, 0);
        if (len > 0) {
            wprefix.resize(static_cast<std::size_t>(len));
            ::MultiByteToWideChar(CP_UTF8, 0, prefix.data(), static_cast<int>(prefix.size()), wprefix.data(), len);
        }
    }
    for (int attempt = 0; attempt < 128; ++attempt) {
        std::wstring suffix(6, L'0');
        for (int i = 0; i < 6; ++i) {
            suffix[static_cast<std::size_t>(i)] = kChars[rng() % (sizeof(kChars) / sizeof(wchar_t) - 1)];
        }
        auto candidate = base / (wprefix + suffix);
        if (::CreateDirectoryW(candidate.wstring().c_str(), nullptr)) {
            std::string s = path_to_utf8(candidate);
            *out_path = cfire_owned_str_copy(s.data(), s.size());
            return CFIRE_OK;
        }
        DWORD err = ::GetLastError();
        if (err != ERROR_ALREADY_EXISTS) {
            int32_t code = classify_win32_error(err);
            set_fs_err(out_err, std::format("fs.mkdtemp failed: win32 error {}", err), code);
            return code;
        }
    }
    set_fs_err(out_err, "fs.mkdtemp failed after 128 attempts", kErrExists);
    return kErrExists;
#else
    auto tmpl = (base / (std::string(prefix) + "XXXXXX")).string();
    char* created = ::mkdtemp(tmpl.data());
    if (!created) {
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("fs.mkdtemp failed: {}", std::strerror(err_no)), code);
        return code;
    }
    *out_path = cfire_owned_str_copy(created, std::strlen(created));
    return CFIRE_OK;
#endif
}

cfire_status_t cfire_fs_copy_file(cfire_str_view from_path, cfire_str_view to_path, cfire_error* out_err) {
    auto from = make_path(from_path);
    auto to = make_path(to_path);
    std::error_code ec;
    std::filesystem::copy_file(resolve_path_cpp(from, false), resolve_path_cpp(to, true),
        std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        int32_t code = classify_error_code(ec);
        set_fs_err(out_err, std::format("copy_file failed from {} to {}: {}", path_to_utf8(from), path_to_utf8(to), ec.message()), code);
        return code;
    }
    return CFIRE_OK;
}

cfire_status_t cfire_fs_file_size(cfire_str_view path, uint64_t* out_size, cfire_error* out_err) {
    if (!out_size) return 1;
    *out_size = 0;
    auto p = make_path(path);
    std::error_code ec;
    auto sz = std::filesystem::file_size(resolve_path_cpp(p, false), ec);
    if (ec) {
        int32_t code = classify_error_code(ec);
        set_fs_err(out_err, std::format("file_size failed for {}: {}", path_to_utf8(p), ec.message()), code);
        return code;
    }
    *out_size = static_cast<std::uint64_t>(sz);
    return CFIRE_OK;
}

cfire_status_t cfire_fs_list_dir(
    cfire_str_view path,
    cfire_owned_str** out_items,
    size_t* out_count,
    cfire_error* out_err
) {
    if (!out_items || !out_count) return 1;
    *out_items = nullptr;
    *out_count = 0;
    auto p = make_path(path);
    std::error_code ec;
    std::vector<std::string> names;
    for (const auto& entry : std::filesystem::directory_iterator(resolve_path_cpp(p, false), ec)) {
        names.push_back(path_to_utf8(entry.path().filename()));
    }
    if (ec) {
        int32_t code = classify_error_code(ec);
        set_fs_err(out_err, std::format("list_dir failed for {}: {}", path_to_utf8(p), ec.message()), code);
        return code;
    }
    std::sort(names.begin(), names.end());
    if (!names.empty()) {
        cfire_owned_str* arr = static_cast<cfire_owned_str*>(cfire_alloc(names.size() * sizeof(cfire_owned_str), alignof(cfire_owned_str)));
        for (std::size_t i = 0; i < names.size(); ++i) {
            arr[i] = cfire_owned_str_copy(names[i].data(), names[i].size());
        }
        *out_items = arr;
        *out_count = names.size();
    }
    return CFIRE_OK;
}

void cfire_fs_str_list_free(cfire_owned_str* items, size_t count) {
    if (!items) return;
    for (std::size_t i = 0; i < count; ++i) {
        cfire_owned_str_free(&items[i]);
    }
    cfire_free(items, count * sizeof(cfire_owned_str), alignof(cfire_owned_str));
}

cfire_status_t cfire_fs_read_bytes(cfire_str_view path, cfire_owned_bytes* out_bytes, cfire_error* out_err) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, false);
    errno = 0;
    std::ifstream f(rp, std::ios::binary | std::ios::ate);
    if (!f.is_open()) {
        std::error_code ex_ec;
        bool ex = std::filesystem::exists(rp, ex_ec);
        int err_no = errno != 0 ? errno : (ex ? EACCES : ENOENT);
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("failed to open file: {}", path_to_utf8(p)), code);
        return code;
    }
    auto sz = static_cast<std::size_t>(f.tellg());
    f.seekg(0, std::ios::beg);
    cfire_owned_bytes buf = cfire_owned_bytes_alloc(sz);
    if (sz > 0 && !f.read(reinterpret_cast<char*>(buf.ptr), static_cast<std::streamsize>(sz))) {
        int err_no = errno;
        cfire_owned_bytes_free(&buf);
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("failed to read file: {}", path_to_utf8(p)), code);
        return code;
    }
    *out_bytes = buf;
    return CFIRE_OK;
}

cfire_status_t cfire_fs_read_text(cfire_str_view path, cfire_owned_str* out_str, cfire_error* out_err) {
    if (!out_str) return 1;
    *out_str = cfire_owned_str{nullptr, 0, 0};
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, false);
    errno = 0;
    std::ifstream f(rp, std::ios::in | std::ios::binary);
    if (!f.is_open()) {
        std::error_code ex_ec;
        bool ex = std::filesystem::exists(rp, ex_ec);
        int err_no = errno != 0 ? errno : (ex ? EACCES : ENOENT);
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("failed to open file: {}", path_to_utf8(p)), code);
        return code;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string text = ss.str();
    *out_str = cfire_owned_str_copy(text.data(), text.size());
    return CFIRE_OK;
}

cfire_status_t cfire_fs_write_bytes(cfire_str_view path, cfire_bytes_view data, cfire_error* out_err) {
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, true);
    errno = 0;
    std::ofstream f(rp, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) {
        int err_no = errno != 0 ? errno : EACCES;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("failed to open file for write: {}", path_to_utf8(p)), code);
        return code;
    }
    if (data.ptr && data.len > 0) {
        f.write(reinterpret_cast<const char*>(data.ptr), static_cast<std::streamsize>(data.len));
    }
    if (!f.good()) {
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("failed to write bytes to: {}", path_to_utf8(p)), code);
        return code;
    }
    return CFIRE_OK;
}

cfire_status_t cfire_fs_append_bytes(cfire_str_view path, cfire_bytes_view data, cfire_error* out_err) {
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, true);
    errno = 0;
    std::ofstream f(rp, std::ios::binary | std::ios::app);
    if (!f.is_open()) {
        int err_no = errno != 0 ? errno : EACCES;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("failed to open file for append: {}", path_to_utf8(p)), code);
        return code;
    }
    if (data.ptr && data.len > 0) {
        f.write(reinterpret_cast<const char*>(data.ptr), static_cast<std::streamsize>(data.len));
    }
    if (!f.good()) {
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("failed to append bytes to: {}", path_to_utf8(p)), code);
        return code;
    }
    return CFIRE_OK;
}

cfire_status_t cfire_fs_open(cfire_str_view path, int32_t mode, int32_t* out_fd, cfire_error* out_err) {
    if (!out_fd) return 1;
    *out_fd = -1;
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, mode != 0);
#if defined(_WIN32)
    int flags = _O_BINARY | _O_NOINHERIT;
    switch (mode) {
        case 0: flags |= _O_RDONLY; break;
        case 1: flags |= _O_RDWR | _O_CREAT | _O_TRUNC; break;
        case 2: flags |= _O_RDWR | _O_CREAT | _O_APPEND; break;
        case 3: flags |= _O_RDWR | _O_CREAT; break;
        default: flags |= _O_RDONLY; break;
    }
    int fd = ::_wopen(rp.wstring().c_str(), flags, 0666);
#else
    int flags = O_CLOEXEC;
    switch (mode) {
        case 0: flags |= O_RDONLY; break;
        case 1: flags |= O_RDWR | O_CREAT | O_TRUNC; break;
        case 2: flags |= O_RDWR | O_CREAT | O_APPEND; break;
        case 3: flags |= O_RDWR | O_CREAT; break;
        default: flags |= O_RDONLY; break;
    }
    int fd = ::open(rp.string().c_str(), flags, 0644);
#endif
    if (fd < 0) {
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("failed to open file {}: {}", path_to_utf8(p), std::strerror(err_no)), code);
        return code;
    }
    *out_fd = static_cast<int32_t>(fd);
    return CFIRE_OK;
}

cfire_status_t cfire_fs_create_new(cfire_str_view path, uint32_t mode, int32_t* out_fd, cfire_error* out_err) {
    if (!out_fd) return 1;
    *out_fd = -1;
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, true);
#if defined(_WIN32)
    DWORD attrs = ((mode & 0200U) != 0) ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_READONLY;
    HANDLE h = ::CreateFileW(
        rp.wstring().c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ,
        nullptr,
        CREATE_NEW,
        attrs,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        DWORD err = ::GetLastError();
        int32_t code = classify_win32_error(err);
        set_fs_err(out_err, std::format("create_new failed for {}: win32 error {}", path_to_utf8(p), err), code);
        return code;
    }
    int fd = ::_open_osfhandle(reinterpret_cast<std::intptr_t>(h), _O_RDWR | _O_BINARY);
    if (fd < 0) {
        int err_no = errno;
        ::CloseHandle(h);
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("create_new failed to wrap handle for {}: {}", path_to_utf8(p), std::strerror(err_no)), code);
        return code;
    }
    *out_fd = static_cast<int32_t>(fd);
    return CFIRE_OK;
#else
    int fd = ::open(rp.string().c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, static_cast<mode_t>(mode & 07777U));
    if (fd < 0) {
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("create_new failed for {}: {}", path_to_utf8(p), std::strerror(err_no)), code);
        return code;
    }
    (void)::fchmod(fd, static_cast<mode_t>(mode & 0777U));
    *out_fd = static_cast<int32_t>(fd);
    return CFIRE_OK;
#endif
}

cfire_status_t cfire_fs_write_atomic(cfire_str_view path, cfire_bytes_view data, cfire_error* out_err) {
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, true);
    std::error_code ec;
    if (rp.has_parent_path()) {
        std::filesystem::create_directories(rp.parent_path(), ec);
        if (ec) {
            int32_t code = classify_error_code(ec);
            set_fs_err(out_err, std::format("write_atomic mkdir failed for {}: {}", path_to_utf8(p), ec.message()), code);
            return code;
        }
    }
    static std::atomic<std::uint64_t> seq{0};
    const std::uint64_t id = seq.fetch_add(1, std::memory_order_relaxed);
    const std::uint64_t tick = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    auto tmp = rp;
    tmp += std::format(".cfire_tmp.{}.{}", tick, id);
    std::string tmp_s = path_to_utf8(tmp);
    int32_t fd = -1;
    cfire_status_t st = cfire_fs_create_new(cfire::abi::view(tmp_s), 0644, &fd, out_err);
    if (st != CFIRE_OK) return st;

    auto cleanup = [&]() {
        std::error_code rm_ec;
        std::filesystem::remove(tmp, rm_ec);
    };
    if (data.ptr && data.len > 0) {
        std::size_t written = 0;
        st = cfire_fs_fd_write_all(fd, data, &written, out_err);
        if (st != CFIRE_OK) {
            cfire_fs_fd_close(fd);
            cleanup();
            return st;
        }
    }
    st = cfire_fs_fd_sync(fd, out_err);
    cfire_fs_fd_close(fd);
    if (st != CFIRE_OK) {
        cleanup();
        return st;
    }
    std::string rp_s = path_to_utf8(rp);
    st = cfire_fs_rename(cfire::abi::view(tmp_s), cfire::abi::view(rp_s), out_err);
    if (st != CFIRE_OK) {
        cleanup();
        return st;
    }
    return CFIRE_OK;
}

cfire_status_t cfire_fs_stat(cfire_str_view path, cfire_fs_stat_info* out_info, cfire_error* out_err) {
    if (!out_info) return 1;
    *out_info = cfire_fs_stat_info{};
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, false);
#if defined(_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!::GetFileAttributesExW(rp.wstring().c_str(), GetFileExInfoStandard, &fad)) {
        DWORD err = ::GetLastError();
        int32_t code = classify_win32_error(err);
        set_fs_err(out_err, std::format("stat failed for {}: win32 error {}", path_to_utf8(p), err), code);
        return code;
    }
    std::error_code lsec;
    auto lstatus = std::filesystem::symlink_status(rp, lsec);
    const bool is_sym = !lsec && std::filesystem::is_symlink(lstatus);
    bool is_dir = (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    std::uint64_t sz = (static_cast<std::uint64_t>(fad.nFileSizeHigh) << 32) |
                        static_cast<std::uint64_t>(fad.nFileSizeLow);
    FILETIME ft = fad.ftLastWriteTime;
    DWORD attrs = fad.dwFileAttributes;
    if (is_sym) {
        HANDLE th = ::CreateFileW(
            rp.wstring().c_str(), 0,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (th != INVALID_HANDLE_VALUE) {
            BY_HANDLE_FILE_INFORMATION bhfi{};
            if (::GetFileInformationByHandle(th, &bhfi)) {
                is_dir = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                sz = (static_cast<std::uint64_t>(bhfi.nFileSizeHigh) << 32) |
                     static_cast<std::uint64_t>(bhfi.nFileSizeLow);
                ft = bhfi.ftLastWriteTime;
                attrs = bhfi.dwFileAttributes;
            }
            ::CloseHandle(th);
        }
    }
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    constexpr std::uint64_t kEpochDiff100Ns = 116444736000000000ULL;
    std::int64_t mtime_ms = (uli.QuadPart >= kEpochDiff100Ns)
        ? static_cast<std::int64_t>((uli.QuadPart - kEpochDiff100Ns) / 10000ULL)
        : -static_cast<std::int64_t>((kEpochDiff100Ns - uli.QuadPart) / 10000ULL);
    const bool readonly = (attrs & FILE_ATTRIBUTE_READONLY) != 0;
    std::uint32_t mode = is_dir ? (readonly ? 0555U : 0755U) : (readonly ? 0444U : 0644U);
    out_info->size = is_dir ? 0ULL : sz;
    out_info->mtime_ms = mtime_ms;
    out_info->mode = mode;
    out_info->is_dir = is_dir ? 1 : 0;
    out_info->is_symlink = is_sym ? 1 : 0;
    return CFIRE_OK;
#else
    struct stat lst{};
    if (::lstat(rp.string().c_str(), &lst) != 0) {
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("stat failed for {}: {}", path_to_utf8(p), std::strerror(err_no)), code);
        return code;
    }
    const bool is_sym = S_ISLNK(lst.st_mode);
    struct stat info_st = lst;
    if (is_sym) {
        struct stat tst{};
        if (::stat(rp.string().c_str(), &tst) == 0) info_st = tst;
    }
    out_info->size = static_cast<std::uint64_t>(info_st.st_size < 0 ? 0 : info_st.st_size);
    out_info->mtime_ms = stat_mtime_ms(info_st);
    out_info->mode = static_cast<std::uint32_t>(info_st.st_mode & 07777U);
    out_info->is_dir = S_ISDIR(info_st.st_mode) ? 1 : 0;
    out_info->is_symlink = is_sym ? 1 : 0;
    return CFIRE_OK;
#endif
}

cfire_status_t cfire_fs_realpath(cfire_str_view path, cfire_owned_str* out_path, cfire_error* out_err) {
    if (!out_path) return 1;
    *out_path = cfire_owned_str{nullptr, 0, 0};
    auto p = make_path(path);
    auto rp = resolve_path_cpp(p, false);
#if defined(_WIN32)
    HANDLE h = ::CreateFileW(
        rp.wstring().c_str(), 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD err = ::GetLastError();
        int32_t code = classify_win32_error(err);
        set_fs_err(out_err, std::format("realpath failed for {}: win32 error {}", path_to_utf8(p), err), code);
        return code;
    }
    DWORD needed = ::GetFinalPathNameByHandleW(h, nullptr, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    std::wstring wres;
    if (needed > 0) {
        wres.resize(static_cast<std::size_t>(needed));
        DWORD written = ::GetFinalPathNameByHandleW(h, wres.data(), needed, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        ::CloseHandle(h);
        if (written > 0 && written < needed) wres.resize(static_cast<std::size_t>(written));
        else wres.clear();
    } else {
        ::CloseHandle(h);
    }
    if (!wres.empty()) {
        if (wres.starts_with(L"\\\\?\\UNC\\")) wres = L"\\\\" + wres.substr(8);
        else if (wres.starts_with(L"\\\\?\\")) wres = wres.substr(4);
        std::string s = path_to_utf8(std::filesystem::path(wres));
        *out_path = cfire_owned_str_copy(s.data(), s.size());
        return CFIRE_OK;
    }
    wchar_t* full = ::_wfullpath(nullptr, rp.wstring().c_str(), 0);
    if (!full) {
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("realpath failed for {}: {}", path_to_utf8(p), std::strerror(err_no)), code);
        return code;
    }
    std::wstring fallback_w(full);
    std::free(full);
    std::string s = path_to_utf8(std::filesystem::path(fallback_w));
    *out_path = cfire_owned_str_copy(s.data(), s.size());
    return CFIRE_OK;
#else
    char* resolved = ::realpath(rp.string().c_str(), nullptr);
    if (!resolved) {
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("realpath failed for {}: {}", path_to_utf8(p), std::strerror(err_no)), code);
        return code;
    }
    *out_path = cfire_owned_str_copy(resolved, std::strlen(resolved));
    std::free(resolved);
    return CFIRE_OK;
#endif
}

void cfire_fs_fd_close(int32_t fd) {
    (void)cfire::detail::fd_close(fd);
}

int32_t cfire_fs_fd_is_tty(int32_t fd) {
    return cfire::detail::fd_is_tty(fd) ? 1 : 0;
}

int32_t cfire_fs_fd_poll(int32_t fd, int64_t timeout_ms) {
    return cfire::detail::fd_poll(fd, timeout_ms) ? 1 : 0;
}

int32_t cfire_fs_fd_is_seekable(int32_t fd) {
    if (fd < 0) return 0;
#if defined(_WIN32)
    return ::_lseeki64(fd, 0, SEEK_CUR) >= 0 ? 1 : 0;
#else
    return ::lseek(fd, 0, SEEK_CUR) >= 0 ? 1 : 0;
#endif
}

cfire_status_t cfire_fs_fd_read(int32_t fd, uint8_t* dst, size_t cap, size_t* out_read, cfire_error* out_err) {
    if (!out_read) return 1;
    *out_read = 0;
    if (fd < 0) {
        set_fs_err(out_err, "file is not open");
        return 1;
    }
    auto res = cfire::detail::fd_read(fd, std::span<std::uint8_t>(dst, cap));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() ? res.error().code() : 1;
    }
    *out_read = *res;
    return CFIRE_OK;
}

cfire_status_t cfire_fs_fd_read_exact(int32_t fd, size_t n, cfire_owned_bytes* out_bytes, cfire_error* out_err) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};
    if (fd < 0) {
        set_fs_err(out_err, "file is not open");
        return 1;
    }
    auto res = cfire::detail::fd_read_exact(fd, n);
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() ? res.error().code() : 1;
    }
    *out_bytes = cfire_owned_bytes_copy(res->data(), res->size());
    return CFIRE_OK;
}

cfire_status_t cfire_fs_fd_read_all_bounded(int32_t fd, size_t max_bytes, cfire_owned_bytes* out_bytes, cfire_error* out_err) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};
    if (fd < 0) {
        set_fs_err(out_err, "file is not open");
        return 1;
    }
    if (max_bytes == 0) return CFIRE_OK;
    if (max_bytes < (64ULL * 1024ULL * 1024ULL) && !cfire_fs_fd_is_seekable(fd)) {
        std::vector<std::uint8_t> buf(max_bytes);
        auto n = cfire::detail::fd_read(fd, std::span<std::uint8_t>(buf));
        if (!n) {
            cfire::abi::set_err(out_err, n.error());
            return n.error().code() ? n.error().code() : 1;
        }
        *out_bytes = cfire_owned_bytes_copy(buf.data(), *n);
        return CFIRE_OK;
    }
    auto res = cfire::detail::fd_read_all_bounded(fd, max_bytes);
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() ? res.error().code() : 1;
    }
    *out_bytes = cfire_owned_bytes_copy(res->data(), res->size());
    return CFIRE_OK;
}

cfire_status_t cfire_fs_fd_read_until(int32_t fd, uint8_t delim, size_t max_bytes, cfire_owned_bytes* out_bytes, cfire_error* out_err) {
    if (!out_bytes) return 1;
    *out_bytes = cfire_owned_bytes{nullptr, 0, 0};
    if (fd < 0) {
        set_fs_err(out_err, "file is not open");
        return 1;
    }
    auto res = cfire::detail::fd_read_until(fd, delim, max_bytes);
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() ? res.error().code() : 1;
    }
    *out_bytes = cfire_owned_bytes_copy(res->data(), res->size());
    return CFIRE_OK;
}

int32_t cfire_fs_fd_read_line(int32_t fd, size_t max_bytes, cfire_owned_str* out_line) {
    if (!out_line) return 0;
    *out_line = cfire_owned_str{nullptr, 0, 0};
    if (fd < 0) return 0;
    auto line = cfire::detail::fd_read_line(fd, max_bytes);
    if (!line) return 0;
    *out_line = cfire_owned_str_copy(line->data(), line->size());
    return 1;
}

cfire_status_t cfire_fs_fd_write_all(int32_t fd, cfire_bytes_view data, size_t* out_written, cfire_error* out_err) {
    if (!out_written) return 1;
    *out_written = 0;
    if (fd < 0) {
        set_fs_err(out_err, "file is not open");
        return 1;
    }
    auto res = cfire::detail::fd_write_all(fd, std::span<const std::uint8_t>(data.ptr, data.len));
    if (!res) {
        cfire::abi::set_err(out_err, res.error());
        return res.error().code() ? res.error().code() : 1;
    }
    *out_written = *res;
    return CFIRE_OK;
}

cfire_status_t cfire_fs_fd_seek(int32_t fd, int64_t offset, int32_t whence, int64_t* out_pos, cfire_error* out_err) {
    if (!out_pos) return 1;
    *out_pos = -1;
    if (fd < 0) {
        set_fs_err(out_err, "file is not open");
        return 1;
    }
    int origin = SEEK_SET;
    if (whence == 1) origin = SEEK_CUR;
    else if (whence == 2) origin = SEEK_END;
#if defined(_WIN32)
    auto pos = ::_lseeki64(fd, offset, origin);
#else
    auto pos = ::lseek(fd, static_cast<off_t>(offset), origin);
#endif
    if (pos < 0) {
        set_fs_err(out_err, "file seek error");
        return 1;
    }
    *out_pos = static_cast<std::int64_t>(pos);
    return CFIRE_OK;
}

cfire_status_t cfire_fs_fd_flush(int32_t fd, cfire_error* out_err) {
    if (fd < 0) {
        set_fs_err(out_err, "file is not open");
        return 1;
    }
    if (fd == 1) {
        if (std::fflush(stdout) != 0) {
            int err_no = errno;
            int32_t code = classify_errno(err_no);
            set_fs_err(out_err, "stdout flush failed", code);
            return code;
        }
    } else if (fd == 2) {
        if (std::fflush(stderr) != 0) {
            int err_no = errno;
            int32_t code = classify_errno(err_no);
            set_fs_err(out_err, "stderr flush failed", code);
            return code;
        }
    }
    return CFIRE_OK;
}

cfire_status_t cfire_fs_fd_sync(int32_t fd, cfire_error* out_err) {
    if (fd < 0) {
        set_fs_err(out_err, "file is not open");
        return 1;
    }
#if defined(_WIN32)
    std::intptr_t h = ::_get_osfhandle(fd);
    if (h == -1 || h == -2) {
        set_fs_err(out_err, "file sync failed: invalid OS handle");
        return 1;
    }
    if (!::FlushFileBuffers(reinterpret_cast<HANDLE>(h))) {
        DWORD err = ::GetLastError();
        int32_t code = classify_win32_error(err);
        set_fs_err(out_err, std::format("file sync failed: win32 error {}", err), code);
        return code;
    }
    return CFIRE_OK;
#else
#if defined(__APPLE__) && defined(F_FULLFSYNC)
    if (::fcntl(fd, F_FULLFSYNC) == 0) {
        return CFIRE_OK;
    }
#endif
    while (::fsync(fd) != 0) {
        if (errno == EINTR) continue;
        int err_no = errno;
        int32_t code = classify_errno(err_no);
        set_fs_err(out_err, std::format("file sync failed: {}", std::strerror(err_no)), code);
        return code;
    }
    return CFIRE_OK;
#endif
}

} // extern "C"
