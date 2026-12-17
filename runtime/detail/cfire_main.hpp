#pragma once

#include "../cfire_prelude.hpp"
#include "cfire_demangle.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <unistd.h>
#include <fcntl.h>
#if !defined(__EMSCRIPTEN__)
#include <pthread.h>
#include <signal.h>
#if defined(__APPLE__) && !CFIRE_TARGET_IOS
#include <libproc.h>
#endif
#if __has_include(<execinfo.h>) && (defined(__APPLE__) || defined(__GLIBC__))
#include <execinfo.h>
#define CFIRE_PRELUDE_HAS_BACKTRACE 1
#endif
#if (defined(__APPLE__) && !CFIRE_TARGET_IOS) || (defined(__linux__) && defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 34)))
#include <dlfcn.h>
#define CFIRE_PRELUDE_HAS_DLADDR 1
#endif
#if defined(__linux__) && !defined(__ANDROID__) && __has_include(<link.h>)
#include <link.h>
#define CFIRE_PRELUDE_HAS_LINK_H 1
#endif
#endif
#else
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <io.h>
#include <fcntl.h>
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#if __has_include(<dbghelp.h>)
#include <dbghelp.h>
#define CFIRE_PRELUDE_HAS_DBGHELP_H 1
#endif
#undef GetObject
#undef SendMessage
#undef PostMessage
#undef GetMessage
#undef CreateFile
#undef DeleteFile
#undef CopyFile
#undef MoveFile
#undef CreateDirectory
#undef RemoveDirectory
#undef CreateEvent
#undef CreateMutex
#undef GetCurrentTime
#undef Yield
#undef ERROR
#undef OPTIONAL
#undef interface
#undef min
#undef max
#undef LoadImage
#undef DrawText
#undef PlaySound
#undef SetPort
#undef SearchPath
#undef FormatMessage
#undef GetUserName
#undef GetComputerName
#endif

namespace cfire::detail {

[[nodiscard]] inline auto current_rss_bytes() noexcept -> std::uint64_t {
#if defined(__APPLE__) && !CFIRE_TARGET_IOS
    struct rusage_info_v2 ri{};
    if (::proc_pid_rusage(::getpid(), RUSAGE_INFO_V2, reinterpret_cast<rusage_info_t*>(&ri)) == 0) {
        return ri.ri_phys_footprint > 0 ? ri.ri_phys_footprint : ri.ri_resident_size;
    }
    return 0;
#elif defined(__linux__)
    FILE* f = std::fopen("/proc/self/statm", "r");
    if (!f) return 0;
    unsigned long size_pages = 0;
    unsigned long rss_pages = 0;
    int scanned = std::fscanf(f, "%lu %lu", &size_pages, &rss_pages);
    std::fclose(f);
    if (scanned == 2) {
        long ps = ::sysconf(_SC_PAGESIZE);
        if (ps > 0) return static_cast<std::uint64_t>(rss_pages) * static_cast<std::uint64_t>(ps);
    }
    return 0;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof(pmc);
    if (::K32GetProcessMemoryInfo(::GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<std::uint64_t>(pmc.WorkingSetSize);
    }
    return 0;
#else
    return 0;
#endif
}

inline void write_fd_raw(int fd, const char* s, std::size_t n) noexcept {
    if (!s || n == 0) return;
#if defined(_WIN32)
    (void)::_write(fd, s, static_cast<unsigned>(n));
#else
    (void)!::write(fd, s, n);
#endif
}

inline void write_stderr_raw(const char* s, std::size_t n) noexcept { write_fd_raw(2, s, n); }
inline void write_stderr_cstr(const char* s) noexcept {
    if (s) write_stderr_raw(s, std::strlen(s));
}

inline char g_active_test_name[192]{};
inline std::size_t g_active_test_name_len = 0;
inline std::atomic<bool> g_supervised_meta_handed_off{false};
inline std::atomic<bool> g_watchdog_trace_done{false};
inline std::atomic<int> g_watchdog_bt_fd{2};
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
inline pthread_t g_main_thread_id{};
inline std::atomic<bool> g_has_main_thread_id{false};
#endif

inline void set_active_test_name(std::string_view name) noexcept {
    if (name.empty()) {
        g_active_test_name_len = 0;
        g_active_test_name[0] = '\0';
        return;
    }
    std::size_t n = std::min(name.size(), sizeof(g_active_test_name) - 1);
    std::memcpy(g_active_test_name, name.data(), n);
    g_active_test_name[n] = '\0';
    g_active_test_name_len = n;
}

[[nodiscard]] inline auto fmt_hex_u64(char* buf, std::size_t cap, std::uintptr_t val) noexcept -> std::size_t {
    static constexpr char kHex[] = "0123456789abcdef";
    if (cap < 4) return 0;
    buf[0] = '0';
    buf[1] = 'x';
    if (val == 0) {
        buf[2] = '0';
        buf[3] = '\0';
        return 3;
    }
    char tmp[20]{};
    int len = 0;
    while (val > 0 && len < 16) {
        tmp[len++] = kHex[val & 0xFU];
        val >>= 4;
    }
    std::size_t pos = 2;
    for (int i = len - 1; i >= 0 && pos + 1 < cap; --i) {
        buf[pos++] = tmp[i];
    }
    buf[pos] = '\0';
    return pos;
}

[[nodiscard]] inline auto fmt_dec_u64(char* buf, std::size_t cap, std::size_t val) noexcept -> std::size_t {
    if (cap < 2) return 0;
    if (val == 0) {
        buf[0] = '0';
        buf[1] = '\0';
        return 1;
    }
    char tmp[24]{};
    int len = 0;
    while (val > 0 && len < 22) {
        tmp[len++] = static_cast<char>('0' + (val % 10));
        val /= 10;
    }
    std::size_t pos = 0;
    for (int i = len - 1; i >= 0 && pos + 1 < cap; --i) {
        buf[pos++] = tmp[i];
    }
    buf[pos] = '\0';
    return pos;
}

[[nodiscard]] inline auto executable_load_base(std::uintptr_t* out_pe_image_base = nullptr) noexcept -> std::uintptr_t {
    if (out_pe_image_base) *out_pe_image_base = 0;
#if defined(_WIN32)
    HMODULE hmod = ::GetModuleHandleA(nullptr);
    if (out_pe_image_base && hmod) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(hmod);
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
                reinterpret_cast<const char*>(hmod) + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE) {
                *out_pe_image_base = static_cast<std::uintptr_t>(nt->OptionalHeader.ImageBase);
            }
        }
    }
    return reinterpret_cast<std::uintptr_t>(hmod);
#elif defined(__APPLE__) && !CFIRE_TARGET_IOS && defined(CFIRE_PRELUDE_HAS_DLADDR)
    Dl_info info{};
    if (::dladdr(reinterpret_cast<const void*>(&executable_load_base), &info) && info.dli_fbase) {
        return reinterpret_cast<std::uintptr_t>(info.dli_fbase);
    }
    return 0;
#elif defined(CFIRE_PRELUDE_HAS_LINK_H)
    struct BaseFind {
        std::uintptr_t addr = 0;
        bool done = false;
    } bf;
    ::dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        auto* r = static_cast<BaseFind*>(data);
        if (!r->done && (!info->dlpi_name || !info->dlpi_name[0])) {
            r->addr = static_cast<std::uintptr_t>(info->dlpi_addr);
            r->done = true;
            return 1;
        }
        return 0;
    }, &bf);
    return bf.addr;
#else
    return 0;
#endif
}

struct CapturedBtFrame {
    void* pc = nullptr;
    char name[192]{};
    bool is_internal = false;
    bool in_main_exe = false;
};

#if defined(_WIN32)
struct Win32DbgHelpApi {
    using SymInitFn = BOOL(__stdcall*)(HANDLE, PCSTR, BOOL);
    using SymFromAddrFn = BOOL(__stdcall*)(HANDLE, DWORD64, PDWORD64, void*);
    using StackWalk64Fn = BOOL(__stdcall*)(DWORD, HANDLE, HANDLE, void*, void*, void*, void*, void*, void*);
    SymInitFn sym_init = nullptr;
    SymFromAddrFn sym_from_addr = nullptr;
    StackWalk64Fn stack_walk = nullptr;
    void* sym_fn_table_access = nullptr;
    void* sym_get_mod_base = nullptr;
    bool ready = false;
};

[[nodiscard]] inline auto get_win32_dbghelp() noexcept -> Win32DbgHelpApi& {
    static Win32DbgHelpApi api{};
    static std::atomic<int> state{0}; // 0=uninit, 1=initing, 2=done
    if (state.load(std::memory_order_acquire) == 2) return api;
    int expected = 0;
    if (!state.compare_exchange_strong(expected, 1, std::memory_order_acq_rel)) {
        return api;
    }
    if (HMODULE mod = ::LoadLibraryA("dbghelp.dll")) {
        api.sym_init = reinterpret_cast<Win32DbgHelpApi::SymInitFn>(
            reinterpret_cast<void*>(::GetProcAddress(mod, "SymInitialize")));
        api.sym_from_addr = reinterpret_cast<Win32DbgHelpApi::SymFromAddrFn>(
            reinterpret_cast<void*>(::GetProcAddress(mod, "SymFromAddr")));
        api.stack_walk = reinterpret_cast<Win32DbgHelpApi::StackWalk64Fn>(
            reinterpret_cast<void*>(::GetProcAddress(mod, "StackWalk64")));
        api.sym_fn_table_access = reinterpret_cast<void*>(::GetProcAddress(mod, "SymFunctionTableAccess64"));
        api.sym_get_mod_base = reinterpret_cast<void*>(::GetProcAddress(mod, "SymGetModuleBase64"));
        if (api.sym_init && api.sym_from_addr) {
            api.sym_init(::GetCurrentProcess(), nullptr, TRUE);
            api.ready = true;
        }
    }
    state.store(2, std::memory_order_release);
    return api;
}

inline auto capture_win32_frames_dbghelp(void* ep_ptr, void** out_frames, int max_frames) noexcept -> int {
#if defined(CFIRE_PRELUDE_HAS_DBGHELP_H)
    if (!ep_ptr || !out_frames || max_frames <= 0) return 0;
    auto& api = get_win32_dbghelp();
    if (!api.stack_walk || !api.sym_fn_table_access || !api.sym_get_mod_base) return 0;
    auto* ep = static_cast<EXCEPTION_POINTERS*>(ep_ptr);
    if (!ep || !ep->ContextRecord) return 0;

    CONTEXT ctx = *ep->ContextRecord;
    STACKFRAME64 sf{};
#if defined(_M_AMD64) || defined(__x86_64__)
    const DWORD mach = IMAGE_FILE_MACHINE_AMD64;
    sf.AddrPC.Offset = ctx.Rip;
    sf.AddrFrame.Offset = ctx.Rsp;
    sf.AddrStack.Offset = ctx.Rsp;
#elif defined(_M_ARM64) || defined(__aarch64__)
    const DWORD mach = IMAGE_FILE_MACHINE_ARM64;
    sf.AddrPC.Offset = ctx.Pc;
    sf.AddrFrame.Offset = ctx.Fp;
    sf.AddrStack.Offset = ctx.Sp;
#else
    return 0;
#endif
    sf.AddrPC.Mode = AddrModeFlat;
    sf.AddrFrame.Mode = AddrModeFlat;
    sf.AddrStack.Mode = AddrModeFlat;
    int count = 0;
    HANDLE hProc = ::GetCurrentProcess();
    HANDLE hThr = ::GetCurrentThread();
    while (count < max_frames) {
        if (!api.stack_walk(mach, hProc, hThr, &sf, &ctx, nullptr, api.sym_fn_table_access, api.sym_get_mod_base, nullptr)) {
            break;
        }
        if (sf.AddrPC.Offset == 0) break;
        out_frames[count++] = reinterpret_cast<void*>(static_cast<std::uintptr_t>(sf.AddrPC.Offset));
    }
    return count;
#else
    (void)ep_ptr; (void)out_frames; (void)max_frames;
    return 0;
#endif
}

// Lock-free, loader-free unwind from an exception CONTEXT using RtlLookupFunctionEntry + RtlVirtualUnwind.
// Safe inside EXCEPTION_STACK_OVERFLOW (never calls LoadLibraryA or allocates large stack frames).
inline auto capture_win32_frames_fast_unwind(
    void* ep_ptr, void** out_frames, int max_frames
) noexcept -> int {
    if (!ep_ptr || !out_frames || max_frames <= 0) return 0;
    auto* ep = static_cast<EXCEPTION_POINTERS*>(ep_ptr);
    if (!ep->ContextRecord) return 0;

    static CONTEXT s_unwind_ctx{};
    s_unwind_ctx = *ep->ContextRecord;

    int count = 0;
#if defined(_M_AMD64) || defined(__x86_64__)
    while (count < max_frames) {
        DWORD64 pc = s_unwind_ctx.Rip;
        if (pc == 0) break;
        out_frames[count++] = reinterpret_cast<void*>(static_cast<uintptr_t>(pc));

        DWORD64 image_base = 0;
        PRUNTIME_FUNCTION fn = ::RtlLookupFunctionEntry(pc, &image_base, nullptr);
        if (fn != nullptr) {
            const DWORD64 prev_rsp = s_unwind_ctx.Rsp;
            PVOID handler_data = nullptr;
            DWORD64 establisher_frame = 0;
            ::RtlVirtualUnwind(
                UNW_FLAG_NHANDLER, image_base, pc, fn,
                &s_unwind_ctx, &handler_data, &establisher_frame, nullptr);
            if (s_unwind_ctx.Rip == pc && s_unwind_ctx.Rsp <= prev_rsp) break;
        } else if (count <= 2 && s_unwind_ctx.Rsp != 0) {
            // Leaf / asm prolog helpers (e.g. MinGW ___chkstk_ms) lack .pdata unwind entries
            // and push registers before probing the guard page; scan bounded committed stack
            // slots for the first return address belonging to a registered function.
            MEMORY_BASIC_INFORMATION mbi{};
            std::uintptr_t sp = static_cast<std::uintptr_t>(s_unwind_ctx.Rsp);
            bool found = false;
            if (::VirtualQuery(reinterpret_cast<LPCVOID>(sp), &mbi, sizeof(mbi)) == sizeof(mbi) &&
                mbi.State == MEM_COMMIT && !(mbi.Protect & PAGE_GUARD) &&
                (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_READONLY |
                                PAGE_EXECUTE_READ | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY))) {
                std::uintptr_t region_end =
                    reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
                for (int slot_idx = 0; slot_idx < 16 && (sp + 8) <= region_end; ++slot_idx, sp += 8) {
                    DWORD64 cand = *reinterpret_cast<const DWORD64*>(sp);
                    if (cand < 0x10000ULL) continue;
                    DWORD64 cand_base = 0;
                    if (::RtlLookupFunctionEntry(cand, &cand_base, nullptr) != nullptr) {
                        s_unwind_ctx.Rip = cand;
                        s_unwind_ctx.Rsp = static_cast<DWORD64>(sp + 8);
                        found = true;
                        break;
                    }
                }
            }
            if (!found) break;
        } else {
            break;
        }
    }
#elif defined(_M_ARM64) || defined(__aarch64__)
    while (count < max_frames) {
        DWORD64 pc = s_unwind_ctx.Pc;
        if (pc == 0) break;
        out_frames[count++] = reinterpret_cast<void*>(static_cast<uintptr_t>(pc));

        DWORD64 image_base = 0;
        PRUNTIME_FUNCTION fn = ::RtlLookupFunctionEntry(pc, &image_base, nullptr);
        if (fn != nullptr) {
            const DWORD64 prev_sp = s_unwind_ctx.Sp;
            PVOID handler_data = nullptr;
            DWORD64 establisher_frame = 0;
            ::RtlVirtualUnwind(
                UNW_FLAG_NHANDLER, image_base, pc, fn,
                &s_unwind_ctx, &handler_data, &establisher_frame, nullptr);
            if (s_unwind_ctx.Pc == pc && s_unwind_ctx.Sp <= prev_sp) break;
        } else if (count == 1 && s_unwind_ctx.Lr != 0) {
            s_unwind_ctx.Pc = s_unwind_ctx.Lr;
            s_unwind_ctx.Lr = 0;
        } else {
            break;
        }
    }
#endif
    return count;
}
#endif

[[nodiscard]] inline auto detect_repeating_frame_and_dump_bt(
    int fd,
    bool check_stack_overflow = true,
    bool is_test_crash = false,
    void* win_ep = nullptr
) noexcept -> bool {
    g_supervised_meta_handed_off.store(false, std::memory_order_release);

    static std::atomic<bool> s_in_bt{false};
    if (s_in_bt.exchange(true, std::memory_order_acq_rel)) return false;

    void* raw_pcs[64] = {nullptr};
    int raw_n = 0;
#if defined(_WIN32)
    if (win_ep) {
        raw_n = capture_win32_frames_fast_unwind(win_ep, raw_pcs, 64);
        if (raw_n <= 0 && !check_stack_overflow) {
            raw_n = capture_win32_frames_dbghelp(win_ep, raw_pcs, 64);
        }
    }
    if (raw_n <= 0) {
        raw_n = static_cast<int>(::RtlCaptureStackBackTrace(0, 64, raw_pcs, nullptr));
    }
#elif defined(CFIRE_PRELUDE_HAS_BACKTRACE)
    (void)win_ep;
    raw_n = ::backtrace(raw_pcs, 64);
#else
    (void)fd;
    (void)check_stack_overflow;
    (void)is_test_crash;
    (void)win_ep;
    s_in_bt.store(false, std::memory_order_release);
    return false;
#endif

    if (raw_n <= 0) {
        s_in_bt.store(false, std::memory_order_release);
        return false;
    }

    std::uintptr_t pe_image_base = 0;
    const std::uintptr_t load_base = executable_load_base(&pe_image_base);
#if defined(CFIRE_PRELUDE_HAS_DLADDR)
    Dl_info self_dl{};
    const void* main_exe_fbase = nullptr;
    if (::dladdr(reinterpret_cast<const void*>(&executable_load_base), &self_dl)) {
        main_exe_fbase = self_dl.dli_fbase;
    }
#elif defined(_WIN32)
    HMODULE main_hmod = ::GetModuleHandleA(nullptr);
    std::uintptr_t main_start = reinterpret_cast<std::uintptr_t>(main_hmod);
    std::uintptr_t main_end = 0;
    if (main_hmod) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(main_hmod);
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
                reinterpret_cast<const char*>(main_hmod) + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE) {
                main_end = main_start + static_cast<std::uintptr_t>(nt->OptionalHeader.SizeOfImage);
            }
        }
    }
    static const Win32DbgHelpApi kEmptyDbg{};
    const Win32DbgHelpApi& dbg_api = check_stack_overflow ? kEmptyDbg : get_win32_dbghelp();
#endif

    std::string_view active_test_sv(g_active_test_name, g_active_test_name_len);
    static CapturedBtFrame frames[64]{};
    const int n = std::min(raw_n, 64);
    for (int i = 0; i < n; ++i) {
        frames[i].pc = raw_pcs[i];
        frames[i].name[0] = '\0';
        frames[i].is_internal = false;
        frames[i].in_main_exe = false;
        const char* raw_sym = nullptr;
        bool in_main = false;
#if defined(CFIRE_PRELUDE_HAS_DLADDR)
        Dl_info info{};
        if (raw_pcs[i] && ::dladdr(raw_pcs[i], &info)) {
            raw_sym = info.dli_sname;
            if (main_exe_fbase && info.dli_fbase == main_exe_fbase) {
                in_main = true;
            }
        }
#elif defined(_WIN32)
        if (raw_pcs[i]) {
            const auto pc_val = reinterpret_cast<std::uintptr_t>(raw_pcs[i]);
            if (main_start != 0 && main_end > main_start) {
                in_main = (pc_val >= main_start && pc_val < main_end);
            } else {
                HMODULE frm_mod = nullptr;
                if (::GetModuleHandleExA(
                        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                        reinterpret_cast<LPCSTR>(raw_pcs[i]), &frm_mod)) {
                    in_main = (frm_mod == main_hmod);
                }
            }
            if (!check_stack_overflow && dbg_api.ready) {
#if defined(CFIRE_PRELUDE_HAS_DBGHELP_H)
                alignas(8) char sym_storage[sizeof(SYMBOL_INFO) + 256]{};
                auto* sym = reinterpret_cast<SYMBOL_INFO*>(sym_storage);
                sym->SizeOfStruct = sizeof(SYMBOL_INFO);
                sym->MaxNameLen = 255;
                DWORD64 disp = 0;
                if (dbg_api.sym_from_addr(::GetCurrentProcess(),
                        reinterpret_cast<DWORD64>(raw_pcs[i]), &disp, sym)) {
                    sym->Name[255] = '\0';
                    static thread_local char s_win_sym_copy[256];
                    std::size_t cp_len = std::min<std::size_t>(std::strlen(sym->Name), sizeof(s_win_sym_copy) - 1);
                    std::memcpy(s_win_sym_copy, sym->Name, cp_len);
                    s_win_sym_copy[cp_len] = '\0';
                    raw_sym = s_win_sym_copy;
                }
#endif
            }
        }
#endif
        frames[i].in_main_exe = in_main;
        if (raw_sym && *raw_sym) {
            (void)demangle::demangle_cfire_symbol(raw_sym, frames[i].name, sizeof(frames[i].name), active_test_sv);
        } else {
            (void)fmt_hex_u64(frames[i].name, sizeof(frames[i].name), reinterpret_cast<std::uintptr_t>(raw_pcs[i]));
        }
        frames[i].is_internal = demangle::is_internal_bt_frame(frames[i].name);
    }

    int repeat_count = 0;
    int repeat_idx = -1;
    if (check_stack_overflow) {
        for (int i = 0; i < n; ++i) {
            if (!frames[i].pc) continue;
            int cnt = 0;
            for (int j = 0; j < n; ++j) {
                if (frames[j].pc == frames[i].pc) ++cnt;
            }
            if (cnt > repeat_count || (cnt == repeat_count && repeat_idx >= 0 && frames[repeat_idx].is_internal && !frames[i].is_internal)) {
                repeat_count = cnt;
                repeat_idx = i;
            }
        }
    }
    const bool stack_overflow_likely = check_stack_overflow && (repeat_count >= 6);
    if (stack_overflow_likely && repeat_idx >= 0) {
        static constexpr char hdr[] = "fatal: stack overflow (likely infinite recursion";
        write_fd_raw(fd, hdr, sizeof(hdr) - 1);
        std::size_t nlen = std::strlen(frames[repeat_idx].name);
        if (nlen > 0 && frames[repeat_idx].name[0] != '0') {
            static constexpr char in_s[] = " in '";
            write_fd_raw(fd, in_s, sizeof(in_s) - 1);
            write_fd_raw(fd, frames[repeat_idx].name, nlen);
            static constexpr char close_s[] = "')\n";
            write_fd_raw(fd, close_s, sizeof(close_s) - 1);
        } else {
            static constexpr char end_s[] = ")\n";
            write_fd_raw(fd, end_s, sizeof(end_s) - 1);
        }
    }

#if defined(_WIN32)
    static char s_meta_path[512]{};
    static char s_sup_val[16]{};
    DWORD mp_len = ::GetEnvironmentVariableA("CFIRE_BT_META_FILE", s_meta_path, sizeof(s_meta_path));
    const char* meta_path = (mp_len > 0 && mp_len < sizeof(s_meta_path)) ? s_meta_path : nullptr;
    DWORD sp_len = ::GetEnvironmentVariableA("CFIRE_SUPERVISED", s_sup_val, sizeof(s_sup_val));
    const char* supervised_env = (sp_len > 0 && sp_len < sizeof(s_sup_val)) ? s_sup_val : nullptr;
#else
    const char* meta_path = std::getenv("CFIRE_BT_META_FILE");
    const char* supervised_env = std::getenv("CFIRE_SUPERVISED");
#endif
    if (meta_path && *meta_path) {
        static char line_buf[256]{};
        auto emit_meta_body = [&](auto&& write_raw) {
            auto write_kv = [&](const char* k, const char* v, std::size_t vlen) {
                write_raw(k, std::strlen(k));
                write_raw(v, vlen);
                write_raw("\n", 1);
            };
            std::size_t hlen = fmt_hex_u64(line_buf, sizeof(line_buf), load_base);
            write_kv("base=", line_buf, hlen);
            hlen = fmt_hex_u64(line_buf, sizeof(line_buf), pe_image_base);
            write_kv("image_base=", line_buf, hlen);
            write_kv("test_crashed=", is_test_crash ? "1" : "0", 1);
            if (g_active_test_name_len > 0) {
                write_kv("active_test=", g_active_test_name, g_active_test_name_len);
            }
            for (int i = 0; i < n; ++i) {
                write_raw("frame=", 6);
                std::size_t flen = fmt_hex_u64(line_buf, sizeof(line_buf), reinterpret_cast<std::uintptr_t>(frames[i].pc));
                write_raw(line_buf, flen);
                write_raw(frames[i].in_main_exe ? " 1 " : " 0 ", 3);
                write_raw(frames[i].name, std::strlen(frames[i].name));
                write_raw("\n", 1);
            }
        };
        bool meta_written = false;
#if defined(_WIN32)
        HANDLE mh = ::CreateFileA(
            meta_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (mh != INVALID_HANDLE_VALUE) {
            emit_meta_body([&](const char* p, std::size_t len) {
                if (!p || len == 0) return;
                DWORD written = 0;
                (void)::WriteFile(mh, p, static_cast<DWORD>(len), &written, nullptr);
            });
            ::CloseHandle(mh);
            meta_written = true;
        }
#else
        int mfd = ::open(meta_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (mfd >= 0) {
            emit_meta_body([&](const char* p, std::size_t len) {
                write_fd_raw(mfd, p, len);
            });
            ::close(mfd);
            meta_written = true;
        }
#endif
        if (meta_written && supervised_env && supervised_env[0] == '1' && supervised_env[1] == '\0') {
            g_supervised_meta_handed_off.store(true, std::memory_order_release);
            s_in_bt.store(false, std::memory_order_release);
            return stack_overflow_likely;
        }
    }

    static constexpr char bt_hdr[] = "backtrace:\n";
    write_fd_raw(fd, bt_hdr, sizeof(bt_hdr) - 1);

    int kept[64];
    int kept_n = 0;
    for (int i = 0; i < n; ++i) {
        if (!frames[i].is_internal) kept[kept_n++] = i;
    }
    if (kept_n == 0) {
        for (int i = 0; i < n && kept_n < 20; ++i) kept[kept_n++] = i;
    }

    int display_idx = 0;
    int k = 0;
    while (k < kept_n && display_idx < 24) {
        const int idx = kept[k];
        int rep = 1;
        while (k + rep < kept_n && std::strcmp(frames[kept[k + rep]].name, frames[idx].name) == 0) {
            ++rep;
        }
        if (rep > 1) {
            char ln[320];
            std::size_t pos = 0;
            ln[pos++] = ' '; ln[pos++] = ' '; ln[pos++] = '#';
            pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(display_idx++));
            ln[pos++] = ' '; ln[pos++] = ' ';
            std::size_t sn = std::min(std::strlen(frames[idx].name), std::size_t{160});
            std::memcpy(ln + pos, frames[idx].name, sn);
            pos += sn;
            if (frames[idx].in_main_exe && load_base > 0 && reinterpret_cast<std::uintptr_t>(frames[idx].pc) >= load_base) {
                static constexpr char off_p[] = " [+";
                std::memcpy(ln + pos, off_p, sizeof(off_p) - 1);
                pos += sizeof(off_p) - 1;
                pos += fmt_hex_u64(ln + pos, sizeof(ln) - pos,
                    reinterpret_cast<std::uintptr_t>(frames[idx].pc) - load_base);
                ln[pos++] = ']';
            }
            static constexpr char rep_p[] = "  (repeated ";
            std::memcpy(ln + pos, rep_p, sizeof(rep_p) - 1);
            pos += sizeof(rep_p) - 1;
            pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(rep));
            static constexpr char rep_s[] = "x)\n";
            std::memcpy(ln + pos, rep_s, sizeof(rep_s) - 1);
            pos += sizeof(rep_s) - 1;
            write_fd_raw(fd, ln, pos);
            k += rep;
            continue;
        }

        if (k + 3 < kept_n &&
            std::strcmp(frames[kept[k]].name, frames[kept[k + 2]].name) == 0 &&
            std::strcmp(frames[kept[k + 1]].name, frames[kept[k + 3]].name) == 0 &&
            std::strcmp(frames[kept[k]].name, frames[kept[k + 1]].name) != 0) {
            int cyc = 2;
            while (k + cyc * 2 + 1 < kept_n &&
                   std::strcmp(frames[kept[k]].name, frames[kept[k + cyc * 2]].name) == 0 &&
                   std::strcmp(frames[kept[k + 1]].name, frames[kept[k + cyc * 2 + 1]].name) == 0) {
                ++cyc;
            }
            for (int c = 0; c < 2; ++c) {
                const int fi = kept[k + c];
                char ln[320];
                std::size_t pos = 0;
                ln[pos++] = ' '; ln[pos++] = ' '; ln[pos++] = '#';
                pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(display_idx++));
                ln[pos++] = ' '; ln[pos++] = ' ';
                std::size_t sn = std::min(std::strlen(frames[fi].name), std::size_t{160});
                std::memcpy(ln + pos, frames[fi].name, sn);
                pos += sn;
                if (frames[fi].in_main_exe && load_base > 0 && reinterpret_cast<std::uintptr_t>(frames[fi].pc) >= load_base) {
                    static constexpr char off_p[] = " [+";
                    std::memcpy(ln + pos, off_p, sizeof(off_p) - 1);
                    pos += sizeof(off_p) - 1;
                    pos += fmt_hex_u64(ln + pos, sizeof(ln) - pos,
                        reinterpret_cast<std::uintptr_t>(frames[fi].pc) - load_base);
                    ln[pos++] = ']';
                }
                if (c == 1) {
                    static constexpr char cyc_p[] = "  (cycle repeated ";
                    std::memcpy(ln + pos, cyc_p, sizeof(cyc_p) - 1);
                    pos += sizeof(cyc_p) - 1;
                    pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(cyc));
                    static constexpr char cyc_s[] = "x)";
                    std::memcpy(ln + pos, cyc_s, sizeof(cyc_s) - 1);
                    pos += sizeof(cyc_s) - 1;
                }
                ln[pos++] = '\n';
                write_fd_raw(fd, ln, pos);
            }
            k += cyc * 2;
            continue;
        }

        char ln[320];
        std::size_t pos = 0;
        ln[pos++] = ' '; ln[pos++] = ' '; ln[pos++] = '#';
        pos += fmt_dec_u64(ln + pos, sizeof(ln) - pos, static_cast<std::size_t>(display_idx++));
        ln[pos++] = ' '; ln[pos++] = ' ';
        std::size_t sn = std::min(std::strlen(frames[idx].name), std::size_t{180});
        std::memcpy(ln + pos, frames[idx].name, sn);
        pos += sn;
        if (frames[idx].in_main_exe && load_base > 0 && reinterpret_cast<std::uintptr_t>(frames[idx].pc) >= load_base) {
            static constexpr char off_p[] = " [+";
            std::memcpy(ln + pos, off_p, sizeof(off_p) - 1);
            pos += sizeof(off_p) - 1;
            pos += fmt_hex_u64(ln + pos, sizeof(ln) - pos,
                reinterpret_cast<std::uintptr_t>(frames[idx].pc) - load_base);
            ln[pos++] = ']';
        }
        ln[pos++] = '\n';
        write_fd_raw(fd, ln, pos);
        ++k;
    }

    s_in_bt.store(false, std::memory_order_release);
    return stack_overflow_likely;
}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !CFIRE_TARGET_IOS
inline void watchdog_usr2_signal_handler(int) noexcept {
    const int fd = g_watchdog_bt_fd.load(std::memory_order_relaxed);
    (void)detect_repeating_frame_and_dump_bt(fd, false, false, nullptr);
    g_watchdog_trace_done.store(true, std::memory_order_release);
}

inline void install_watchdog_usr2_handler(int fd) noexcept {
    g_watchdog_bt_fd.store(fd, std::memory_order_relaxed);
    g_main_thread_id = ::pthread_self();
    g_has_main_thread_id.store(true, std::memory_order_release);
    const char* sup = std::getenv("CFIRE_SUPERVISED");
    const char* to = std::getenv("CFIRE_TIMEOUT_SEC");
    const char* ml = std::getenv("CFIRE_MEM_LIMIT_MB");
    if ((sup && sup[0] == '1') || (to && *to) || (ml && *ml)) {
        struct sigaction old_sa{};
        if (::sigaction(SIGUSR2, nullptr, &old_sa) == 0 && old_sa.sa_handler == SIG_DFL) {
            struct sigaction sa{};
            sa.sa_handler = watchdog_usr2_signal_handler;
            sigemptyset(&sa.sa_mask);
            sa.sa_flags = SA_RESTART | SA_ONSTACK;
            (void)::sigaction(SIGUSR2, &sa, nullptr);
        }
    }
}
#else
inline void install_watchdog_usr2_handler(int) noexcept {}
#endif

inline void install_posix_altstack_once() noexcept {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !CFIRE_TARGET_IOS
    static std::atomic<bool> installed{false};
    if (installed.exchange(true, std::memory_order_acq_rel)) return;
    alignas(16) static char alt_buf[65536];
    stack_t ss{};
    ss.ss_sp = alt_buf;
    ss.ss_size = sizeof(alt_buf);
    ss.ss_flags = 0;
    (void)::sigaltstack(&ss, nullptr);
#elif defined(_WIN32)
    ULONG guarantee = 32768;
    (void)::SetThreadStackGuarantee(&guarantee);
#endif
}

struct DumpBacktraceHookRegistrar {
    DumpBacktraceHookRegistrar() noexcept {
        g_dump_backtrace_hook = &detect_repeating_frame_and_dump_bt;
    }
};
inline DumpBacktraceHookRegistrar g_dump_backtrace_hook_registrar{};

#if defined(_WIN32)
struct Win32ConsoleAndStdioInit {
    Win32ConsoleAndStdioInit() noexcept {
        ::SetConsoleOutputCP(CP_UTF8);
        ::SetConsoleCP(CP_UTF8);
        (void)::_setmode(0, _O_BINARY);
        (void)::_setmode(1, _O_BINARY);
        (void)::_setmode(2, _O_BINARY);
    }
};
inline Win32ConsoleAndStdioInit g_win32_console_and_stdio_init{};
#endif

inline void sync_process_args_to_abi(const std::vector<std::string>& args) {
    std::vector<cfire_str_view> views;
    views.reserve(args.size());
    for (const auto& s : args) {
        views.push_back(cfire_str_view{s.data(), s.size()});
    }
    cfire_rt_set_process_args(static_cast<std::int32_t>(views.size()), views.empty() ? nullptr : views.data());
}

inline void set_process_args(int argc, char** argv) {
    auto& out = process_args_storage();
    out.clear();
#if defined(_WIN32)
    int wargc = 0;
    if (LPWSTR* wargv = ::CommandLineToArgvW(::GetCommandLineW(), &wargc)) {
        out.reserve(static_cast<std::size_t>(wargc));
        for (int i = 0; i < wargc; ++i) {
            int wlen = static_cast<int>(::wcslen(wargv[i]));
            int len = ::WideCharToMultiByte(CP_UTF8, 0, wargv[i], wlen, nullptr, 0, nullptr, nullptr);
            std::string a(static_cast<std::size_t>(len > 0 ? len : 0), '\0');
            if (len > 0) {
                ::WideCharToMultiByte(CP_UTF8, 0, wargv[i], wlen, a.data(), len, nullptr, nullptr);
            }
            out.push_back(std::move(a));
        }
        ::LocalFree(wargv);
        sync_process_args_to_abi(out);
        return;
    }
#endif
    if (argc > 0 && argv) {
        out.reserve(static_cast<std::size_t>(argc));
        for (int i = 0; i < argc; ++i) {
            if (argv[i]) out.emplace_back(argv[i]);
        }
    }
    sync_process_args_to_abi(out);
}

inline void set_filtered_process_args(int argc, char** argv) {
    set_process_args(argc, argv);
    auto& out = process_args_storage();
    if (out.size() > 1) {
        auto is_internal_flag = [](std::string_view a) {
            return a == "--cfire-test-json" || a == "--cfire-bench" ||
                   a.starts_with("--cfire-test-filter=") || a.starts_with("--cfire-fuzz-runs=") ||
                   a.starts_with("--cfire-seed=") || a.starts_with("--cfire-bench-time=") ||
                   a.starts_with("--cfire-arg=");
        };
        out.erase(std::remove_if(out.begin() + 1, out.end(), is_internal_flag), out.end());
    }
    sync_process_args_to_abi(out);
}

#if defined(_WIN32)
inline LONG WINAPI main_win32_exception_filter(EXCEPTION_POINTERS* ep) noexcept {
    const DWORD code = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0;
    if (code == EXCEPTION_STACK_OVERFLOW) {
        write_stderr_cstr("fatal: stack overflow (likely infinite recursion)\n");
        (void)detect_repeating_frame_and_dump_bt(2, true, false, ep);
        std::fflush(nullptr);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    if (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_ILLEGAL_INSTRUCTION) {
        if (code == EXCEPTION_INT_DIVIDE_BY_ZERO) write_stderr_cstr("fatal: integer division by zero\n");
        else if (code == EXCEPTION_ILLEGAL_INSTRUCTION) write_stderr_cstr("fatal: illegal instruction / sanitizer trap\n");
        else write_stderr_cstr("fatal: invalid memory access (access violation)\n");
        (void)detect_repeating_frame_and_dump_bt(2, false, false, ep);
        std::fflush(nullptr);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
inline void main_crash_signal_handler(int sig) noexcept {
    static constexpr char prefix[] = "fatal: process terminated by signal: ";
    write_stderr_raw(prefix, sizeof(prefix) - 1);
    switch (sig) {
#if defined(SIGTRAP)
        case SIGTRAP:
#endif
        case SIGILL: write_stderr_cstr("sanitizer trap or illegal instruction\n"); break;
        case SIGSEGV: write_stderr_cstr("SIGSEGV (invalid memory access or stack overflow)\n"); break;
#if defined(SIGBUS)
        case SIGBUS: write_stderr_cstr("SIGBUS (invalid memory access or stack guard)\n"); break;
#endif
        case SIGFPE: write_stderr_cstr("SIGFPE (arithmetic exception)\n"); break;
        case SIGABRT: write_stderr_cstr("SIGABRT (aborted)\n"); break;
        default: write_stderr_cstr("fatal signal\n"); break;
    }
    (void)detect_repeating_frame_and_dump_bt(2, true, false, nullptr);
    struct sigaction sa{};
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    (void)::sigaction(sig, &sa, nullptr);
    (void)::raise(sig);
    std::_Exit(128 + sig);
}
#endif

inline void install_main_crash_guards() noexcept {
    g_dump_backtrace_hook = &detect_repeating_frame_and_dump_bt;
    install_posix_altstack_once();
    install_watchdog_usr2_handler(2);
#if defined(_WIN32)
    ::SetUnhandledExceptionFilter(main_win32_exception_filter);
#elif !defined(__EMSCRIPTEN__)
    const int sigs[] = {
#if defined(SIGTRAP)
        SIGTRAP,
#endif
#if defined(SIGBUS)
        SIGBUS,
#endif
        SIGILL, SIGSEGV, SIGFPE, SIGABRT};
    for (int sig : sigs) {
        struct sigaction sa{};
        sa.sa_handler = main_crash_signal_handler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESETHAND | SA_ONSTACK;
        (void)::sigaction(sig, &sa, nullptr);
    }
#endif
    std::set_new_handler([]() {
        static constexpr char p1[] = "fatal: out of memory (allocation failed, rss=";
        write_stderr_raw(p1, sizeof(p1) - 1);
        char mb_buf[32]{};
        std::size_t mb_len = fmt_dec_u64(mb_buf, sizeof(mb_buf),
            static_cast<std::size_t>(current_rss_bytes() / (1024ULL * 1024ULL)));
        write_stderr_raw(mb_buf, mb_len);
        static constexpr char p2[] = " MB)\n";
        write_stderr_raw(p2, sizeof(p2) - 1);
        (void)detect_repeating_frame_and_dump_bt(2, false, false, nullptr);
        std::fflush(nullptr);
        std::_Exit(137);
    });
}

template <typename Fn>
inline auto run_main_guarded(int argc, char** argv, Fn&& body) -> int {
    cfire_rt_init();
#if defined(CFIRE_TEST_MODE) && CFIRE_TEST_MODE
    cfire_rt_set_test_mode(1);
#else
    cfire_rt_set_test_mode(0);
#endif
#if defined(CFIRE_RELEASE_BUILD)
    cfire_rt_set_release_build(1);
#endif
#if defined(CFIRE_APP_ICON_PATH)
    cfire_rt_set_app_icon_path(CFIRE_APP_ICON_PATH);
#endif
    set_process_args(argc, argv);
    install_main_crash_guards();
    if (const char* sup = std::getenv("CFIRE_SUPERVISED"); sup && sup[0] == '1') {
        std::setvbuf(stdout, nullptr, _IONBF, 0);
    }

    auto read_env_u64 = [](const char* name) noexcept -> std::uint64_t {
        const char* val = std::getenv(name);
        if (!val || !*val) return 0;
        std::uint64_t out = 0;
        auto [p, ec] = std::from_chars(val, val + std::strlen(val), out);
        return ec == std::errc{} ? out : 0;
    };
    const std::uint64_t timeout_sec = read_env_u64("CFIRE_TIMEOUT_SEC");
    const std::uint64_t mem_limit_mb = read_env_u64("CFIRE_MEM_LIMIT_MB");

#if !defined(__EMSCRIPTEN__)
    struct WatchdogGuard {
        std::atomic<bool> stop{false};
        std::mutex mtx{};
        std::condition_variable cv{};
        std::thread thr{};
        ~WatchdogGuard() {
            stop.store(true, std::memory_order_release);
            cv.notify_all();
            if (thr.joinable()) thr.join();
        }
    };
    std::unique_ptr<WatchdogGuard> wd;
    if (timeout_sec > 0 || mem_limit_mb > 0) {
        wd = std::make_unique<WatchdogGuard>();
        auto start_tp = std::chrono::steady_clock::now();
        wd->thr = std::thread([w = wd.get(), start_tp, timeout_sec, mem_limit_mb]() {
            std::unique_lock<std::mutex> lk(w->mtx);
            while (!w->stop.load(std::memory_order_acquire)) {
                w->cv.wait_for(lk, std::chrono::milliseconds(100), [&] {
                    return w->stop.load(std::memory_order_acquire);
                });
                if (w->stop.load(std::memory_order_acquire)) break;
                if (timeout_sec > 0) {
                    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now() - start_tp).count();
                    if (elapsed >= static_cast<long long>(timeout_sec)) {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !CFIRE_TARGET_IOS
                        if (g_has_main_thread_id.load(std::memory_order_acquire)) {
                            g_watchdog_trace_done.store(false, std::memory_order_release);
                            (void)::pthread_kill(g_main_thread_id, SIGUSR2);
                            for (int wi = 0; wi < 20 && !g_watchdog_trace_done.load(std::memory_order_acquire); ++wi) {
                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                            }
                        }
#endif
                        rt_fmt::Buf{}.lit("fatal: execution timed out after ").val(timeout_sec).lit("s (CFIRE_TIMEOUT_SEC)").println(stderr);
                        std::fflush(nullptr);
                        std::_Exit(124);
                    }
                }
                if (mem_limit_mb > 0) {
                    std::uint64_t rss_mb = current_rss_bytes() / (1024ULL * 1024ULL);
                    if (rss_mb > mem_limit_mb) {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !CFIRE_TARGET_IOS
                        if (g_has_main_thread_id.load(std::memory_order_acquire)) {
                            g_watchdog_trace_done.store(false, std::memory_order_release);
                            (void)::pthread_kill(g_main_thread_id, SIGUSR2);
                            for (int wi = 0; wi < 20 && !g_watchdog_trace_done.load(std::memory_order_acquire); ++wi) {
                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                            }
                        }
#endif
                        rt_fmt::Buf{}.lit("fatal: memory limit exceeded (rss=").val(rss_mb).lit(" MB > limit=").val(mem_limit_mb).lit(" MB, CFIRE_MEM_LIMIT_MB)").println(stderr);
                        std::fflush(nullptr);
                        std::_Exit(137);
                    }
                }
            }
        });
    }
#else
    (void)timeout_sec;
    (void)mem_limit_mb;
#endif

    try {
        return body();
    } catch (const std::bad_alloc&) {
        rt_fmt::Buf{}.lit("fatal: out of memory (std::bad_alloc, rss=").val(current_rss_bytes() / (1024ULL * 1024ULL)).lit(" MB)").println(stderr);
        std::fflush(nullptr);
        return 137;
    } catch (const std::exception& ex) {
        rt_fmt::Buf{}.lit("fatal: unhandled exception: ").lit(ex.what() ? ex.what() : "").println(stderr);
        std::fflush(nullptr);
        return 1;
    } catch (...) {
        rt_fmt::println_lit("fatal: unknown unhandled exception", stderr);
        std::fflush(nullptr);
        return 1;
    }
}

} // namespace cfire::detail
