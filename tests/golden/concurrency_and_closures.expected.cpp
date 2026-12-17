#include "cfire_prelude.hpp"
#include "detail/cfire_async.hpp"
#include "detail/cfire_main.hpp"
#include "core/sync.hpp"
#if defined(_WIN32)
#include "detail/win32_clean_macros.hpp"
#ifdef interface
#undef interface
#endif
#endif

[[nodiscard]] inline auto run_tasks() -> std::int64_t;
[[nodiscard]] inline auto apply_op(std::int32_t val, const std::function<std::int32_t(std::int32_t)>& op) -> std::int32_t;

#line 5 "concurrency_and_closures.cf"
[[nodiscard]] inline auto run_tasks() -> std::int64_t {
    #line 6 "concurrency_and_closures.cf"
    std::int64_t counter = 0;
    #line 7 "concurrency_and_closures.cf"
    {
        cfire::async::Scope scope(2);
        #line 8 "concurrency_and_closures.cf"
        (void)(scope.spawn([=]() mutable {
            #line 9 "concurrency_and_closures.cf"
            (void)(cfire::rt_fmt::println_lit("worker 1 finished"));
        }));
        #line 11 "concurrency_and_closures.cf"
        (void)(scope.spawn([=]() mutable {
            #line 12 "concurrency_and_closures.cf"
            (void)(cfire::rt_fmt::println_lit("worker 2 finished"));
        }));
        scope.join_all();
    }
    #line 15 "concurrency_and_closures.cf"
    return counter;
}

#line 18 "concurrency_and_closures.cf"
[[nodiscard]] inline auto apply_op(std::int32_t val, const std::function<std::int32_t(std::int32_t)>& op) -> std::int32_t {
    #line 19 "concurrency_and_closures.cf"
    return op(val);
}

#line 22 "concurrency_and_closures.cf"
auto main(int argc, char** argv) -> int {
    return cfire::detail::run_main_guarded(argc, argv, [&]() -> int {
        #line 23 "concurrency_and_closures.cf"
        std::int32_t base = 10;
        #line 24 "concurrency_and_closures.cf"
        auto cl = [&](std::int32_t x) -> std::int32_t {
            return (x + base);
        };
        #line 25 "concurrency_and_closures.cf"
        std::int32_t res = apply_op(5, cl);
        #line 26 "concurrency_and_closures.cf"
        (void)run_tasks();
        #line 27 "concurrency_and_closures.cf"
        (void)(cfire::rt_fmt::Buf{}.lit("closure result: ").val(res).println());
        return 0;
    });
}
