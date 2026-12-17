#pragma once
// runtime/core/fs.hpp — Thin C++23 Wrapper for core:fs (libcfire_fs.a)

#include "../cfire_prelude.hpp"
#include "../detail/cfire_fs_path.hpp"
#include "../abi/cfire_fs_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <cerrno>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cfire::fs {

inline constexpr std::int32_t ERR_EXISTS = 17;
inline constexpr std::int32_t ERR_NOT_FOUND = 2;
inline constexpr std::int32_t ERR_PERMISSION = 13;

struct FileInfo {
    std::uint64_t size = 0;
    std::int64_t mtime_ms = 0;
    std::uint32_t mode = 0;
    bool is_dir = false;
    bool is_symlink = false;

    friend constexpr auto operator==(const FileInfo&, const FileInfo&) noexcept -> bool = default;
};

namespace detail {

[[nodiscard]] inline auto path_to_utf8(const std::filesystem::path& p) -> std::string {
#if defined(_WIN32)
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
#else
    return p.string();
#endif
}

[[nodiscard]] inline auto classify_errno(int e) noexcept -> int {
    if (e == EEXIST) return ERR_EXISTS;
    if (e == ENOENT || e == ENOTDIR) return ERR_NOT_FOUND;
    if (e == EACCES || e == EPERM) return ERR_PERMISSION;
    return e;
}

[[nodiscard]] inline auto classify_win32_error(std::uint32_t err) noexcept -> int {
    // Win32 constants without pulling <windows.h> into fs.hpp:
    // ERROR_FILE_EXISTS=80, ERROR_ALREADY_EXISTS=183, ERROR_FILE_NOT_FOUND=2, ERROR_PATH_NOT_FOUND=3,
    // ERROR_BAD_NETPATH=53, ERROR_ACCESS_DENIED=5, ERROR_SHARING_VIOLATION=32, ERROR_PRIVILEGE_NOT_HELD=1314
    if (err == 80 || err == 183) return ERR_EXISTS;
    if (err == 2 || err == 3 || err == 53) return ERR_NOT_FOUND;
    if (err == 5 || err == 32 || err == 1314) return ERR_PERMISSION;
    return static_cast<int>(err);
}

[[nodiscard]] inline auto resolve_path(const std::filesystem::path& p, bool for_write = false) noexcept -> std::filesystem::path {
#if CFIRE_TARGET_IOS
    std::string raw = path_to_utf8(p);
    cfire_owned_str s = cfire_fs_resolve_path(cfire::abi::view(raw), for_write ? 1 : 0);
    std::string out = cfire::abi::take_str(s);
    return std::filesystem::path(out);
#else
    (void)for_write;
    return p;
#endif
}

} // namespace detail

[[nodiscard]] inline auto exists(const std::filesystem::path& p) noexcept -> bool {
    std::string ps = detail::path_to_utf8(p);
    return cfire_fs_exists(cfire::abi::view(ps)) != 0;
}

[[nodiscard]] inline auto is_dir(const std::filesystem::path& p) noexcept -> bool {
    std::string ps = detail::path_to_utf8(p);
    return cfire_fs_is_dir(cfire::abi::view(ps)) != 0;
}

[[nodiscard]] inline auto is_file(const std::filesystem::path& p) noexcept -> bool {
    std::string ps = detail::path_to_utf8(p);
    return cfire_fs_is_file(cfire::abi::view(ps)) != 0;
}

[[nodiscard]] inline auto mkdir_all(const std::filesystem::path& p) -> std::expected<void, cfire::Error> {
    std::string ps = detail::path_to_utf8(p);
    cfire_error err{};
    if (cfire_fs_mkdir_all(cfire::abi::view(ps), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto remove(const std::filesystem::path& p) -> std::expected<void, cfire::Error> {
    std::string ps = detail::path_to_utf8(p);
    cfire_error err{};
    if (cfire_fs_remove(cfire::abi::view(ps), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto remove_all(const std::filesystem::path& p) -> std::expected<void, cfire::Error> {
    return cfire::fs::remove(p);
}

[[nodiscard]] inline auto rename(const std::filesystem::path& from, const std::filesystem::path& to)
    -> std::expected<void, cfire::Error>
{
    std::string fs = detail::path_to_utf8(from);
    std::string ts = detail::path_to_utf8(to);
    cfire_error err{};
    if (cfire_fs_rename(cfire::abi::view(fs), cfire::abi::view(ts), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto mkdtemp(std::string_view prefix = "cfire-") -> std::expected<std::string, cfire::Error> {
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_fs_mkdtemp(cfire::abi::view(prefix), &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto copy_file(const std::filesystem::path& from, const std::filesystem::path& to)
    -> std::expected<void, cfire::Error>
{
    std::string fs = detail::path_to_utf8(from);
    std::string ts = detail::path_to_utf8(to);
    cfire_error err{};
    if (cfire_fs_copy_file(cfire::abi::view(fs), cfire::abi::view(ts), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto file_size(const std::filesystem::path& p) -> std::expected<std::uint64_t, cfire::Error> {
    std::string ps = detail::path_to_utf8(p);
    std::uint64_t sz = 0;
    cfire_error err{};
    if (cfire_fs_file_size(cfire::abi::view(ps), &sz, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return sz;
}

[[nodiscard]] inline auto list_dir(const std::filesystem::path& p)
    -> std::expected<std::vector<std::string>, cfire::Error>
{
    std::string ps = detail::path_to_utf8(p);
    cfire_owned_str* items = nullptr;
    size_t count = 0;
    cfire_error err{};
    if (cfire_fs_list_dir(cfire::abi::view(ps), &items, &count, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    std::vector<std::string> names;
    names.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        if (items[i].ptr && items[i].len > 0) {
            names.emplace_back(items[i].ptr, items[i].len);
        } else {
            names.emplace_back();
        }
    }
    cfire_fs_str_list_free(items, count);
    return names;
}

[[nodiscard]] inline auto read_bytes(const std::filesystem::path& p)
    -> std::expected<std::vector<std::uint8_t>, cfire::Error>
{
    std::string ps = detail::path_to_utf8(p);
    cfire_owned_bytes out{};
    cfire_error err{};
    if (cfire_fs_read_bytes(cfire::abi::view(ps), &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_bytes(out);
}

[[nodiscard]] inline auto read_text(const std::filesystem::path& p)
    -> std::expected<std::string, cfire::Error>
{
    std::string ps = detail::path_to_utf8(p);
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_fs_read_text(cfire::abi::view(ps), &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto write_bytes(
    const std::filesystem::path& p,
    std::span<const std::uint8_t> data
) -> std::expected<void, cfire::Error> {
    std::string ps = detail::path_to_utf8(p);
    cfire_error err{};
    if (cfire_fs_write_bytes(cfire::abi::view(ps), cfire::abi::bytes_view(data), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto write_text(
    const std::filesystem::path& p,
    std::string_view text
) -> std::expected<void, cfire::Error> {
    return write_bytes(p, to_bytes(text));
}

[[nodiscard]] inline auto append_bytes(
    const std::filesystem::path& p,
    std::span<const std::uint8_t> data
) -> std::expected<void, cfire::Error> {
    std::string ps = detail::path_to_utf8(p);
    cfire_error err{};
    if (cfire_fs_append_bytes(cfire::abi::view(ps), cfire::abi::bytes_view(data), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto append_text(
    const std::filesystem::path& p,
    std::string_view text
) -> std::expected<void, cfire::Error> {
    return append_bytes(p, to_bytes(text));
}

enum class OpenMode : int {
    Read = 0,
    Write = 1,
    Append = 2,
    ReadWrite = 3,
};

enum class SeekWhence : int {
    Start = 0,
    Current = 1,
    End = 2,
};

class File {
public:
    File() noexcept = default;
    explicit File(int fd, bool owned = true) noexcept : fd_(fd), owned_(owned) {}
    ~File() { close(); }

    File(const File&) = delete;
    auto operator=(const File&) -> File& = delete;

    File(File&& other) noexcept
        : fd_(std::exchange(other.fd_, -1)),
          owned_(std::exchange(other.owned_, false)) {}

    auto operator=(File&& other) noexcept -> File& {
        if (this != &other) {
            close();
            fd_ = std::exchange(other.fd_, -1);
            owned_ = std::exchange(other.owned_, false);
        }
        return *this;
    }

    [[nodiscard]] auto is_open() const noexcept -> bool { return fd_ >= 0; }
    [[nodiscard]] auto fd() const noexcept -> std::int32_t { return static_cast<std::int32_t>(fd_); }
    [[nodiscard]] auto release_fd() noexcept -> int {
        owned_ = false;
        return std::exchange(fd_, -1);
    }
    [[nodiscard]] auto is_tty() const noexcept -> bool { return cfire_fs_fd_is_tty(fd_) != 0; }
    [[nodiscard]] auto poll(std::int64_t timeout_ms = 0) const noexcept -> bool {
        return cfire_fs_fd_poll(fd_, timeout_ms) != 0;
    }

    void close() noexcept {
        if (fd_ >= 0) {
            int f = std::exchange(fd_, -1);
            bool own = std::exchange(owned_, false);
            if (own) cfire_fs_fd_close(f);
        }
    }

    [[nodiscard]] auto read_into(std::span<std::uint8_t> buf) -> std::expected<std::size_t, cfire::Error> {
        size_t n = 0;
        cfire_error err{};
        if (cfire_fs_fd_read(fd_, buf.data(), buf.size(), &n, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return n;
    }

    [[nodiscard]] auto read_exact(std::size_t n) -> std::expected<std::vector<std::uint8_t>, cfire::Error> {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (cfire_fs_fd_read_exact(fd_, n, &out, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return cfire::abi::take_bytes(out);
    }

    [[nodiscard]] auto read_bytes(std::size_t max_bytes = 64ULL * 1024ULL * 1024ULL)
        -> std::expected<std::vector<std::uint8_t>, cfire::Error>
    {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (cfire_fs_fd_read_all_bounded(fd_, max_bytes, &out, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return cfire::abi::take_bytes(out);
    }

    [[nodiscard]] auto read_text(std::size_t max_bytes = 64ULL * 1024ULL * 1024ULL)
        -> std::expected<std::string, cfire::Error>
    {
        auto b = read_bytes(max_bytes);
        if (!b) return std::unexpected(b.error());
        return std::string(reinterpret_cast<const char*>(b->data()), b->size());
    }

    [[nodiscard]] auto read_bytes_until(std::uint8_t delim, std::size_t max_bytes = 65536)
        -> std::expected<std::vector<std::uint8_t>, cfire::Error>
    {
        cfire_owned_bytes out{};
        cfire_error err{};
        if (cfire_fs_fd_read_until(fd_, delim, max_bytes, &out, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return cfire::abi::take_bytes(out);
    }

    [[nodiscard]] auto read_text_until(std::string_view delim, std::size_t max_bytes = 65536)
        -> std::expected<std::string, cfire::Error>
    {
        if (fd_ < 0) return cfire::make_error("file is not open");
        if (delim.empty()) return cfire::make_error("read_text_until requires non-empty delimiter");
        std::string out;
        std::uint8_t ch{0};
        while (out.size() < max_bytes) {
            auto n = read_into(std::span<std::uint8_t>(&ch, 1));
            if (!n) return std::unexpected(n.error());
            if (*n == 0) break;
            out.push_back(static_cast<char>(ch));
            if (out.ends_with(delim)) break;
        }
        return out;
    }

    [[nodiscard]] auto read_line(std::size_t max_bytes = 65536) -> std::optional<std::string> {
        cfire_owned_str out{};
        if (cfire_fs_fd_read_line(fd_, max_bytes, &out) == 0) {
            return std::nullopt;
        }
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto read_lines() -> std::expected<std::vector<std::string>, cfire::Error> {
        if (fd_ < 0) return cfire::make_error("file is not open");
        std::vector<std::string> lines;
        while (auto line = read_line()) {
            lines.push_back(std::move(*line));
        }
        return lines;
    }

    [[nodiscard]] auto write_bytes(std::span<const std::uint8_t> data) -> std::expected<std::size_t, cfire::Error> {
        size_t written = 0;
        cfire_error err{};
        if (cfire_fs_fd_write_all(fd_, cfire::abi::bytes_view(data), &written, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return written;
    }

    [[nodiscard]] auto write_text(std::string_view s) -> std::expected<std::size_t, cfire::Error> {
        return write_bytes(cfire::as_u8(std::span(s.data(), s.size())));
    }

    [[nodiscard]] auto seek(std::int64_t offset, SeekWhence whence = SeekWhence::Start)
        -> std::expected<std::int64_t, cfire::Error>
    {
        std::int64_t pos = -1;
        cfire_error err{};
        if (cfire_fs_fd_seek(fd_, offset, static_cast<int32_t>(whence), &pos, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return pos;
    }

    [[nodiscard]] auto tell() -> std::expected<std::int64_t, cfire::Error> {
        return seek(0, SeekWhence::Current);
    }

    [[nodiscard]] auto flush() -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (cfire_fs_fd_flush(fd_, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return {};
    }

    [[nodiscard]] auto sync() -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (cfire_fs_fd_sync(fd_, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return {};
    }

private:
    int fd_ = -1;
    bool owned_ = true;
};

[[nodiscard]] inline auto open(const std::filesystem::path& p, OpenMode mode = OpenMode::Read)
    -> std::expected<File, cfire::Error>
{
    std::string ps = detail::path_to_utf8(p);
    int32_t fd = -1;
    cfire_error err{};
    if (cfire_fs_open(cfire::abi::view(ps), static_cast<int32_t>(mode), &fd, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return File(fd, true);
}

[[nodiscard]] inline auto create_new(const std::filesystem::path& p, std::uint32_t mode = 0600)
    -> std::expected<File, cfire::Error>
{
    std::string ps = detail::path_to_utf8(p);
    int32_t fd = -1;
    cfire_error err{};
    if (cfire_fs_create_new(cfire::abi::view(ps), mode, &fd, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return File(fd, true);
}

[[nodiscard]] inline auto write_atomic(
    const std::filesystem::path& p,
    std::span<const std::uint8_t> data
) -> std::expected<void, cfire::Error> {
    std::string ps = detail::path_to_utf8(p);
    cfire_error err{};
    if (cfire_fs_write_atomic(cfire::abi::view(ps), cfire::abi::bytes_view(data), &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return {};
}

[[nodiscard]] inline auto write_text_atomic(
    const std::filesystem::path& p,
    std::string_view text
) -> std::expected<void, cfire::Error> {
    return write_atomic(p, to_bytes(text));
}

[[nodiscard]] inline auto stat(const std::filesystem::path& p)
    -> std::expected<FileInfo, cfire::Error>
{
    std::string ps = detail::path_to_utf8(p);
    cfire_fs_stat_info info{};
    cfire_error err{};
    if (cfire_fs_stat(cfire::abi::view(ps), &info, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    FileInfo out;
    out.size = info.size;
    out.mtime_ms = info.mtime_ms;
    out.mode = info.mode;
    out.is_dir = info.is_dir != 0;
    out.is_symlink = info.is_symlink != 0;
    return out;
}

[[nodiscard]] inline auto realpath(const std::filesystem::path& p)
    -> std::expected<std::string, cfire::Error>
{
    std::string ps = detail::path_to_utf8(p);
    cfire_owned_str out{};
    cfire_error err{};
    if (cfire_fs_realpath(cfire::abi::view(ps), &out, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return cfire::abi::take_str(out);
}

[[nodiscard]] inline auto dirname(std::string_view p) -> std::string {
    std::filesystem::path fp{p};
    return fp.parent_path().string();
}

[[nodiscard]] inline auto basename(std::string_view p) -> std::string {
    std::filesystem::path fp{p};
    return fp.filename().string();
}

[[nodiscard]] inline auto extension(std::string_view p) -> std::string {
    std::filesystem::path fp{p};
    return fp.extension().string();
}

[[nodiscard]] inline auto with_ext(std::string_view p, std::string_view ext) -> std::string {
    return cfire::path_with_ext(std::filesystem::path{p}, ext).string();
}

} // namespace cfire::fs
