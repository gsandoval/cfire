// runtime/src/async.cpp — async.scope C-ABI Implementation (libcfire_async.a)

#include "../abi/cfire_async_abi.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <new>
#include <thread>
#include <utility>
#include <vector>

namespace {

inline std::size_t async_norm_align(std::size_t a) noexcept {
    if (a < sizeof(void*)) a = sizeof(void*);
    if ((a & (a - 1)) != 0) {
        std::size_t p = 1;
        while (p < a) p <<= 1;
        a = p;
    }
    return a;
}

inline void* async_alloc_bytes(std::size_t size, std::size_t align) {
    const std::size_t sz = size == 0 ? 1 : size;
    const std::size_t al = async_norm_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        return std::malloc(sz);
    }
    return ::operator new(sz, std::align_val_t(al));
}

inline void async_free_bytes(void* p, std::size_t align) noexcept {
    if (!p) return;
    const std::size_t al = async_norm_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        std::free(p);
    } else {
        ::operator delete(p, std::align_val_t(al));
    }
}

} // namespace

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
    std::vector<cfire_async_task_t> tracked_results;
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
        std::vector<cfire_async_task_t> rem_results;
        void* ep = nullptr;
        cfire_async_err_free_fn ffn = nullptr;
        {
            std::lock_guard<std::mutex> lk(state_mu);
            rem_defers.swap(defers);
            rem_results.swap(tracked_results);
            ep = std::exchange(first_err, nullptr);
            first_err_throw = nullptr;
            ffn = std::exchange(first_err_free, nullptr);
        }
        for (auto& cl : rem_defers) {
            free_closure(cl);
        }
        for (cfire_async_task_t t : rem_results) {
            cfire_async_task_release(t);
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
            cfire_async_scope_s* prev = current_scope_state;
            current_scope_state = this;
            run_and_free_closure(task);
            current_scope_state = prev;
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

cfire_async_scope_t cfire_async_scope_current(void) {
    return cfire_async_scope_s::current_scope_state;
}

bool cfire_async_scope_help_one(cfire_async_scope_t scope) {
    return scope ? scope->help_one_task() : false;
}

struct cfire_async_task_s {
    std::atomic<std::size_t> refs{2};
    cfire_async_scope_t scope{nullptr};
    std::mutex mu{};
    std::condition_variable cv{};
    bool done{false};
    bool consumed{false};
    void* val_buf{nullptr};
    std::size_t val_size{0};
    std::size_t val_align{sizeof(void*)};
    cfire_async_val_drop_fn val_drop{nullptr};

    cfire_async_task_s(
        cfire_async_scope_t sc,
        std::size_t sz,
        std::size_t al,
        cfire_async_val_drop_fn drop_fn
    ) : scope(sc), val_size(sz), val_align(async_norm_align(al)), val_drop(drop_fn) {
        if (scope) cfire_async_scope_retain(scope);
        if (val_size > 0) {
            val_buf = async_alloc_bytes(val_size, val_align);
            std::memset(val_buf, 0, val_size);
        }
    }

    ~cfire_async_task_s() {
        if (val_buf) {
            if (done && !consumed && val_drop) {
                val_drop(val_buf);
            }
            async_free_bytes(val_buf, val_align);
            val_buf = nullptr;
        }
        if (scope) {
            cfire_async_scope_release(scope);
            scope = nullptr;
        }
    }
};

struct AsyncTaskClosureCtx {
    cfire_async_task_s* task;
    cfire_async_task_fn fn;
    void* user_ctx;
    void (*user_drop)(void*);
};

static void async_task_trampoline_fn(void* p) {
    auto* c = static_cast<AsyncTaskClosureCtx*>(p);
    if (!c) return;
    cfire_async_task_s* t = c->task;
    if (c->fn) {
        c->fn(c->user_ctx, t ? t->val_buf : nullptr);
    }
    if (c->user_drop) {
        c->user_drop(c->user_ctx);
        c->user_drop = nullptr;
        c->user_ctx = nullptr;
    }
    if (t) {
        {
            std::lock_guard<std::mutex> lk(t->mu);
            t->done = true;
        }
        t->cv.notify_all();
        cfire_async_task_release(t);
        c->task = nullptr;
    }
}

static void async_task_trampoline_drop(void* p) {
    auto* c = static_cast<AsyncTaskClosureCtx*>(p);
    if (!c) return;
    if (c->user_drop) {
        c->user_drop(c->user_ctx);
        c->user_drop = nullptr;
        c->user_ctx = nullptr;
    }
    if (c->task) {
        {
            std::lock_guard<std::mutex> lk(c->task->mu);
            c->task->done = true;
        }
        c->task->cv.notify_all();
        cfire_async_task_release(c->task);
        c->task = nullptr;
    }
    delete c;
}

cfire_async_task_t cfire_async_scope_spawn_task(
    cfire_async_scope_t scope,
    cfire_async_task_fn fn,
    void* ctx,
    void (*ctx_drop)(void*),
    size_t val_size,
    size_t val_align,
    cfire_async_val_drop_fn val_drop
) {
    auto* t = new cfire_async_task_s(scope, val_size, val_align, val_drop);
    if (!scope) {
        if (fn) fn(ctx, t->val_buf);
        if (ctx_drop) ctx_drop(ctx);
        {
            std::lock_guard<std::mutex> lk(t->mu);
            t->done = true;
        }
        cfire_async_task_release(t); // drop worker ref; caller retains refs==1
        return t;
    }
    auto* cctx = new AsyncTaskClosureCtx{t, fn, ctx, ctx_drop};
    cfire_closure_void posted{async_task_trampoline_fn, cctx, async_task_trampoline_drop};
    scope->post(posted);
    return t;
}

void cfire_async_task_retain(cfire_async_task_t task) {
    if (!task) return;
    task->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_async_task_release(cfire_async_task_t task) {
    if (!task) return;
    if (task->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete task;
    }
}

void cfire_async_task_join(cfire_async_task_t task, void* out_val) {
    if (!task) return;
    {
        std::unique_lock<std::mutex> lk(task->mu);
        while (!task->done) {
            if (task->scope && cfire_async_scope_is_current(task->scope)) {
                lk.unlock();
                if (!cfire_async_scope_help_one(task->scope)) {
                    lk.lock();
                    task->cv.wait_for(lk, std::chrono::milliseconds(1), [task] { return task->done; });
                } else {
                    lk.lock();
                }
            } else {
                task->cv.wait(lk, [task] { return task->done; });
            }
        }
        if (out_val && task->val_buf && task->val_size > 0 && !task->consumed) {
            std::memcpy(out_val, task->val_buf, task->val_size);
            task->consumed = true;
        }
    }
}

void cfire_async_scope_track_result(cfire_async_scope_t scope, cfire_async_task_t task) {
    if (!scope || !task) return;
    cfire_async_task_retain(task);
    std::lock_guard<std::mutex> lk(scope->state_mu);
    scope->tracked_results.push_back(task);
}

cfire_owned_vec cfire_async_scope_collect_results(
    cfire_async_scope_t scope,
    size_t elem_size,
    size_t elem_align
) {
    cfire_owned_vec out{nullptr, 0, 0};
    if (!scope) return out;
    std::vector<cfire_async_task_t> items;
    {
        std::lock_guard<std::mutex> lk(scope->state_mu);
        items.swap(scope->tracked_results);
    }
    const std::size_t n = items.size();
    if (n == 0 || elem_size == 0) {
        for (cfire_async_task_t t : items) cfire_async_task_release(t);
        return out;
    }
    std::uint8_t* buf = static_cast<std::uint8_t*>(async_alloc_bytes(n * elem_size, elem_align));
    std::memset(buf, 0, n * elem_size);
    for (std::size_t i = 0; i < n; ++i) {
        cfire_async_task_join(items[i], buf + i * elem_size);
        cfire_async_task_release(items[i]);
    }
    out.ptr = buf;
    out.len = n;
    out.cap = n;
    return out;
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
