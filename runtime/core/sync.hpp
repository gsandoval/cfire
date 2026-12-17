#pragma once
// runtime/core/sync.hpp — Thin C++23 Wrapper for core:sync (libcfire_sync.a)

#include "../cfire_prelude.hpp"
#if !defined(CFIRE_ABI_NO_SUBSYSTEM_HEADERS)
#include "../abi/cfire_sync_abi.h"
#else
#ifndef CFIRE_MUTEX_ABI_DECLARED
#define CFIRE_MUTEX_ABI_DECLARED 1
extern "C" {
typedef struct cfire_mutex_s* cfire_mutex_t;
cfire_mutex_t cfire_mutex_create(void);
void cfire_mutex_retain(cfire_mutex_t mu);
void cfire_mutex_release(cfire_mutex_t mu);
void cfire_mutex_lock(cfire_mutex_t mu);
void cfire_mutex_unlock(cfire_mutex_t mu);
bool cfire_mutex_try_lock(cfire_mutex_t mu);
}
#endif
#endif
#include "../abi/cfire_abi_cpp.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <utility>

#if !defined(CFIRE_ABI_NO_SUBSYSTEM_HEADERS)
namespace cfire::sync::context {

namespace detail {

inline void fn_invoke(void* p) {
    auto* fp = static_cast<std::function<void()>*>(p);
    if (fp && *fp) (*fp)();
}

inline void fn_drop(void* p) {
    delete static_cast<std::function<void()>*>(p);
}

class WeakContext {
public:
    WeakContext() = default;
    explicit WeakContext(cfire_ctx_weak_t w) noexcept : weak_(w) {}
    ~WeakContext() { reset(); }
    WeakContext(const WeakContext&) = delete;
    auto operator=(const WeakContext&) -> WeakContext& = delete;
    WeakContext(WeakContext&& o) noexcept : weak_(std::exchange(o.weak_, nullptr)) {}
    auto operator=(WeakContext&& o) noexcept -> WeakContext& {
        if (this != &o) {
            reset();
            weak_ = std::exchange(o.weak_, nullptr);
        }
        return *this;
    }

    void reset() noexcept {
        if (weak_) {
            cfire_ctx_weak_release(weak_);
            weak_ = nullptr;
        }
    }

    [[nodiscard]] auto expired() const noexcept -> bool {
        return !weak_ || cfire_ctx_weak_expired(weak_);
    }

private:
    cfire_ctx_weak_t weak_ = nullptr;
};

} // namespace detail

class Context {
public:
    Context() noexcept : handle_(cfire_ctx_create()) {}
    explicit Context(cfire_ctx_t owned_handle) noexcept : handle_(owned_handle) {}
    ~Context() {
        if (handle_) cfire_ctx_release(handle_);
    }
    Context(const Context& o) noexcept : handle_(o.handle_) {
        if (handle_) cfire_ctx_retain(handle_);
    }
    auto operator=(const Context& o) noexcept -> Context& {
        if (this != &o) {
            if (o.handle_) cfire_ctx_retain(o.handle_);
            if (handle_) cfire_ctx_release(handle_);
            handle_ = o.handle_;
        }
        return *this;
    }
    Context(Context&& o) noexcept : handle_(std::exchange(o.handle_, nullptr)) {}
    auto operator=(Context&& o) noexcept -> Context& {
        if (this != &o) {
            if (handle_) cfire_ctx_release(handle_);
            handle_ = std::exchange(o.handle_, nullptr);
        }
        return *this;
    }

    [[nodiscard]] bool is_cancelled() const noexcept {
        return cfire_ctx_is_cancelled(handle_);
    }
    [[nodiscard]] bool done() const noexcept {
        return is_cancelled();
    }
    [[nodiscard]] std::string reason() const {
        return cfire::abi::take_str(cfire_ctx_reason(handle_));
    }
    auto on_cancel(std::function<void()> cb) const -> std::uint64_t {
        if (!handle_ || !cb) return 0;
        auto* heap_fn = new std::function<void()>(std::move(cb));
        return cfire_ctx_on_cancel(handle_, cfire_closure_void{detail::fn_invoke, heap_fn, detail::fn_drop});
    }
    void remove_cancel_callback(std::uint64_t id) const {
        cfire_ctx_remove_cancel_cb(handle_, id);
    }
    void wait() const {
        cfire_ctx_wait(handle_);
    }
    [[nodiscard]] bool wait_for(std::int64_t ms) const {
        return cfire_ctx_wait_timeout(handle_, ms);
    }

    [[nodiscard]] auto abi_handle() const noexcept -> cfire_ctx_t {
        return handle_;
    }

    [[nodiscard]] auto weak_for_test() const noexcept -> detail::WeakContext {
        return detail::WeakContext(cfire_ctx_downgrade(handle_));
    }

    [[nodiscard]] auto pending_callbacks_for_test() const noexcept -> std::size_t {
        return cfire_ctx_pending_callback_count(handle_);
    }

private:
    cfire_ctx_t handle_ = nullptr;
};

class CancelFunc {
public:
    CancelFunc() = default;
    explicit CancelFunc(Context target) noexcept : target_(std::move(target)) {}
    void operator()() const {
        if (target_) cfire_ctx_cancel(target_->abi_handle(), cfire::abi::view("cancelled"));
    }
    void operator()(std::string_view reason) const {
        if (!target_) return;
        std::string r = reason.empty() ? "cancelled" : std::string(reason);
        cfire_ctx_cancel(target_->abi_handle(), cfire::abi::view(r));
    }

private:
    std::optional<Context> target_{};
};

[[nodiscard]] inline auto background() -> Context {
    return Context();
}

[[nodiscard]] inline auto with_cancel(const Context& parent) -> std::pair<Context, CancelFunc> {
    Context child(cfire_ctx_with_cancel(parent.abi_handle()));
    return {child, CancelFunc(child)};
}

[[nodiscard]] inline auto with_timeout(const Context& parent, std::int64_t ms) -> std::pair<Context, CancelFunc> {
    Context child(cfire_ctx_with_timeout(parent.abi_handle(), ms));
    return {child, CancelFunc(child)};
}

} // namespace cfire::sync::context

namespace cfire::context {
using namespace cfire::sync::context;
}
#endif

namespace cfire::sync {

template <typename T>
class Channel {
public:
    explicit Channel(std::size_t capacity = 0) : state_(std::make_shared<State>()) {
        state_->capacity = capacity;
    }

    void send(T val) const {
        std::unique_lock<std::mutex> lk(state_->mu);
        if (state_->capacity > 0) {
            state_->cv.wait(lk, [&] {
                return state_->q.size() < state_->capacity || state_->closed;
            });
        }
        if (state_->closed) return;
        state_->q.push(std::move(val));
        state_->cv.notify_all();
    }

    [[nodiscard]] auto recv() const -> std::optional<T> {
        std::unique_lock<std::mutex> lk(state_->mu);
        state_->cv.wait(lk, [&] { return !state_->q.empty() || state_->closed; });
        if (state_->q.empty()) {
            return std::nullopt;
        }
        T val = std::move(state_->q.front());
        state_->q.pop();
        state_->cv.notify_all();
        return val;
    }

    [[nodiscard]] auto try_recv() const -> std::optional<T> {
        std::unique_lock<std::mutex> lk(state_->mu);
        if (state_->q.empty()) {
            return std::nullopt;
        }
        T val = std::move(state_->q.front());
        state_->q.pop();
        state_->cv.notify_all();
        return val;
    }

    [[nodiscard]] auto recv_timeout(std::int64_t ms) const -> std::optional<T> {
        std::unique_lock<std::mutex> lk(state_->mu);
        if (!state_->cv.wait_for(lk, std::chrono::milliseconds(ms), [&] {
            return !state_->q.empty() || state_->closed;
        })) {
            return std::nullopt;
        }
        if (state_->q.empty()) {
            return std::nullopt;
        }
        T val = std::move(state_->q.front());
        state_->q.pop();
        state_->cv.notify_all();
        return val;
    }

    [[nodiscard]] auto length() const -> std::int64_t {
        std::unique_lock<std::mutex> lk(state_->mu);
        return static_cast<std::int64_t>(state_->q.size());
    }

    [[nodiscard]] auto len() const -> std::size_t {
        std::unique_lock<std::mutex> lk(state_->mu);
        return state_->q.size();
    }

    [[nodiscard]] auto size() const -> std::size_t {
        return len();
    }

    template <typename Ctx>
    [[nodiscard]] auto recv_ctx(const Ctx& ctx) const -> std::expected<T, cfire::Error> {
        auto ctx_is_cancelled = [&]() -> bool {
            if constexpr (requires { ctx.is_cancelled(); }) return ctx.is_cancelled();
            else return cfire_method_is_cancelled(ctx);
        };
        auto ctx_reason = [&]() -> std::string {
            if constexpr (requires { ctx.reason(); }) return ctx.reason();
            else return cfire_method_reason(ctx);
        };
        auto ctx_on_cancel = [&](std::function<void()> cb) -> std::uint64_t {
            if constexpr (requires { ctx.on_cancel(std::move(cb)); }) return ctx.on_cancel(std::move(cb));
            else return cfire_method_on_cancel(ctx, std::move(cb));
        };
        auto ctx_remove_cancel = [&](std::uint64_t id) {
            if constexpr (requires { ctx.remove_cancel_cb(id); }) ctx.remove_cancel_cb(id);
            else if constexpr (requires { ctx.remove_cancel_callback(id); }) ctx.remove_cancel_callback(id);
            else cfire_method_remove_cancel_cb(ctx, id);
        };
        std::unique_lock<std::mutex> lk(state_->mu);
        if (ctx_is_cancelled()) {
            return cfire::make_error("context cancelled: " + ctx_reason());
        }
        std::weak_ptr<State> weak_state = state_;
        std::uint64_t cb_id = ctx_on_cancel([weak_state] {
            if (auto st = weak_state.lock()) {
                st->cv.notify_all();
            }
        });
        auto cb_guard = cfire::scope_exit([&] {
            ctx_remove_cancel(cb_id);
        });
        state_->cv.wait(lk, [&] {
            return !state_->q.empty() || state_->closed || ctx_is_cancelled();
        });
        if (ctx_is_cancelled()) {
            return cfire::make_error("context cancelled: " + ctx_reason());
        }
        if (state_->q.empty()) {
            return cfire::make_error("channel closed");
        }
        T val = std::move(state_->q.front());
        state_->q.pop();
        state_->cv.notify_all();
        return val;
    }

    void close() const {
        std::unique_lock<std::mutex> lk(state_->mu);
        state_->closed = true;
        state_->cv.notify_all();
    }

    struct ChannelIterator {
        const Channel* ch{nullptr};
        mutable std::optional<T> cur{};

        bool operator==(std::default_sentinel_t) const noexcept {
            return !cur.has_value();
        }
        const T& operator*() const noexcept {
            return *cur;
        }
        ChannelIterator& operator++() {
            if (ch) cur = ch->recv();
            return *this;
        }
    };

    [[nodiscard]] auto begin() const -> ChannelIterator {
        return ChannelIterator{this, recv()};
    }

    [[nodiscard]] auto end() const noexcept -> std::default_sentinel_t {
        return std::default_sentinel;
    }

private:
    struct State {
        std::mutex mu{};
        std::condition_variable cv{};
        std::queue<T> q{};
        std::size_t capacity = 0;
        bool closed = false;
    };
    std::shared_ptr<State> state_;
};

template <typename T>
[[nodiscard]] inline auto make_channel(std::size_t capacity = 0) -> Channel<T> {
    return Channel<T>{capacity};
}

template <typename T>
class MutexGuard {
public:
    struct State {
        std::mutex mtx;
        T value;
        template <typename... Args>
        explicit State(Args&&... args) : value(std::forward<Args>(args)...) {}
    };

    MutexGuard() = default;
    MutexGuard(std::shared_ptr<State> state, std::unique_lock<std::mutex> lock)
        : state_(std::move(state)), lock_(std::move(lock)) {}

    auto get() const -> const T& { return state_->value; }
    auto get() -> T& { return state_->value; }
    void set(T v) { state_->value = std::move(v); }

    auto operator->() -> T* { return &state_->value; }
    auto operator->() const -> const T* { return &state_->value; }
    auto operator*() -> T& { return state_->value; }
    auto operator*() const -> const T& { return state_->value; }

    void unlock() { if (lock_.owns_lock()) lock_.unlock(); }

private:
    std::shared_ptr<State> state_{};
    std::unique_lock<std::mutex> lock_{};
};

template <typename T>
class MutexT {
public:
    using Guard = MutexGuard<T>;
    using State = typename MutexGuard<T>::State;

    MutexT() : state_(std::make_shared<State>()) {}
    explicit MutexT(T initial) : state_(std::make_shared<State>(std::move(initial))) {}

    template <typename Fn>
    decltype(auto) with_lock(Fn&& fn) const {
        std::lock_guard<std::mutex> lk(state_->mtx);
        return fn(state_->value);
    }

    auto lock() const -> MutexGuard<T> {
        return MutexGuard<T>(state_, std::unique_lock<std::mutex>(state_->mtx));
    }

    auto try_lock() const -> std::optional<MutexGuard<T>> {
        std::unique_lock<std::mutex> lk(state_->mtx, std::try_to_lock);
        if (lk.owns_lock()) {
            return MutexGuard<T>(state_, std::move(lk));
        }
        return std::nullopt;
    }

    auto get() const -> T {
        std::lock_guard<std::mutex> lk(state_->mtx);
        return state_->value;
    }

    void set(T val) const {
        std::lock_guard<std::mutex> lk(state_->mtx);
        state_->value = std::move(val);
    }

private:
    std::shared_ptr<State> state_;
};

template <>
class MutexT<void> {
public:
    MutexT() noexcept : mu_(cfire_mutex_create()) {}
    ~MutexT() { if (mu_) cfire_mutex_release(mu_); }
    MutexT(const MutexT& o) noexcept : mu_(o.mu_) { if (mu_) cfire_mutex_retain(mu_); }
    auto operator=(const MutexT& o) noexcept -> MutexT& {
        if (this != &o) {
            if (o.mu_) cfire_mutex_retain(o.mu_);
            if (mu_) cfire_mutex_release(mu_);
            mu_ = o.mu_;
        }
        return *this;
    }
    MutexT(MutexT&& o) noexcept : mu_(std::exchange(o.mu_, nullptr)) {}
    auto operator=(MutexT&& o) noexcept -> MutexT& {
        if (this != &o) {
            if (mu_) cfire_mutex_release(mu_);
            mu_ = std::exchange(o.mu_, nullptr);
        }
        return *this;
    }

    void lock() const { cfire_mutex_lock(mu_); }
    void unlock() const { cfire_mutex_unlock(mu_); }
    [[nodiscard]] auto try_lock() const -> bool { return cfire_mutex_try_lock(mu_); }

    template <typename Fn>
    decltype(auto) with_lock(Fn&& fn) const {
        lock();
        auto guard = cfire::scope_exit([this] { unlock(); });
        return fn();
    }

private:
    cfire_mutex_t mu_ = nullptr;
};

class Mutex {
public:
    Mutex() noexcept : mu_(cfire_mutex_create()) {}
    ~Mutex() { if (mu_) cfire_mutex_release(mu_); }
    Mutex(const Mutex& o) noexcept : mu_(o.mu_) { if (mu_) cfire_mutex_retain(mu_); }
    auto operator=(const Mutex& o) noexcept -> Mutex& {
        if (this != &o) {
            if (o.mu_) cfire_mutex_retain(o.mu_);
            if (mu_) cfire_mutex_release(mu_);
            mu_ = o.mu_;
        }
        return *this;
    }
    Mutex(Mutex&& o) noexcept : mu_(std::exchange(o.mu_, nullptr)) {}
    auto operator=(Mutex&& o) noexcept -> Mutex& {
        if (this != &o) {
            if (mu_) cfire_mutex_release(mu_);
            mu_ = std::exchange(o.mu_, nullptr);
        }
        return *this;
    }

    void lock() const { cfire_mutex_lock(mu_); }
    void unlock() const { cfire_mutex_unlock(mu_); }
    [[nodiscard]] auto try_lock() const -> bool { return cfire_mutex_try_lock(mu_); }

    template <typename Fn>
    decltype(auto) with_lock(Fn&& fn) const {
        lock();
        auto guard = cfire::scope_exit([this] { unlock(); });
        return fn();
    }

private:
    cfire_mutex_t mu_ = nullptr;
};

template <typename T>
[[nodiscard]] inline auto make_mutex(T initial) -> MutexT<T> {
    return MutexT<T>(std::move(initial));
}

[[nodiscard]] inline auto new_mutex() -> Mutex {
    return Mutex{};
}

template <typename T = int64_t>
class Atomic {
public:
    Atomic() : val_(std::make_shared<std::atomic<T>>(T{})) {}
    explicit Atomic(T initial) : val_(std::make_shared<std::atomic<T>>(initial)) {}

    auto load() const -> T { return val_->load(); }
    void store(T v) const { val_->store(v); }
    auto add(T delta) const -> T { return val_->fetch_add(delta) + delta; }
    auto sub(T delta) const -> T { return val_->fetch_sub(delta) - delta; }
    auto fetch_add(T delta) const -> T { return val_->fetch_add(delta); }
    auto fetch_sub(T delta) const -> T { return val_->fetch_sub(delta); }
    auto cas(T expected, T desired) const -> bool {
        return val_->compare_exchange_strong(expected, desired);
    }

private:
    std::shared_ptr<std::atomic<T>> val_;
};

template <typename T = int64_t>
[[nodiscard]] inline auto make_atomic(T initial = T{}) -> Atomic<T> {
    return Atomic<T>(initial);
}

} // namespace cfire::sync
