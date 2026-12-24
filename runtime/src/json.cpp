// runtime/src/json.cpp — core:json C-ABI Implementation (libcfire_json.a)

#include "../abi/cfire_json_abi.h"
#include "../detail/cfire_encoding_util.hpp"

#include <atomic>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(CFIRE_USE_SIMDJSON) && !defined(PLATFORM_WEB) && !defined(__wasm__) && __has_include(<simdjson.h>)
#include <simdjson.h>
#define CFIRE_JSON_USE_SIMDJSON 1
#else
#define CFIRE_JSON_USE_SIMDJSON 0
#endif

namespace {

constexpr int kMaxJsonDepth = 128;

enum class JsonKind : uint8_t {
    Null = 0,
    Bool,
    Int64,
    Uint64,
    Double,
    String,
    Array,
    Object,
};

[[nodiscard]] inline auto sv_of(cfire_str_view v) noexcept -> std::string_view {
    return (v.ptr && v.len > 0) ? std::string_view(v.ptr, v.len) : std::string_view{};
}

[[nodiscard]] inline auto make_owned_str(std::string_view sv) noexcept -> cfire_owned_str {
    if (sv.empty()) {
        return cfire_owned_str{nullptr, 0u, 0u};
    }
    return cfire_owned_str_copy(sv.data(), sv.size());
}

inline void set_err_sv(cfire_error* out_err, std::string_view msg) noexcept {
    if (!out_err) return;
    *out_err = cfire_error_make(1, cfire_str_view{msg.data(), msg.size()});
}

} // namespace

struct cfire_json_value_s {
    std::atomic<uint64_t> rc{1};
    JsonKind kind{JsonKind::Null};
    bool bval{false};
    int64_t ival{0};
    uint64_t uval{0};
    double dval{0.0};
    std::string sval{};
    std::vector<cfire_json_value> arr{};
    std::vector<std::pair<std::string, cfire_json_value>> obj{};

    ~cfire_json_value_s() {
        for (auto& el : arr) {
            cfire_json_release(&el);
        }
        for (auto& kv : obj) {
            cfire_json_release(&kv.second);
        }
    }
};

namespace {

[[nodiscard]] auto make_val(JsonKind k) -> cfire_json_value {
    if (k == JsonKind::Null) return cfire_json_value{nullptr};
    auto* p = new (std::nothrow) cfire_json_value_s();
    if (!p) return cfire_json_value{nullptr};
    p->kind = k;
    return cfire_json_value{p};
}

[[nodiscard]] auto eq_impl(const cfire_json_value_s* a, const cfire_json_value_s* b) noexcept -> bool {
    if (a == b) return true;
    JsonKind ka = a ? a->kind : JsonKind::Null;
    JsonKind kb = b ? b->kind : JsonKind::Null;
    if (ka != kb) return false;
    switch (ka) {
        case JsonKind::Null: return true;
        case JsonKind::Bool: return a->bval == b->bval;
        case JsonKind::Int64: return a->ival == b->ival;
        case JsonKind::Uint64: return a->uval == b->uval;
        case JsonKind::Double: return a->dval == b->dval;
        case JsonKind::String: return a->sval == b->sval;
        case JsonKind::Array: {
            if (a->arr.size() != b->arr.size()) return false;
            for (std::size_t i = 0; i < a->arr.size(); ++i) {
                if (!eq_impl(a->arr[i].ptr, b->arr[i].ptr)) return false;
            }
            return true;
        }
        case JsonKind::Object: {
            if (a->obj.size() != b->obj.size()) return false;
            for (std::size_t i = 0; i < a->obj.size(); ++i) {
                if (a->obj[i].first != b->obj[i].first) return false;
                if (!eq_impl(a->obj[i].second.ptr, b->obj[i].second.ptr)) return false;
            }
            return true;
        }
    }
    return false;
}

void stringify_to(cfire_json_value v, std::string& out, int32_t indent, int32_t depth) {
    if (!v.ptr || v.ptr->kind == JsonKind::Null) {
        out += "null";
        return;
    }
    const auto* n = v.ptr;
    switch (n->kind) {
        case JsonKind::Null:
            out += "null";
            break;
        case JsonKind::Bool:
            out += n->bval ? "true" : "false";
            break;
        case JsonKind::Int64:
            out += std::to_string(n->ival);
            break;
        case JsonKind::Uint64:
            out += std::to_string(n->uval);
            break;
        case JsonKind::Double: {
            cfire_fmt_spec sp{};
            sp.width = -1;
            sp.prec = -1;
            cfire_owned_str fs = cfire_fmt_f64(n->dval, sp);
            if (fs.ptr && fs.len > 0) out.append(fs.ptr, fs.len);
            else out += "0";
            cfire_owned_str_free(&fs);
            break;
        }
        case JsonKind::String:
            out.push_back('"');
            out += cfire::detail::json_escape(n->sval);
            out.push_back('"');
            break;
        case JsonKind::Array: {
            if (n->arr.empty()) {
                out += "[]";
                break;
            }
            out.push_back('[');
            if (indent > 0) out.push_back('\n');
            for (std::size_t i = 0; i < n->arr.size(); ++i) {
                if (indent > 0) out.append(static_cast<std::size_t>(depth + 1) * static_cast<std::size_t>(indent), ' ');
                stringify_to(n->arr[i], out, indent, depth + 1);
                if (i + 1 < n->arr.size()) out.push_back(',');
                if (indent > 0) out.push_back('\n');
            }
            if (indent > 0) out.append(static_cast<std::size_t>(depth) * static_cast<std::size_t>(indent), ' ');
            out.push_back(']');
            break;
        }
        case JsonKind::Object: {
            if (n->obj.empty()) {
                out += "{}";
                break;
            }
            out.push_back('{');
            if (indent > 0) out.push_back('\n');
            for (std::size_t i = 0; i < n->obj.size(); ++i) {
                if (indent > 0) out.append(static_cast<std::size_t>(depth + 1) * static_cast<std::size_t>(indent), ' ');
                out.push_back('"');
                out += cfire::detail::json_escape(n->obj[i].first);
                out += "\":";
                if (indent > 0) out.push_back(' ');
                stringify_to(n->obj[i].second, out, indent, depth + 1);
                if (i + 1 < n->obj.size()) out.push_back(',');
                if (indent > 0) out.push_back('\n');
            }
            if (indent > 0) out.append(static_cast<std::size_t>(depth) * static_cast<std::size_t>(indent), ' ');
            out.push_back('}');
            break;
        }
    }
}

class FallbackParser {
public:
    explicit FallbackParser(std::string_view s) noexcept : src_(s) {}

    [[nodiscard]] auto parse(cfire_json_value* out, cfire_error* out_err) -> cfire_status_t {
        skip_ws();
        cfire_json_value v{nullptr};
        if (parse_val(&v, out_err) != CFIRE_OK) {
            return 1;
        }
        skip_ws();
        if (pos_ < src_.size()) {
            cfire_json_release(&v);
            std::string msg = "unexpected trailing characters at position " + std::to_string(pos_);
            set_err_sv(out_err, msg);
            return 1;
        }
        *out = v;
        return CFIRE_OK;
    }

private:
    std::string_view src_;
    std::size_t pos_{0};
    int depth_{0};

    void skip_ws() noexcept {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++pos_;
            else break;
        }
    }

    [[nodiscard]] char cur() const noexcept {
        return pos_ < src_.size() ? src_[pos_] : '\0';
    }

    [[nodiscard]] auto parse_val(cfire_json_value* out, cfire_error* out_err) -> cfire_status_t {
        if (depth_ >= kMaxJsonDepth) {
            set_err_sv(out_err, "maximum JSON nesting depth (128) exceeded");
            return 1;
        }
        ++depth_;
        skip_ws();
        char c = cur();
        cfire_status_t st = 1;
        if (c == '{') st = parse_obj(out, out_err);
        else if (c == '[') st = parse_arr(out, out_err);
        else if (c == '"') st = parse_str_val(out, out_err);
        else if (c == 't' || c == 'f') st = parse_bool(out, out_err);
        else if (c == 'n') st = parse_null(out, out_err);
        else if (c == '-' || (c >= '0' && c <= '9')) st = parse_num(out, out_err);
        else {
            std::string msg = "unexpected token '";
            msg.push_back(c);
            msg += "' at position " + std::to_string(pos_);
            set_err_sv(out_err, msg);
        }
        --depth_;
        return st;
    }

    [[nodiscard]] auto parse_str_raw(std::string& s, cfire_error* out_err) -> cfire_status_t {
        ++pos_; // '"'
        s.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return CFIRE_OK;
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    set_err_sv(out_err, "unexpected end of string escape");
                    return 1;
                }
                char esc = src_[pos_++];
                switch (esc) {
                    case '"': s.push_back('"'); break;
                    case '\\': s.push_back('\\'); break;
                    case '/': s.push_back('/'); break;
                    case 'b': s.push_back('\b'); break;
                    case 'f': s.push_back('\f'); break;
                    case 'n': s.push_back('\n'); break;
                    case 'r': s.push_back('\r'); break;
                    case 't': s.push_back('\t'); break;
                    case 'u': {
                        auto parse_hex4 = [&](uint32_t& cp) -> bool {
                            if (pos_ + 4 > src_.size()) return false;
                            unsigned int v = 0;
                            auto [p, ec] = std::from_chars(src_.data() + pos_, src_.data() + pos_ + 4, v, 16);
                            if (ec != std::errc() || p != src_.data() + pos_ + 4) return false;
                            pos_ += 4;
                            cp = static_cast<uint32_t>(v);
                            return true;
                        };
                        uint32_t cp = 0;
                        if (!parse_hex4(cp)) {
                            set_err_sv(out_err, "invalid or incomplete unicode escape");
                            return 1;
                        }
                        if (cp >= 0xD800u && cp <= 0xDBFFu &&
                            pos_ + 6 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            std::size_t saved = pos_;
                            pos_ += 2;
                            uint32_t lo = 0;
                            if (parse_hex4(lo) && lo >= 0xDC00u && lo <= 0xDFFFu) {
                                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                            } else {
                                pos_ = saved;
                            }
                        }
                        if (cp < 0x80u) {
                            s.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800u) {
                            s.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                            s.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        } else if (cp < 0x10000u) {
                            s.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                            s.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                            s.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        } else {
                            s.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                            s.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                            s.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                            s.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        }
                        break;
                    }
                    default:
                        s.push_back(esc);
                        break;
                }
            } else {
                s.push_back(c);
            }
        }
        set_err_sv(out_err, "unterminated string");
        return 1;
    }

    [[nodiscard]] auto parse_str_val(cfire_json_value* out, cfire_error* out_err) -> cfire_status_t {
        std::string s;
        if (parse_str_raw(s, out_err) != CFIRE_OK) return 1;
        cfire_json_value v = make_val(JsonKind::String);
        if (!v.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
        v.ptr->sval = std::move(s);
        *out = v;
        return CFIRE_OK;
    }

    [[nodiscard]] auto parse_obj(cfire_json_value* out, cfire_error* out_err) -> cfire_status_t {
        ++pos_; // '{'
        skip_ws();
        cfire_json_value v = make_val(JsonKind::Object);
        if (!v.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
        if (cur() == '}') {
            ++pos_;
            *out = v;
            return CFIRE_OK;
        }
        while (pos_ < src_.size()) {
            skip_ws();
            if (cur() != '"') {
                cfire_json_release(&v);
                set_err_sv(out_err, "expected string key in object at position " + std::to_string(pos_));
                return 1;
            }
            std::string key;
            if (parse_str_raw(key, out_err) != CFIRE_OK) {
                cfire_json_release(&v);
                return 1;
            }
            skip_ws();
            if (cur() != ':') {
                cfire_json_release(&v);
                set_err_sv(out_err, "expected ':' after key in object at position " + std::to_string(pos_));
                return 1;
            }
            ++pos_; // ':'
            skip_ws();
            cfire_json_value child{nullptr};
            if (parse_val(&child, out_err) != CFIRE_OK) {
                cfire_json_release(&v);
                return 1;
            }
            v.ptr->obj.emplace_back(std::move(key), child);
            skip_ws();
            if (cur() == '}') {
                ++pos_;
                *out = v;
                return CFIRE_OK;
            }
            if (cur() == ',') {
                ++pos_;
            } else {
                cfire_json_release(&v);
                set_err_sv(out_err, "expected ',' or '}' in object at position " + std::to_string(pos_));
                return 1;
            }
        }
        cfire_json_release(&v);
        set_err_sv(out_err, "unterminated object");
        return 1;
    }

    [[nodiscard]] auto parse_arr(cfire_json_value* out, cfire_error* out_err) -> cfire_status_t {
        ++pos_; // '['
        skip_ws();
        cfire_json_value v = make_val(JsonKind::Array);
        if (!v.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
        if (cur() == ']') {
            ++pos_;
            *out = v;
            return CFIRE_OK;
        }
        while (pos_ < src_.size()) {
            skip_ws();
            cfire_json_value child{nullptr};
            if (parse_val(&child, out_err) != CFIRE_OK) {
                cfire_json_release(&v);
                return 1;
            }
            v.ptr->arr.push_back(child);
            skip_ws();
            if (cur() == ']') {
                ++pos_;
                *out = v;
                return CFIRE_OK;
            }
            if (cur() == ',') {
                ++pos_;
            } else {
                cfire_json_release(&v);
                set_err_sv(out_err, "expected ',' or ']' in array at position " + std::to_string(pos_));
                return 1;
            }
        }
        cfire_json_release(&v);
        set_err_sv(out_err, "unterminated array");
        return 1;
    }

    [[nodiscard]] auto parse_bool(cfire_json_value* out, cfire_error* out_err) -> cfire_status_t {
        if (src_.substr(pos_).starts_with("true")) {
            pos_ += 4;
            cfire_json_value v = make_val(JsonKind::Bool);
            if (!v.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            v.ptr->bval = true;
            *out = v;
            return CFIRE_OK;
        }
        if (src_.substr(pos_).starts_with("false")) {
            pos_ += 5;
            cfire_json_value v = make_val(JsonKind::Bool);
            if (!v.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            v.ptr->bval = false;
            *out = v;
            return CFIRE_OK;
        }
        set_err_sv(out_err, "invalid boolean at position " + std::to_string(pos_));
        return 1;
    }

    [[nodiscard]] auto parse_null(cfire_json_value* out, cfire_error* out_err) -> cfire_status_t {
        if (src_.substr(pos_).starts_with("null")) {
            pos_ += 4;
            *out = cfire_json_value{nullptr};
            return CFIRE_OK;
        }
        set_err_sv(out_err, "invalid null at position " + std::to_string(pos_));
        return 1;
    }

    [[nodiscard]] auto parse_num(cfire_json_value* out, cfire_error* out_err) -> cfire_status_t {
        std::size_t start = pos_;
        bool is_float = false;
        bool is_neg = false;
        if (cur() == '-') {
            is_neg = true;
            ++pos_;
        }
        std::size_t digits_start = pos_;
        while (pos_ < src_.size() && (src_[pos_] >= '0' && src_[pos_] <= '9')) ++pos_;
        if (pos_ == digits_start) {
            set_err_sv(out_err, "invalid number at position " + std::to_string(start));
            return 1;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            is_float = true;
            ++pos_;
            std::size_t fstart = pos_;
            while (pos_ < src_.size() && (src_[pos_] >= '0' && src_[pos_] <= '9')) ++pos_;
            if (pos_ == fstart) {
                set_err_sv(out_err, "invalid fractional number at position " + std::to_string(start));
                return 1;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            std::size_t estart = pos_;
            while (pos_ < src_.size() && (src_[pos_] >= '0' && src_[pos_] <= '9')) ++pos_;
            if (pos_ == estart) {
                set_err_sv(out_err, "invalid exponent at position " + std::to_string(start));
                return 1;
            }
        }
        std::string_view ns = src_.substr(start, pos_ - start);
        if (is_float) {
            std::string tmp(ns);
            char* endptr = nullptr;
            double d = std::strtod(tmp.c_str(), &endptr);
            cfire_json_value v = make_val(JsonKind::Double);
            if (!v.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            v.ptr->dval = d;
            *out = v;
            return CFIRE_OK;
        }
        int64_t i = 0;
        auto [pi, eci] = std::from_chars(ns.data(), ns.data() + ns.size(), i);
        if (eci == std::errc() && pi == ns.data() + ns.size()) {
            cfire_json_value v = make_val(JsonKind::Int64);
            if (!v.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            v.ptr->ival = i;
            *out = v;
            return CFIRE_OK;
        }
        if (!is_neg) {
            uint64_t u = 0;
            auto [pu, ecu] = std::from_chars(ns.data(), ns.data() + ns.size(), u);
            if (ecu == std::errc() && pu == ns.data() + ns.size()) {
                cfire_json_value v = make_val(JsonKind::Uint64);
                if (!v.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
                v.ptr->uval = u;
                *out = v;
                return CFIRE_OK;
            }
        }
        set_err_sv(out_err, "invalid integer number '" + std::string(ns) + "'");
        return 1;
    }
};

#if CFIRE_JSON_USE_SIMDJSON
template <typename ValLike>
[[nodiscard]] auto simdjson_to_value(ValLike&& v, cfire_json_value* out, int depth, cfire_error* out_err) -> cfire_status_t {
    if (depth >= kMaxJsonDepth) {
        set_err_sv(out_err, "maximum JSON nesting depth (128) exceeded");
        return 1;
    }
    auto t = v.type();
    if (t.error()) {
        set_err_sv(out_err, std::string("simdjson type error: ") + simdjson::error_message(t.error()));
        return 1;
    }
    switch (t.value()) {
        case simdjson::ondemand::json_type::null: {
            auto isn = v.is_null();
            if (isn.error() || !isn.value()) {
                set_err_sv(out_err, "invalid null value");
                return 1;
            }
            *out = cfire_json_value{nullptr};
            return CFIRE_OK;
        }
        case simdjson::ondemand::json_type::boolean: {
            auto b = v.get_bool();
            if (b.error()) {
                set_err_sv(out_err, "invalid boolean value");
                return 1;
            }
            cfire_json_value nv = make_val(JsonKind::Bool);
            if (!nv.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            nv.ptr->bval = b.value();
            *out = nv;
            return CFIRE_OK;
        }
        case simdjson::ondemand::json_type::string: {
            auto s = v.get_string();
            if (s.error()) {
                set_err_sv(out_err, "invalid string value");
                return 1;
            }
            cfire_json_value nv = make_val(JsonKind::String);
            if (!nv.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            nv.ptr->sval = std::string(s.value());
            *out = nv;
            return CFIRE_OK;
        }
        case simdjson::ondemand::json_type::number: {
            auto num = v.get_number();
            if (num.error()) {
                set_err_sv(out_err, "invalid number value");
                return 1;
            }
            if (num.value().is_double()) {
                cfire_json_value nv = make_val(JsonKind::Double);
                if (!nv.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
                nv.ptr->dval = num.value().get_double();
                *out = nv;
                return CFIRE_OK;
            }
            if (num.value().is_uint64()) {
                uint64_t uv = num.value().get_uint64();
                cfire_json_value nv = make_val(uv <= static_cast<uint64_t>(INT64_MAX) ? JsonKind::Int64 : JsonKind::Uint64);
                if (!nv.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
                nv.ptr->ival = static_cast<int64_t>(uv);
                nv.ptr->uval = uv;
                *out = nv;
                return CFIRE_OK;
            }
            cfire_json_value nv = make_val(JsonKind::Int64);
            if (!nv.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            nv.ptr->ival = num.value().get_int64();
            *out = nv;
            return CFIRE_OK;
        }
        case simdjson::ondemand::json_type::array: {
            auto arr = v.get_array();
            if (arr.error()) {
                set_err_sv(out_err, "invalid array value");
                return 1;
            }
            cfire_json_value nv = make_val(JsonKind::Array);
            if (!nv.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            for (auto el : arr.value()) {
                simdjson::ondemand::value ev;
                if (auto err = el.get(ev); err) {
                    cfire_json_release(&nv);
                    set_err_sv(out_err, "invalid array element");
                    return 1;
                }
                cfire_json_value child{nullptr};
                if (simdjson_to_value(ev, &child, depth + 1, out_err) != CFIRE_OK) {
                    cfire_json_release(&nv);
                    return 1;
                }
                nv.ptr->arr.push_back(child);
            }
            *out = nv;
            return CFIRE_OK;
        }
        case simdjson::ondemand::json_type::object: {
            auto obj = v.get_object();
            if (obj.error()) {
                set_err_sv(out_err, "invalid object value");
                return 1;
            }
            cfire_json_value nv = make_val(JsonKind::Object);
            if (!nv.ptr) { set_err_sv(out_err, "out of memory"); return 1; }
            for (auto field : obj.value()) {
                auto k = field.unescaped_key();
                if (k.error()) {
                    cfire_json_release(&nv);
                    set_err_sv(out_err, "invalid object key");
                    return 1;
                }
                std::string kstr(k.value());
                simdjson::ondemand::value fv;
                if (auto err = field.value().get(fv); err) {
                    cfire_json_release(&nv);
                    set_err_sv(out_err, "invalid object field value");
                    return 1;
                }
                cfire_json_value child{nullptr};
                if (simdjson_to_value(fv, &child, depth + 1, out_err) != CFIRE_OK) {
                    cfire_json_release(&nv);
                    return 1;
                }
                nv.ptr->obj.emplace_back(std::move(kstr), child);
            }
            *out = nv;
            return CFIRE_OK;
        }
        default:
            *out = cfire_json_value{nullptr};
            return CFIRE_OK;
    }
}
#endif

} // namespace

cfire_json_value cfire_json_retain(cfire_json_value v) {
    if (v.ptr) {
        v.ptr->rc.fetch_add(1u, std::memory_order_relaxed);
    }
    return v;
}

void cfire_json_release(cfire_json_value* v) {
    if (!v || !v->ptr) return;
    cfire_json_value_s* p = v->ptr;
    v->ptr = nullptr;
    if (p->rc.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
        delete p;
    }
}

bool cfire_json_eq(cfire_json_value a, cfire_json_value b) {
    return eq_impl(a.ptr, b.ptr);
}

cfire_status_t cfire_json_parse_dynamic(cfire_str_view payload, cfire_json_value* out, cfire_error* out_err) {
    if (!out) {
        set_err_sv(out_err, "internal null output pointer in cfire_json_parse_dynamic");
        return 1;
    }
    *out = cfire_json_value{nullptr};
    std::string_view sv = sv_of(payload);
#if CFIRE_JSON_USE_SIMDJSON
    simdjson::ondemand::parser parser;
    simdjson::padded_string padded(sv.data() ? sv.data() : "", sv.size());
    auto doc = parser.iterate(padded);
    if (doc.error()) {
        set_err_sv(out_err, std::string("simdjson iterate error: ") + simdjson::error_message(doc.error()));
        return 1;
    }
    cfire_json_value parsed{nullptr};
    if (simdjson_to_value(doc, &parsed, 0, out_err) != CFIRE_OK) {
        cfire_json_release(&parsed);
        return 1;
    }
    if (!doc.at_end()) {
        cfire_json_release(&parsed);
        set_err_sv(out_err, "unexpected trailing characters in JSON document");
        return 1;
    }
    *out = parsed;
    return CFIRE_OK;
#else
    FallbackParser p(sv);
    return p.parse(out, out_err);
#endif
}

cfire_owned_str cfire_json_stringify_dynamic(cfire_json_value v, int32_t indent) {
    std::string out;
    stringify_to(v, out, indent, 0);
    return make_owned_str(out);
}

cfire_owned_str cfire_json_escape_string(cfire_str_view s) {
    std::string esc = cfire::detail::json_escape(sv_of(s));
    return make_owned_str(esc);
}

void cfire_json_set_err(cfire_error* out_err, cfire_str_view msg) {
    set_err_sv(out_err, sv_of(msg));
}

bool cfire_json_is_null(cfire_json_value v) {
    return !v.ptr || v.ptr->kind == JsonKind::Null;
}

bool cfire_json_is_bool(cfire_json_value v) {
    return v.ptr && v.ptr->kind == JsonKind::Bool;
}

bool cfire_json_is_int(cfire_json_value v) {
    return v.ptr && (v.ptr->kind == JsonKind::Int64 || v.ptr->kind == JsonKind::Uint64);
}

bool cfire_json_is_float(cfire_json_value v) {
    return v.ptr && v.ptr->kind == JsonKind::Double;
}

bool cfire_json_is_number(cfire_json_value v) {
    return cfire_json_is_int(v) || cfire_json_is_float(v);
}

bool cfire_json_is_string(cfire_json_value v) {
    return v.ptr && v.ptr->kind == JsonKind::String;
}

bool cfire_json_is_array(cfire_json_value v) {
    return v.ptr && v.ptr->kind == JsonKind::Array;
}

bool cfire_json_is_object(cfire_json_value v) {
    return v.ptr && v.ptr->kind == JsonKind::Object;
}

bool cfire_json_as_bool(cfire_json_value v) {
    return (v.ptr && v.ptr->kind == JsonKind::Bool) ? v.ptr->bval : false;
}

int64_t cfire_json_as_int(cfire_json_value v) {
    if (!v.ptr) return 0;
    if (v.ptr->kind == JsonKind::Int64) return v.ptr->ival;
    if (v.ptr->kind == JsonKind::Uint64) return static_cast<int64_t>(v.ptr->uval);
    if (v.ptr->kind == JsonKind::Double) return static_cast<int64_t>(v.ptr->dval);
    return 0;
}

double cfire_json_as_float(cfire_json_value v) {
    if (!v.ptr) return 0.0;
    if (v.ptr->kind == JsonKind::Double) return v.ptr->dval;
    if (v.ptr->kind == JsonKind::Int64) return static_cast<double>(v.ptr->ival);
    if (v.ptr->kind == JsonKind::Uint64) return static_cast<double>(v.ptr->uval);
    return 0.0;
}

cfire_owned_str cfire_json_as_str_owned(cfire_json_value v) {
    if (!v.ptr || v.ptr->kind != JsonKind::String) {
        return cfire_owned_str{nullptr, 0u, 0u};
    }
    return make_owned_str(v.ptr->sval);
}

cfire_str_view cfire_json_as_str_view(cfire_json_value v) {
    if (!v.ptr || v.ptr->kind != JsonKind::String || v.ptr->sval.empty()) {
        return cfire_str_view{nullptr, 0u};
    }
    return cfire_str_view{v.ptr->sval.data(), v.ptr->sval.size()};
}

size_t cfire_json_size(cfire_json_value v) {
    if (!v.ptr) return 0;
    switch (v.ptr->kind) {
        case JsonKind::Array: return v.ptr->arr.size();
        case JsonKind::Object: return v.ptr->obj.size();
        case JsonKind::String: return v.ptr->sval.size();
        default: return 0;
    }
}

cfire_owned_vec cfire_json_keys(cfire_json_value v) {
    cfire_owned_vec out{nullptr, 0u, 0u};
    if (!v.ptr || v.ptr->kind != JsonKind::Object || v.ptr->obj.empty()) return out;
    const size_t n = v.ptr->obj.size();
    auto* buf = static_cast<cfire_owned_str*>(cfire_alloc(n * sizeof(cfire_owned_str), alignof(cfire_owned_str)));
    if (!buf) return out;
    for (size_t i = 0; i < n; ++i) {
        buf[i] = make_owned_str(v.ptr->obj[i].first);
    }
    out.ptr = buf;
    out.len = n;
    out.cap = n;
    return out;
}

cfire_owned_vec cfire_json_as_array(cfire_json_value v) {
    cfire_owned_vec out{nullptr, 0u, 0u};
    if (!v.ptr || v.ptr->kind != JsonKind::Array || v.ptr->arr.empty()) return out;
    const size_t n = v.ptr->arr.size();
    auto* buf = static_cast<cfire_json_value*>(cfire_alloc(n * sizeof(cfire_json_value), alignof(cfire_json_value)));
    if (!buf) return out;
    for (size_t i = 0; i < n; ++i) {
        buf[i] = cfire_json_retain(v.ptr->arr[i]);
    }
    out.ptr = buf;
    out.len = n;
    out.cap = n;
    return out;
}

bool cfire_json_get_opt(cfire_json_value v, cfire_str_view key, cfire_json_value* out) {
    if (out) *out = cfire_json_value{nullptr};
    if (!v.ptr || v.ptr->kind != JsonKind::Object) return false;
    std::string_view k = sv_of(key);
    for (const auto& kv : v.ptr->obj) {
        if (kv.first == k) {
            if (out) *out = cfire_json_retain(kv.second);
            return true;
        }
    }
    return false;
}

bool cfire_json_at_opt(cfire_json_value v, size_t index, cfire_json_value* out) {
    if (out) *out = cfire_json_value{nullptr};
    if (!v.ptr || v.ptr->kind != JsonKind::Array || index >= v.ptr->arr.size()) return false;
    if (out) *out = cfire_json_retain(v.ptr->arr[index]);
    return true;
}

cfire_json_value cfire_json_index_key_borrowed(cfire_json_value v, cfire_str_view key) {
    if (!v.ptr || v.ptr->kind != JsonKind::Object) return cfire_json_value{nullptr};
    std::string_view k = sv_of(key);
    for (const auto& kv : v.ptr->obj) {
        if (kv.first == k) return kv.second;
    }
    return cfire_json_value{nullptr};
}

cfire_json_value cfire_json_index_at_borrowed(cfire_json_value v, size_t index) {
    if (!v.ptr || v.ptr->kind != JsonKind::Array || index >= v.ptr->arr.size()) {
        return cfire_json_value{nullptr};
    }
    return v.ptr->arr[index];
}

bool cfire_json_obj_lookup_borrowed(cfire_json_value obj, cfire_str_view key, cfire_json_value* out_borrowed) {
    if (out_borrowed) *out_borrowed = cfire_json_value{nullptr};
    if (!obj.ptr || obj.ptr->kind != JsonKind::Object) return false;
    std::string_view k = sv_of(key);
    for (const auto& kv : obj.ptr->obj) {
        if (kv.first == k) {
            if (out_borrowed) *out_borrowed = kv.second;
            return true;
        }
    }
    return false;
}

cfire_status_t cfire_json_decode_bool(cfire_json_value v, cfire_str_view key, bool* out, cfire_error* out_err) {
    if (!v.ptr || v.ptr->kind != JsonKind::Bool) {
        std::string_view k = sv_of(key);
        std::string msg = k.empty() ? std::string("expected json boolean") : ("missing or invalid bool field '" + std::string(k) + "'");
        set_err_sv(out_err, msg);
        return 1;
    }
    if (out) *out = v.ptr->bval;
    return CFIRE_OK;
}

cfire_status_t cfire_json_decode_i64_range(
    cfire_json_value v,
    cfire_str_view key,
    int64_t min_v,
    int64_t max_v,
    cfire_str_view label,
    int64_t* out,
    cfire_error* out_err
) {
    std::string_view k = sv_of(key);
    std::string_view lbl = sv_of(label);
    if (!v.ptr || (v.ptr->kind != JsonKind::Int64 && v.ptr->kind != JsonKind::Uint64)) {
        std::string msg = k.empty() ? std::string("expected json integer") : ("missing or invalid " + std::string(lbl) + " field '" + std::string(k) + "'");
        set_err_sv(out_err, msg);
        return 1;
    }
    if (v.ptr->kind == JsonKind::Uint64) {
        if (v.ptr->uval > static_cast<uint64_t>(max_v)) {
            std::string msg = "integer value " + std::to_string(v.ptr->uval) + " out of range for " + std::string(lbl);
            if (!k.empty()) msg += " field '" + std::string(k) + "'";
            set_err_sv(out_err, msg);
            return 1;
        }
        if (out) *out = static_cast<int64_t>(v.ptr->uval);
        return CFIRE_OK;
    }
    int64_t iv = v.ptr->ival;
    if (iv < min_v || iv > max_v) {
        std::string msg = "integer value " + std::to_string(iv) + " out of range for " + std::string(lbl);
        if (!k.empty()) msg += " field '" + std::string(k) + "'";
        set_err_sv(out_err, msg);
        return 1;
    }
    if (out) *out = iv;
    return CFIRE_OK;
}

cfire_status_t cfire_json_decode_u64_range(
    cfire_json_value v,
    cfire_str_view key,
    uint64_t max_v,
    cfire_str_view label,
    uint64_t* out,
    cfire_error* out_err
) {
    std::string_view k = sv_of(key);
    std::string_view lbl = sv_of(label);
    if (!v.ptr || (v.ptr->kind != JsonKind::Int64 && v.ptr->kind != JsonKind::Uint64)) {
        std::string msg = k.empty() ? std::string("expected non-negative integer") : ("missing or invalid " + std::string(lbl) + " field '" + std::string(k) + "'");
        set_err_sv(out_err, msg);
        return 1;
    }
    uint64_t uv = 0;
    if (v.ptr->kind == JsonKind::Int64) {
        if (v.ptr->ival < 0) {
            std::string msg = k.empty() ? std::string("expected non-negative integer") : ("missing or invalid " + std::string(lbl) + " field '" + std::string(k) + "'");
            set_err_sv(out_err, msg);
            return 1;
        }
        uv = static_cast<uint64_t>(v.ptr->ival);
    } else {
        uv = v.ptr->uval;
    }
    if (uv > max_v) {
        std::string msg = "unsigned value " + std::to_string(uv) + " out of range for " + std::string(lbl);
        if (!k.empty()) msg += " field '" + std::string(k) + "'";
        set_err_sv(out_err, msg);
        return 1;
    }
    if (out) *out = uv;
    return CFIRE_OK;
}

cfire_status_t cfire_json_decode_f64(cfire_json_value v, cfire_str_view key, double* out, cfire_error* out_err) {
    std::string_view k = sv_of(key);
    if (!v.ptr || (v.ptr->kind != JsonKind::Double && v.ptr->kind != JsonKind::Int64 && v.ptr->kind != JsonKind::Uint64)) {
        std::string msg = k.empty() ? std::string("expected json number") : ("missing or invalid float field '" + std::string(k) + "'");
        set_err_sv(out_err, msg);
        return 1;
    }
    double d = 0.0;
    if (v.ptr->kind == JsonKind::Double) d = v.ptr->dval;
    else if (v.ptr->kind == JsonKind::Int64) d = static_cast<double>(v.ptr->ival);
    else d = static_cast<double>(v.ptr->uval);
    if (out) *out = d;
    return CFIRE_OK;
}

cfire_status_t cfire_json_decode_str(cfire_json_value v, cfire_str_view key, cfire_owned_str* out, cfire_error* out_err) {
    std::string_view k = sv_of(key);
    if (!v.ptr || v.ptr->kind != JsonKind::String) {
        std::string msg = k.empty() ? std::string("expected json string") : ("missing or invalid string field '" + std::string(k) + "'");
        set_err_sv(out_err, msg);
        return 1;
    }
    if (out) {
        cfire_owned_str_free(out);
        *out = make_owned_str(v.ptr->sval);
    }
    return CFIRE_OK;
}

// ---------------------------------------------------------------------------
// Phase 8 Wave 8B-2d: Pointer-and-scalar LLVM ABI wrappers (`cfire_ll_json_*`)
// ---------------------------------------------------------------------------

extern "C" {

void* cfire_ll_json_retain(void* p) {
    return cfire_json_retain(cfire_json_value{ static_cast<cfire_json_value_s*>(p) }).ptr;
}

void cfire_ll_json_release(void** pp) {
    if (!pp) return;
    cfire_json_value v{ static_cast<cfire_json_value_s*>(*pp) };
    cfire_json_release(&v);
    *pp = v.ptr;
}

int8_t cfire_ll_json_eq(void* a, void* b) {
    return cfire_json_eq(
        cfire_json_value{ static_cast<cfire_json_value_s*>(a) },
        cfire_json_value{ static_cast<cfire_json_value_s*>(b) }) ? 1 : 0;
}

int32_t cfire_ll_json_parse_dynamic(const char* p, size_t n, void** out, cfire_error* out_err) {
    cfire_json_value v{ nullptr };
    cfire_status_t st = cfire_json_parse_dynamic(cfire_str_view{ p ? p : "", n }, &v, out_err);
    if (out) *out = v.ptr;
    return st;
}

void cfire_ll_json_stringify_dynamic(void* v, int32_t indent, cfire_owned_str* out) {
    if (out) *out = cfire_json_stringify_dynamic(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }, indent);
}

void cfire_ll_json_escape_string(const char* p, size_t n, cfire_owned_str* out) {
    if (out) *out = cfire_json_escape_string(cfire_str_view{ p ? p : "", n });
}

void cfire_ll_json_set_err(cfire_error* out_err, const char* p, size_t n) {
    cfire_json_set_err(out_err, cfire_str_view{ p ? p : "", n });
}

int8_t cfire_ll_json_is_null(void* v)   { return cfire_json_is_null(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }
int8_t cfire_ll_json_is_bool(void* v)   { return cfire_json_is_bool(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }
int8_t cfire_ll_json_is_int(void* v)    { return cfire_json_is_int(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }
int8_t cfire_ll_json_is_float(void* v)  { return cfire_json_is_float(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }
int8_t cfire_ll_json_is_number(void* v) { return cfire_json_is_number(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }
int8_t cfire_ll_json_is_string(void* v) { return cfire_json_is_string(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }
int8_t cfire_ll_json_is_array(void* v)  { return cfire_json_is_array(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }
int8_t cfire_ll_json_is_object(void* v) { return cfire_json_is_object(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }

int8_t  cfire_ll_json_as_bool(void* v)  { return cfire_json_as_bool(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }) ? 1 : 0; }
int64_t cfire_ll_json_as_int(void* v)   { return cfire_json_as_int(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }); }
double  cfire_ll_json_as_float(void* v) { return cfire_json_as_float(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }); }

void cfire_ll_json_as_str_owned(void* v, cfire_owned_str* out) {
    if (out) *out = cfire_json_as_str_owned(cfire_json_value{ static_cast<cfire_json_value_s*>(v) });
}

void cfire_ll_json_as_str_view(void* v, const char** out_p, size_t* out_n) {
    cfire_str_view sv = cfire_json_as_str_view(cfire_json_value{ static_cast<cfire_json_value_s*>(v) });
    if (out_p) *out_p = sv.ptr;
    if (out_n) *out_n = sv.len;
}

size_t cfire_ll_json_size(void* v) {
    return cfire_json_size(cfire_json_value{ static_cast<cfire_json_value_s*>(v) });
}

void cfire_ll_json_keys(void* v, cfire_owned_vec* out) {
    if (out) *out = cfire_json_keys(cfire_json_value{ static_cast<cfire_json_value_s*>(v) });
}

void cfire_ll_json_as_array(void* v, cfire_owned_vec* out) {
    if (out) *out = cfire_json_as_array(cfire_json_value{ static_cast<cfire_json_value_s*>(v) });
}

int8_t cfire_ll_json_get_opt(void* v, const char* kp, size_t kn, void** out) {
    cfire_json_value r{ nullptr };
    bool ok = cfire_json_get_opt(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }, cfire_str_view{ kp ? kp : "", kn }, &r);
    if (out) *out = r.ptr;
    return ok ? 1 : 0;
}

int8_t cfire_ll_json_at_opt(void* v, size_t idx, void** out) {
    cfire_json_value r{ nullptr };
    bool ok = cfire_json_at_opt(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }, idx, &r);
    if (out) *out = r.ptr;
    return ok ? 1 : 0;
}

void* cfire_ll_json_index_key_borrowed(void* v, const char* kp, size_t kn) {
    return cfire_json_index_key_borrowed(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }, cfire_str_view{ kp ? kp : "", kn }).ptr;
}

void* cfire_ll_json_index_at_borrowed(void* v, size_t idx) {
    return cfire_json_index_at_borrowed(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }, idx).ptr;
}

int8_t cfire_ll_json_obj_lookup_borrowed(void* obj, const char* kp, size_t kn, void** out) {
    cfire_json_value r{ nullptr };
    bool ok = cfire_json_obj_lookup_borrowed(cfire_json_value{ static_cast<cfire_json_value_s*>(obj) }, cfire_str_view{ kp ? kp : "", kn }, &r);
    if (out) *out = r.ptr;
    return ok ? 1 : 0;
}

int32_t cfire_ll_json_decode_bool(void* v, const char* kp, size_t kn, bool* out, cfire_error* out_err) {
    return cfire_json_decode_bool(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }, cfire_str_view{ kp ? kp : "", kn }, out, out_err);
}

int32_t cfire_ll_json_decode_i64_range(void* v, const char* kp, size_t kn, int64_t mn, int64_t mx, const char* lp, size_t ln, int64_t* out, cfire_error* out_err) {
    return cfire_json_decode_i64_range(
        cfire_json_value{ static_cast<cfire_json_value_s*>(v) },
        cfire_str_view{ kp ? kp : "", kn }, mn, mx, cfire_str_view{ lp ? lp : "", ln }, out, out_err);
}

int32_t cfire_ll_json_decode_u64_range(void* v, const char* kp, size_t kn, uint64_t mx, const char* lp, size_t ln, uint64_t* out, cfire_error* out_err) {
    return cfire_json_decode_u64_range(
        cfire_json_value{ static_cast<cfire_json_value_s*>(v) },
        cfire_str_view{ kp ? kp : "", kn }, mx, cfire_str_view{ lp ? lp : "", ln }, out, out_err);
}

int32_t cfire_ll_json_decode_f64(void* v, const char* kp, size_t kn, double* out, cfire_error* out_err) {
    return cfire_json_decode_f64(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }, cfire_str_view{ kp ? kp : "", kn }, out, out_err);
}

int32_t cfire_ll_json_decode_str(void* v, const char* kp, size_t kn, cfire_owned_str* out, cfire_error* out_err) {
    return cfire_json_decode_str(cfire_json_value{ static_cast<cfire_json_value_s*>(v) }, cfire_str_view{ kp ? kp : "", kn }, out, out_err);
}

cfire_status_t cfire_json_check_known_keys(
    cfire_json_value v,
    const cfire_str_view* keys,
    size_t key_count,
    cfire_str_view type_name,
    cfire_error* out_err
) {
    if (!v.ptr || v.ptr->kind != JsonKind::Object) return CFIRE_OK;
    for (const auto& kv : v.ptr->obj) {
        bool found = false;
        for (size_t i = 0; i < key_count; ++i) {
            if (kv.first == sv_of(keys[i])) {
                found = true;
                break;
            }
        }
        if (!found) {
            std::string msg = "unknown JSON field '";
            msg += kv.first;
            msg += "' for type '";
            msg += sv_of(type_name);
            msg += "'";
            set_err_sv(out_err, msg);
            return 1;
        }
    }
    return CFIRE_OK;
}

int32_t cfire_ll_json_check_known_keys(
    void* v,
    const char* const* kptrs,
    const size_t* klens,
    size_t key_count,
    const char* tnp,
    size_t tnl,
    cfire_error* out_err
) {
    std::vector<cfire_str_view> svs;
    svs.reserve(key_count);
    for (size_t i = 0; i < key_count; ++i) {
        svs.push_back(cfire_str_view{ kptrs && kptrs[i] ? kptrs[i] : "", klens ? klens[i] : 0u });
    }
    return cfire_json_check_known_keys(
        cfire_json_value{ static_cast<cfire_json_value_s*>(v) },
        svs.data(), svs.size(), cfire_str_view{ tnp ? tnp : "", tnl }, out_err);
}

} // extern "C"
