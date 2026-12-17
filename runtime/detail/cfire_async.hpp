#pragma once
// runtime/detail/cfire_async.hpp — Thin C++23 Wrapper for async.scope (libcfire_async.a)

#include "../cfire_prelude.hpp"
#include "../abi/cfire_async_abi.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace cfire::async {

namespace detail {

class ScopeRef {
public:
    ScopeRef() = default;
    explicit ScopeRef(cfire_async_scope_t h) noexcept : h_(h) {}
    ~ScopeRef() {
        if (h_) cfire_async_scope_release(h_);
    }
    ScopeRef(const ScopeRef& o) noexcept : h_(o.h_) {
        if (h_) cfire_async_scope_retain(h_);
    }
    auto operator=(const ScopeRef& o) noexcept -> ScopeRef& {
        if (this != &o) {
            if (o.h_) cfire_async_scope_retain(o.h_);
            if (h_) cfire_async_scope_release(h_);
            h_ = o.h_;
        }
        return *this;
    }
    ScopeRef(ScopeRef&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    auto operator=(ScopeRef&& o) noexcept -> ScopeRef& {
        if (this != &o) {
            if (h_) cfire_async_scope_release(h_);
            h_ = std::exchange(o.h_, nullptr);
        }
        return *this;
    }
    [[nodiscard]] auto get() const noexcept -> cfire_async_scope_t { return h_; }
    explicit operator bool() const noexcept { return h_ != nullptr; }

private:
    cfire_async_scope_t h_ = nullptr;
};

template <typename Fn>
inline auto make_closure(Fn&& fn) -> cfire_closure_void {
    using D = std::decay_t<Fn>;
    auto* heap_fn = new D(std::forward<Fn>(fn));
    return cfire_closure_void{
        [](void* p) { (*static_cast<D*>(p))(); },
        heap_fn,
        [](void* p) { delete static_cast<D*>(p); },
    };
}

inline void rethrow_and_free_err(void* ep) {
    auto* ptr = static_cast<std::exception_ptr*>(ep);
    std::exception_ptr copy = ptr ? *ptr : nullptr;
    delete ptr;
    if (copy) std::rethrow_exception(copy);
}

inline void free_err_only(void* ep) {
    delete static_cast<std::exception_ptr*>(ep);
}

inline void record_scope_exception(const ScopeRef& scope, std::exception_ptr ep) {
    if (!ep || !scope) return;
    auto* holder = new std::exception_ptr(std::move(ep));
    cfire_async_scope_record_error(scope.get(), holder, &rethrow_and_free_err, &free_err_only);
}

} // namespace detail

template <typename T>
class Task {
public:
    struct Shared {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        std::exception_ptr err = nullptr;
        std::optional<T> value;
        detail::ScopeRef scope;
    };

    Task() = default;
    explicit Task(std::shared_ptr<Shared> st) : state_(std::move(st)) {}

    auto join() -> T {
        if (!state_) return T{};
        auto st = state_;
        while (true) {
            {
                std::unique_lock<std::mutex> lk(st->mu);
                if (st->done) break;
                if (cfire_async_scope_is_current(st->scope.get())) {
                    lk.unlock();
                    if (!cfire_async_scope_help_one(st->scope.get())) {
                        std::unique_lock<std::mutex> lk2(st->mu);
                        st->cv.wait_for(lk2, std::chrono::milliseconds(2), [&] { return st->done; });
                    }
                } else {
                    st->cv.wait(lk, [&] { return st->done; });
                }
            }
        }
        if (st->err) {
            std::rethrow_exception(st->err);
        }
        return std::move(*st->value);
    }

private:
    std::shared_ptr<Shared> state_;
};

template <>
class Task<void> {
public:
    struct Shared {
        std::mutex mu;
        std::condition_variable cv;
        bool done = false;
        std::exception_ptr err = nullptr;
        detail::ScopeRef scope;
    };

    Task() = default;
    explicit Task(std::shared_ptr<Shared> st) : state_(std::move(st)) {}

    void join() {
        if (!state_) return;
        auto st = state_;
        while (true) {
            {
                std::unique_lock<std::mutex> lk(st->mu);
                if (st->done) break;
                if (cfire_async_scope_is_current(st->scope.get())) {
                    lk.unlock();
                    if (!cfire_async_scope_help_one(st->scope.get())) {
                        std::unique_lock<std::mutex> lk2(st->mu);
                        st->cv.wait_for(lk2, std::chrono::milliseconds(2), [&] { return st->done; });
                    }
                } else {
                    st->cv.wait(lk, [&] { return st->done; });
                }
            }
        }
        if (st->err) {
            std::rethrow_exception(st->err);
        }
    }

private:
    std::shared_ptr<Shared> state_;
};

class Scope {
public:
    explicit Scope(std::size_t max_workers = 0)
        : scope_(cfire_async_scope_create(max_workers)),
          is_owner_(true) {}

    Scope(const Scope& other) noexcept
        : scope_(other.scope_), is_owner_(false) {}

    auto operator=(const Scope& other) noexcept -> Scope& {
        if (this != &other) {
            if (is_owner_) join_all();
            scope_ = other.scope_;
            is_owner_ = false;
        }
        return *this;
    }

    Scope(Scope&& other) noexcept
        : scope_(std::move(other.scope_)),
          is_owner_(std::exchange(other.is_owner_, false)) {}

    auto operator=(Scope&& other) noexcept -> Scope& {
        if (this != &other) {
            if (is_owner_) join_all();
            scope_ = std::move(other.scope_);
            is_owner_ = std::exchange(other.is_owner_, false);
        }
        return *this;
    }

    ~Scope() {
        if (is_owner_) {
            join_all();
        }
    }

    template <typename F>
    auto spawn(F&& task) {
        using R = std::decay_t<std::invoke_result_t<std::decay_t<F>&>>;
        if constexpr (std::is_void_v<R>) {
            auto task_state = std::make_shared<typename Task<void>::Shared>();
            task_state->scope = scope_;
            if (scope_) {
                cfire_async_scope_post(scope_.get(), detail::make_closure(
                    [task_state, fn = std::forward<F>(task)]() mutable {
                        try {
                            fn();
                        } catch (...) {
                            task_state->err = std::current_exception();
                            detail::record_scope_exception(task_state->scope, task_state->err);
                        }
                        {
                            std::lock_guard<std::mutex> lk(task_state->mu);
                            task_state->done = true;
                        }
                        task_state->cv.notify_all();
                    }));
            }
            return Task<void>(task_state);
        } else {
            auto task_state = std::make_shared<typename Task<R>::Shared>();
            task_state->scope = scope_;
            if (scope_) {
                cfire_async_scope_post(scope_.get(), detail::make_closure(
                    [task_state, fn = std::forward<F>(task)]() mutable {
                        try {
                            task_state->value = fn();
                        } catch (...) {
                            task_state->err = std::current_exception();
                            detail::record_scope_exception(task_state->scope, task_state->err);
                        }
                        {
                            std::lock_guard<std::mutex> lk(task_state->mu);
                            task_state->done = true;
                        }
                        task_state->cv.notify_all();
                    }));
            }
            return Task<R>(task_state);
        }
    }

    template <typename F>
    void defer(F&& fn) {
        if (!scope_) return;
        cfire_async_scope_defer(scope_.get(), detail::make_closure(std::forward<F>(fn)));
    }

    void join_all() {
        if (!scope_) return;
        void* err_ptr = nullptr;
        cfire_async_err_throw_fn throw_fn = nullptr;
        cfire_async_scope_finish(scope_.get(), &err_ptr, &throw_fn);
        if (err_ptr && throw_fn) {
            throw_fn(err_ptr);
        }
    }

private:
    detail::ScopeRef scope_{};
    bool is_owner_ = false;
};

template <typename F>
void run_scope(std::size_t workers, F&& body) {
    Scope s(workers);
    body(s);
    s.join_all();
}

template <typename T>
class Results {
public:
    void add(Task<T> task) { tasks_.push_back(std::move(task)); }
    [[nodiscard]] auto take() -> std::vector<T> {
        std::vector<T> out;
        out.reserve(tasks_.size());
        for (auto& t : tasks_) out.push_back(t.join());
        tasks_.clear();
        return out;
    }

private:
    std::vector<Task<T>> tasks_;
};

} // namespace cfire::async
