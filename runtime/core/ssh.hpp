#pragma once
// runtime/core/ssh.hpp — Thin C++23 Wrapper for ext:net/ssh (libcfire_ssh.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_ssh_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <atomic>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cfire::ssh {

struct ExecResult {
    std::int32_t exit_code = 0;
    std::string stdout_cf_{};
    std::string stderr_cf_{};
};

struct SftpEntry {
    std::string name{};
    std::uint64_t size = 0;
    bool is_dir = false;
    std::uint32_t permissions = 0644;
};

namespace detail {

struct MockFlagProxy {
    void store(bool v, std::memory_order = std::memory_order_seq_cst) const noexcept {
        cfire_ssh_set_mock_enabled(v);
    }
    [[nodiscard]] auto load(std::memory_order = std::memory_order_seq_cst) const noexcept -> bool {
        return cfire_ssh_get_mock_enabled();
    }
};

inline auto mock_enabled_flag() noexcept -> MockFlagProxy {
    return MockFlagProxy{};
}

[[nodiscard]] inline auto is_mock_mode() noexcept -> bool {
    return cfire_ssh_is_mock_mode();
}

inline auto take_abi_error(cfire_error& err) -> cfire::Error {
    std::string msg = cfire::abi::take_str(err.message);
    cfire_error_free(&err);
    return Error(std::move(msg));
}

} // namespace detail

inline void enable_mock_server(bool enabled = true) {
    cfire_ssh_set_mock_enabled(enabled);
}

class Channel {
public:
    Channel() = default;
    explicit Channel(cfire_ssh_channel_t owned) noexcept : ch_(owned) {}
    ~Channel() {
        if (ch_) cfire_ssh_channel_release(ch_);
    }
    Channel(const Channel& o) noexcept : ch_(o.ch_) {
        if (ch_) cfire_ssh_channel_retain(ch_);
    }
    auto operator=(const Channel& o) noexcept -> Channel& {
        if (this != &o) {
            if (o.ch_) cfire_ssh_channel_retain(o.ch_);
            if (ch_) cfire_ssh_channel_release(ch_);
            ch_ = o.ch_;
        }
        return *this;
    }
    Channel(Channel&& o) noexcept : ch_(std::exchange(o.ch_, nullptr)) {}
    auto operator=(Channel&& o) noexcept -> Channel& {
        if (this != &o) {
            if (ch_) cfire_ssh_channel_release(ch_);
            ch_ = std::exchange(o.ch_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto read_text(std::size_t max_bytes = 4096) -> std::expected<std::string, Error> {
        cfire_owned_str out{};
        cfire_error err{};
        if (cfire_ssh_channel_read_text(ch_, max_bytes, &out, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto read_bytes(std::size_t max_bytes = 4096) -> std::expected<std::vector<std::uint8_t>, Error> {
        auto s = read_text(max_bytes);
        if (!s) return std::unexpected(s.error());
        auto sp = cfire::to_bytes(*s);
        return std::vector<std::uint8_t>(sp.begin(), sp.end());
    }

    [[nodiscard]] auto write_text(std::string_view data) -> std::expected<std::size_t, Error> {
        std::size_t written = 0;
        cfire_error err{};
        cfire_bytes_view bv{reinterpret_cast<const std::uint8_t*>(data.data()), data.size()};
        if (cfire_ssh_channel_write_text(ch_, bv, &written, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return written;
    }

    [[nodiscard]] auto write_bytes(std::span<const std::uint8_t> data) -> std::expected<std::size_t, Error> {
        std::size_t written = 0;
        cfire_error err{};
        if (cfire_ssh_channel_write_text(ch_, cfire::abi::bytes_view(data), &written, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return written;
    }

    [[nodiscard]] auto resize_pty(std::int32_t cols, std::int32_t rows) -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_channel_resize_pty(ch_, cols, rows, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto is_eof() const -> bool {
        return cfire_ssh_channel_is_eof(ch_);
    }

    void close() {
        cfire_ssh_channel_close(ch_);
    }

private:
    cfire_ssh_channel_t ch_ = nullptr;
};

class Session {
public:
    Session() = default;
    explicit Session(cfire_ssh_session_t owned) noexcept : sess_(owned) {}
    ~Session() {
        if (sess_) cfire_ssh_session_release(sess_);
    }
    Session(const Session& o) noexcept : sess_(o.sess_) {
        if (sess_) cfire_ssh_session_retain(sess_);
    }
    auto operator=(const Session& o) noexcept -> Session& {
        if (this != &o) {
            if (o.sess_) cfire_ssh_session_retain(o.sess_);
            if (sess_) cfire_ssh_session_release(sess_);
            sess_ = o.sess_;
        }
        return *this;
    }
    Session(Session&& o) noexcept : sess_(std::exchange(o.sess_, nullptr)) {}
    auto operator=(Session&& o) noexcept -> Session& {
        if (this != &o) {
            if (sess_) cfire_ssh_session_release(sess_);
            sess_ = std::exchange(o.sess_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] auto is_connected() const -> bool {
        return cfire_ssh_session_is_connected(sess_);
    }

    [[nodiscard]] auto host_key_fingerprint() const -> std::string {
        return cfire::abi::take_str(cfire_ssh_session_host_fingerprint(sess_));
    }

    [[nodiscard]] auto is_known_host() const -> bool {
        return cfire_ssh_session_is_known_host(sess_);
    }

    [[nodiscard]] auto write_known_host() -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_session_write_known_host(sess_, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto auth_publickey_mem(std::string_view private_key_pem, std::string_view passphrase = "") -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_session_auth_publickey_mem(
                sess_, cfire::abi::view(private_key_pem), cfire::abi::view(passphrase), &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto auth_publickey_file(std::string_view private_key_path, std::string_view passphrase = "") -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_session_auth_publickey_file(
                sess_, cfire::abi::view(private_key_path), cfire::abi::view(passphrase), &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto auth_password(std::string_view password) -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_session_auth_password(sess_, cfire::abi::view(password), &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto auth_agent() -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_session_auth_agent(sess_, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto exec(std::string_view command) -> std::expected<ExecResult, Error> {
        int32_t exit_code = 0;
        cfire_owned_str out_s{};
        cfire_owned_str err_s{};
        cfire_error err{};
        if (cfire_ssh_session_exec(sess_, cfire::abi::view(command), &exit_code, &out_s, &err_s, &err) != CFIRE_OK) {
            cfire_owned_str_free(&out_s);
            cfire_owned_str_free(&err_s);
            return std::unexpected(detail::take_abi_error(err));
        }
        ExecResult res;
        res.exit_code = exit_code;
        res.stdout_cf_ = cfire::abi::take_str(out_s);
        res.stderr_cf_ = cfire::abi::take_str(err_s);
        return res;
    }

    [[nodiscard]] auto open_pty(
        std::string_view term = "xterm-256color",
        std::int32_t cols = 80,
        std::int32_t rows = 24
    ) -> std::expected<Channel, Error> {
        cfire_ssh_channel_t ch = nullptr;
        cfire_error err{};
        if (cfire_ssh_session_open_pty(sess_, cfire::abi::view(term), cols, rows, &ch, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return Channel(ch);
    }

    [[nodiscard]] auto open_forward(
        std::string_view remote_host,
        std::uint16_t remote_port,
        std::string_view source_host = "127.0.0.1",
        std::uint16_t local_port = 0
    ) -> std::expected<Channel, Error> {
        cfire_ssh_channel_t ch = nullptr;
        cfire_error err{};
        if (cfire_ssh_session_open_forward(
                sess_, cfire::abi::view(remote_host), remote_port, cfire::abi::view(source_host), local_port, &ch, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return Channel(ch);
    }

    [[nodiscard]] auto sftp_write_text(std::string_view remote_path, std::string_view data, std::uint32_t mode = 0644) -> std::expected<void, Error> {
        cfire_error err{};
        cfire_bytes_view bv{reinterpret_cast<const std::uint8_t*>(data.data()), data.size()};
        if (cfire_ssh_session_sftp_write(sess_, cfire::abi::view(remote_path), bv, mode, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto sftp_write_bytes(std::string_view remote_path, std::span<const std::uint8_t> data, std::uint32_t mode = 0644) -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_session_sftp_write(sess_, cfire::abi::view(remote_path), cfire::abi::bytes_view(data), mode, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto sftp_read_text(std::string_view remote_path) -> std::expected<std::string, Error> {
        cfire_owned_str out{};
        cfire_error err{};
        if (cfire_ssh_session_sftp_read(sess_, cfire::abi::view(remote_path), &out, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return cfire::abi::take_str(out);
    }

    [[nodiscard]] auto sftp_read_bytes(std::string_view remote_path) -> std::expected<std::vector<std::uint8_t>, Error> {
        auto s = sftp_read_text(remote_path);
        if (!s) return std::unexpected(s.error());
        auto sp = cfire::to_bytes(*s);
        return std::vector<std::uint8_t>(sp.begin(), sp.end());
    }

    [[nodiscard]] auto sftp_list_dir(std::string_view remote_path) -> std::expected<std::vector<SftpEntry>, Error> {
        cfire_owned_bytes packed{};
        cfire_error err{};
        if (cfire_ssh_session_sftp_list_dir_packed(sess_, cfire::abi::view(remote_path), &packed, &err) != CFIRE_OK) {
            cfire_owned_bytes_free(&packed);
            return std::unexpected(detail::take_abi_error(err));
        }
        auto bytes = cfire::abi::take_bytes(packed);
        std::vector<SftpEntry> entries;
        if (bytes.size() < 4) return entries;
        std::size_t off = 0;
        auto read_u32 = [&]() -> std::uint32_t {
            if (off + 4 > bytes.size()) return 0;
            std::uint32_t v = static_cast<std::uint32_t>(bytes[off]) |
                              (static_cast<std::uint32_t>(bytes[off + 1]) << 8) |
                              (static_cast<std::uint32_t>(bytes[off + 2]) << 16) |
                              (static_cast<std::uint32_t>(bytes[off + 3]) << 24);
            off += 4;
            return v;
        };
        auto read_u64 = [&]() -> std::uint64_t {
            if (off + 8 > bytes.size()) return 0;
            std::uint64_t v = 0;
            for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(bytes[off + i]) << (i * 8);
            off += 8;
            return v;
        };
        std::uint32_t count = read_u32();
        entries.reserve(count);
        for (std::uint32_t i = 0; i < count && off < bytes.size(); ++i) {
            std::uint32_t nlen = read_u32();
            if (off + nlen + 13 > bytes.size()) break;
            std::string name(reinterpret_cast<const char*>(bytes.data() + off), nlen);
            off += nlen;
            std::uint64_t sz = read_u64();
            bool is_dir = bytes[off++] != 0;
            std::uint32_t perm = read_u32();
            entries.push_back(SftpEntry{std::move(name), sz, is_dir, perm});
        }
        return entries;
    }

    [[nodiscard]] auto sftp_mkdir(std::string_view remote_path, std::uint32_t mode = 0755) -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_session_sftp_mkdir(sess_, cfire::abi::view(remote_path), mode, &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    [[nodiscard]] auto sftp_remove(std::string_view remote_path) -> std::expected<void, Error> {
        cfire_error err{};
        if (cfire_ssh_session_sftp_remove(sess_, cfire::abi::view(remote_path), &err) != CFIRE_OK) {
            return std::unexpected(detail::take_abi_error(err));
        }
        return {};
    }

    void close() {
        cfire_ssh_session_close(sess_);
    }

private:
    cfire_ssh_session_t sess_ = nullptr;
};

[[nodiscard]] inline auto dial(
    std::string_view host,
    std::uint16_t port = 22,
    std::string_view user = "",
    std::int64_t timeout_ms = 10000
) -> std::expected<Session, Error> {
    cfire_ssh_session_t sess = nullptr;
    cfire_error err{};
    if (cfire_ssh_dial(cfire::abi::view(host), port, cfire::abi::view(user), timeout_ms, &sess, &err) != CFIRE_OK) {
        return std::unexpected(detail::take_abi_error(err));
    }
    return Session(sess);
}

[[nodiscard]] inline auto connect(
    std::string_view host,
    std::uint16_t port = 22,
    std::string_view user = "",
    std::int64_t timeout_ms = 10000
) -> std::expected<Session, Error> {
    return dial(host, port, user, timeout_ms);
}

} // namespace cfire::ssh

namespace cfire::core {
namespace ssh = ::cfire::ssh;
} // namespace cfire::core

namespace ssh = ::cfire::ssh;
