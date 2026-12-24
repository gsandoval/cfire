#pragma once
// runtime/core/sqlite.hpp — Thin C++23 Wrapper for ext:db/sqlite (libcfire_sqlite.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_sqlite_abi.h"
#include "../abi/cfire_abi_cpp.hpp"
#include "fs.hpp"

#include <concepts>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef CFIRE_USE_SQLITE
typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;

namespace cfire::sqlite {

template <typename T>
auto map_row(sqlite3_stmt* stmt) -> T;

inline void bind_arg(sqlite3_stmt* stmt, int idx, std::string_view v) {
    cfire_sqlite_bind_text(stmt, idx, cfire::abi::view(v));
}
inline void bind_arg(sqlite3_stmt* stmt, int idx, const char* v) {
    bind_arg(stmt, idx, std::string_view(v ? v : ""));
}
inline void bind_arg(sqlite3_stmt* stmt, int idx, const std::string& v) {
    bind_arg(stmt, idx, std::string_view(v));
}
template <std::integral T>
    requires (!std::is_same_v<std::decay_t<T>, bool>)
inline void bind_arg(sqlite3_stmt* stmt, int idx, T v) {
    if constexpr (sizeof(T) <= 4) {
        cfire_sqlite_bind_i32(stmt, idx, static_cast<int32_t>(v));
    } else {
        cfire_sqlite_bind_i64(stmt, idx, static_cast<int64_t>(v));
    }
}
inline void bind_arg(sqlite3_stmt* stmt, int idx, double v) {
    cfire_sqlite_bind_f64(stmt, idx, v);
}
inline void bind_arg(sqlite3_stmt* stmt, int idx, float v) {
    cfire_sqlite_bind_f64(stmt, idx, static_cast<double>(v));
}
template <typename B>
    requires std::is_same_v<std::decay_t<B>, bool>
inline void bind_arg(sqlite3_stmt* stmt, int idx, B v) {
    cfire_sqlite_bind_i32(stmt, idx, v ? 1 : 0);
}
inline void bind_arg(sqlite3_stmt* stmt, int idx, const std::vector<std::uint8_t>& v) {
    cfire_sqlite_bind_blob(stmt, idx, cfire::abi::bytes_view(v));
}
inline void bind_arg(sqlite3_stmt* stmt, int idx, const std::vector<float>& v) {
    cfire_bytes_view bv{
        reinterpret_cast<const std::uint8_t*>(v.data()),
        v.size() * sizeof(float),
    };
    cfire_sqlite_bind_blob(stmt, idx, bv);
}

class Conn {
public:
    explicit Conn(sqlite3* db) noexcept : db_(db) {}
    ~Conn() {
        close();
    }
    Conn(Conn&& other) noexcept : db_(std::exchange(other.db_, nullptr)) {}
    auto operator=(Conn&& other) noexcept -> Conn& {
        if (this != &other) {
            close();
            db_ = std::exchange(other.db_, nullptr);
        }
        return *this;
    }

    void close() noexcept {
        if (db_) {
            cfire_sqlite_close(db_);
            db_ = nullptr;
        }
    }

    [[nodiscard]] auto exec_script(std::string_view sql) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (cfire_sqlite_exec_script(db_, cfire::abi::view(sql), &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return {};
    }

    template <typename... Args>
    [[nodiscard]] auto exec(std::string_view sql, const Args&... args) -> std::expected<void, cfire::Error> {
        if constexpr (sizeof...(Args) == 0) {
            cfire_error err{};
            if (cfire_sqlite_exec_raw(db_, cfire::abi::view(sql), &err) != CFIRE_OK) {
                return cfire::abi::take_err(err);
            }
            return {};
        } else {
            void* raw_stmt = nullptr;
            cfire_error err{};
            if (cfire_sqlite_prepare(db_, cfire::abi::view(sql), &raw_stmt, &err) != CFIRE_OK) {
                return cfire::abi::take_err(err);
            }
            auto guard = cfire::scope_exit([raw_stmt] { cfire_sqlite_finalize(raw_stmt); });
            auto* stmt = static_cast<sqlite3_stmt*>(raw_stmt);
            int idx = 1;
            (bind_arg(stmt, idx++, args), ...);
            int32_t code = -1;
            if (cfire_sqlite_step(db_, raw_stmt, &code, &err) != CFIRE_OK) {
                return cfire::abi::take_err(err);
            }
            return {};
        }
    }

    template <typename T, typename... Args>
    [[nodiscard]] auto query(std::string_view sql, const Args&... args) -> std::expected<std::vector<T>, cfire::Error> {
        void* raw_stmt = nullptr;
        cfire_error err{};
        if (cfire_sqlite_prepare(db_, cfire::abi::view(sql), &raw_stmt, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        auto guard = cfire::scope_exit([raw_stmt] { cfire_sqlite_finalize(raw_stmt); });
        auto* stmt = static_cast<sqlite3_stmt*>(raw_stmt);
        int idx = 1;
        (bind_arg(stmt, idx++, args), ...);
        std::vector<T> rows;
        while (true) {
            int32_t code = -1;
            if (cfire_sqlite_step(db_, raw_stmt, &code, &err) != CFIRE_OK) {
                return cfire::abi::take_err(err);
            }
            if (code != 1) break;
            rows.push_back(map_row<T>(stmt));
        }
        return rows;
    }

    template <typename... Args>
    [[nodiscard]] auto query_scalar_i64(std::string_view sql, const Args&... args)
        -> std::expected<std::optional<std::int64_t>, cfire::Error>
    {
        return query_scalar_impl<std::int64_t>(
            sql,
            [](void* stmt) -> std::int64_t {
                return cfire_sqlite_column_i64(stmt, 0);
            },
            args...
        );
    }

    template <typename... Args>
    [[nodiscard]] auto query_scalar_f64(std::string_view sql, const Args&... args)
        -> std::expected<std::optional<double>, cfire::Error>
    {
        return query_scalar_impl<double>(
            sql,
            [](void* stmt) -> double {
                return cfire_sqlite_column_f64(stmt, 0);
            },
            args...
        );
    }

    template <typename... Args>
    [[nodiscard]] auto query_scalar_str(std::string_view sql, const Args&... args)
        -> std::expected<std::optional<std::string>, cfire::Error>
    {
        return query_scalar_impl<std::string>(
            sql,
            [](void* stmt) -> std::string {
                return cfire::abi::take_str(cfire_sqlite_column_text_len(stmt, 0));
            },
            args...
        );
    }

    [[nodiscard]] auto user_version() -> std::expected<std::int64_t, cfire::Error> {
        auto v = query_scalar_i64("PRAGMA user_version;");
        if (!v) return std::unexpected(v.error());
        return v->value_or(0);
    }

    [[nodiscard]] auto set_user_version(std::int64_t version) -> std::expected<void, cfire::Error> {
        return exec("PRAGMA user_version = " + std::to_string(version) + ";");
    }

    template <typename F>
    [[nodiscard]] auto tx(F&& fn) -> std::expected<void, cfire::Error> {
        CFIRE_TRY(exec("BEGIN IMMEDIATE"));
        std::expected<void, cfire::Error> res;
        if constexpr (std::is_invocable_v<F, Conn&>) {
            res = fn(*this);
        } else {
            res = fn();
        }
        if (!res.has_value()) {
            (void)exec("ROLLBACK");
            return res;
        }
        CFIRE_TRY(exec("COMMIT"));
        return {};
    }

    [[nodiscard]] auto load_extension(std::string_view path, std::string_view entry_point = "") -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (cfire_sqlite_load_extension(db_, cfire::abi::view(path), cfire::abi::view(entry_point), &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return {};
    }

    [[nodiscard]] auto has_cipher_support() -> bool {
        return cfire_sqlite_has_cipher_support(db_);
    }

    [[nodiscard]] auto apply_key(std::string_view key) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        cfire_bytes_view kv{reinterpret_cast<const std::uint8_t*>(key.data()), key.size()};
        if (cfire_sqlite_apply_key(db_, kv, false, false, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return {};
    }

    [[nodiscard]] auto apply_key(std::span<const std::uint8_t> key) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (cfire_sqlite_apply_key(db_, cfire::abi::bytes_view(key), true, false, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return {};
    }

    [[nodiscard]] auto rekey(std::string_view new_key) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        cfire_bytes_view kv{reinterpret_cast<const std::uint8_t*>(new_key.data()), new_key.size()};
        if (cfire_sqlite_apply_key(db_, kv, false, true, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return {};
    }

    [[nodiscard]] auto rekey(std::span<const std::uint8_t> new_key) -> std::expected<void, cfire::Error> {
        cfire_error err{};
        if (cfire_sqlite_apply_key(db_, cfire::abi::bytes_view(new_key), true, true, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        return {};
    }

private:
    template <typename T, typename ExtractFn, typename... Args>
    [[nodiscard]] auto query_scalar_impl(std::string_view sql, ExtractFn&& extract, const Args&... args)
        -> std::expected<std::optional<T>, cfire::Error>
    {
        if (!db_) return cfire::make_error("sqlite connection is closed");
        void* raw_stmt = nullptr;
        cfire_error err{};
        if (cfire_sqlite_prepare(db_, cfire::abi::view(sql), &raw_stmt, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        auto guard = cfire::scope_exit([raw_stmt] { cfire_sqlite_finalize(raw_stmt); });
        auto* stmt = static_cast<sqlite3_stmt*>(raw_stmt);
        int idx = 1;
        (bind_arg(stmt, idx++, args), ...);
        int32_t code = -1;
        if (cfire_sqlite_step(db_, raw_stmt, &code, &err) != CFIRE_OK) {
            return cfire::abi::take_err(err);
        }
        if (code == 0) {
            return std::optional<T>{std::nullopt};
        }
        if (cfire_sqlite_column_is_null(raw_stmt, 0)) {
            return std::optional<T>{std::nullopt};
        }
        return std::optional<T>{extract(raw_stmt)};
    }

    sqlite3* db_ = nullptr;
};

[[nodiscard]] inline auto open(const std::filesystem::path& p) -> std::expected<Conn, cfire::Error> {
    std::string ps = cfire::fs::detail::path_to_utf8(p);
    void* raw = nullptr;
    cfire_error err{};
    if (cfire_sqlite_open(cfire::abi::view(ps), &raw, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return Conn(static_cast<sqlite3*>(raw));
}

[[nodiscard]] inline auto open_encrypted(const std::filesystem::path& p, std::string_view key)
    -> std::expected<Conn, cfire::Error>
{
    std::string ps = cfire::fs::detail::path_to_utf8(p);
    void* raw = nullptr;
    cfire_error err{};
    cfire_bytes_view kv{reinterpret_cast<const std::uint8_t*>(key.data()), key.size()};
    if (cfire_sqlite_open_encrypted(cfire::abi::view(ps), kv, false, &raw, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return Conn(static_cast<sqlite3*>(raw));
}

[[nodiscard]] inline auto open_encrypted(const std::filesystem::path& p, std::span<const std::uint8_t> key)
    -> std::expected<Conn, cfire::Error>
{
    std::string ps = cfire::fs::detail::path_to_utf8(p);
    void* raw = nullptr;
    cfire_error err{};
    if (cfire_sqlite_open_encrypted(cfire::abi::view(ps), cfire::abi::bytes_view(key), true, &raw, &err) != CFIRE_OK) {
        return cfire::abi::take_err(err);
    }
    return Conn(static_cast<sqlite3*>(raw));
}

[[nodiscard]] inline auto col_str(sqlite3_stmt* stmt, int col) -> std::string {
    return cfire::abi::take_str(cfire_sqlite_column_str(stmt, col));
}
[[nodiscard]] inline auto col_u64(sqlite3_stmt* stmt, int col) -> std::uint64_t {
    return static_cast<std::uint64_t>(cfire_sqlite_column_i64(stmt, col));
}
[[nodiscard]] inline auto col_i64(sqlite3_stmt* stmt, int col) -> std::int64_t {
    return cfire_sqlite_column_i64(stmt, col);
}
[[nodiscard]] inline auto col_i32(sqlite3_stmt* stmt, int col) -> std::int32_t {
    return cfire_sqlite_column_i32(stmt, col);
}
[[nodiscard]] inline auto col_f64(sqlite3_stmt* stmt, int col) -> double {
    return cfire_sqlite_column_f64(stmt, col);
}
[[nodiscard]] inline auto col_f32(sqlite3_stmt* stmt, int col) -> float {
    return static_cast<float>(cfire_sqlite_column_f64(stmt, col));
}
[[nodiscard]] inline auto col_bool(sqlite3_stmt* stmt, int col) -> bool {
    return cfire_sqlite_column_i32(stmt, col) != 0;
}
[[nodiscard]] inline auto col_bytes(sqlite3_stmt* stmt, int col) -> std::vector<std::uint8_t> {
    return cfire::abi::take_bytes(cfire_sqlite_column_bytes(stmt, col));
}
[[nodiscard]] inline auto col_u8_vec(sqlite3_stmt* stmt, int col) -> std::vector<std::uint8_t> {
    return col_bytes(stmt, col);
}
[[nodiscard]] inline auto col_f32_vec(sqlite3_stmt* stmt, int col) -> std::vector<float> {
    cfire_owned_bytes b = cfire_sqlite_column_bytes(stmt, col);
    if (!b.ptr || b.len == 0) {
        cfire_owned_bytes_free(&b);
        return {};
    }
    std::size_t count = b.len / sizeof(float);
    std::vector<float> out(count);
    std::memcpy(out.data(), b.ptr, count * sizeof(float));
    cfire_owned_bytes_free(&b);
    return out;
}

} // namespace cfire::sqlite
#endif
