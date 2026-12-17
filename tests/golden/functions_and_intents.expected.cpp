#include "cfire_prelude.hpp"
#include "core/builtin_methods.hpp"
#include "detail/cfire_main.hpp"
#if defined(_WIN32)
#include "detail/win32_clean_macros.hpp"
#ifdef interface
#undef interface
#endif
#endif

[[nodiscard]] inline auto divide_mod(std::int64_t a, std::int64_t b) -> std::tuple<std::int64_t, std::int64_t>;
inline auto append_value(std::vector<std::int32_t>& list, std::int32_t val) -> void;
[[nodiscard]] inline auto consume_payload(std::string&& payload) -> std::int64_t;

#line 3 "functions_and_intents.cf"
[[nodiscard]] inline auto divide_mod(std::int64_t a, std::int64_t b) -> std::tuple<std::int64_t, std::int64_t> {
    #line 4 "functions_and_intents.cf"
    return std::make_tuple(cfire::div(a, b), cfire::mod(a, b));
}

#line 7 "functions_and_intents.cf"
inline auto append_value(std::vector<std::int32_t>& list, std::int32_t val) -> void {
    #line 8 "functions_and_intents.cf"
    (void)(cfire::vec_push(list, val));
}

#line 11 "functions_and_intents.cf"
[[nodiscard]] inline auto consume_payload(std::string&& payload) -> std::int64_t {
    #line 12 "functions_and_intents.cf"
    return cfire::bm::length(std::move(payload));
}

#line 15 "functions_and_intents.cf"
auto main(int argc, char** argv) -> int {
    return cfire::detail::run_main_guarded(argc, argv, [&]() -> int {
        #line 16 "functions_and_intents.cf"
        auto [q, r] = divide_mod(23, 5);
        #line 17 "functions_and_intents.cf"
        std::vector<std::int32_t> nums = {1, 2};
        #line 18 "functions_and_intents.cf"
        (void)(append_value(nums, 3));
        #line 19 "functions_and_intents.cf"
        std::string msg = "temporary buffer";
        #line 20 "functions_and_intents.cf"
        std::int64_t len = consume_payload(std::move(msg));
        #line 21 "functions_and_intents.cf"
        (void)(cfire::rt_fmt::Buf{}.lit("q: ").val(q).lit(", r: ").val(r).lit(", nums_len: ").val(static_cast<std::int64_t>(nums.size())).lit(", len: ").val(len).println());
        return 0;
    });
}
