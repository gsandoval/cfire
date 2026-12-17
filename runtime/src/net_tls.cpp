// runtime/src/net_tls.cpp — core:net/tls C-ABI Implementation (libcfire_net_tls.a)

#include "../abi/cfire_net_tls_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {

constexpr int kSslCtrlSetTlsextHostname = 55;
constexpr long kTlsextNametypeHostName = 0;
constexpr int kSslFiletypePem = 1;
constexpr int kSslVerifyNone = 0;
constexpr int kSslVerifyPeer = 1;
constexpr int kSslErrorWantRead = 2;
constexpr int kSslErrorWantWrite = 3;
constexpr int kSslErrorZeroReturn = 6;
constexpr int kEvpPkeyRsa = 6;
constexpr int kEvpPkeyOpKeygen = 4;
constexpr int kEvpPkeyCtrlRsaKeygenBits = 0x1001;

struct OpenSslApi {
    bool loaded = false;

    int (*OPENSSL_init_ssl)(std::uint64_t, const void*) = nullptr;
    const void* (*TLS_server_method)(void) = nullptr;
    const void* (*TLS_client_method)(void) = nullptr;
    void* (*SSL_CTX_new)(const void*) = nullptr;
    void (*SSL_CTX_free)(void*) = nullptr;
    int (*SSL_CTX_set_default_verify_paths)(void*) = nullptr;
    int (*SSL_CTX_load_verify_locations)(void*, const char*, const char*) = nullptr;
    int (*SSL_CTX_use_certificate_chain_file)(void*, const char*) = nullptr;
    int (*SSL_CTX_use_PrivateKey_file)(void*, const char*, int) = nullptr;
    int (*SSL_CTX_use_certificate)(void*, void*) = nullptr;
    int (*SSL_CTX_use_PrivateKey)(void*, void*) = nullptr;
    int (*SSL_CTX_check_private_key)(const void*) = nullptr;
    void (*SSL_CTX_set_verify)(void*, int, void*) = nullptr;

    void* (*SSL_new)(void*) = nullptr;
    void (*SSL_free)(void*) = nullptr;
    int (*SSL_set_fd)(void*, int) = nullptr;
    int (*SSL_accept)(void*) = nullptr;
    int (*SSL_connect)(void*) = nullptr;
    int (*SSL_read)(void*, void*, int) = nullptr;
    int (*SSL_write)(void*, const void*, int) = nullptr;
    int (*SSL_pending)(const void*) = nullptr;
    int (*SSL_get_error)(const void*, int) = nullptr;
    long (*SSL_ctrl)(void*, int, long, void*) = nullptr;
    int (*SSL_set1_host)(void*, const char*) = nullptr;
    void (*SSL_set_verify)(void*, int, void*) = nullptr;
    int (*SSL_shutdown)(void*) = nullptr;

    void* (*BIO_new)(const void*) = nullptr;
    const void* (*BIO_s_mem)(void) = nullptr;
    void* (*BIO_new_mem_buf)(const void*, int) = nullptr;
    int (*BIO_free)(void*) = nullptr;
    long (*BIO_ctrl)(void*, int, long, void*) = nullptr;
    void* (*PEM_read_bio_X509)(void*, void**, void*, void*) = nullptr;
    void* (*PEM_read_bio_PrivateKey)(void*, void**, void*, void*) = nullptr;
    int (*PEM_write_bio_X509)(void*, void*) = nullptr;
    int (*PEM_write_bio_PrivateKey)(void*, void*, const void*, unsigned char*, int, void*, void*) = nullptr;

    void* (*X509_new)(void) = nullptr;
    void (*X509_free)(void*) = nullptr;
    int (*X509_set_version)(void*, long) = nullptr;
    void* (*X509_get_serialNumber)(void*) = nullptr;
    int (*ASN1_INTEGER_set)(void*, long) = nullptr;
    void* (*X509_gmtime_adj)(void*, long) = nullptr;
    void* (*X509_getm_notBefore)(const void*) = nullptr;
    void* (*X509_getm_notAfter)(const void*) = nullptr;
    int (*X509_set_pubkey)(void*, void*) = nullptr;
    void* (*X509_get_subject_name)(const void*) = nullptr;
    int (*X509_NAME_add_entry_by_txt)(void*, const char*, int, const unsigned char*, int, int, int) = nullptr;
    int (*X509_set_issuer_name)(void*, void*) = nullptr;
    int (*X509_sign)(void*, void*, const void*) = nullptr;
    const void* (*EVP_sha256)(void) = nullptr;
    void (*EVP_PKEY_free)(void*) = nullptr;
    void* (*EVP_RSA_gen)(unsigned int) = nullptr;
    void* (*EVP_PKEY_CTX_new_id)(int, void*) = nullptr;
    void (*EVP_PKEY_CTX_free)(void*) = nullptr;
    int (*EVP_PKEY_keygen_init)(void*) = nullptr;
    int (*EVP_PKEY_CTX_ctrl)(void*, int, int, int, int, void*) = nullptr;
    int (*EVP_PKEY_keygen)(void*, void**) = nullptr;

    unsigned long (*ERR_get_error)(void) = nullptr;
    void (*ERR_error_string_n)(unsigned long, char*, size_t) = nullptr;
};

#if defined(_WIN32)
using LibHandle = HMODULE;
auto open_lib(const char* name) -> LibHandle { return ::LoadLibraryA(name); }
auto sym_lib(LibHandle h, const char* name) -> void* { return reinterpret_cast<void*>(::GetProcAddress(h, name)); }
#else
using LibHandle = void*;
auto open_lib(const char* name) -> LibHandle { return ::dlopen(name, RTLD_LAZY | RTLD_LOCAL); }
auto sym_lib(LibHandle h, const char* name) -> void* { return ::dlsym(h, name); }
#endif

auto openssl() -> const OpenSslApi& {
    static OpenSslApi api = []() {
        OpenSslApi a;
#if defined(_WIN32)
        const char* ssl_names[] = {"libssl-3-x64.dll", "libssl-3.dll", "libssl-1_1-x64.dll", "ssleay32.dll"};
        const char* crypto_names[] = {"libcrypto-3-x64.dll", "libcrypto-3.dll", "libcrypto-1_1-x64.dll", "libeay32.dll"};
#elif defined(__APPLE__)
        const char* ssl_names[] = {
            "/opt/homebrew/opt/openssl@3/lib/libssl.3.dylib",
            "/usr/local/opt/openssl@3/lib/libssl.3.dylib",
            "libssl.3.dylib",
            "libssl.dylib",
        };
        const char* crypto_names[] = {
            "/opt/homebrew/opt/openssl@3/lib/libcrypto.3.dylib",
            "/usr/local/opt/openssl@3/lib/libcrypto.3.dylib",
            "libcrypto.3.dylib",
            "libcrypto.dylib",
        };
#else
        const char* ssl_names[] = {"libssl.so.3", "libssl.so.1.1", "libssl.so"};
        const char* crypto_names[] = {"libcrypto.so.3", "libcrypto.so.1.1", "libcrypto.so"};
#endif
        LibHandle ssl = nullptr;
        for (const char* n : ssl_names) {
            ssl = open_lib(n);
            if (ssl) break;
        }
        LibHandle crypto = nullptr;
        for (const char* n : crypto_names) {
            crypto = open_lib(n);
            if (crypto) break;
        }
        if (!ssl || !crypto) return a;

        auto load = [&](auto& fn, const char* name) {
            void* s = sym_lib(ssl, name);
            if (!s) s = sym_lib(crypto, name);
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(s);
        };
        load(a.OPENSSL_init_ssl, "OPENSSL_init_ssl");
        load(a.TLS_server_method, "TLS_server_method");
        load(a.TLS_client_method, "TLS_client_method");
        load(a.SSL_CTX_new, "SSL_CTX_new");
        load(a.SSL_CTX_free, "SSL_CTX_free");
        load(a.SSL_CTX_set_default_verify_paths, "SSL_CTX_set_default_verify_paths");
        load(a.SSL_CTX_load_verify_locations, "SSL_CTX_load_verify_locations");
        load(a.SSL_CTX_use_certificate_chain_file, "SSL_CTX_use_certificate_chain_file");
        load(a.SSL_CTX_use_PrivateKey_file, "SSL_CTX_use_PrivateKey_file");
        load(a.SSL_CTX_use_certificate, "SSL_CTX_use_certificate");
        load(a.SSL_CTX_use_PrivateKey, "SSL_CTX_use_PrivateKey");
        load(a.SSL_CTX_check_private_key, "SSL_CTX_check_private_key");
        load(a.SSL_CTX_set_verify, "SSL_CTX_set_verify");
        load(a.SSL_new, "SSL_new");
        load(a.SSL_free, "SSL_free");
        load(a.SSL_set_fd, "SSL_set_fd");
        load(a.SSL_accept, "SSL_accept");
        load(a.SSL_connect, "SSL_connect");
        load(a.SSL_read, "SSL_read");
        load(a.SSL_write, "SSL_write");
        load(a.SSL_pending, "SSL_pending");
        load(a.SSL_get_error, "SSL_get_error");
        load(a.SSL_ctrl, "SSL_ctrl");
        load(a.SSL_set1_host, "SSL_set1_host");
        load(a.SSL_set_verify, "SSL_set_verify");
        load(a.SSL_shutdown, "SSL_shutdown");
        load(a.BIO_new, "BIO_new");
        load(a.BIO_s_mem, "BIO_s_mem");
        load(a.BIO_new_mem_buf, "BIO_new_mem_buf");
        load(a.BIO_free, "BIO_free");
        load(a.BIO_ctrl, "BIO_ctrl");
        load(a.PEM_read_bio_X509, "PEM_read_bio_X509");
        load(a.PEM_read_bio_PrivateKey, "PEM_read_bio_PrivateKey");
        load(a.PEM_write_bio_X509, "PEM_write_bio_X509");
        load(a.PEM_write_bio_PrivateKey, "PEM_write_bio_PrivateKey");
        load(a.X509_new, "X509_new");
        load(a.X509_free, "X509_free");
        load(a.X509_set_version, "X509_set_version");
        load(a.X509_get_serialNumber, "X509_get_serialNumber");
        load(a.ASN1_INTEGER_set, "ASN1_INTEGER_set");
        load(a.X509_gmtime_adj, "X509_gmtime_adj");
        load(a.X509_getm_notBefore, "X509_getm_notBefore");
        load(a.X509_getm_notAfter, "X509_getm_notAfter");
        load(a.X509_set_pubkey, "X509_set_pubkey");
        load(a.X509_get_subject_name, "X509_get_subject_name");
        load(a.X509_NAME_add_entry_by_txt, "X509_NAME_add_entry_by_txt");
        load(a.X509_set_issuer_name, "X509_set_issuer_name");
        load(a.X509_sign, "X509_sign");
        load(a.EVP_sha256, "EVP_sha256");
        load(a.EVP_PKEY_free, "EVP_PKEY_free");
        load(a.EVP_RSA_gen, "EVP_RSA_gen");
        load(a.EVP_PKEY_CTX_new_id, "EVP_PKEY_CTX_new_id");
        load(a.EVP_PKEY_CTX_free, "EVP_PKEY_CTX_free");
        load(a.EVP_PKEY_keygen_init, "EVP_PKEY_keygen_init");
        load(a.EVP_PKEY_CTX_ctrl, "EVP_PKEY_CTX_ctrl");
        load(a.EVP_PKEY_keygen, "EVP_PKEY_keygen");
        load(a.ERR_get_error, "ERR_get_error");
        load(a.ERR_error_string_n, "ERR_error_string_n");

        if (a.TLS_server_method && a.TLS_client_method && a.SSL_CTX_new && a.SSL_CTX_free &&
            a.SSL_new && a.SSL_free && a.SSL_set_fd && a.SSL_accept && a.SSL_connect &&
            a.SSL_read && a.SSL_write && a.SSL_get_error) {
            if (a.OPENSSL_init_ssl) a.OPENSSL_init_ssl(0, nullptr);
            a.loaded = true;
        }
        return a;
    }();
    return api;
}

auto ssl_err_str(const OpenSslApi& api) -> std::string {
    if (!api.ERR_get_error || !api.ERR_error_string_n) return "openssl error";
    unsigned long e = api.ERR_get_error();
    if (e == 0) return "openssl error";
    char buf[256]{};
    api.ERR_error_string_n(e, buf, sizeof(buf));
    return std::string(buf);
}

int tls_read_bridge(void* ssl, void* buf, int n) {
    const auto& api = openssl();
    return api.SSL_read ? api.SSL_read(ssl, buf, n) : -1;
}

int tls_write_bridge(void* ssl, const void* buf, int n) {
    const auto& api = openssl();
    return api.SSL_write ? api.SSL_write(ssl, buf, n) : -1;
}

void tls_free_bridge(void* ssl, void* ctx) {
    const auto& api = openssl();
    if (ssl) {
        if (api.SSL_shutdown) (void)api.SSL_shutdown(ssl);
        if (api.SSL_free) api.SSL_free(ssl);
    }
    if (ctx && api.SSL_CTX_free) {
        api.SSL_CTX_free(ctx);
    }
}

int tls_pending_bridge(void* ssl) {
    const auto& api = openssl();
    return (ssl && api.SSL_pending) ? api.SSL_pending(ssl) : 0;
}

auto classify_io_impl(const OpenSslApi& api, void* ssl, int ret) -> int {
    int err = api.SSL_get_error(ssl, ret);
    if (err == kSslErrorWantRead) return CFIRE_NET_IO_WANT_READ;
    if (err == kSslErrorWantWrite) return CFIRE_NET_IO_WANT_WRITE;
    if (err == kSslErrorZeroReturn) return CFIRE_NET_IO_EOF;
    return CFIRE_NET_IO_ERROR;
}

} // namespace

struct cfire_tls_ctx_s {
    std::atomic<std::size_t> refs{1};
    void* ssl_ctx{nullptr};
};

extern "C" {

int cfire_tls_available(void) {
    return openssl().loaded ? 1 : 0;
}

int cfire_tls_generate_self_signed_pem(
    const char* cn_ptr,
    size_t cn_len,
    int days,
    cfire_owned_str* out_cert_pem,
    cfire_owned_str* out_key_pem,
    cfire_error* out_err
) {
    if (out_cert_pem) *out_cert_pem = cfire_owned_str{};
    if (out_key_pem) *out_key_pem = cfire_owned_str{};
    const auto& api = openssl();
    if (!api.loaded || !api.X509_new || !api.X509_free || !api.EVP_PKEY_free ||
        !api.BIO_new || !api.BIO_s_mem || !api.BIO_free || !api.BIO_ctrl ||
        !api.PEM_write_bio_X509 || !api.PEM_write_bio_PrivateKey || !api.X509_sign || !api.EVP_sha256) {
        cfire::abi::set_err(out_err, "OpenSSL library not found; cannot generate self-signed certificate");
        return 0;
    }

    std::string cn = (cn_ptr && cn_len > 0) ? std::string(cn_ptr, cn_len) : std::string("localhost");
    void* pkey = nullptr;
    if (api.EVP_RSA_gen) {
        pkey = api.EVP_RSA_gen(2048);
    } else if (api.EVP_PKEY_CTX_new_id && api.EVP_PKEY_keygen_init && api.EVP_PKEY_keygen) {
        void* kctx = api.EVP_PKEY_CTX_new_id(kEvpPkeyRsa, nullptr);
        if (kctx) {
            if (api.EVP_PKEY_keygen_init(kctx) > 0) {
                if (api.EVP_PKEY_CTX_ctrl) {
                    (void)api.EVP_PKEY_CTX_ctrl(kctx, kEvpPkeyRsa, kEvpPkeyOpKeygen, kEvpPkeyCtrlRsaKeygenBits, 2048, nullptr);
                }
                (void)api.EVP_PKEY_keygen(kctx, &pkey);
            }
            if (api.EVP_PKEY_CTX_free) api.EVP_PKEY_CTX_free(kctx);
        }
    }
    if (!pkey) {
        cfire::abi::set_err(out_err, "failed to generate RSA 2048 key: " + ssl_err_str(api));
        return 0;
    }

    void* x509 = api.X509_new();
    if (!x509) {
        api.EVP_PKEY_free(pkey);
        cfire::abi::set_err(out_err, "X509_new failed");
        return 0;
    }

    if (api.X509_set_version) api.X509_set_version(x509, 2);
    if (api.X509_get_serialNumber && api.ASN1_INTEGER_set) {
        api.ASN1_INTEGER_set(api.X509_get_serialNumber(x509), 1);
    }
    if (api.X509_gmtime_adj) {
        void* nb = api.X509_getm_notBefore ? api.X509_getm_notBefore(x509) : nullptr;
        void* na = api.X509_getm_notAfter ? api.X509_getm_notAfter(x509) : nullptr;
        if (nb) api.X509_gmtime_adj(nb, 0);
        if (na) api.X509_gmtime_adj(na, static_cast<long>(days) * 86400L);
    }
    if (api.X509_set_pubkey) api.X509_set_pubkey(x509, pkey);
    if (api.X509_get_subject_name && api.X509_NAME_add_entry_by_txt && api.X509_set_issuer_name) {
        void* name = api.X509_get_subject_name(x509);
        if (name) {
            api.X509_NAME_add_entry_by_txt(name, "CN", 0x1001, reinterpret_cast<const unsigned char*>(cn.c_str()), -1, -1, 0);
            api.X509_set_issuer_name(x509, name);
        }
    }
    if (!api.X509_sign(x509, pkey, api.EVP_sha256())) {
        api.X509_free(x509);
        api.EVP_PKEY_free(pkey);
        cfire::abi::set_err(out_err, "X509_sign failed: " + ssl_err_str(api));
        return 0;
    }

    auto read_bio = [&](void* bio) -> std::string {
        char* data = nullptr;
        // BIO_CTRL_INFO = 3
        long len = api.BIO_ctrl(bio, 3, 0, &data);
        if (len <= 0 || !data) return {};
        return std::string(data, static_cast<std::size_t>(len));
    };

    void* cert_bio = api.BIO_new(api.BIO_s_mem());
    void* key_bio = api.BIO_new(api.BIO_s_mem());
    std::string cert_pem;
    std::string key_pem;
    if (cert_bio && key_bio &&
        api.PEM_write_bio_X509(cert_bio, x509) == 1 &&
        api.PEM_write_bio_PrivateKey(key_bio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1) {
        cert_pem = read_bio(cert_bio);
        key_pem = read_bio(key_bio);
    }
    if (cert_bio) api.BIO_free(cert_bio);
    if (key_bio) api.BIO_free(key_bio);
    api.X509_free(x509);
    api.EVP_PKEY_free(pkey);

    if (cert_pem.empty() || key_pem.empty()) {
        cfire::abi::set_err(out_err, "failed to serialize self-signed certificate/key PEM");
        return 0;
    }
    if (out_cert_pem) *out_cert_pem = cfire_owned_str_copy(cert_pem.data(), cert_pem.size());
    if (out_key_pem) *out_key_pem = cfire_owned_str_copy(key_pem.data(), key_pem.size());
    return 1;
}

int cfire_tls_ctx_from_files(
    const char* cert_file,
    size_t cert_len,
    const char* key_file,
    size_t key_len,
    cfire_tls_ctx_t* out_ctx,
    cfire_error* out_err
) {
    if (out_ctx) *out_ctx = nullptr;
    const auto& api = openssl();
    if (!api.loaded) {
        cfire::abi::set_err(out_err, "OpenSSL library not found");
        return 0;
    }
    void* ctx = api.SSL_CTX_new(api.TLS_server_method());
    if (!ctx) {
        cfire::abi::set_err(out_err, "SSL_CTX_new failed: " + ssl_err_str(api));
        return 0;
    }
    std::string cpath(cert_file ? cert_file : "", cert_len);
    std::string kpath(key_file ? key_file : "", key_len);
    if (!api.SSL_CTX_use_certificate_chain_file ||
        api.SSL_CTX_use_certificate_chain_file(ctx, cpath.c_str()) != 1) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "failed to load certificate file: " + cpath);
        return 0;
    }
    if (!api.SSL_CTX_use_PrivateKey_file ||
        api.SSL_CTX_use_PrivateKey_file(ctx, kpath.c_str(), kSslFiletypePem) != 1) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "failed to load private key file: " + kpath);
        return 0;
    }
    if (api.SSL_CTX_check_private_key && api.SSL_CTX_check_private_key(ctx) != 1) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "certificate and private key do not match");
        return 0;
    }
    if (out_ctx) *out_ctx = new cfire_tls_ctx_s{1, ctx};
    else api.SSL_CTX_free(ctx);
    return 1;
}

int cfire_tls_ctx_from_pem(
    const char* cert_pem,
    size_t cert_len,
    const char* key_pem,
    size_t key_len,
    cfire_tls_ctx_t* out_ctx,
    cfire_error* out_err
) {
    if (out_ctx) *out_ctx = nullptr;
    const auto& api = openssl();
    if (!api.loaded || !api.BIO_new_mem_buf || !api.BIO_free || !api.PEM_read_bio_X509 ||
        !api.PEM_read_bio_PrivateKey || !api.SSL_CTX_use_certificate || !api.SSL_CTX_use_PrivateKey ||
        !api.X509_free || !api.EVP_PKEY_free) {
        cfire::abi::set_err(out_err, "OpenSSL library not found or incomplete for PEM load");
        return 0;
    }
    void* ctx = api.SSL_CTX_new(api.TLS_server_method());
    if (!ctx) {
        cfire::abi::set_err(out_err, "SSL_CTX_new failed");
        return 0;
    }
    void* cbio = api.BIO_new_mem_buf(cert_pem, static_cast<int>(cert_len));
    void* cert = cbio ? api.PEM_read_bio_X509(cbio, nullptr, nullptr, nullptr) : nullptr;
    if (cbio) api.BIO_free(cbio);
    if (!cert) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "invalid certificate PEM: " + ssl_err_str(api));
        return 0;
    }
    int ok_c = api.SSL_CTX_use_certificate(ctx, cert);
    api.X509_free(cert);
    if (ok_c != 1) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "SSL_CTX_use_certificate failed");
        return 0;
    }
    void* kbio = api.BIO_new_mem_buf(key_pem, static_cast<int>(key_len));
    void* pkey = kbio ? api.PEM_read_bio_PrivateKey(kbio, nullptr, nullptr, nullptr) : nullptr;
    if (kbio) api.BIO_free(kbio);
    if (!pkey) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "invalid private key PEM: " + ssl_err_str(api));
        return 0;
    }
    int ok_k = api.SSL_CTX_use_PrivateKey(ctx, pkey);
    api.EVP_PKEY_free(pkey);
    if (ok_k != 1) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "SSL_CTX_use_PrivateKey failed");
        return 0;
    }
    if (api.SSL_CTX_check_private_key && api.SSL_CTX_check_private_key(ctx) != 1) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "PEM certificate and key do not match");
        return 0;
    }
    if (out_ctx) *out_ctx = new cfire_tls_ctx_s{1, ctx};
    else api.SSL_CTX_free(ctx);
    return 1;
}

void cfire_tls_ctx_retain(cfire_tls_ctx_t ctx) {
    if (ctx) ctx->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_tls_ctx_release(cfire_tls_ctx_t ctx) {
    if (!ctx) return;
    if (ctx->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        if (ctx->ssl_ctx && openssl().SSL_CTX_free) {
            openssl().SSL_CTX_free(ctx->ssl_ctx);
        }
        delete ctx;
    }
}

int cfire_tls_ctx_valid(cfire_tls_ctx_t ctx) {
    return (ctx && ctx->ssl_ctx != nullptr) ? 1 : 0;
}

int cfire_tls_ctx_wrap_server(cfire_tls_ctx_t ctx, cfire_tcp_conn_t conn, cfire_error* out_err) {
    if (!ctx || !ctx->ssl_ctx || !conn) {
        cfire::abi::set_err(out_err, "invalid TLS server context or connection");
        return 0;
    }
    const auto& api = openssl();
    if (!api.loaded) {
        cfire::abi::set_err(out_err, "OpenSSL not available");
        return 0;
    }
    void* ssl = api.SSL_new(ctx->ssl_ctx);
    if (!ssl) {
        cfire::abi::set_err(out_err, "SSL_new failed");
        return 0;
    }
    api.SSL_set_fd(ssl, cfire_tcp_conn_fd(conn));
    int ret = api.SSL_accept(ssl);
    if (ret != 1) {
        api.SSL_free(ssl);
        cfire::abi::set_err(out_err, "TLS server handshake failed: " + ssl_err_str(api));
        return 0;
    }
    cfire_tcp_conn_enable_tls(conn, cfire_tls_stream_vtable{
        ssl, nullptr, tls_read_bridge, tls_write_bridge, tls_free_bridge, tls_pending_bridge
    });
    return 1;
}

int cfire_tls_ctx_begin_accept(cfire_tls_ctx_t ctx, cfire_tcp_conn_t conn) {
    if (!ctx || !ctx->ssl_ctx || !conn) return 0;
    const auto& api = openssl();
    if (!api.loaded) return 0;
    void* ssl = api.SSL_new(ctx->ssl_ctx);
    if (!ssl) return 0;
    api.SSL_set_fd(ssl, cfire_tcp_conn_fd(conn));
    cfire_tcp_conn_enable_tls(conn, cfire_tls_stream_vtable{
        ssl, nullptr, tls_read_bridge, tls_write_bridge, tls_free_bridge, tls_pending_bridge
    });
    return 1;
}

int cfire_tls_continue_accept(cfire_tcp_conn_t conn) {
    if (!conn) return CFIRE_NET_IO_ERROR;
    void* ssl = cfire_tcp_conn_tls_handle(conn);
    if (!ssl) return CFIRE_NET_IO_ERROR;
    const auto& api = openssl();
    int ret = api.SSL_accept(ssl);
    return ret == 1 ? CFIRE_NET_IO_OK : classify_io_impl(api, ssl, ret);
}

int cfire_tls_read_some(cfire_tcp_conn_t conn, uint8_t* buf, size_t cap, size_t* out_n) {
    if (out_n) *out_n = 0;
    if (!conn) return CFIRE_NET_IO_ERROR;
    void* ssl = cfire_tcp_conn_tls_handle(conn);
    if (!ssl) return CFIRE_NET_IO_ERROR;
    const auto& api = openssl();
    int r = api.SSL_read(ssl, buf, static_cast<int>(cap));
    if (r > 0) {
        if (out_n) *out_n = static_cast<size_t>(r);
        return CFIRE_NET_IO_OK;
    }
    return classify_io_impl(api, ssl, r);
}

int cfire_tls_pending(cfire_tcp_conn_t conn) {
    if (!conn) return 0;
    return tls_pending_bridge(cfire_tcp_conn_tls_handle(conn));
}

int cfire_tls_ssl_read(void* ssl, void* buf, int n) {
    return tls_read_bridge(ssl, buf, n);
}

int cfire_tls_ssl_write(void* ssl, const void* buf, int n) {
    return tls_write_bridge(ssl, buf, n);
}

void cfire_tls_ssl_free(void* ssl, void* ctx) {
    tls_free_bridge(ssl, ctx);
}

int cfire_tls_wrap_client(
    cfire_tcp_conn_t conn,
    const char* sni_ptr,
    size_t sni_len,
    int verify_peer,
    const char* ca_ptr,
    size_t ca_len,
    cfire_error* out_err
) {
    if (!conn) {
        cfire::abi::set_err(out_err, "tls wrap_client: null tcp connection");
        return 0;
    }
    const auto& api = openssl();
    if (!api.loaded) {
        cfire::abi::set_err(out_err, "OpenSSL library not found; cannot open TLS connection");
        return 0;
    }
    void* ctx = api.SSL_CTX_new(api.TLS_client_method());
    if (!ctx) {
        cfire::abi::set_err(out_err, "SSL_CTX_new client failed");
        return 0;
    }
    std::string ca_file = (ca_ptr && ca_len > 0) ? std::string(ca_ptr, ca_len) : std::string{};
    if (verify_peer) {
        if (api.SSL_CTX_set_verify) api.SSL_CTX_set_verify(ctx, kSslVerifyPeer, nullptr);
        if (!ca_file.empty()) {
            if (!api.SSL_CTX_load_verify_locations ||
                api.SSL_CTX_load_verify_locations(ctx, ca_file.c_str(), nullptr) != 1) {
                api.SSL_CTX_free(ctx);
                cfire::abi::set_err(out_err, "failed to load TLS CA file: " + ca_file);
                return 0;
            }
        } else if (api.SSL_CTX_set_default_verify_paths) {
            (void)api.SSL_CTX_set_default_verify_paths(ctx);
        }
    } else if (api.SSL_CTX_set_verify) {
        api.SSL_CTX_set_verify(ctx, kSslVerifyNone, nullptr);
    }

    void* ssl = api.SSL_new(ctx);
    if (!ssl) {
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "SSL_new client failed");
        return 0;
    }
    std::string server_name = (sni_ptr && sni_len > 0) ? std::string(sni_ptr, sni_len) : std::string{};
    if (!server_name.empty()) {
        if (api.SSL_ctrl) {
            api.SSL_ctrl(ssl, kSslCtrlSetTlsextHostname, kTlsextNametypeHostName, const_cast<char*>(server_name.c_str()));
        }
        if (verify_peer && api.SSL_set1_host) {
            (void)api.SSL_set1_host(ssl, server_name.c_str());
        }
    }
    api.SSL_set_fd(ssl, cfire_tcp_conn_fd(conn));
    int ret = api.SSL_connect(ssl);
    if (ret != 1) {
        std::string msg = ssl_err_str(api);
        api.SSL_free(ssl);
        api.SSL_CTX_free(ctx);
        cfire::abi::set_err(out_err, "TLS client handshake failed: " + msg);
        return 0;
    }
    cfire_tcp_conn_enable_tls(conn, cfire_tls_stream_vtable{
        ssl, ctx, tls_read_bridge, tls_write_bridge, tls_free_bridge, tls_pending_bridge
    });
    return 1;
}

} // extern "C"
