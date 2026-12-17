// runtime/src/ssh.cpp — ext:net/ssh C-ABI Implementation (libcfire_ssh.a)

#include "../abi/cfire_ssh_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../core/crypto.hpp"
#include "../core/encoding.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

#if (defined(CFIRE_HAS_LIBSSH) || defined(CFIRE_USE_SSH)) && __has_include(<libssh/libssh.h>) && __has_include(<libssh/sftp.h>)
#include <libssh/libssh.h>
#include <libssh/sftp.h>
#define CFIRE_LIBSSH_ACTIVE 1
#elif defined(CFIRE_USE_SSH) && !defined(CFIRE_TEST_MODE)
#define CFIRE_LIBSSH_ACTIVE 0
#else
#define CFIRE_LIBSSH_ACTIVE 0
#endif

namespace {

std::atomic<bool>& mock_flag_ref() noexcept {
    static std::atomic<bool> s_mock{false};
    return s_mock;
}

bool is_mock_active() noexcept {
    if (!cfire_rt_is_test_mode()) return false;
    if (mock_flag_ref().load(std::memory_order_acquire)) return true;
    if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST")) {
        std::string_view v(env_h);
        if (v == "1" || v == "true" || v == "TRUE") return true;
    }
    return false;
}

struct MockServerState {
    std::mutex mtx;
    std::map<std::string, std::string> known_hosts;
    std::map<std::string, std::string> sftp_files;
    std::map<std::string, std::uint32_t> sftp_modes;
};

MockServerState& mock_server() {
    static MockServerState s_srv;
    return s_srv;
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFu));
    }
}

} // namespace

struct cfire_ssh_channel_t_s {
    std::atomic<std::size_t> refs{1};
    std::mutex mtx;
    bool open = true;
    bool eof = false;
    bool is_mock = false;
    std::string term = "xterm-256color";
    std::int32_t cols = 80;
    std::int32_t rows = 24;
    std::string read_buffer;
#if CFIRE_LIBSSH_ACTIVE
    ssh_channel raw_channel = nullptr;
#endif

    ~cfire_ssh_channel_t_s() { close(); }

    void close() {
        std::lock_guard<std::mutex> lock(mtx);
        if (!open) return;
        open = false;
        eof = true;
#if CFIRE_LIBSSH_ACTIVE
        if (raw_channel) {
            ::ssh_channel_send_eof(raw_channel);
            ::ssh_channel_close(raw_channel);
            ::ssh_channel_free(raw_channel);
            raw_channel = nullptr;
        }
#endif
    }
};

struct cfire_ssh_session_t_s {
    std::atomic<std::size_t> refs{1};
    std::mutex mtx;
    std::string host;
    std::uint16_t port = 22;
    std::string user{};
    bool connected = false;
    bool authenticated = false;
    bool is_mock = false;
    std::string host_fingerprint;
#if CFIRE_LIBSSH_ACTIVE
    ssh_session raw_session = nullptr;
    sftp_session raw_sftp = nullptr;
#endif

    ~cfire_ssh_session_t_s() { close(); }

    void close() {
        std::lock_guard<std::mutex> lock(mtx);
        if (!connected) return;
        connected = false;
        authenticated = false;
#if CFIRE_LIBSSH_ACTIVE
        if (raw_sftp) {
            ::sftp_free(raw_sftp);
            raw_sftp = nullptr;
        }
        if (raw_session) {
            ::ssh_disconnect(raw_session);
            ::ssh_free(raw_session);
            raw_session = nullptr;
        }
#endif
    }

#if CFIRE_LIBSSH_ACTIVE
    bool ensure_sftp_locked() {
        if (raw_sftp) return true;
        if (!raw_session) return false;
        raw_sftp = ::sftp_new(raw_session);
        if (!raw_sftp) return false;
        if (::sftp_init(raw_sftp) != SSH_OK) {
            ::sftp_free(raw_sftp);
            raw_sftp = nullptr;
            return false;
        }
        return true;
    }
#endif
};

extern "C" {

void cfire_ssh_set_mock_enabled(bool enabled) {
    mock_flag_ref().store(enabled, std::memory_order_release);
}

bool cfire_ssh_get_mock_enabled(void) {
    return mock_flag_ref().load(std::memory_order_acquire);
}

bool cfire_ssh_is_mock_mode(void) {
    return is_mock_active();
}

void cfire_ssh_channel_retain(cfire_ssh_channel_t ch) {
    if (ch) ch->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_ssh_channel_release(cfire_ssh_channel_t ch) {
    if (ch && ch->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete ch;
    }
}

cfire_status_t cfire_ssh_channel_read_text(
    cfire_ssh_channel_t ch,
    size_t max_bytes,
    cfire_owned_str* out_text,
    cfire_error* out_err
) {
    if (!out_text) return 1;
    *out_text = cfire_owned_str{nullptr, 0, 0};
    if (!ch) {
        cfire::abi::set_err(out_err, "ssh.Channel.read_text: invalid channel");
        return 1;
    }
    std::lock_guard<std::mutex> lock(ch->mtx);
    if (!ch->open) {
        cfire::abi::set_err(out_err, "ssh.Channel.read_text: channel closed");
        return 1;
    }
    if (ch->is_mock) {
        if (ch->read_buffer.empty()) return CFIRE_OK;
        std::size_t take = std::min(max_bytes, ch->read_buffer.size());
        *out_text = cfire_owned_str_copy(ch->read_buffer.data(), take);
        ch->read_buffer.erase(0, take);
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    if (!ch->raw_channel) {
        cfire::abi::set_err(out_err, "ssh.Channel.read_text: null native channel");
        return 1;
    }
    std::string buf(max_bytes, '\0');
    int n = ::ssh_channel_read_nonblocking(ch->raw_channel, buf.data(), static_cast<uint32_t>(max_bytes), 0);
    if (n == SSH_ERROR) {
        cfire::abi::set_err(out_err, "ssh.Channel.read_text: ssh_channel_read_nonblocking failed");
        return 1;
    }
    if (n <= 0) {
        if (::ssh_channel_is_eof(ch->raw_channel)) ch->eof = true;
        return CFIRE_OK;
    }
    *out_text = cfire_owned_str_copy(buf.data(), static_cast<std::size_t>(n));
    return CFIRE_OK;
#else
    (void)max_bytes;
    cfire::abi::set_err(out_err, "ssh.Channel.read_text: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_channel_write_text(
    cfire_ssh_channel_t ch,
    cfire_bytes_view data,
    size_t* out_written,
    cfire_error* out_err
) {
    if (out_written) *out_written = 0;
    if (!ch) {
        cfire::abi::set_err(out_err, "ssh.Channel.write_text: invalid channel");
        return 1;
    }
    std::lock_guard<std::mutex> lock(ch->mtx);
    if (!ch->open) {
        cfire::abi::set_err(out_err, "ssh.Channel.write_text: channel closed");
        return 1;
    }
    if (ch->is_mock) {
        ch->read_buffer.append(reinterpret_cast<const char*>(data.ptr), data.len);
        if (out_written) *out_written = data.len;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    if (!ch->raw_channel) {
        cfire::abi::set_err(out_err, "ssh.Channel.write_text: null native channel");
        return 1;
    }
    int written = ::ssh_channel_write(ch->raw_channel, data.ptr, static_cast<uint32_t>(data.len));
    if (written == SSH_ERROR || written < 0) {
        cfire::abi::set_err(out_err, "ssh.Channel.write_text: ssh_channel_write failed");
        return 1;
    }
    if (out_written) *out_written = static_cast<std::size_t>(written);
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "ssh.Channel.write_text: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_channel_resize_pty(
    cfire_ssh_channel_t ch,
    int32_t cols,
    int32_t rows,
    cfire_error* out_err
) {
    if (!ch) {
        cfire::abi::set_err(out_err, "ssh.Channel.resize_pty: invalid channel");
        return 1;
    }
    std::lock_guard<std::mutex> lock(ch->mtx);
    if (!ch->open) {
        cfire::abi::set_err(out_err, "ssh.Channel.resize_pty: channel closed");
        return 1;
    }
    ch->cols = cols;
    ch->rows = rows;
    if (ch->is_mock) {
        ch->read_buffer.append(std::format("\x1b[8;{};{}t", rows, cols));
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    if (!ch->raw_channel) {
        cfire::abi::set_err(out_err, "ssh.Channel.resize_pty: null native channel");
        return 1;
    }
    if (::ssh_channel_change_pty_size(ch->raw_channel, cols, rows) != SSH_OK) {
        cfire::abi::set_err(out_err, "ssh.Channel.resize_pty: ssh_channel_change_pty_size failed");
        return 1;
    }
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "ssh.Channel.resize_pty: libssh not compiled in");
    return 1;
#endif
}

bool cfire_ssh_channel_is_eof(cfire_ssh_channel_t ch) {
    if (!ch) return true;
    std::lock_guard<std::mutex> lock(ch->mtx);
#if CFIRE_LIBSSH_ACTIVE
    if (!ch->is_mock && ch->raw_channel) {
        return ::ssh_channel_is_eof(ch->raw_channel) != 0;
    }
#endif
    return ch->eof;
}

void cfire_ssh_channel_close(cfire_ssh_channel_t ch) {
    if (ch) ch->close();
}

void cfire_ssh_session_retain(cfire_ssh_session_t sess) {
    if (sess) sess->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_ssh_session_release(cfire_ssh_session_t sess) {
    if (sess && sess->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete sess;
    }
}

cfire_status_t cfire_ssh_dial(
    cfire_str_view host,
    uint16_t port,
    cfire_str_view user,
    int64_t timeout_ms,
    cfire_ssh_session_t* out_sess,
    cfire_error* out_err
) {
    if (!out_sess) return 1;
    *out_sess = nullptr;
    std::string_view host_sv = cfire::abi::to_sv(host);
    std::string_view user_sv = cfire::abi::to_sv(user);
    if (host_sv.empty()) {
        cfire::abi::set_err(out_err, "ssh.dial: empty host");
        return 1;
    }
    std::string effective_user(user_sv);
    if (effective_user.empty()) {
        for (const char* var : {"USER", "LOGNAME", "USERNAME"}) {
            if (const char* v = std::getenv(var); v && *v) { effective_user = v; break; }
        }
    }
    if (effective_user.empty()) {
        cfire::abi::set_err(out_err, "ssh.dial: no user given and no local login name ($USER/$LOGNAME) is set");
        return 1;
    }

    auto* st = new cfire_ssh_session_t_s{};
    st->host = std::string(host_sv);
    st->port = port;
    st->user = std::move(effective_user);
    st->is_mock = is_mock_active();

    if (st->is_mock) {
        st->connected = true;
        auto digest = cfire::sha256::hash_bytes(std::format("cfire-mock-hostkey:{}:{}", host_sv, port));
        st->host_fingerprint = "SHA256:" + cfire::base64::encode(digest);
        *out_sess = st;
        return CFIRE_OK;
    }

#if CFIRE_LIBSSH_ACTIVE
    ssh_session sess = ::ssh_new();
    if (!sess) {
        delete st;
        cfire::abi::set_err(out_err, "ssh.dial: ssh_new failed");
        return 1;
    }
    int port_int = static_cast<int>(port);
    long timeout_sec = static_cast<long>(std::max<std::int64_t>(1, (timeout_ms + 999) / 1000));
    ::ssh_options_set(sess, SSH_OPTIONS_HOST, st->host.c_str());
    ::ssh_options_set(sess, SSH_OPTIONS_PORT, &port_int);
    ::ssh_options_set(sess, SSH_OPTIONS_USER, st->user.c_str());
    ::ssh_options_set(sess, SSH_OPTIONS_TIMEOUT, &timeout_sec);

    if (::ssh_connect(sess) != SSH_OK) {
        std::string err = ::ssh_get_error(sess);
        ::ssh_free(sess);
        delete st;
        cfire::abi::set_err(out_err, std::format("ssh.dial({}:{}): {}", host_sv, port, err));
        return 1;
    }

    ssh_key srv_key = nullptr;
    if (::ssh_get_server_publickey(sess, &srv_key) == SSH_OK && srv_key) {
        unsigned char* hash = nullptr;
        std::size_t hlen = 0;
        if (::ssh_get_publickey_hash(srv_key, SSH_PUBLICKEY_HASH_SHA256, &hash, &hlen) == SSH_OK && hash) {
            st->host_fingerprint = "SHA256:" + cfire::base64::encode(
                std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(hash), hlen));
            ::ssh_clean_pubkey_hash(&hash);
        }
        ::ssh_key_free(srv_key);
    }

    st->raw_session = sess;
    st->connected = true;
    *out_sess = st;
    return CFIRE_OK;
#else
    (void)timeout_ms;
    delete st;
    cfire::abi::set_err(out_err, "ssh.dial: libssh is not installed on this system");
    return 1;
#endif
}

bool cfire_ssh_session_is_connected(cfire_ssh_session_t sess) {
    if (!sess) return false;
    std::lock_guard<std::mutex> lock(sess->mtx);
    return sess->connected;
}

cfire_owned_str cfire_ssh_session_host_fingerprint(cfire_ssh_session_t sess) {
    if (!sess) return cfire_owned_str{nullptr, 0, 0};
    std::lock_guard<std::mutex> lock(sess->mtx);
    return cfire_owned_str_copy(sess->host_fingerprint.data(), sess->host_fingerprint.size());
}

bool cfire_ssh_session_is_known_host(cfire_ssh_session_t sess) {
    if (!sess) return false;
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (sess->is_mock) {
        auto& srv = mock_server();
        std::lock_guard<std::mutex> slock(srv.mtx);
        auto key = std::format("{}:{}", sess->host, sess->port);
        auto it = srv.known_hosts.find(key);
        return it != srv.known_hosts.end() && it->second == sess->host_fingerprint;
    }
#if CFIRE_LIBSSH_ACTIVE
    if (sess->raw_session) {
        return ::ssh_session_is_known_server(sess->raw_session) == SSH_KNOWN_HOSTS_OK;
    }
#endif
    return false;
}

cfire_status_t cfire_ssh_session_write_known_host(cfire_ssh_session_t sess, cfire_error* out_err) {
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.write_known_host: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (sess->is_mock) {
        auto& srv = mock_server();
        std::lock_guard<std::mutex> slock(srv.mtx);
        auto key = std::format("{}:{}", sess->host, sess->port);
        srv.known_hosts[key] = sess->host_fingerprint;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    if (!sess->raw_session) {
        cfire::abi::set_err(out_err, "ssh.Session.write_known_host: disconnected");
        return 1;
    }
    if (::ssh_session_update_known_hosts(sess->raw_session) != SSH_OK) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.write_known_host: {}", ::ssh_get_error(sess->raw_session)));
        return 1;
    }
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "ssh.Session.write_known_host: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_auth_publickey_mem(
    cfire_ssh_session_t sess,
    cfire_str_view private_key_pem,
    cfire_str_view passphrase,
    cfire_error* out_err
) {
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_mem: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_mem: not connected");
        return 1;
    }
    std::string_view pem_sv = cfire::abi::to_sv(private_key_pem);
    std::string_view pass_sv = cfire::abi::to_sv(passphrase);
    if (pem_sv.empty()) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_mem: empty private key");
        return 1;
    }
    if (sess->is_mock) {
        sess->authenticated = true;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    ssh_key pkey = nullptr;
    std::string pem_str(pem_sv);
    std::string pass_str(pass_sv);
    const char* pass_ptr = pass_sv.empty() ? nullptr : pass_str.c_str();
    int rc = ::ssh_pki_import_privkey_base64(pem_str.c_str(), pass_ptr, nullptr, nullptr, &pkey);
    if (rc != SSH_OK || !pkey) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_mem: failed to parse private key from memory");
        return 1;
    }
    rc = ::ssh_userauth_publickey(sess->raw_session, nullptr, pkey);
    ::ssh_key_free(pkey);
    if (rc != SSH_AUTH_SUCCESS) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.auth_publickey_mem: authentication rejected ({})", ::ssh_get_error(sess->raw_session)));
        return 1;
    }
    sess->authenticated = true;
    return CFIRE_OK;
#else
    (void)pass_sv;
    cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_mem: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_auth_publickey_file(
    cfire_ssh_session_t sess,
    cfire_str_view private_key_path,
    cfire_str_view passphrase,
    cfire_error* out_err
) {
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_file: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_file: not connected");
        return 1;
    }
    std::string_view path_sv = cfire::abi::to_sv(private_key_path);
    std::string_view pass_sv = cfire::abi::to_sv(passphrase);
    if (sess->is_mock) {
        if (path_sv.empty()) {
            cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_file: empty path");
            return 1;
        }
        sess->authenticated = true;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    ssh_key pkey = nullptr;
    std::string path_str(path_sv);
    std::string pass_str(pass_sv);
    const char* pass_ptr = pass_sv.empty() ? nullptr : pass_str.c_str();
    int rc = ::ssh_pki_import_privkey_file(path_str.c_str(), pass_ptr, nullptr, nullptr, &pkey);
    if (rc != SSH_OK || !pkey) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.auth_publickey_file: failed to load key '{}'", path_sv));
        return 1;
    }
    rc = ::ssh_userauth_publickey(sess->raw_session, nullptr, pkey);
    ::ssh_key_free(pkey);
    if (rc != SSH_AUTH_SUCCESS) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.auth_publickey_file: authentication rejected ({})", ::ssh_get_error(sess->raw_session)));
        return 1;
    }
    sess->authenticated = true;
    return CFIRE_OK;
#else
    (void)pass_sv;
    cfire::abi::set_err(out_err, "ssh.Session.auth_publickey_file: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_auth_password(
    cfire_ssh_session_t sess,
    cfire_str_view password,
    cfire_error* out_err
) {
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_password: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_password: not connected");
        return 1;
    }
    std::string_view pw_sv = cfire::abi::to_sv(password);
    if (pw_sv.empty()) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_password: empty password");
        return 1;
    }
    if (sess->is_mock) {
        sess->authenticated = true;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    std::string pw(pw_sv);
    int rc = ::ssh_userauth_password(sess->raw_session, nullptr, pw.c_str());
    if (rc != SSH_AUTH_SUCCESS) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.auth_password: authentication rejected ({})", ::ssh_get_error(sess->raw_session)));
        return 1;
    }
    sess->authenticated = true;
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "ssh.Session.auth_password: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_auth_agent(
    cfire_ssh_session_t sess,
    cfire_error* out_err
) {
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_agent: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected) {
        cfire::abi::set_err(out_err, "ssh.Session.auth_agent: not connected");
        return 1;
    }
    if (sess->is_mock) {
        sess->authenticated = true;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    int rc = ::ssh_userauth_agent(sess->raw_session, nullptr);
    if (rc != SSH_AUTH_SUCCESS) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.auth_agent: authentication failed ({})", ::ssh_get_error(sess->raw_session)));
        return 1;
    }
    sess->authenticated = true;
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "ssh.Session.auth_agent: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_exec(
    cfire_ssh_session_t sess,
    cfire_str_view command,
    int32_t* out_exit_code,
    cfire_owned_str* out_stdout,
    cfire_owned_str* out_stderr,
    cfire_error* out_err
) {
    if (out_exit_code) *out_exit_code = -1;
    if (out_stdout) *out_stdout = cfire_owned_str{nullptr, 0, 0};
    if (out_stderr) *out_stderr = cfire_owned_str{nullptr, 0, 0};
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.exec: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected || !sess->authenticated) {
        cfire::abi::set_err(out_err, "ssh.Session.exec: session not authenticated");
        return 1;
    }
    std::string_view cmd_sv = cfire::abi::to_sv(command);
    if (sess->is_mock) {
        std::string s = std::format("mock-exec[{}@{}]: {}\n", sess->user, sess->host, cmd_sv);
        if (out_exit_code) *out_exit_code = 0;
        if (out_stdout) *out_stdout = cfire_owned_str_copy(s.data(), s.size());
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    ssh_channel ch = ::ssh_channel_new(sess->raw_session);
    if (!ch) {
        cfire::abi::set_err(out_err, "ssh.Session.exec: ssh_channel_new failed");
        return 1;
    }
    if (::ssh_channel_open_session(ch) != SSH_OK) {
        ::ssh_channel_free(ch);
        cfire::abi::set_err(out_err, "ssh.Session.exec: ssh_channel_open_session failed");
        return 1;
    }
    std::string cmd_str(cmd_sv);
    if (::ssh_channel_request_exec(ch, cmd_str.c_str()) != SSH_OK) {
        ::ssh_channel_close(ch);
        ::ssh_channel_free(ch);
        cfire::abi::set_err(out_err, "ssh.Session.exec: ssh_channel_request_exec failed");
        return 1;
    }
    std::string out_s;
    std::string err_s;
    char buf[4096];
    int nbytes = 0;
    while ((nbytes = ::ssh_channel_read(ch, buf, sizeof(buf), 0)) > 0) {
        out_s.append(buf, static_cast<std::size_t>(nbytes));
    }
    while ((nbytes = ::ssh_channel_read(ch, buf, sizeof(buf), 1)) > 0) {
        err_s.append(buf, static_cast<std::size_t>(nbytes));
    }
    int32_t exit_code = 0;
#if defined(LIBSSH_VERSION_MAJOR) && (LIBSSH_VERSION_MAJOR > 0 || (LIBSSH_VERSION_MAJOR == 0 && LIBSSH_VERSION_MINOR >= 11))
    std::uint32_t exit_u32 = 0;
    if (::ssh_channel_get_exit_state(ch, &exit_u32, nullptr, nullptr) == SSH_OK) {
        exit_code = static_cast<std::int32_t>(exit_u32);
    } else {
        exit_code = -1;
    }
#else
    exit_code = ::ssh_channel_get_exit_status(ch);
#endif
    ::ssh_channel_send_eof(ch);
    ::ssh_channel_close(ch);
    ::ssh_channel_free(ch);
    if (out_exit_code) *out_exit_code = exit_code;
    if (out_stdout) *out_stdout = cfire_owned_str_copy(out_s.data(), out_s.size());
    if (out_stderr) *out_stderr = cfire_owned_str_copy(err_s.data(), err_s.size());
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "ssh.Session.exec: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_open_pty(
    cfire_ssh_session_t sess,
    cfire_str_view term,
    int32_t cols,
    int32_t rows,
    cfire_ssh_channel_t* out_ch,
    cfire_error* out_err
) {
    if (!out_ch) return 1;
    *out_ch = nullptr;
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.open_pty: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected || !sess->authenticated) {
        cfire::abi::set_err(out_err, "ssh.Session.open_pty: session not authenticated");
        return 1;
    }
    std::string_view term_sv = cfire::abi::to_sv(term);
    auto* ch_state = new cfire_ssh_channel_t_s{};
    ch_state->term = std::string(term_sv);
    ch_state->cols = cols;
    ch_state->rows = rows;
    ch_state->is_mock = sess->is_mock;
    if (sess->is_mock) {
        ch_state->read_buffer = std::format("{}@{}:~$ ", sess->user, sess->host);
        *out_ch = ch_state;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    ssh_channel ch = ::ssh_channel_new(sess->raw_session);
    if (!ch) {
        delete ch_state;
        cfire::abi::set_err(out_err, "ssh.Session.open_pty: ssh_channel_new failed");
        return 1;
    }
    if (::ssh_channel_open_session(ch) != SSH_OK) {
        ::ssh_channel_free(ch);
        delete ch_state;
        cfire::abi::set_err(out_err, "ssh.Session.open_pty: ssh_channel_open_session failed");
        return 1;
    }
    std::string term_str(term_sv);
    if (::ssh_channel_request_pty_size(ch, term_str.c_str(), cols, rows) != SSH_OK) {
        ::ssh_channel_close(ch);
        ::ssh_channel_free(ch);
        delete ch_state;
        cfire::abi::set_err(out_err, "ssh.Session.open_pty: ssh_channel_request_pty_size failed");
        return 1;
    }
    if (::ssh_channel_request_shell(ch) != SSH_OK) {
        ::ssh_channel_close(ch);
        ::ssh_channel_free(ch);
        delete ch_state;
        cfire::abi::set_err(out_err, "ssh.Session.open_pty: ssh_channel_request_shell failed");
        return 1;
    }
    ch_state->raw_channel = ch;
    *out_ch = ch_state;
    return CFIRE_OK;
#else
    delete ch_state;
    cfire::abi::set_err(out_err, "ssh.Session.open_pty: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_open_forward(
    cfire_ssh_session_t sess,
    cfire_str_view remote_host,
    uint16_t remote_port,
    cfire_str_view source_host,
    uint16_t local_port,
    cfire_ssh_channel_t* out_ch,
    cfire_error* out_err
) {
    if (!out_ch) return 1;
    *out_ch = nullptr;
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.open_forward: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected || !sess->authenticated) {
        cfire::abi::set_err(out_err, "ssh.Session.open_forward: session not authenticated");
        return 1;
    }
    auto* ch_state = new cfire_ssh_channel_t_s{};
    ch_state->is_mock = sess->is_mock;
    if (sess->is_mock) {
        *out_ch = ch_state;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    ssh_channel ch = ::ssh_channel_new(sess->raw_session);
    if (!ch) {
        delete ch_state;
        cfire::abi::set_err(out_err, "ssh.Session.open_forward: ssh_channel_new failed");
        return 1;
    }
    std::string rhost(cfire::abi::to_sv(remote_host));
    std::string shost(cfire::abi::to_sv(source_host));
    if (::ssh_channel_open_forward(ch, rhost.c_str(), remote_port, shost.c_str(), local_port) != SSH_OK) {
        ::ssh_channel_free(ch);
        delete ch_state;
        cfire::abi::set_err(out_err, "ssh.Session.open_forward: ssh_channel_open_forward failed");
        return 1;
    }
    ch_state->raw_channel = ch;
    *out_ch = ch_state;
    return CFIRE_OK;
#else
    (void)remote_host; (void)remote_port; (void)source_host; (void)local_port;
    delete ch_state;
    cfire::abi::set_err(out_err, "ssh.Session.open_forward: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_sftp_write(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    cfire_bytes_view data,
    uint32_t mode,
    cfire_error* out_err
) {
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_write_text: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected || !sess->authenticated) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_write_text: session not authenticated");
        return 1;
    }
    std::string rpath(cfire::abi::to_sv(remote_path));
    if (sess->is_mock) {
        auto& srv = mock_server();
        std::lock_guard<std::mutex> slock(srv.mtx);
        srv.sftp_files[rpath] = std::string(reinterpret_cast<const char*>(data.ptr), data.len);
        srv.sftp_modes[rpath] = mode;
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    if (!sess->ensure_sftp_locked()) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_write_text: failed to initialize SFTP subsystem");
        return 1;
    }
    sftp_file f = ::sftp_open(sess->raw_sftp, rpath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, static_cast<mode_t>(mode));
    if (!f) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.sftp_write_text: failed to open '{}'", rpath));
        return 1;
    }
    ssize_t n = ::sftp_write(f, data.ptr, data.len);
    ::sftp_close(f);
    if (n < 0 || static_cast<std::size_t>(n) != data.len) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_write_text: incomplete SFTP write");
        return 1;
    }
    return CFIRE_OK;
#else
    (void)data; (void)mode;
    cfire::abi::set_err(out_err, "ssh.Session.sftp_write_text: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_sftp_read(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    cfire_owned_str* out_data,
    cfire_error* out_err
) {
    if (!out_data) return 1;
    *out_data = cfire_owned_str{nullptr, 0, 0};
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_read_text: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected || !sess->authenticated) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_read_text: session not authenticated");
        return 1;
    }
    std::string rpath(cfire::abi::to_sv(remote_path));
    if (sess->is_mock) {
        auto& srv = mock_server();
        std::lock_guard<std::mutex> slock(srv.mtx);
        auto it = srv.sftp_files.find(rpath);
        if (it == srv.sftp_files.end()) {
            cfire::abi::set_err(out_err, std::format("ssh.Session.sftp_read_text: remote file '{}' not found", rpath));
            return 1;
        }
        *out_data = cfire_owned_str_copy(it->second.data(), it->second.size());
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    if (!sess->ensure_sftp_locked()) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_read_text: failed to initialize SFTP subsystem");
        return 1;
    }
    sftp_file f = ::sftp_open(sess->raw_sftp, rpath.c_str(), O_RDONLY, 0);
    if (!f) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.sftp_read_text: failed to open '{}'", rpath));
        return 1;
    }
    std::string out;
    char buf[8192];
    ssize_t n = 0;
    while ((n = ::sftp_read(f, buf, sizeof(buf))) > 0) {
        out.append(buf, static_cast<std::size_t>(n));
    }
    ::sftp_close(f);
    if (n < 0) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_read_text: read error");
        return 1;
    }
    *out_data = cfire_owned_str_copy(out.data(), out.size());
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "ssh.Session.sftp_read_text: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_sftp_list_dir_packed(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    cfire_owned_bytes* out_packed,
    cfire_error* out_err
) {
    if (!out_packed) return 1;
    *out_packed = cfire_owned_bytes{nullptr, 0, 0};
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_list_dir: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected || !sess->authenticated) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_list_dir: session not authenticated");
        return 1;
    }
    struct Entry {
        std::string name;
        std::uint64_t size;
        bool is_dir;
        std::uint32_t perm;
    };
    std::vector<Entry> entries;
    std::string rpath(cfire::abi::to_sv(remote_path));
    if (sess->is_mock) {
        auto& srv = mock_server();
        std::lock_guard<std::mutex> slock(srv.mtx);
        std::string prefix = rpath;
        if (!prefix.ends_with("/")) prefix += "/";
        for (const auto& [k, v] : srv.sftp_files) {
            if (k.starts_with(prefix)) {
                std::string rel = k.substr(prefix.size());
                if (!rel.empty() && rel.find('/') == std::string::npos) {
                    entries.push_back(Entry{
                        rel,
                        v.size(),
                        false,
                        srv.sftp_modes.contains(k) ? srv.sftp_modes[k] : 0644u,
                    });
                }
            }
        }
    } else {
#if CFIRE_LIBSSH_ACTIVE
        if (!sess->ensure_sftp_locked()) {
            cfire::abi::set_err(out_err, "ssh.Session.sftp_list_dir: failed to initialize SFTP subsystem");
            return 1;
        }
        sftp_dir dir = ::sftp_opendir(sess->raw_sftp, rpath.c_str());
        if (!dir) {
            cfire::abi::set_err(out_err, std::format("ssh.Session.sftp_list_dir: failed to open dir '{}'", rpath));
            return 1;
        }
        while (sftp_attributes attr = ::sftp_readdir(sess->raw_sftp, dir)) {
            std::string name = attr->name ? attr->name : "";
            if (name != "." && name != "..") {
                entries.push_back(Entry{
                    std::move(name),
                    attr->size,
                    attr->type == SSH_FILEXFER_TYPE_DIRECTORY,
                    attr->permissions,
                });
            }
            ::sftp_attributes_free(attr);
        }
        ::sftp_closedir(dir);
#else
        cfire::abi::set_err(out_err, "ssh.Session.sftp_list_dir: libssh not compiled in");
        return 1;
#endif
    }

    std::vector<std::uint8_t> buf;
    append_u32(buf, static_cast<std::uint32_t>(entries.size()));
    for (const auto& e : entries) {
        append_u32(buf, static_cast<std::uint32_t>(e.name.size()));
        buf.insert(buf.end(), e.name.begin(), e.name.end());
        append_u64(buf, e.size);
        buf.push_back(e.is_dir ? 1 : 0);
        append_u32(buf, e.perm);
    }
    *out_packed = cfire_owned_bytes_copy(buf.data(), buf.size());
    return CFIRE_OK;
}

cfire_status_t cfire_ssh_session_sftp_mkdir(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    uint32_t mode,
    cfire_error* out_err
) {
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_mkdir: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected || !sess->authenticated) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_mkdir: session not authenticated");
        return 1;
    }
    if (sess->is_mock) return CFIRE_OK;
#if CFIRE_LIBSSH_ACTIVE
    if (!sess->ensure_sftp_locked()) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_mkdir: failed to initialize SFTP subsystem");
        return 1;
    }
    std::string rpath(cfire::abi::to_sv(remote_path));
    if (::sftp_mkdir(sess->raw_sftp, rpath.c_str(), static_cast<mode_t>(mode)) != SSH_OK) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.sftp_mkdir: failed to create '{}'", rpath));
        return 1;
    }
    return CFIRE_OK;
#else
    (void)remote_path; (void)mode;
    cfire::abi::set_err(out_err, "ssh.Session.sftp_mkdir: libssh not compiled in");
    return 1;
#endif
}

cfire_status_t cfire_ssh_session_sftp_remove(
    cfire_ssh_session_t sess,
    cfire_str_view remote_path,
    cfire_error* out_err
) {
    if (!sess) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_remove: invalid session");
        return 1;
    }
    std::lock_guard<std::mutex> lock(sess->mtx);
    if (!sess->connected || !sess->authenticated) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_remove: session not authenticated");
        return 1;
    }
    std::string rpath(cfire::abi::to_sv(remote_path));
    if (sess->is_mock) {
        auto& srv = mock_server();
        std::lock_guard<std::mutex> slock(srv.mtx);
        srv.sftp_files.erase(rpath);
        srv.sftp_modes.erase(rpath);
        return CFIRE_OK;
    }
#if CFIRE_LIBSSH_ACTIVE
    if (!sess->ensure_sftp_locked()) {
        cfire::abi::set_err(out_err, "ssh.Session.sftp_remove: failed to initialize SFTP subsystem");
        return 1;
    }
    if (::sftp_unlink(sess->raw_sftp, rpath.c_str()) != SSH_OK) {
        cfire::abi::set_err(out_err, std::format("ssh.Session.sftp_remove: failed to remove '{}'", rpath));
        return 1;
    }
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "ssh.Session.sftp_remove: libssh not compiled in");
    return 1;
#endif
}

void cfire_ssh_session_close(cfire_ssh_session_t sess) {
    if (sess) sess->close();
}

} // extern "C"
