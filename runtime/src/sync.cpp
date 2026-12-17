// runtime/src/sync.cpp — core:sync C-ABI Implementation (libcfire_sync.a)

#include "../abi/cfire_sync_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

struct ContextImpl {
    std::atomic<bool> cancelled{false};
    std::string reason{"cancelled"};
    mutable std::mutex mu{};
    mutable std::condition_variable cv{};
    std::uint64_t next_cb_id{1};
    std::vector<std::pair<std::uint64_t, cfire_closure_void>> callbacks{};
    std::thread timer_thread{};
    std::weak_ptr<ContextImpl> parent{};
    std::uint64_t parent_cb_id{0};

    static void free_cb(cfire_closure_void& cl) noexcept {
        if (cl.drop) {
            cl.drop(cl.ctx);
        }
        cl.fn = nullptr;
        cl.ctx = nullptr;
        cl.drop = nullptr;
    }

    static void invoke_and_free_cb(cfire_closure_void& cl) noexcept {
        auto fn = cl.fn;
        void* ctx = cl.ctx;
        auto drop = cl.drop;
        cl.fn = nullptr;
        cl.ctx = nullptr;
        cl.drop = nullptr;
        if (fn) fn(ctx);
        if (drop) drop(ctx);
    }

    void detach_from_parent() {
        std::shared_ptr<ContextImpl> p;
        std::uint64_t id = 0;
        {
            std::lock_guard<std::mutex> lk(mu);
            p = parent.lock();
            id = std::exchange(parent_cb_id, 0);
            parent.reset();
        }
        if (!p || id == 0) return;
        std::vector<cfire_closure_void> removed;
        {
            std::lock_guard<std::mutex> lk(p->mu);
            auto& cbs = p->callbacks;
            for (auto it = cbs.begin(); it != cbs.end();) {
                if (it->first == id) {
                    removed.push_back(it->second);
                    it = cbs.erase(it);
                } else {
                    ++it;
                }
            }
        }
        for (auto& cl : removed) {
            free_cb(cl);
        }
    }

    ~ContextImpl() {
        std::vector<cfire_closure_void> leftover;
        {
            std::lock_guard<std::mutex> lk(mu);
            cancelled.store(true, std::memory_order_relaxed);
            for (auto& kv : callbacks) {
                leftover.push_back(kv.second);
            }
            callbacks.clear();
        }
        cv.notify_all();
        if (timer_thread.joinable()) {
            if (timer_thread.get_id() == std::this_thread::get_id()) {
                timer_thread.detach();
            } else {
                timer_thread.join();
            }
        }
        detach_from_parent();
        for (auto& cl : leftover) {
            free_cb(cl);
        }
    }
};

struct CtxHandle {
    std::atomic<std::size_t> refs{1};
    std::shared_ptr<ContextImpl> impl;
};

struct CtxWeakHandle {
    std::weak_ptr<ContextImpl> weak;
};

struct MutexImpl {
    std::atomic<std::size_t> refs{1};
    std::mutex mu{};
};

void cancel_state_impl(const std::shared_ptr<ContextImpl>& st, std::string_view reason) {
    if (!st) return;
    std::vector<std::pair<std::uint64_t, cfire_closure_void>> to_run;
    {
        std::lock_guard<std::mutex> lk(st->mu);
        if (st->cancelled.exchange(true, std::memory_order_relaxed)) return;
        if (!reason.empty()) st->reason = std::string(reason);
        to_run = std::move(st->callbacks);
    }
    st->cv.notify_all();
    st->detach_from_parent();
    for (auto& [id, cb] : to_run) {
        (void)id;
        ContextImpl::invoke_and_free_cb(cb);
    }
}

struct ParentCancelClosureState {
    std::weak_ptr<ContextImpl> weak_child;
    std::weak_ptr<ContextImpl> weak_parent;
};

void parent_cancel_fn(void* userdata) {
    auto* st = static_cast<ParentCancelClosureState*>(userdata);
    if (!st) return;
    auto c = st->weak_child.lock();
    if (!c) return;
    std::string reason = "cancelled";
    if (auto p = st->weak_parent.lock()) {
        std::lock_guard<std::mutex> lk(p->mu);
        reason = p->reason;
    }
    cancel_state_impl(c, reason);
}

void parent_cancel_drop(void* userdata) {
    delete static_cast<ParentCancelClosureState*>(userdata);
}

uint64_t register_cancel_cb_impl(const std::shared_ptr<ContextImpl>& st, cfire_closure_void cb) {
    if (!st || !cb.fn) {
        ContextImpl::free_cb(cb);
        return 0;
    }
    {
        std::lock_guard<std::mutex> lk(st->mu);
        if (!st->cancelled.load(std::memory_order_relaxed)) {
            std::uint64_t id = st->next_cb_id++;
            st->callbacks.emplace_back(id, cb);
            return id;
        }
    }
    // Already cancelled: run outside the lock, since callbacks may query this context.
    ContextImpl::invoke_and_free_cb(cb);
    return 0;
}

std::shared_ptr<ContextImpl> create_with_cancel_impl(const std::shared_ptr<ContextImpl>& parent) {
    auto child_state = std::make_shared<ContextImpl>();
    if (!parent) {
        return child_state;
    }
    auto* closure_state = new ParentCancelClosureState{child_state, parent};
    cfire_closure_void cl{parent_cancel_fn, closure_state, parent_cancel_drop};
    std::uint64_t cb_id = register_cancel_cb_impl(parent, cl);
    if (cb_id != 0) {
        std::lock_guard<std::mutex> lk(child_state->mu);
        child_state->parent = parent;
        child_state->parent_cb_id = cb_id;
    }
    return child_state;
}

} // namespace

extern "C" {

cfire_ctx_t cfire_ctx_create(void) {
    return reinterpret_cast<cfire_ctx_t>(new CtxHandle{1, std::make_shared<ContextImpl>()});
}

void cfire_ctx_retain(cfire_ctx_t ctx) {
    if (!ctx) return;
    reinterpret_cast<CtxHandle*>(ctx)->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_ctx_release(cfire_ctx_t ctx) {
    if (!ctx) return;
    auto* h = reinterpret_cast<CtxHandle*>(ctx);
    if (h->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete h;
    }
}

bool cfire_ctx_is_cancelled(cfire_ctx_t ctx) {
    if (!ctx) return false;
    auto* h = reinterpret_cast<CtxHandle*>(ctx);
    return h->impl && h->impl->cancelled.load(std::memory_order_relaxed);
}

cfire_owned_str cfire_ctx_reason(cfire_ctx_t ctx) {
    if (!ctx) return cfire_owned_str{nullptr, 0, 0};
    auto* h = reinterpret_cast<CtxHandle*>(ctx);
    if (!h->impl) return cfire_owned_str{nullptr, 0, 0};
    std::string r;
    {
        std::lock_guard<std::mutex> lk(h->impl->mu);
        r = h->impl->reason;
    }
    return cfire_owned_str_copy(r.data(), r.size());
}

uint64_t cfire_ctx_on_cancel(cfire_ctx_t ctx, cfire_closure_void cb) {
    if (!ctx) {
        ContextImpl::free_cb(cb);
        return 0;
    }
    return register_cancel_cb_impl(reinterpret_cast<CtxHandle*>(ctx)->impl, cb);
}

void cfire_ctx_remove_cancel_cb(cfire_ctx_t ctx, uint64_t cb_id) {
    if (!ctx || cb_id == 0) return;
    auto st = reinterpret_cast<CtxHandle*>(ctx)->impl;
    if (!st) return;
    std::vector<cfire_closure_void> removed;
    {
        std::lock_guard<std::mutex> lk(st->mu);
        auto& cbs = st->callbacks;
        for (auto it = cbs.begin(); it != cbs.end();) {
            if (it->first == cb_id) {
                removed.push_back(it->second);
                it = cbs.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& cl : removed) {
        ContextImpl::free_cb(cl);
    }
}

void cfire_ctx_wait(cfire_ctx_t ctx) {
    if (!ctx) return;
    auto st = reinterpret_cast<CtxHandle*>(ctx)->impl;
    if (!st) return;
    std::unique_lock<std::mutex> lk(st->mu);
    st->cv.wait(lk, [&] { return st->cancelled.load(std::memory_order_relaxed); });
}

bool cfire_ctx_wait_timeout(cfire_ctx_t ctx, int64_t ms) {
    if (!ctx) return false;
    auto st = reinterpret_cast<CtxHandle*>(ctx)->impl;
    if (!st) return false;
    std::unique_lock<std::mutex> lk(st->mu);
    return st->cv.wait_for(lk, std::chrono::milliseconds(ms), [&] {
        return st->cancelled.load(std::memory_order_relaxed);
    });
}

cfire_ctx_t cfire_ctx_with_cancel(cfire_ctx_t parent) {
    std::shared_ptr<ContextImpl> p_impl =
        parent ? reinterpret_cast<CtxHandle*>(parent)->impl : nullptr;
    auto child = create_with_cancel_impl(p_impl);
    return reinterpret_cast<cfire_ctx_t>(new CtxHandle{1, std::move(child)});
}

cfire_ctx_t cfire_ctx_with_timeout(cfire_ctx_t parent, int64_t ms) {
    std::shared_ptr<ContextImpl> p_impl =
        parent ? reinterpret_cast<CtxHandle*>(parent)->impl : nullptr;
    auto child = create_with_cancel_impl(p_impl);
    if (ms <= 0) {
        cancel_state_impl(child, "deadline exceeded");
        return reinterpret_cast<cfire_ctx_t>(new CtxHandle{1, std::move(child)});
    }
    std::thread timer([child, ms] {
        std::unique_lock<std::mutex> lk(child->mu);
        if (child->cv.wait_for(lk, std::chrono::milliseconds(ms), [&] {
                return child->cancelled.load(std::memory_order_relaxed);
            })) {
            return;
        }
        std::vector<std::pair<std::uint64_t, cfire_closure_void>> to_run;
        child->cancelled.store(true, std::memory_order_relaxed);
        child->reason = "deadline exceeded";
        to_run = std::move(child->callbacks);
        lk.unlock();
        child->cv.notify_all();
        child->detach_from_parent();
        for (auto& [id, cb] : to_run) {
            (void)id;
            ContextImpl::invoke_and_free_cb(cb);
        }
    });
    {
        std::lock_guard<std::mutex> lk(child->mu);
        child->timer_thread = std::move(timer);
    }
    return reinterpret_cast<cfire_ctx_t>(new CtxHandle{1, std::move(child)});
}

void cfire_ctx_cancel(cfire_ctx_t ctx, cfire_str_view reason) {
    if (!ctx) return;
    auto st = reinterpret_cast<CtxHandle*>(ctx)->impl;
    cancel_state_impl(st, cfire::abi::to_sv(reason));
}

cfire_ctx_weak_t cfire_ctx_downgrade(cfire_ctx_t ctx) {
    if (!ctx) return reinterpret_cast<cfire_ctx_weak_t>(new CtxWeakHandle{});
    auto* h = reinterpret_cast<CtxHandle*>(ctx);
    return reinterpret_cast<cfire_ctx_weak_t>(new CtxWeakHandle{h->impl});
}

bool cfire_ctx_weak_expired(cfire_ctx_weak_t weak) {
    if (!weak) return true;
    return reinterpret_cast<CtxWeakHandle*>(weak)->weak.expired();
}

void cfire_ctx_weak_release(cfire_ctx_weak_t weak) {
    delete reinterpret_cast<CtxWeakHandle*>(weak);
}

size_t cfire_ctx_pending_callback_count(cfire_ctx_t ctx) {
    if (!ctx) return 0;
    auto st = reinterpret_cast<CtxHandle*>(ctx)->impl;
    if (!st) return 0;
    std::lock_guard<std::mutex> lk(st->mu);
    return st->callbacks.size();
}

cfire_mutex_t cfire_mutex_create(void) {
    return reinterpret_cast<cfire_mutex_t>(new MutexImpl{});
}

void cfire_mutex_retain(cfire_mutex_t mu) {
    if (!mu) return;
    reinterpret_cast<MutexImpl*>(mu)->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_mutex_release(cfire_mutex_t mu) {
    if (!mu) return;
    auto* m = reinterpret_cast<MutexImpl*>(mu);
    if (m->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete m;
    }
}

void cfire_mutex_lock(cfire_mutex_t mu) {
    if (mu) reinterpret_cast<MutexImpl*>(mu)->mu.lock();
}

void cfire_mutex_unlock(cfire_mutex_t mu) {
    if (mu) reinterpret_cast<MutexImpl*>(mu)->mu.unlock();
}

bool cfire_mutex_try_lock(cfire_mutex_t mu) {
    if (!mu) return false;
    return reinterpret_cast<MutexImpl*>(mu)->mu.try_lock();
}

} // extern "C"
