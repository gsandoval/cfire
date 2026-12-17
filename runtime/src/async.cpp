// runtime/src/async.cpp — async.scope C-ABI Implementation (libcfire_async.a)

#include "../abi/cfire_async_abi.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

struct cfire_async_scope_s {
    std::atomic<std::size_t> refs{1};
    std::mutex queue_mu;
    std::condition_variable cv;
    std::condition_variable done_cv;
    std::deque<cfire_closure_void> queue;
    std::vector<std::thread> workers;
    std::atomic<std::size_t> active_tasks{0};
    std::atomic<bool> stopping{false};
    std::vector<cfire_closure_void> defers;
    std::mutex state_mu;
    void* first_err{nullptr};
    cfire_async_err_throw_fn first_err_throw{nullptr};
    cfire_async_err_free_fn first_err_free{nullptr};

    static inline thread_local cfire_async_scope_s* current_scope_state = nullptr;

    static void free_closure(cfire_closure_void& cl) noexcept {
        if (cl.drop) cl.drop(cl.ctx);
        cl.fn = nullptr;
        cl.ctx = nullptr;
        cl.drop = nullptr;
    }

    static void run_and_free_closure(cfire_closure_void& cl) noexcept {
        auto fn = cl.fn;
        void* ctx = cl.ctx;
        auto drop = cl.drop;
        cl.fn = nullptr;
        cl.ctx = nullptr;
        cl.drop = nullptr;
        if (fn) fn(ctx);
        if (drop) drop(ctx);
    }

    explicit cfire_async_scope_s(std::size_t limit) {
        if (limit == 0) {
            limit = std::max(1u, std::thread::hardware_concurrency());
        }
        for (std::size_t i = 0; i < limit; ++i) {
            workers.emplace_back([this] {
                current_scope_state = this;
                while (true) {
                    cfire_closure_void task{};
                    {
                        std::unique_lock<std::mutex> lk(queue_mu);
                        cv.wait(lk, [this] { return stopping.load() || !queue.empty(); });
                        if (stopping.load() && queue.empty()) {
                            break;
                        }
                        if (!queue.empty()) {
                            task = queue.front();
                            queue.pop_front();
                        }
                    }
                    if (task.fn || task.drop) {
                        run_and_free_closure(task);
                        --active_tasks;
                        done_cv.notify_all();
                    }
                }
            });
        }
    }

    ~cfire_async_scope_s() {
        stop_and_join();
        std::vector<cfire_closure_void> rem_queue;
        {
            std::lock_guard<std::mutex> lk(queue_mu);
            while (!queue.empty()) {
                rem_queue.push_back(queue.front());
                queue.pop_front();
            }
        }
        for (auto& cl : rem_queue) {
            free_closure(cl);
        }
        std::vector<cfire_closure_void> rem_defers;
        void* ep = nullptr;
        cfire_async_err_free_fn ffn = nullptr;
        {
            std::lock_guard<std::mutex> lk(state_mu);
            rem_defers.swap(defers);
            ep = std::exchange(first_err, nullptr);
            first_err_throw = nullptr;
            ffn = std::exchange(first_err_free, nullptr);
        }
        for (auto& cl : rem_defers) {
            free_closure(cl);
        }
        if (ep && ffn) {
            ffn(ep);
        }
    }

    void post(cfire_closure_void task) {
        {
            std::lock_guard<std::mutex> lk(queue_mu);
            ++active_tasks;
            queue.push_back(task);
        }
        cv.notify_one();
    }

    bool help_one_task() {
        cfire_closure_void task{};
        {
            std::lock_guard<std::mutex> lk(queue_mu);
            if (queue.empty()) return false;
            task = queue.front();
            queue.pop_front();
        }
        if (task.fn || task.drop) {
            run_and_free_closure(task);
            --active_tasks;
            done_cv.notify_all();
            return true;
        }
        return false;
    }

    void stop_and_join() {
        {
            std::lock_guard<std::mutex> lk(queue_mu);
            stopping.store(true);
        }
        cv.notify_all();
        for (auto& w : workers) {
            if (w.joinable()) {
                w.join();
            }
        }
        workers.clear();
    }
};

extern "C" {

cfire_async_scope_t cfire_async_scope_create(size_t max_workers) {
    return new cfire_async_scope_s(max_workers);
}

void cfire_async_scope_retain(cfire_async_scope_t scope) {
    if (!scope) return;
    scope->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_async_scope_release(cfire_async_scope_t scope) {
    if (!scope) return;
    if (scope->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete scope;
    }
}

void cfire_async_scope_post(cfire_async_scope_t scope, cfire_closure_void task) {
    if (!scope) {
        cfire_async_scope_s::free_closure(task);
        return;
    }
    scope->post(task);
}

void cfire_async_scope_defer(cfire_async_scope_t scope, cfire_closure_void fn) {
    if (!scope) {
        cfire_async_scope_s::free_closure(fn);
        return;
    }
    std::lock_guard<std::mutex> lk(scope->state_mu);
    scope->defers.push_back(fn);
}

bool cfire_async_scope_is_current(cfire_async_scope_t scope) {
    return scope != nullptr && cfire_async_scope_s::current_scope_state == scope;
}

bool cfire_async_scope_help_one(cfire_async_scope_t scope) {
    return scope ? scope->help_one_task() : false;
}

void cfire_async_scope_record_error(
    cfire_async_scope_t scope,
    void* err_ptr,
    cfire_async_err_throw_fn throw_fn,
    cfire_async_err_free_fn free_fn
) {
    if (!err_ptr) return;
    if (!scope) {
        if (free_fn) free_fn(err_ptr);
        return;
    }
    bool accepted = false;
    {
        std::lock_guard<std::mutex> lk(scope->state_mu);
        if (!scope->first_err) {
            scope->first_err = err_ptr;
            scope->first_err_throw = throw_fn;
            scope->first_err_free = free_fn;
            accepted = true;
        }
    }
    if (!accepted && free_fn) {
        free_fn(err_ptr);
    }
}

void cfire_async_scope_finish(
    cfire_async_scope_t scope,
    void** out_err,
    cfire_async_err_throw_fn* out_throw_fn
) {
    if (out_err) *out_err = nullptr;
    if (out_throw_fn) *out_throw_fn = nullptr;
    if (!scope) return;

    while (scope->active_tasks.load() > 0) {
        if (!scope->help_one_task()) {
            std::unique_lock<std::mutex> lk(scope->queue_mu);
            scope->done_cv.wait_for(lk, std::chrono::milliseconds(2), [scope] {
                return scope->active_tasks.load() == 0;
            });
        }
    }
    scope->stop_and_join();

    std::vector<cfire_closure_void> defers;
    {
        std::lock_guard<std::mutex> lk(scope->state_mu);
        defers.swap(scope->defers);
    }
    while (!defers.empty()) {
        auto cl = defers.back();
        defers.pop_back();
        cfire_async_scope_s::run_and_free_closure(cl);
    }

    void* ep = nullptr;
    cfire_async_err_throw_fn tfn = nullptr;
    {
        std::lock_guard<std::mutex> lk(scope->state_mu);
        ep = std::exchange(scope->first_err, nullptr);
        tfn = std::exchange(scope->first_err_throw, nullptr);
        scope->first_err_free = nullptr;
    }
    if (out_err) *out_err = ep;
    if (out_throw_fn) *out_throw_fn = tfn;
}

} // extern "C"
