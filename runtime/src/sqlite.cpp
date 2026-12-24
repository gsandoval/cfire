// runtime/src/sqlite.cpp — ext:db/sqlite C-ABI Implementation (libcfire_sqlite.a)

#include "../abi/cfire_sqlite_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "../detail/cfire_encoding_util.hpp"
#include "../core/fs.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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

#if defined(CFIRE_USE_SQLITE) && __has_include(<sqlite3.h>)
#include <sqlite3.h>
#define CFIRE_SQLITE_NATIVE_IMPL 1
#endif

#ifdef CFIRE_SQLITE_NATIVE_IMPL
namespace {

auto extract_f32_span(sqlite3_value* val, std::vector<float>& scratch) noexcept -> std::span<const float> {
    int type = sqlite3_value_type(val);
    if (type == SQLITE_BLOB) {
        const void* ptr = sqlite3_value_blob(val);
        int bytes = sqlite3_value_bytes(val);
        if (!ptr || bytes <= 0 || (bytes % static_cast<int>(sizeof(float))) != 0) return {};
        return std::span<const float>(static_cast<const float*>(ptr), static_cast<std::size_t>(bytes) / sizeof(float));
    }
    if (type == SQLITE_TEXT) {
        const char* txt = reinterpret_cast<const char*>(sqlite3_value_text(val));
        int len = sqlite3_value_bytes(val);
        if (!txt || len <= 0) return {};
        scratch.clear();
        std::string_view sv(txt, static_cast<std::size_t>(len));
        std::size_t i = 0;
        while (i < sv.size()) {
            while (i < sv.size() && (sv[i] == '[' || sv[i] == ']' || sv[i] == ',' || sv[i] == ' ' || sv[i] == '\t' || sv[i] == '\n' || sv[i] == '\r')) ++i;
            if (i >= sv.size()) break;
            std::size_t start = i;
            while (i < sv.size() && sv[i] != ',' && sv[i] != ']' && sv[i] != ' ' && sv[i] != '\t' && sv[i] != '\n' && sv[i] != '\r') ++i;
            std::string tok(sv.substr(start, i - start));
            char* endptr = nullptr;
            float f = std::strtof(tok.c_str(), &endptr);
            if (endptr && endptr != tok.c_str()) {
                scratch.push_back(f);
            }
        }
        return std::span<const float>(scratch.data(), scratch.size());
    }
    return {};
}

double simd_cosine_sim(std::span<const float> a, std::span<const float> b) noexcept {
    if (a.empty() || b.empty()) return 0.0;
    const size_t n = (a.size() < b.size()) ? a.size() : b.size();
    return cfire_simd_cosine_f32_f64(a.data(), b.data(), n);
}

void sql_vec_cosine_similarity(sqlite3_context* ctx, int argc, sqlite3_value** argv) noexcept {
    if (argc < 2) { sqlite3_result_double(ctx, 0.0); return; }
    std::vector<float> s0, s1;
    auto a = extract_f32_span(argv[0], s0);
    auto b = extract_f32_span(argv[1], s1);
    sqlite3_result_double(ctx, simd_cosine_sim(a, b));
}

void sql_vec_cosine_distance(sqlite3_context* ctx, int argc, sqlite3_value** argv) noexcept {
    if (argc < 2) { sqlite3_result_double(ctx, 1.0); return; }
    std::vector<float> s0, s1;
    auto a = extract_f32_span(argv[0], s0);
    auto b = extract_f32_span(argv[1], s1);
    if (a.empty() || b.empty()) { sqlite3_result_double(ctx, 1.0); return; }
    sqlite3_result_double(ctx, 1.0 - simd_cosine_sim(a, b));
}

void sql_vec_l2_distance(sqlite3_context* ctx, int argc, sqlite3_value** argv) noexcept {
    if (argc < 2) { sqlite3_result_double(ctx, 0.0); return; }
    std::vector<float> s0, s1;
    auto a = extract_f32_span(argv[0], s0);
    auto b = extract_f32_span(argv[1], s1);
    const size_t n = (a.size() < b.size()) ? a.size() : b.size();
    sqlite3_result_double(ctx, n == 0 ? 0.0 : cfire_simd_l2_f32_f64(a.data(), b.data(), n));
}

void sql_vec_dot(sqlite3_context* ctx, int argc, sqlite3_value** argv) noexcept {
    if (argc < 2) { sqlite3_result_double(ctx, 0.0); return; }
    std::vector<float> s0, s1;
    auto a = extract_f32_span(argv[0], s0);
    auto b = extract_f32_span(argv[1], s1);
    const size_t n = (a.size() < b.size()) ? a.size() : b.size();
    sqlite3_result_double(ctx, n == 0 ? 0.0 : cfire_simd_dot_f32_f64(a.data(), b.data(), n));
}

void sql_vec_dims(sqlite3_context* ctx, int argc, sqlite3_value** argv) noexcept {
    if (argc < 1) { sqlite3_result_int(ctx, 0); return; }
    std::vector<float> s0;
    auto a = extract_f32_span(argv[0], s0);
    sqlite3_result_int(ctx, static_cast<int>(a.size()));
}

void register_vector_functions(sqlite3* db) noexcept {
    if (!db) return;
    int flags = SQLITE_UTF8 | SQLITE_DETERMINISTIC;
    sqlite3_create_function_v2(db, "vec_cosine_similarity", 2, flags, nullptr, sql_vec_cosine_similarity, nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "vec_cosine_distance",   2, flags, nullptr, sql_vec_cosine_distance,   nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "vec_l2_distance",       2, flags, nullptr, sql_vec_l2_distance,       nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "vec_dot",               2, flags, nullptr, sql_vec_dot,               nullptr, nullptr, nullptr);
    sqlite3_create_function_v2(db, "vec_dims",              1, flags, nullptr, sql_vec_dims,              nullptr, nullptr, nullptr);
}

cfire_status_t exec_simple(sqlite3* db, std::string_view sql, cfire_error* out_err) {
    if (!db) {
        cfire::abi::set_err(out_err, "sqlite connection is closed");
        return 1;
    }
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql.data(), static_cast<int>(sql.size()), &stmt, nullptr) != SQLITE_OK) {
        cfire::abi::set_err(out_err, std::format("sqlite prepare error: {}", sqlite3_errmsg(db)));
        return 1;
    }
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
        cfire::abi::set_err(out_err, std::format("sqlite step error: {}", sqlite3_errmsg(db)));
        return 1;
    }
    return CFIRE_OK;
}

bool has_cipher_impl(sqlite3* db) {
    if (!db) return false;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "PRAGMA cipher_version;", -1, &stmt, nullptr) != SQLITE_OK || !stmt) {
        return false;
    }
    bool ok = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* ver = sqlite3_column_text(stmt, 0);
        ok = (ver && ver[0] != '\0');
    }
    sqlite3_finalize(stmt);
    return ok;
}

cfire_status_t apply_key_impl(
    sqlite3* db,
    cfire_bytes_view key,
    bool is_hex_key,
    bool is_rekey,
    cfire_error* out_err
) {
    if (!db) {
        cfire::abi::set_err(out_err, "sqlite connection is closed");
        return 1;
    }
    if (!has_cipher_impl(db)) {
        cfire::abi::set_err(out_err, is_rekey
            ? "sqlite.rekey requires SQLCipher (linked libsqlite3 does not support encryption; install sqlcipher)"
            : "sqlite.open_encrypted requires SQLCipher (linked libsqlite3 does not support encryption; install sqlcipher)");
        return 1;
    }
    const char* pragma_name = is_rekey ? "rekey" : "key";
    if (is_hex_key) {
        std::span<const std::uint8_t> sp(key.ptr, key.len);
        return exec_simple(db, std::format("PRAGMA {} = \"x'{}'\";", pragma_name, cfire::detail::bytes_to_hex(sp)), out_err);
    }
    std::string_view ksv(reinterpret_cast<const char*>(key.ptr), key.len);
    std::string escaped;
    escaped.reserve(ksv.size() + 8);
    for (char c : ksv) {
        if (c == '\'') escaped += "''";
        else escaped.push_back(c);
    }
    return exec_simple(db, std::format("PRAGMA {} = '{}';", pragma_name, escaped), out_err);
}

} // namespace
#endif

extern "C" {

int32_t cfire_sqlite_warmup(void) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    unsigned char sq_warm = 0;
    sqlite3_randomness(1, &sq_warm);
    return 1;
#else
    return 0;
#endif
}

cfire_status_t cfire_sqlite_open(cfire_str_view path, void** out_db, cfire_error* out_err) {
    if (!out_db) return 1;
    *out_db = nullptr;
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    std::string_view psv = cfire::abi::to_sv(path);
    std::filesystem::path resolved = std::filesystem::path(psv);
#if CFIRE_TARGET_IOS
    if (psv != ":memory:" && resolved.is_relative()) {
        std::error_code ec;
        auto read_cand = cfire::fs::detail::resolve_path(resolved, false);
        if (std::filesystem::exists(read_cand, ec)) {
            resolved = read_cand;
        } else {
            resolved = cfire::fs::detail::resolve_path(resolved, true);
        }
        if (resolved.has_parent_path()) {
            std::filesystem::create_directories(resolved.parent_path(), ec);
        }
    }
#endif
    sqlite3* raw = nullptr;
    auto u8 = resolved.u8string();
    std::string resolved_str(reinterpret_cast<const char*>(u8.data()), u8.size());
    if (sqlite3_open(resolved_str.c_str(), &raw) != SQLITE_OK) {
        std::string err = raw ? sqlite3_errmsg(raw) : "unknown sqlite open error";
        if (raw) sqlite3_close(raw);
        cfire::abi::set_err(out_err, err);
        return 1;
    }
    register_vector_functions(raw);
    cfire_error ignore_err{};
    (void)exec_simple(raw, "PRAGMA journal_mode=WAL;", &ignore_err);
    cfire_error_free(&ignore_err);
    *out_db = raw;
    return CFIRE_OK;
#else
    (void)path;
    cfire::abi::set_err(out_err, "sqlite not enabled");
    return 1;
#endif
}

cfire_status_t cfire_sqlite_open_encrypted(
    cfire_str_view path,
    cfire_bytes_view key,
    bool is_hex_key,
    void** out_db,
    cfire_error* out_err
) {
    if (!out_db) return 1;
    *out_db = nullptr;
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    std::string_view psv = cfire::abi::to_sv(path);
    std::filesystem::path p(psv);
    std::error_code ec;
    auto u8 = p.u8string();
    std::string p_str(reinterpret_cast<const char*>(u8.data()), u8.size());
    bool existed_before = (p_str == ":memory:") || std::filesystem::exists(p, ec);
    sqlite3* raw = nullptr;
    if (sqlite3_open(p_str.c_str(), &raw) != SQLITE_OK) {
        std::string err = raw ? sqlite3_errmsg(raw) : "unknown sqlite open error";
        if (raw) sqlite3_close(raw);
        cfire::abi::set_err(out_err, err);
        return 1;
    }
    register_vector_functions(raw);
    if (apply_key_impl(raw, key, is_hex_key, false, out_err) != CFIRE_OK) {
        sqlite3_close(raw);
        if (!existed_before) {
            std::filesystem::remove(p, ec);
        }
        return 1;
    }
    cfire_error ignore_err{};
    (void)exec_simple(raw, "PRAGMA journal_mode=WAL;", &ignore_err);
    cfire_error_free(&ignore_err);
    *out_db = raw;
    return CFIRE_OK;
#else
    (void)path; (void)key; (void)is_hex_key;
    cfire::abi::set_err(out_err, "sqlite not enabled");
    return 1;
#endif
}

void cfire_sqlite_close(void* db) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (db) {
        sqlite3_close(static_cast<sqlite3*>(db));
    }
#else
    (void)db;
#endif
}

cfire_status_t cfire_sqlite_exec_raw(void* db, cfire_str_view sql, cfire_error* out_err) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    return exec_simple(static_cast<sqlite3*>(db), cfire::abi::to_sv(sql), out_err);
#else
    (void)db; (void)sql;
    cfire::abi::set_err(out_err, "sqlite not enabled");
    return 1;
#endif
}

cfire_status_t cfire_sqlite_exec_script(void* db, cfire_str_view sql, cfire_error* out_err) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    auto* raw_db = static_cast<sqlite3*>(db);
    if (!raw_db) {
        cfire::abi::set_err(out_err, "sqlite connection is closed");
        return 1;
    }
    std::string sql_z(cfire::abi::to_sv(sql));
    char* errmsg = nullptr;
    int rc = sqlite3_exec(raw_db, sql_z.c_str(), nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
        std::string msg = errmsg ? std::string(errmsg) : std::string(sqlite3_errmsg(raw_db));
        if (errmsg) sqlite3_free(errmsg);
        cfire::abi::set_err(out_err, std::format("sqlite script error: {}", msg));
        return 1;
    }
    return CFIRE_OK;
#else
    (void)db; (void)sql;
    cfire::abi::set_err(out_err, "sqlite not enabled");
    return 1;
#endif
}

cfire_status_t cfire_sqlite_prepare(void* db, cfire_str_view sql, void** out_stmt, cfire_error* out_err) {
    if (!out_stmt) return 1;
    *out_stmt = nullptr;
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    auto* raw_db = static_cast<sqlite3*>(db);
    if (!raw_db) {
        cfire::abi::set_err(out_err, "sqlite connection is closed");
        return 1;
    }
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(raw_db, sql.ptr ? sql.ptr : "", static_cast<int>(sql.len), &stmt, nullptr) != SQLITE_OK) {
        cfire::abi::set_err(out_err, std::format("sqlite prepare error: {}", sqlite3_errmsg(raw_db)));
        return 1;
    }
    *out_stmt = stmt;
    return CFIRE_OK;
#else
    (void)db; (void)sql;
    cfire::abi::set_err(out_err, "sqlite not enabled");
    return 1;
#endif
}

void cfire_sqlite_finalize(void* stmt) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (stmt) sqlite3_finalize(static_cast<sqlite3_stmt*>(stmt));
#else
    (void)stmt;
#endif
}

void cfire_sqlite_bind_text(void* stmt, int32_t idx, cfire_str_view val) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (stmt) {
        sqlite3_bind_text(static_cast<sqlite3_stmt*>(stmt), idx, val.ptr ? val.ptr : "", static_cast<int>(val.len), SQLITE_TRANSIENT);
    }
#else
    (void)stmt; (void)idx; (void)val;
#endif
}

void cfire_sqlite_bind_i32(void* stmt, int32_t idx, int32_t val) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (stmt) sqlite3_bind_int(static_cast<sqlite3_stmt*>(stmt), idx, val);
#else
    (void)stmt; (void)idx; (void)val;
#endif
}

void cfire_sqlite_bind_i64(void* stmt, int32_t idx, int64_t val) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (stmt) sqlite3_bind_int64(static_cast<sqlite3_stmt*>(stmt), idx, static_cast<sqlite3_int64>(val));
#else
    (void)stmt; (void)idx; (void)val;
#endif
}

void cfire_sqlite_bind_f64(void* stmt, int32_t idx, double val) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (stmt) sqlite3_bind_double(static_cast<sqlite3_stmt*>(stmt), idx, val);
#else
    (void)stmt; (void)idx; (void)val;
#endif
}

void cfire_sqlite_bind_blob(void* stmt, int32_t idx, cfire_bytes_view val) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (stmt) {
        sqlite3_bind_blob(
            static_cast<sqlite3_stmt*>(stmt),
            idx,
            (val.ptr && val.len > 0) ? static_cast<const void*>(val.ptr) : static_cast<const void*>(""),
            static_cast<int>(val.len),
            SQLITE_TRANSIENT);
    }
#else
    (void)stmt; (void)idx; (void)val;
#endif
}

cfire_status_t cfire_sqlite_step(void* db, void* stmt, int32_t* out_code, cfire_error* out_err) {
    if (out_code) *out_code = -1;
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (!stmt) return 1;
    int rc = sqlite3_step(static_cast<sqlite3_stmt*>(stmt));
    if (rc == SQLITE_DONE) {
        if (out_code) *out_code = 0;
        return CFIRE_OK;
    }
    if (rc == SQLITE_ROW) {
        if (out_code) *out_code = 1;
        return CFIRE_OK;
    }
    auto* raw_db = static_cast<sqlite3*>(db);
    cfire::abi::set_err(out_err, std::format("sqlite step error: {}", raw_db ? sqlite3_errmsg(raw_db) : "error"));
    return 1;
#else
    (void)db; (void)stmt;
    cfire::abi::set_err(out_err, "sqlite not enabled");
    return 1;
#endif
}

bool cfire_sqlite_column_is_null(void* stmt, int32_t col) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    return stmt ? (sqlite3_column_type(static_cast<sqlite3_stmt*>(stmt), col) == SQLITE_NULL) : true;
#else
    (void)stmt; (void)col;
    return true;
#endif
}

cfire_owned_str cfire_sqlite_column_str(void* stmt, int32_t col) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (!stmt) return cfire_owned_str{nullptr, 0, 0};
    const unsigned char* txt = sqlite3_column_text(static_cast<sqlite3_stmt*>(stmt), col);
    if (!txt) return cfire_owned_str{nullptr, 0, 0};
    const char* s = reinterpret_cast<const char*>(txt);
    return cfire_owned_str_copy(s, std::strlen(s));
#else
    (void)stmt; (void)col;
    return cfire_owned_str{nullptr, 0, 0};
#endif
}

cfire_owned_str cfire_sqlite_column_text_len(void* stmt, int32_t col) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (!stmt) return cfire_owned_str{nullptr, 0, 0};
    auto* st = static_cast<sqlite3_stmt*>(stmt);
    const unsigned char* txt = sqlite3_column_text(st, col);
    int len = sqlite3_column_bytes(st, col);
    if (!txt || len <= 0) return cfire_owned_str{nullptr, 0, 0};
    return cfire_owned_str_copy(reinterpret_cast<const char*>(txt), static_cast<std::size_t>(len));
#else
    (void)stmt; (void)col;
    return cfire_owned_str{nullptr, 0, 0};
#endif
}

int64_t cfire_sqlite_column_i64(void* stmt, int32_t col) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    return stmt ? static_cast<int64_t>(sqlite3_column_int64(static_cast<sqlite3_stmt*>(stmt), col)) : 0;
#else
    (void)stmt; (void)col;
    return 0;
#endif
}

int32_t cfire_sqlite_column_i32(void* stmt, int32_t col) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    return stmt ? static_cast<int32_t>(sqlite3_column_int(static_cast<sqlite3_stmt*>(stmt), col)) : 0;
#else
    (void)stmt; (void)col;
    return 0;
#endif
}

double cfire_sqlite_column_f64(void* stmt, int32_t col) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    return stmt ? sqlite3_column_double(static_cast<sqlite3_stmt*>(stmt), col) : 0.0;
#else
    (void)stmt; (void)col;
    return 0.0;
#endif
}

cfire_owned_bytes cfire_sqlite_column_bytes(void* stmt, int32_t col) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    if (!stmt) return cfire_owned_bytes{nullptr, 0, 0};
    auto* st = static_cast<sqlite3_stmt*>(stmt);
    const void* blob = sqlite3_column_blob(st, col);
    int n = sqlite3_column_bytes(st, col);
    if (!blob || n <= 0) return cfire_owned_bytes{nullptr, 0, 0};
    return cfire_owned_bytes_copy(static_cast<const uint8_t*>(blob), static_cast<size_t>(n));
#else
    (void)stmt; (void)col;
    return cfire_owned_bytes{nullptr, 0, 0};
#endif
}

cfire_status_t cfire_sqlite_load_extension(
    void* db,
    cfire_str_view path,
    cfire_str_view entry_point,
    cfire_error* out_err
) {
#if defined(CFIRE_SQLITE_NATIVE_IMPL) && !defined(PLATFORM_WEB) && !CFIRE_TARGET_IOS
    auto* raw_db = static_cast<sqlite3*>(db);
    if (!raw_db) {
        cfire::abi::set_err(out_err, "sqlite connection is closed");
        return 1;
    }
    using EnableExtFn = int(*)(sqlite3*, int);
    using LoadExtFn = int(*)(sqlite3*, const char*, const char*, char**);
    auto find_sym = [](const char* name) -> void* {
#if defined(_WIN32)
        for (const char* mod : {"libsqlite3-0.dll", "sqlite3.dll"}) {
            if (HMODULE h = ::GetModuleHandleA(mod)) {
                if (auto p = ::GetProcAddress(h, name)) return reinterpret_cast<void*>(p);
            }
        }
        return nullptr;
#else
        return ::dlsym(RTLD_DEFAULT, name);
#endif
    };
    auto fn_enable = reinterpret_cast<EnableExtFn>(find_sym("sqlite3_enable_load_extension"));
    auto fn_load = reinterpret_cast<LoadExtFn>(find_sym("sqlite3_load_extension"));
    if (!fn_enable || !fn_load) {
        cfire::abi::set_err(out_err, "system libsqlite3 does not expose sqlite3_load_extension; use built-in vec_cosine_similarity / vec_l2_distance functions");
        return 1;
    }
    fn_enable(raw_db, 1);
    std::string p_str(cfire::abi::to_sv(path));
    std::string ep_str(cfire::abi::to_sv(entry_point));
    char* err_msg = nullptr;
    int rc = fn_load(raw_db, p_str.c_str(), ep_str.empty() ? nullptr : ep_str.c_str(), &err_msg);
    if (rc != SQLITE_OK) {
        std::string err = err_msg ? err_msg : "failed to load sqlite extension";
        if (err_msg) sqlite3_free(err_msg);
        cfire::abi::set_err(out_err, std::format("sqlite load_extension('{}') failed: {}", p_str, err));
        return 1;
    }
    return CFIRE_OK;
#else
    (void)db; (void)path; (void)entry_point;
    cfire::abi::set_err(out_err, "dynamic SQLite extensions are disabled on this target platform; use built-in vec_cosine_similarity / vec_l2_distance functions");
    return 1;
#endif
}

bool cfire_sqlite_has_cipher_support(void* db) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    return has_cipher_impl(static_cast<sqlite3*>(db));
#else
    (void)db;
    return false;
#endif
}

cfire_status_t cfire_sqlite_apply_key(
    void* db,
    cfire_bytes_view key,
    bool is_hex_key,
    bool is_rekey,
    cfire_error* out_err
) {
#ifdef CFIRE_SQLITE_NATIVE_IMPL
    return apply_key_impl(static_cast<sqlite3*>(db), key, is_hex_key, is_rekey, out_err);
#else
    (void)db; (void)key; (void)is_hex_key; (void)is_rekey;
    cfire::abi::set_err(out_err, "sqlite not enabled");
    return 1;
#endif
}

// ---------------------------------------------------------------------------
// Pointer-and-scalar LLVM ABI wrappers (avoid passing/returning 2-3 word structs by value)
// ---------------------------------------------------------------------------

cfire_status_t cfire_ll_sqlite_open(const char* path_ptr, size_t path_len, void** out_db, cfire_error* out_err) {
    return cfire_sqlite_open(cfire_str_view{path_ptr, path_len}, out_db, out_err);
}

cfire_status_t cfire_ll_sqlite_open_encrypted(
    const char* path_ptr,
    size_t path_len,
    const uint8_t* key_ptr,
    size_t key_len,
    uint8_t is_hex_key,
    void** out_db,
    cfire_error* out_err
) {
    return cfire_sqlite_open_encrypted(
        cfire_str_view{path_ptr, path_len},
        cfire_bytes_view{key_ptr, key_len},
        is_hex_key != 0,
        out_db,
        out_err);
}

cfire_status_t cfire_ll_sqlite_exec_raw(void* db, const char* sql_ptr, size_t sql_len, cfire_error* out_err) {
    return cfire_sqlite_exec_raw(db, cfire_str_view{sql_ptr, sql_len}, out_err);
}

cfire_status_t cfire_ll_sqlite_exec_script(void* db, const char* sql_ptr, size_t sql_len, cfire_error* out_err) {
    return cfire_sqlite_exec_script(db, cfire_str_view{sql_ptr, sql_len}, out_err);
}

cfire_status_t cfire_ll_sqlite_prepare(void* db, const char* sql_ptr, size_t sql_len, void** out_stmt, cfire_error* out_err) {
    return cfire_sqlite_prepare(db, cfire_str_view{sql_ptr, sql_len}, out_stmt, out_err);
}

void cfire_ll_sqlite_bind_text(void* stmt, int32_t idx, const char* val_ptr, size_t val_len) {
    cfire_sqlite_bind_text(stmt, idx, cfire_str_view{val_ptr, val_len});
}

void cfire_ll_sqlite_bind_blob(void* stmt, int32_t idx, const uint8_t* val_ptr, size_t val_len) {
    cfire_sqlite_bind_blob(stmt, idx, cfire_bytes_view{val_ptr, val_len});
}

uint8_t cfire_ll_sqlite_column_is_null(void* stmt, int32_t col) {
    return cfire_sqlite_column_is_null(stmt, col) ? 1u : 0u;
}

void cfire_ll_sqlite_column_str(void* stmt, int32_t col, cfire_owned_str* out) {
    if (out) *out = cfire_sqlite_column_str(stmt, col);
}

void cfire_ll_sqlite_column_text_len(void* stmt, int32_t col, cfire_owned_str* out) {
    if (out) *out = cfire_sqlite_column_text_len(stmt, col);
}

void cfire_ll_sqlite_column_bytes(void* stmt, int32_t col, cfire_owned_bytes* out) {
    if (out) *out = cfire_sqlite_column_bytes(stmt, col);
}

cfire_status_t cfire_ll_sqlite_load_extension(
    void* db,
    const char* path_ptr,
    size_t path_len,
    const char* ep_ptr,
    size_t ep_len,
    cfire_error* out_err
) {
    return cfire_sqlite_load_extension(
        db,
        cfire_str_view{path_ptr, path_len},
        cfire_str_view{ep_ptr, ep_len},
        out_err);
}

uint8_t cfire_ll_sqlite_has_cipher_support(void* db) {
    return cfire_sqlite_has_cipher_support(db) ? 1u : 0u;
}

cfire_status_t cfire_ll_sqlite_apply_key(
    void* db,
    const uint8_t* key_ptr,
    size_t key_len,
    uint8_t is_hex_key,
    uint8_t is_rekey,
    cfire_error* out_err
) {
    return cfire_sqlite_apply_key(
        db,
        cfire_bytes_view{key_ptr, key_len},
        is_hex_key != 0,
        is_rekey != 0,
        out_err);
}

cfire_status_t cfire_ll_sqlite_set_user_version(void* db, int64_t version, cfire_error* out_err) {
    std::string sql = std::format("PRAGMA user_version = {};", version);
    return cfire_sqlite_exec_raw(db, cfire_str_view{sql.data(), sql.size()}, out_err);
}

} // extern "C"
