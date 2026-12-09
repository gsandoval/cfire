// @cfire-link: -lsimdjson
#define CFIRE_USE_SIMDJSON 1
#include "cfire_prelude.hpp"
#include "core/cli.hpp"
#include "core/json.hpp"
#if defined(_WIN32)
#include "detail/win32_clean_macros.hpp"
#ifdef interface
#undef interface
#endif
#endif

struct Shape;
struct Config;

#line 6 "structs_and_enums.cf"
struct Config {
    std::string Host{};
    std::uint16_t Port{};
    friend auto operator==(const Config&, const Config&) -> bool = default;
    template <typename S = Config> requires(true && cfire::detail::key_hashable<std::remove_cvref_t<decltype(std::declval<const S&>().Host)>> && cfire::detail::key_hashable<std::remove_cvref_t<decltype(std::declval<const S&>().Port)>>) [[nodiscard]] auto cfire_hash() const -> std::size_t { std::size_t seed = 2; cfire::detail::hash_field(seed, Host); cfire::detail::hash_field(seed, Port); return seed; }
};

template <>
struct std::formatter<::Config, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const ::Config& s, FormatContext& ctx) const {
        auto out = ctx.out();
        out = std::format_to(std::move(out), "Config{{");
        out = std::format_to(std::move(out), "Host: ");
        out = cfire::detail::format_value_to(std::move(out), s.Host);
        out = std::format_to(std::move(out), ", Port: ");
        out = cfire::detail::format_value_to(std::move(out), s.Port);
        return std::format_to(std::move(out), "}}");
    }
};

template <>
struct cfire::reflect_struct<Config> {
    static constexpr std::string_view name = "Config";
    static constexpr std::size_t field_count = 2;
    static constexpr std::array<std::string_view, 2> field_names = {
        "Host",
        "Port",
    };
    static constexpr std::array<std::string_view, 2> field_tags = {
        R"tag(cli:"--host,-h" default:"127.0.0.1" json:"host")tag",
        R"tag(cli:"--port,-p" default:"8080"      json:"port")tag",
    };
};

template <>
struct cfire::testing_detail::Arbitrary<Config> {
    static auto generate(cfire::testing_detail::FuzzRng& rng, std::size_t iter) -> Config {
        Config out{};
        out.Host = cfire::testing_detail::Arbitrary<std::decay_t<decltype(out.Host)>>::generate(rng, iter + 0);
        out.Port = cfire::testing_detail::Arbitrary<std::decay_t<decltype(out.Port)>>::generate(rng, iter + 1);
        return out;
    }
};

template <>
inline auto cfire::cli::parse<Config>(int argc, char** argv) -> std::expected<Config, cfire::Error> {
    Config out{};
    out.Host = "127.0.0.1";
    out.Port = static_cast<std::uint16_t>(8080);
    cfire::cli::FlagReader reader(argc, argv);
    reader.bind("--host", "-h", out.Host);
    reader.bind("--port", "-p", out.Port);
    if (reader.has_errors()) return std::unexpected(cfire::make_error(cfire::cli::join_errors(reader.errors())));
    return out;
}

template <>
inline auto cfire::json::parse_struct<Config>(simdjson::ondemand::object obj) -> std::expected<Config, cfire::Error> {
    (void)obj;
    Config out{};
    out.Host = "127.0.0.1";
    CFIRE_TRY_ASSIGN(out.Host, cfire::json::get_str(obj, "host", out.Host));
    out.Port = static_cast<std::uint16_t>(8080);
    CFIRE_TRY_ASSIGN(out.Port, cfire::json::get_u16(obj, "port", out.Port));
    return out;
}

template <>
inline auto cfire::json::stringify_struct<Config>(const Config& val) -> std::string {
    (void)val;
    std::string out = "{";
    out += std::format("\"host\":\"{}\"", cfire::json::escape_string(val.Host));
    out += std::format(",\"port\":{}", val.Port);
    out += "}";
    return out;
}

template <>
inline auto cfire::json::schema_struct<Config>() -> std::string {
    std::string props = "{";
    std::string req = "[";
    props += std::format("\"host\":{}", cfire::json::schema<std::string>());
    req += "\"host\"";
    props += std::format(",\"port\":{}", cfire::json::schema<std::uint16_t>());
    req += ",\"port\"";
    props += "}";
    req += "]";
    return std::format(R"({{"type":"object","properties":{},"required":{},"additionalProperties":false}})", props, req);
}

#line 11 "structs_and_enums.cf"
struct Shape {
    struct _Circle {
        double _0;
        _Circle() : _0{} {}
        explicit _Circle(double a0) : _0(std::move(a0)) {}
        bool operator==(const _Circle&) const = default;
        auto operator<=>(const _Circle&) const = default;
    };
    struct _Rectangle {
        double _0;
        double _1;
        _Rectangle() : _0{}, _1{} {}
        explicit _Rectangle(double a0, double a1) : _0(std::move(a0)), _1(std::move(a1)) {}
        bool operator==(const _Rectangle&) const = default;
        auto operator<=>(const _Rectangle&) const = default;
    };
    std::variant<_Circle, _Rectangle> _v;
    bool operator==(const Shape&) const = default;
    auto operator<=>(const Shape&) const = default;
    template <typename S = Shape> requires(true && cfire::detail::key_hashable<std::remove_cvref_t<decltype(std::declval<const typename S::_Circle&>()._0)>> && cfire::detail::key_hashable<std::remove_cvref_t<decltype(std::declval<const typename S::_Rectangle&>()._0)>> && cfire::detail::key_hashable<std::remove_cvref_t<decltype(std::declval<const typename S::_Rectangle&>()._1)>>) [[nodiscard]] auto cfire_hash() const -> std::size_t { std::size_t seed = _v.index(); if (const auto* _p = std::get_if<_Circle>(&_v)) { cfire::detail::hash_field(seed, _p->_0); } else if (const auto* _p = std::get_if<_Rectangle>(&_v)) { cfire::detail::hash_field(seed, _p->_0); cfire::detail::hash_field(seed, _p->_1); } return seed; }
    explicit operator std::int8_t() const noexcept { return static_cast<std::int8_t>(_v.index()); }
    explicit operator std::int16_t() const noexcept { return static_cast<std::int16_t>(_v.index()); }
    explicit operator std::int32_t() const noexcept { return static_cast<std::int32_t>(_v.index()); }
    explicit operator std::int64_t() const noexcept { return static_cast<std::int64_t>(_v.index()); }
    explicit operator std::uint8_t() const noexcept { return static_cast<std::uint8_t>(_v.index()); }
    explicit operator std::uint16_t() const noexcept { return static_cast<std::uint16_t>(_v.index()); }
    explicit operator std::uint32_t() const noexcept { return static_cast<std::uint32_t>(_v.index()); }
    explicit operator std::uint64_t() const noexcept { return static_cast<std::uint64_t>(_v.index()); }
    template <typename T> requires (std::is_integral_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, std::int8_t> && !std::is_same_v<T, std::int16_t> && !std::is_same_v<T, std::int32_t> && !std::is_same_v<T, std::int64_t> && !std::is_same_v<T, std::uint8_t> && !std::is_same_v<T, std::uint16_t> && !std::is_same_v<T, std::uint32_t> && !std::is_same_v<T, std::uint64_t>)
    explicit operator T() const noexcept { return static_cast<T>(_v.index()); }
    [[nodiscard]] auto to_i32() const noexcept -> std::int32_t { return static_cast<std::int32_t>(_v.index()); }
    [[nodiscard]] auto to_i64() const noexcept -> std::int64_t { return static_cast<std::int64_t>(_v.index()); }
    [[nodiscard]] auto to_string() const -> std::string_view {
        switch (_v.index()) {
        case 0: return "Circle";
        case 1: return "Rectangle";
        default: return "";
        }
    }
    [[nodiscard]] static auto Circle(double a0) -> Shape { return Shape{_Circle{std::move(a0)}}; }
    [[nodiscard]] static auto Rectangle(double a0, double a1) -> Shape { return Shape{_Rectangle{std::move(a0), std::move(a1)}}; }
    [[nodiscard]] static auto from_i32(std::int32_t val) -> std::optional<Shape> {
        switch (val) {
        default: return std::nullopt;
        }
    }
    [[nodiscard]] static auto from_i64(std::int64_t val) -> std::optional<Shape> {
        return from_i32(static_cast<std::int32_t>(val));
    }
    [[nodiscard]] static auto from_string(std::string_view s) -> std::optional<Shape> {
        return std::nullopt;
    }
};

template <>
struct std::formatter<::Shape, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const ::Shape& e, FormatContext& ctx) const {
        auto out = ctx.out();
        if (const auto* _p = std::get_if<::Shape::_Circle>(&e._v)) {
            out = std::format_to(std::move(out), "Circle(");
            out = cfire::detail::format_value_to(std::move(out), _p->_0);
            return std::format_to(std::move(out), ")");
        } else if (const auto* _p = std::get_if<::Shape::_Rectangle>(&e._v)) {
            out = std::format_to(std::move(out), "Rectangle(");
            out = cfire::detail::format_value_to(std::move(out), _p->_0);
            out = std::format_to(std::move(out), ", ");
            out = cfire::detail::format_value_to(std::move(out), _p->_1);
            return std::format_to(std::move(out), ")");
        }
        return out;
    }
};

template <>
struct cfire::reflect_enum<Shape> {
    static constexpr bool is_enum = true;
    static constexpr std::string_view name = "Shape";
    static constexpr std::size_t variant_count = 2;
    static constexpr std::array<std::string_view, 2> variant_names = {
        "Circle",
        "Rectangle",
    };
    static auto from_string(std::string_view s) -> std::optional<Shape> {
        return Shape::from_string(s);
    }
};

template <>
inline auto cfire::json::stringify_struct<Shape>(const Shape& val) -> std::string {
    return std::format("\"{}\"", val.to_string());
}

template <>
inline auto cfire::json::schema_struct<Shape>() -> std::string {
    return R"({"type":"string","enum":["Circle","Rectangle"]})";
}

[[nodiscard]] inline auto area(const Shape& s) -> double;

#line 16 "structs_and_enums.cf"
[[nodiscard]] inline auto area(const Shape& s) -> double {
    #line 17 "structs_and_enums.cf"
    double res = 0.0;
    #line 18 "structs_and_enums.cf"
    {
        const Shape& _target = s;
        bool _matched = false;
        if (!_matched) {
            if (auto* _p = std::get_if<Shape::_Circle>(&_target._v)) {
                const double& r = _p->_0;
                _matched = true;
                #line 20 "structs_and_enums.cf"
                res = ((3.1415926535 * r) * r);
            }
        }
        if (!_matched) {
            if (auto* _p = std::get_if<Shape::_Rectangle>(&_target._v)) {
                const double& w = _p->_0;
                const double& h = _p->_1;
                _matched = true;
                #line 23 "structs_and_enums.cf"
                res = (w * h);
            }
        }
    }
    #line 26 "structs_and_enums.cf"
    return res;
}

#line 29 "structs_and_enums.cf"
auto main(int argc, char** argv) -> int {
    return cfire::detail::run_main_guarded(argc, argv, [&]() -> int {
        #line 30 "structs_and_enums.cf"
        Config c = Config{.Host = "localhost", .Port = 9000};
        #line 31 "structs_and_enums.cf"
        std::string c_json = cfire::json::stringify(c);
        #line 32 "structs_and_enums.cf"
        Shape s = Shape::Circle(2.5);
        #line 33 "structs_and_enums.cf"
        double a = area(s);
        #line 34 "structs_and_enums.cf"
        (void)(std::println("config: {}, area: {:.2f}", c_json, a));
        return 0;
    });
}
