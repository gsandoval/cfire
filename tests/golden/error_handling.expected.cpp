#include "cfire_prelude.hpp"
#include "detail/cfire_main.hpp"
#if defined(_WIN32)
#include "detail/win32_clean_macros.hpp"
#ifdef interface
#undef interface
#endif
#endif

[[nodiscard]] inline auto parse_even(cfire::str_ref s) -> std::expected<std::int64_t, cfire::Error>;
[[nodiscard]] inline auto find_name(std::int32_t id) -> std::optional<std::string>;

#line 3 "error_handling.cf"
[[nodiscard]] inline auto parse_even(cfire::str_ref s) -> std::expected<std::int64_t, cfire::Error> {
    #line 4 "error_handling.cf"
    if (s == "fail") {
        #line 5 "error_handling.cf"
        return cfire::detail::make_error_at("simulated parse failure", "error_handling.cf", 5, "parse_even");
    }
    #line 7 "error_handling.cf"
    std::int64_t val = 42;
    #line 8 "error_handling.cf"
    if (cfire::mod(val, 2) != 0) {
        #line 9 "error_handling.cf"
        return cfire::detail::make_error_at("odd number rejected", "error_handling.cf", 9, "parse_even");
    }
    #line 11 "error_handling.cf"
    return val;
}

#line 14 "error_handling.cf"
[[nodiscard]] inline auto find_name(std::int32_t id) -> std::optional<std::string> {
    #line 15 "error_handling.cf"
    if (id == 1) {
        #line 16 "error_handling.cf"
        return "alice";
    }
    #line 18 "error_handling.cf"
    return cfire::none;
}

#line 21 "error_handling.cf"
auto main(int argc, char** argv) -> int {
    return cfire::detail::run_main_guarded(argc, argv, [&]() -> int {
        #line 22 "error_handling.cf"
        std::expected<std::int64_t, cfire::Error> _try_1 = parse_even("42");
        if (!_try_1.has_value()) {
            cfire::detail::push_error_frame(_try_1.error(), "error_handling.cf", 22, "main");
            cfire::detail::report_error(_try_1.error());
            return 1;
        }
        std::int64_t num = std::move(*_try_1);
        #line 23 "error_handling.cf"
        std::optional<std::string> _res_2 = find_name(1);
        if (!_res_2.has_value()) {
            cfire::detail::report_error(cfire::detail::make_error_at("user not found", "error_handling.cf", 23, "main").error());
            return 1;
        }
        std::string user = std::move(*_res_2);
        #line 24 "error_handling.cf"
        (void)(cfire::rt_fmt::Buf{}.lit("user ").val(user).lit(" with num ").val(num).println());
        return 0;
    });
}
