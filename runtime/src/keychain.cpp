// runtime/src/keychain.cpp — core:keychain C-ABI Implementation (libcfire_keychain.a)

#include "../abi/cfire_keychain_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__APPLE__) && !defined(PLATFORM_WEB)
#include <TargetConditionals.h>
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <dlfcn.h>
#include <objc/message.h>
#include <objc/runtime.h>
#ifndef CFIRE_OBJC_AUTORELEASE_DECLARED
#define CFIRE_OBJC_AUTORELEASE_DECLARED 1
extern "C" {
void* objc_autoreleasePoolPush(void);
void objc_autoreleasePoolPop(void*);
}
#endif
#ifndef CFIRE_OBJC_STACK_BLOCK_DECLARED
#define CFIRE_OBJC_STACK_BLOCK_DECLARED 1
extern "C" {
extern void* _NSConcreteStackBlock[];
}
#endif
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#include <wincred.h>
#endif

namespace {

auto memory_fallback_store() -> std::pair<std::mutex&, std::unordered_map<std::string, std::string>&> {
    static std::mutex mu;
    static std::unordered_map<std::string, std::string> store;
    return {mu, store};
}

bool is_headless_test() noexcept {
    if (!cfire_rt_is_test_mode()) return false;
    if (const char* env_h = std::getenv("CFIRE_HEADLESS_TEST"); env_h && std::string_view(env_h) == "1") {
        return true;
    }
    return false;
}

auto mock_biometric_slot() -> std::pair<std::mutex&, std::string&> {
    static std::mutex mu;
    static std::string mode;
    return {mu, mode};
}

[[maybe_unused]] auto posix_shell_quote(std::string_view s) -> std::string {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

#if defined(_WIN32)
auto utf8_to_wide(std::string_view s) -> std::wstring {
    if (s.empty()) return {};
    int needed = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}
#endif

#if defined(__APPLE__) && !defined(PLATFORM_WEB)
auto kc_objc_cls(const char* name) noexcept -> void* {
#if defined(__OBJC__) && __has_feature(objc_arc)
    return (__bridge void*)objc_getClass(name);
#else
    return reinterpret_cast<void*>(objc_getClass(name));
#endif
}

auto ns_error_info(void* err_obj, std::string_view fallback) -> std::pair<int, std::string> {
    if (!err_obj) return {0, std::string(fallback)};
    using FnCode = long (*)(void*, SEL);
    using FnObj = void* (*)(void*, SEL);
    using FnUtf8 = const char* (*)(void*, SEL);
    long code = reinterpret_cast<FnCode>(objc_msgSend)(err_obj, sel_registerName("code"));
    void* desc_ns = reinterpret_cast<FnObj>(objc_msgSend)(err_obj, sel_registerName("localizedDescription"));
    const char* desc_c = desc_ns ? reinterpret_cast<FnUtf8>(objc_msgSend)(desc_ns, sel_registerName("UTF8String")) : nullptr;
    std::string msg = (desc_c && *desc_c) ? std::string(desc_c) : std::string(fallback);
    return {static_cast<int>(code), std::move(msg)};
}

auto is_gui_main_thread() noexcept -> bool {
    void* nsthread_cls = kc_objc_cls("NSThread");
    if (!nsthread_cls) return false;
    using FnBool = BOOL (*)(void*, SEL);
    if (reinterpret_cast<FnBool>(objc_msgSend)(nsthread_cls, sel_registerName("isMainThread")) == 0) {
        return false;
    }
#if !CFIRE_TARGET_IOS
    void* ns_app_sym = ::dlsym(RTLD_DEFAULT, "NSApp");
    if (!ns_app_sym) return false;
    void* app = *reinterpret_cast<void**>(ns_app_sym);
    if (!app) return false;
    return reinterpret_cast<FnBool>(objc_msgSend)(app, sel_registerName("isRunning")) != 0;
#else
    void* uiapp_cls = kc_objc_cls("UIApplication");
    if (!uiapp_cls) return false;
    using FnApp = void* (*)(void*, SEL);
    void* app = reinterpret_cast<FnApp>(objc_msgSend)(uiapp_cls, sel_registerName("sharedApplication"));
    return app != nullptr;
#endif
}

struct LaReplyResult {
    bool ok = false;
    bool has_error = false;
    int err_code = 0;
    std::string err_msg{};
};

struct LaReplyState {
    std::promise<LaReplyResult> promise{};
    std::atomic<bool> completed{false};
};

struct LaBlockDescriptor {
    unsigned long reserved;
    unsigned long size;
    void (*copy_helper)(void* dst, void* src);
    void (*dispose_helper)(void* src);
};

struct LaReplyBlock {
    void* isa;
    int flags;
    int reserved;
    void (*invoke)(void*, BOOL, void*);
    const LaBlockDescriptor* descriptor;
    std::shared_ptr<LaReplyState>* state_holder;
};

void la_block_copy(void* dst_raw, void* src_raw) {
    auto* dst = static_cast<LaReplyBlock*>(dst_raw);
    auto* src = static_cast<LaReplyBlock*>(src_raw);
    dst->state_holder = new std::shared_ptr<LaReplyState>(*src->state_holder);
}

void la_block_dispose(void* src_raw) {
    auto* src = static_cast<LaReplyBlock*>(src_raw);
    delete src->state_holder;
    src->state_holder = nullptr;
}

void la_block_invoke(void* blk_raw, BOOL success, void* err_obj) {
    void* pool = ::objc_autoreleasePoolPush();
    auto pool_guard = cfire::scope_exit([&] { ::objc_autoreleasePoolPop(pool); });

    auto* blk = static_cast<LaReplyBlock*>(blk_raw);
    if (!blk || !blk->state_holder || !*blk->state_holder) return;
    auto state = *blk->state_holder;
    if (state->completed.exchange(true, std::memory_order_acq_rel)) return;

    if (success != 0) {
        state->promise.set_value(LaReplyResult{true, false, 0, {}});
        return;
    }
    if (err_obj) {
        auto [code, desc] = ns_error_info(err_obj, "biometric evaluation failed");
        if (code == -1 || code == -2) {
            state->promise.set_value(LaReplyResult{false, false, 0, {}});
        } else {
            state->promise.set_value(LaReplyResult{false, true, code, std::move(desc)});
        }
        return;
    }
    state->promise.set_value(LaReplyResult{false, false, 0, {}});
}
#endif

} // namespace

extern "C" {

cfire_status_t cfire_keychain_set(
    cfire_str_view service,
    cfire_str_view account,
    cfire_bytes_view secret,
    cfire_error* out_err
) {
    std::string_view svc_sv = cfire::abi::to_sv(service);
    std::string_view acc_sv = cfire::abi::to_sv(account);
    std::span<const std::uint8_t> sec_sp(secret.ptr, secret.len);
    std::string_view sec_sv(reinterpret_cast<const char*>(sec_sp.data()), sec_sp.size());

    if (svc_sv.empty() || acc_sv.empty()) {
        cfire::abi::set_err(out_err, "keychain.set requires non-empty service and account");
        return 1;
    }
    if (is_headless_test()) {
        std::string key_id = std::format("{}:{}", svc_sv, acc_sv);
        auto [mu, store] = memory_fallback_store();
        std::lock_guard<std::mutex> lk(mu);
        store[key_id] = std::string(sec_sv);
        return CFIRE_OK;
    }

#if defined(__APPLE__) && !defined(PLATFORM_WEB)
    CFStringRef cf_service = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(svc_sv.data()), static_cast<CFIndex>(svc_sv.size()),
        kCFStringEncodingUTF8, false);
    CFStringRef cf_account = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(acc_sv.data()), static_cast<CFIndex>(acc_sv.size()),
        kCFStringEncodingUTF8, false);
    CFDataRef cf_secret = CFDataCreate(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(sec_sv.data()), static_cast<CFIndex>(sec_sv.size()));

    auto guard = cfire::scope_exit([&] {
        if (cf_service) CFRelease(cf_service);
        if (cf_account) CFRelease(cf_account);
        if (cf_secret) CFRelease(cf_secret);
    });
    if (!cf_service || !cf_account || !cf_secret) {
        cfire::abi::set_err(out_err, "keychain.set failed to allocate CoreFoundation objects");
        return 1;
    }

    const void* query_keys[] = { kSecClass, kSecAttrService, kSecAttrAccount };
    const void* query_vals[] = { kSecClassGenericPassword, cf_service, cf_account };
    CFDictionaryRef query = CFDictionaryCreate(kCFAllocatorDefault, query_keys, query_vals, 3,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    auto q_guard = cfire::scope_exit([&] { if (query) CFRelease(query); });

    const void* upd_keys[] = { kSecValueData };
    const void* upd_vals[] = { cf_secret };
    CFDictionaryRef upd_dict = CFDictionaryCreate(kCFAllocatorDefault, upd_keys, upd_vals, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    auto u_guard = cfire::scope_exit([&] { if (upd_dict) CFRelease(upd_dict); });
    OSStatus upd_status = SecItemUpdate(query, upd_dict);
    if (upd_status == errSecSuccess) return CFIRE_OK;
    if (upd_status != errSecItemNotFound) {
        cfire::abi::set_err(out_err, std::format("macOS Keychain SecItemUpdate failed (OSStatus {})", static_cast<int>(upd_status)));
        return 1;
    }

    const void* add_keys[] = { kSecClass, kSecAttrService, kSecAttrAccount, kSecValueData };
    const void* add_vals[] = { kSecClassGenericPassword, cf_service, cf_account, cf_secret };
    CFDictionaryRef add_dict = CFDictionaryCreate(kCFAllocatorDefault, add_keys, add_vals, 4,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    auto a_guard = cfire::scope_exit([&] { if (add_dict) CFRelease(add_dict); });

    OSStatus status = SecItemAdd(add_dict, nullptr);
    if (status != errSecSuccess) {
        cfire::abi::set_err(out_err, std::format("macOS Keychain SecItemAdd failed (OSStatus {})", static_cast<int>(status)));
        return 1;
    }
    return CFIRE_OK;
#elif defined(__linux__) && !defined(PLATFORM_WEB)
    std::string q_svc = posix_shell_quote(svc_sv);
    std::string q_acc = posix_shell_quote(acc_sv);
    std::string cmd = std::format(
        "secret-tool store --label={} service {} account {} >/dev/null 2>&1",
        q_svc, q_svc, q_acc);
    FILE* pipe = ::popen(cmd.c_str(), "w");
    if (!pipe) {
        cfire::abi::set_err(out_err, "keychain.set failed to spawn secret-tool");
        return 1;
    }
    bool write_ok = true;
    if (!sec_sv.empty()) {
        write_ok = (std::fwrite(sec_sv.data(), 1, sec_sv.size(), pipe) == sec_sv.size());
    }
    int rc = ::pclose(pipe);
    if (!write_ok || rc != 0) {
        cfire::abi::set_err(out_err, "keychain.set failed: secret-tool store returned an error (ensure libsecret-tools and D-Bus session are active)");
        return 1;
    }
    return CFIRE_OK;
#elif defined(_WIN32)
    if (sec_sv.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        cfire::abi::set_err(out_err, std::format("keychain.set secret exceeds Windows Credential Manager limit ({} bytes)", CRED_MAX_CREDENTIAL_BLOB_SIZE));
        return 1;
    }
    std::wstring target_name = utf8_to_wide(std::format("{}/{}", svc_sv, acc_sv));
    std::wstring user_name = utf8_to_wide(acc_sv);
    std::vector<BYTE> blob(sec_sv.begin(), sec_sv.end());
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = target_name.data();
    cred.CredentialBlobSize = static_cast<DWORD>(blob.size());
    cred.CredentialBlob = blob.empty() ? nullptr : blob.data();
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.UserName = user_name.data();
    if (!::CredWriteW(&cred, 0)) {
        cfire::abi::set_err(out_err, std::format("Windows CredWriteW failed (error {})", static_cast<unsigned long>(::GetLastError())));
        return 1;
    }
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "keychain.set is not supported on this platform");
    return 1;
#endif
}

cfire_status_t cfire_keychain_get(
    cfire_str_view service,
    cfire_str_view account,
    cfire_owned_str* out_secret,
    cfire_error* out_err
) {
    if (!out_secret) return 1;
    *out_secret = cfire_owned_str{nullptr, 0, 0};
    std::string_view svc_sv = cfire::abi::to_sv(service);
    std::string_view acc_sv = cfire::abi::to_sv(account);

    if (svc_sv.empty() || acc_sv.empty()) {
        cfire::abi::set_err(out_err, "keychain.get requires non-empty service and account");
        return 1;
    }
    if (is_headless_test()) {
        std::string key_id = std::format("{}:{}", svc_sv, acc_sv);
        auto [mu, store] = memory_fallback_store();
        std::lock_guard<std::mutex> lk(mu);
        if (auto it = store.find(key_id); it != store.end()) {
            *out_secret = cfire_owned_str_copy(it->second.data(), it->second.size());
            return CFIRE_OK;
        }
        cfire::abi::set_err(out_err, std::format("keychain item not found for service='{}', account='{}'", svc_sv, acc_sv));
        return 1;
    }

#if defined(__APPLE__) && !defined(PLATFORM_WEB)
    CFStringRef cf_service = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(svc_sv.data()), static_cast<CFIndex>(svc_sv.size()),
        kCFStringEncodingUTF8, false);
    CFStringRef cf_account = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(acc_sv.data()), static_cast<CFIndex>(acc_sv.size()),
        kCFStringEncodingUTF8, false);
    auto guard = cfire::scope_exit([&] {
        if (cf_service) CFRelease(cf_service);
        if (cf_account) CFRelease(cf_account);
    });

    const void* query_keys[] = { kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnData, kSecMatchLimit };
    const void* query_vals[] = { kSecClassGenericPassword, cf_service, cf_account, kCFBooleanTrue, kSecMatchLimitOne };
    CFDictionaryRef query = CFDictionaryCreate(kCFAllocatorDefault, query_keys, query_vals, 5,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    auto q_guard = cfire::scope_exit([&] { if (query) CFRelease(query); });

    CFTypeRef result = nullptr;
    OSStatus status = SecItemCopyMatching(query, &result);
    if (status == errSecSuccess && result != nullptr) {
        CFDataRef data = static_cast<CFDataRef>(result);
        *out_secret = cfire_owned_str_copy(
            reinterpret_cast<const char*>(CFDataGetBytePtr(data)),
            static_cast<std::size_t>(CFDataGetLength(data)));
        CFRelease(result);
        return CFIRE_OK;
    }
    cfire::abi::set_err(out_err, std::format("keychain item not found for service='{}', account='{}' (OSStatus {})",
        svc_sv, acc_sv, static_cast<int>(status)));
    return 1;
#elif defined(__linux__) && !defined(PLATFORM_WEB)
    std::string q_svc = posix_shell_quote(svc_sv);
    std::string q_acc = posix_shell_quote(acc_sv);
    std::string cmd = std::format("secret-tool lookup service {} account {} 2>/dev/null", q_svc, q_acc);
    FILE* pipe = ::popen(cmd.c_str(), "r");
    if (!pipe) {
        cfire::abi::set_err(out_err, "keychain.get failed to spawn secret-tool");
        return 1;
    }
    std::string out;
    char buf[512];
    while (std::size_t n = std::fread(buf, 1, sizeof(buf), pipe)) {
        out.append(buf, n);
    }
    int rc = ::pclose(pipe);
    if (rc != 0) {
        cfire::abi::set_err(out_err, std::format("keychain item not found for service='{}', account='{}'", svc_sv, acc_sv));
        return 1;
    }
    if (!out.empty() && out.back() == '\n') {
        out.pop_back();
    }
    *out_secret = cfire_owned_str_copy(out.data(), out.size());
    return CFIRE_OK;
#elif defined(_WIN32)
    std::wstring target_name = utf8_to_wide(std::format("{}/{}", svc_sv, acc_sv));
    PCREDENTIALW pcred = nullptr;
    if (::CredReadW(target_name.c_str(), CRED_TYPE_GENERIC, 0, &pcred) && pcred != nullptr) {
        *out_secret = cfire_owned_str_copy(
            reinterpret_cast<const char*>(pcred->CredentialBlob),
            static_cast<std::size_t>(pcred->CredentialBlobSize));
        ::CredFree(pcred);
        return CFIRE_OK;
    }
    cfire::abi::set_err(out_err, std::format("keychain item not found for service='{}', account='{}'", svc_sv, acc_sv));
    return 1;
#else
    cfire::abi::set_err(out_err, "keychain.get is not supported on this platform");
    return 1;
#endif
}

cfire_status_t cfire_keychain_delete_password(
    cfire_str_view service,
    cfire_str_view account,
    cfire_error* out_err
) {
    std::string_view svc_sv = cfire::abi::to_sv(service);
    std::string_view acc_sv = cfire::abi::to_sv(account);
    if (svc_sv.empty() || acc_sv.empty()) {
        cfire::abi::set_err(out_err, "keychain.delete_password requires non-empty service and account");
        return 1;
    }
    if (is_headless_test()) {
        std::string key_id = std::format("{}:{}", svc_sv, acc_sv);
        auto [mu, store] = memory_fallback_store();
        std::lock_guard<std::mutex> lk(mu);
        store.erase(key_id);
        return CFIRE_OK;
    }

#if defined(__APPLE__) && !defined(PLATFORM_WEB)
    CFStringRef cf_service = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(svc_sv.data()), static_cast<CFIndex>(svc_sv.size()),
        kCFStringEncodingUTF8, false);
    CFStringRef cf_account = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(acc_sv.data()), static_cast<CFIndex>(acc_sv.size()),
        kCFStringEncodingUTF8, false);
    auto guard = cfire::scope_exit([&] {
        if (cf_service) CFRelease(cf_service);
        if (cf_account) CFRelease(cf_account);
    });

    const void* query_keys[] = { kSecClass, kSecAttrService, kSecAttrAccount };
    const void* query_vals[] = { kSecClassGenericPassword, cf_service, cf_account };
    CFDictionaryRef query = CFDictionaryCreate(kCFAllocatorDefault, query_keys, query_vals, 3,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    auto q_guard = cfire::scope_exit([&] { if (query) CFRelease(query); });

    OSStatus status = SecItemDelete(query);
    if (status != errSecSuccess && status != errSecItemNotFound) {
        cfire::abi::set_err(out_err, std::format("macOS Keychain SecItemDelete failed (OSStatus {})", static_cast<int>(status)));
        return 1;
    }
    return CFIRE_OK;
#elif defined(__linux__) && !defined(PLATFORM_WEB)
    std::string cmd = std::format(
        "secret-tool clear service {} account {} >/dev/null 2>&1",
        posix_shell_quote(svc_sv), posix_shell_quote(acc_sv));
    FILE* pipe = ::popen(cmd.c_str(), "r");
    if (!pipe) {
        cfire::abi::set_err(out_err, "keychain.delete_password failed to spawn secret-tool");
        return 1;
    }
    int rc = ::pclose(pipe);
    if (rc != 0) {
        cfire::abi::set_err(out_err, "keychain.delete_password failed: secret-tool clear returned an error");
        return 1;
    }
    return CFIRE_OK;
#elif defined(_WIN32)
    std::wstring target_name = utf8_to_wide(std::format("{}/{}", svc_sv, acc_sv));
    if (!::CredDeleteW(target_name.c_str(), CRED_TYPE_GENERIC, 0)) {
        DWORD err = ::GetLastError();
        if (err != ERROR_NOT_FOUND) {
            cfire::abi::set_err(out_err, std::format("Windows CredDeleteW failed (error {})", static_cast<unsigned long>(err)));
            return 1;
        }
    }
    return CFIRE_OK;
#else
    cfire::abi::set_err(out_err, "keychain.delete_password is not supported on this platform");
    return 1;
#endif
}

cfire_status_t cfire_keychain_authenticate_biometric(
    cfire_str_view reason,
    bool allow_passcode,
    bool* out_ok,
    cfire_error* out_err
) {
    if (!out_ok) return 1;
    *out_ok = false;
    std::string_view reason_sv = cfire::abi::to_sv(reason);
    if (reason_sv.empty()) {
        cfire::abi::set_err(out_err, "keychain.authenticate_biometric requires a non-empty reason");
        return 1;
    }
    if (is_headless_test()) {
        std::string mode;
        {
            auto [mu, slot] = mock_biometric_slot();
            std::lock_guard<std::mutex> lk(mu);
            mode = slot;
        }
        if (mode.empty()) {
            if (const char* env_m = std::getenv("CFIRE_MOCK_BIOMETRIC"); env_m && *env_m) {
                mode.assign(env_m);
            }
        }
        if (mode.empty() || mode == "1" || mode == "true") {
            *out_ok = true;
            return CFIRE_OK;
        }
        if (mode == "0" || mode == "false") {
            *out_ok = false;
            return CFIRE_OK;
        }
        if (mode == "err" || mode == "error") {
            cfire::abi::set_err(out_err, "biometric authentication unavailable (mock)");
            return 1;
        }
        cfire::abi::set_err(out_err, std::format("biometric authentication mock error: {}", mode));
        return 1;
    }
#if defined(__APPLE__) && !defined(PLATFORM_WEB)
    if (is_gui_main_thread()) {
        cfire::abi::set_err(out_err, "biometric authentication must run on a background thread (e.g. bind_async)");
        return 1;
    }

    void* pool = ::objc_autoreleasePoolPush();
    auto pool_guard = cfire::scope_exit([&] { ::objc_autoreleasePoolPop(pool); });

    static void* la_lib = ::dlopen(
        "/System/Library/Frameworks/LocalAuthentication.framework/LocalAuthentication",
        RTLD_LAZY);
    (void)la_lib;

    void* la_cls = kc_objc_cls("LAContext");
    void* nsstr_cls = kc_objc_cls("NSString");
    if (!la_cls || !nsstr_cls) {
        cfire::abi::set_err(out_err, "LocalAuthentication framework unavailable on this system");
        return 1;
    }

    using FnZero = void* (*)(void*, SEL);
    void* ctx_alloc = reinterpret_cast<FnZero>(objc_msgSend)(la_cls, sel_registerName("alloc"));
    void* ctx = ctx_alloc ? reinterpret_cast<FnZero>(objc_msgSend)(ctx_alloc, sel_registerName("init")) : nullptr;
    if (!ctx) {
        cfire::abi::set_err(out_err, "keychain.authenticate_biometric failed to allocate LAContext");
        return 1;
    }
    auto ctx_guard = cfire::scope_exit([&] {
        reinterpret_cast<void (*)(void*, SEL)>(objc_msgSend)(ctx, sel_registerName("release"));
    });

    const long policy = allow_passcode ? 2L : 1L;
    void* can_err = nullptr;
    using FnCanEval = BOOL (*)(void*, SEL, long, void**);
    BOOL can_eval = reinterpret_cast<FnCanEval>(objc_msgSend)(
        ctx, sel_registerName("canEvaluatePolicy:error:"), policy, &can_err);
    if (can_eval == 0) {
        auto [code, desc] = ns_error_info(can_err, "biometric authentication is not available");
        cfire::abi::set_err(out_err, desc, code);
        return 1;
    }

    std::string reason_str(reason_sv);
    using FnStrUtf8 = void* (*)(void*, SEL, const char*);
    void* ns_reason = reinterpret_cast<FnStrUtf8>(objc_msgSend)(
        nsstr_cls, sel_registerName("stringWithUTF8String:"), reason_str.c_str());
    if (!ns_reason) {
        cfire::abi::set_err(out_err, "keychain.authenticate_biometric failed to encode reason string");
        return 1;
    }

    auto state = std::make_shared<LaReplyState>();
    auto fut = state->promise.get_future();

    static const LaBlockDescriptor kDesc{
        0,
        sizeof(LaReplyBlock),
        la_block_copy,
        la_block_dispose,
    };
    LaReplyBlock reply_blk{
        _NSConcreteStackBlock,
        (1 << 25),
        0,
        la_block_invoke,
        &kDesc,
        &state,
    };

    using FnEval = void (*)(void*, SEL, long, void*, void*);
    reinterpret_cast<FnEval>(objc_msgSend)(
        ctx, sel_registerName("evaluatePolicy:localizedReason:reply:"), policy, ns_reason, &reply_blk);
    LaReplyResult res = fut.get();
    if (res.has_error) {
        cfire::abi::set_err(out_err, res.err_msg, res.err_code);
        return 1;
    }
    *out_ok = res.ok;
    return CFIRE_OK;
#else
    (void)allow_passcode;
    cfire::abi::set_err(out_err, "biometric authentication is not supported on this platform");
    return 1;
#endif
}

void cfire_keychain_set_mock_biometric(cfire_str_view mode) {
    auto [mu, slot] = mock_biometric_slot();
    std::lock_guard<std::mutex> lk(mu);
    slot.assign(cfire::abi::to_sv(mode));
}

void cfire_keychain_clear_mock_biometric(void) {
    auto [mu, slot] = mock_biometric_slot();
    std::lock_guard<std::mutex> lk(mu);
    slot.clear();
}

} // extern "C"
