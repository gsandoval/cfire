// runtime/src/sync.cpp — core:sync C-ABI Implementation (libcfire_sync.a)

#include "../abi/cfire_sync_abi.h"
#include "../abi/cfire_abi_cpp.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#include <queue>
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

inline std::size_t sync_norm_align(std::size_t a) noexcept {
    if (a < sizeof(void*)) a = sizeof(void*);
    if ((a & (a - 1)) != 0) {
        std::size_t p = 1;
        while (p < a) p <<= 1;
        a = p;
    }
    return a;
}

inline void* sync_alloc_bytes(std::size_t size, std::size_t align) {
    const std::size_t sz = size == 0 ? 1 : size;
    const std::size_t al = sync_norm_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        return std::malloc(sz);
    }
    return ::operator new(sz, std::align_val_t(al));
}

inline void sync_free_bytes(void* p, std::size_t align) noexcept {
    if (!p) return;
    const std::size_t al = sync_norm_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        std::free(p);
    } else {
        ::operator delete(p, std::align_val_t(al));
    }
}

struct MutexBoxImpl {
    std::atomic<std::size_t> refs{1};
    std::mutex mu{};
    void* data{nullptr};
    std::size_t elem_size{0};
    std::size_t elem_align{sizeof(void*)};
    cfire_sync_drop_fn elem_drop{nullptr};

    MutexBoxImpl(const void* init_val, std::size_t sz, std::size_t al, cfire_sync_drop_fn drop)
        : elem_size(sz), elem_align(sync_norm_align(al)), elem_drop(drop) {
        const std::size_t alloc_sz = sz == 0 ? 1 : sz;
        data = sync_alloc_bytes(alloc_sz, elem_align);
        if (init_val && sz > 0) {
            std::memcpy(data, init_val, sz);
        } else {
            std::memset(data, 0, alloc_sz);
        }
    }

    ~MutexBoxImpl() {
        if (data) {
            if (elem_drop && elem_size > 0) {
                elem_drop(data);
            }
            sync_free_bytes(data, elem_align);
            data = nullptr;
        }
    }
};

struct ChanImpl {
    std::mutex mu{};
    std::condition_variable not_empty_cv{};
    std::condition_variable not_full_cv{};
    std::deque<void*> queue{};
    std::size_t capacity{0};
    std::size_t elem_size{0};
    std::size_t elem_align{sizeof(void*)};
    cfire_sync_drop_fn elem_drop{nullptr};
    bool closed{false};

    ChanImpl(std::size_t cap, std::size_t sz, std::size_t al, cfire_sync_drop_fn drop)
        : capacity(cap), elem_size(sz), elem_align(sync_norm_align(al)), elem_drop(drop) {}

    ~ChanImpl() {
        while (!queue.empty()) {
            void* slot = queue.front();
            queue.pop_front();
            if (slot) {
                if (elem_drop && elem_size > 0) elem_drop(slot);
                sync_free_bytes(slot, elem_align);
            }
        }
    }
};

struct ChanHandle {
    std::atomic<std::size_t> refs{1};
    std::shared_ptr<ChanImpl> impl;
};

struct ChanCancelState {
    std::weak_ptr<ChanImpl> weak;
};

void chan_cancel_notify_fn(void* userdata) {
    auto* st = static_cast<ChanCancelState*>(userdata);
    if (!st) return;
    if (auto impl = st->weak.lock()) {
        {
            std::lock_guard<std::mutex> lk(impl->mu);
        }
        impl->not_empty_cv.notify_all();
    }
}

void chan_cancel_notify_drop(void* userdata) {
    delete static_cast<ChanCancelState*>(userdata);
}

struct AtomicImpl {
    std::atomic<std::size_t> refs{1};
    std::atomic<std::uint64_t> val{0};
    std::uint64_t mask{UINT64_MAX};

    AtomicImpl(std::uint64_t init, std::uint8_t width_bytes) {
        switch (width_bytes) {
            case 1: mask = 0xFFULL; break;
            case 2: mask = 0xFFFFULL; break;
            case 4: mask = 0xFFFFFFFFULL; break;
            default: mask = UINT64_MAX; break;
        }
        val.store(init & mask, std::memory_order_relaxed);
    }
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

class ContextTimerScheduler {
    struct TimerEntry {
        std::chrono::steady_clock::time_point deadline;
        std::uint64_t seq;
        std::weak_ptr<ContextImpl> weak_ctx;
    };

    struct TimerEntryGreater {
        bool operator()(const TimerEntry& a, const TimerEntry& b) const noexcept {
            return a.deadline > b.deadline || (a.deadline == b.deadline && a.seq > b.seq);
        }
    };

    std::mutex mu_{};
    std::condition_variable cv_{};
    std::priority_queue<TimerEntry, std::vector<TimerEntry>, TimerEntryGreater> heap_{};
    bool stop_{false};
    std::uint64_t next_seq_{1};
    std::size_t prune_threshold_{256};
    std::thread worker_{};

    void run() {
        std::unique_lock<std::mutex> lk(mu_);
        for (;;) {
            if (stop_) return;
            if (heap_.empty()) {
                cv_.wait(lk, [this] { return stop_ || !heap_.empty(); });
                continue;
            }
            const auto next_deadline = heap_.top().deadline;
            const auto now = std::chrono::steady_clock::now();
            if (next_deadline > now) {
                cv_.wait_until(lk, next_deadline);
                continue;
            }
            std::vector<std::shared_ptr<ContextImpl>> due;
            while (!heap_.empty() && heap_.top().deadline <= now) {
                auto entry = heap_.top();
                heap_.pop();
                if (auto ctx = entry.weak_ctx.lock()) {
                    due.push_back(std::move(ctx));
                }
            }
            lk.unlock();
            for (auto& ctx : due) {
                cancel_state_impl(ctx, "deadline exceeded");
            }
            lk.lock();
        }
    }

public:
    void schedule(std::chrono::steady_clock::time_point deadline, std::weak_ptr<ContextImpl> weak_ctx) {
        std::lock_guard<std::mutex> lk(mu_);
        if (stop_) return;
        if (!worker_.joinable()) {
            worker_ = std::thread([this] { run(); });
        }
        if (heap_.size() >= prune_threshold_) {
            std::vector<TimerEntry> live;
            live.reserve(heap_.size());
            while (!heap_.empty()) {
                auto entry = heap_.top();
                heap_.pop();
                if (!entry.weak_ctx.expired()) {
                    live.push_back(std::move(entry));
                }
            }
            heap_ = std::priority_queue<TimerEntry, std::vector<TimerEntry>, TimerEntryGreater>(
                TimerEntryGreater{}, std::move(live));
            prune_threshold_ = std::max<std::size_t>(256, heap_.size() * 2);
        }
        const bool earliest = heap_.empty() || deadline < heap_.top().deadline;
        heap_.push(TimerEntry{deadline, next_seq_++, std::move(weak_ctx)});
        if (earliest) {
            cv_.notify_one();
        }
    }

    ~ContextTimerScheduler() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
    }
};

ContextTimerScheduler& context_timer_scheduler() {
    static ContextTimerScheduler sched;
    return sched;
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

extern "C" uint64_t cfire_ll_ctx_on_cancel(cfire_ctx_t ctx, const cfire_closure_void* cb) {
    if (!cb) return 0;
    return cfire_ctx_on_cancel(ctx, *cb);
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
    if (!child->cancelled.load(std::memory_order_relaxed)) {
        context_timer_scheduler().schedule(
            std::chrono::steady_clock::now() + std::chrono::milliseconds(ms),
            child);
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

cfire_mutex_box_t cfire_mutex_box_create(
    const void* init_val,
    size_t elem_size,
    size_t elem_align,
    cfire_sync_drop_fn elem_drop
) {
    return reinterpret_cast<cfire_mutex_box_t>(
        new MutexBoxImpl(init_val, elem_size, elem_align, elem_drop));
}

void cfire_mutex_box_retain(cfire_mutex_box_t box) {
    if (!box) return;
    reinterpret_cast<MutexBoxImpl*>(box)->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_mutex_box_release(cfire_mutex_box_t box) {
    if (!box) return;
    auto* b = reinterpret_cast<MutexBoxImpl*>(box);
    if (b->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete b;
    }
}

void* cfire_mutex_box_lock(cfire_mutex_box_t box) {
    if (!box) return nullptr;
    auto* b = reinterpret_cast<MutexBoxImpl*>(box);
    b->mu.lock();
    return b->data;
}

void* cfire_mutex_box_try_lock(cfire_mutex_box_t box) {
    if (!box) return nullptr;
    auto* b = reinterpret_cast<MutexBoxImpl*>(box);
    if (!b->mu.try_lock()) return nullptr;
    return b->data;
}

void cfire_mutex_box_unlock(cfire_mutex_box_t box) {
    if (!box) return;
    reinterpret_cast<MutexBoxImpl*>(box)->mu.unlock();
}

void* cfire_mutex_box_data(cfire_mutex_box_t box) {
    if (!box) return nullptr;
    return reinterpret_cast<MutexBoxImpl*>(box)->data;
}

cfire_chan_t cfire_chan_create(
    size_t capacity,
    size_t elem_size,
    size_t elem_align,
    cfire_sync_drop_fn elem_drop
) {
    return reinterpret_cast<cfire_chan_t>(
        new ChanHandle{1, std::make_shared<ChanImpl>(capacity, elem_size, elem_align, elem_drop)});
}

void cfire_chan_retain(cfire_chan_t ch) {
    if (!ch) return;
    reinterpret_cast<ChanHandle*>(ch)->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_chan_release(cfire_chan_t ch) {
    if (!ch) return;
    auto* h = reinterpret_cast<ChanHandle*>(ch);
    if (h->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete h;
    }
}

bool cfire_chan_send(cfire_chan_t ch, void* elem_in) {
    if (!ch) return false;
    auto st = reinterpret_cast<ChanHandle*>(ch)->impl;
    if (!st) return false;
    std::unique_lock<std::mutex> lk(st->mu);
    if (st->capacity > 0) {
        st->not_full_cv.wait(lk, [&] {
            return st->queue.size() < st->capacity || st->closed;
        });
    }
    if (st->closed) {
        lk.unlock();
        if (elem_in && st->elem_drop && st->elem_size > 0) {
            st->elem_drop(elem_in);
        }
        return false;
    }
    const std::size_t sz = st->elem_size == 0 ? 1 : st->elem_size;
    void* slot = sync_alloc_bytes(sz, st->elem_align);
    if (elem_in && st->elem_size > 0) {
        std::memcpy(slot, elem_in, st->elem_size);
    } else {
        std::memset(slot, 0, sz);
    }
    st->queue.push_back(slot);
    st->not_empty_cv.notify_one();
    return true;
}

bool cfire_chan_recv(cfire_chan_t ch, void* elem_out) {
    if (!ch) return false;
    auto st = reinterpret_cast<ChanHandle*>(ch)->impl;
    if (!st) return false;
    std::unique_lock<std::mutex> lk(st->mu);
    st->not_empty_cv.wait(lk, [&] {
        return !st->queue.empty() || st->closed;
    });
    if (st->queue.empty()) return false;
    void* slot = st->queue.front();
    st->queue.pop_front();
    if (elem_out && slot && st->elem_size > 0) {
        std::memcpy(elem_out, slot, st->elem_size);
    }
    sync_free_bytes(slot, st->elem_align);
    st->not_full_cv.notify_one();
    return true;
}

bool cfire_chan_try_recv(cfire_chan_t ch, void* elem_out) {
    if (!ch) return false;
    auto st = reinterpret_cast<ChanHandle*>(ch)->impl;
    if (!st) return false;
    std::unique_lock<std::mutex> lk(st->mu);
    if (st->queue.empty()) return false;
    void* slot = st->queue.front();
    st->queue.pop_front();
    if (elem_out && slot && st->elem_size > 0) {
        std::memcpy(elem_out, slot, st->elem_size);
    }
    sync_free_bytes(slot, st->elem_align);
    st->not_full_cv.notify_one();
    return true;
}

bool cfire_chan_recv_timeout(cfire_chan_t ch, int64_t timeout_ms, void* elem_out) {
    if (!ch) return false;
    auto st = reinterpret_cast<ChanHandle*>(ch)->impl;
    if (!st) return false;
    std::unique_lock<std::mutex> lk(st->mu);
    if (!st->not_empty_cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), [&] {
            return !st->queue.empty() || st->closed;
        })) {
        return false;
    }
    if (st->queue.empty()) return false;
    void* slot = st->queue.front();
    st->queue.pop_front();
    if (elem_out && slot && st->elem_size > 0) {
        std::memcpy(elem_out, slot, st->elem_size);
    }
    sync_free_bytes(slot, st->elem_align);
    st->not_full_cv.notify_one();
    return true;
}

cfire_status_t cfire_chan_recv_ctx(
    cfire_chan_t ch,
    cfire_ctx_t ctx,
    void* elem_out,
    cfire_error* err_out
) {
    if (err_out) *err_out = cfire_error{};
    if (!ch) {
        if (err_out) *err_out = cfire_error_make(1, cfire::abi::view("channel closed"));
        return 1;
    }
    auto st = reinterpret_cast<ChanHandle*>(ch)->impl;
    if (!st) {
        if (err_out) *err_out = cfire_error_make(1, cfire::abi::view("channel closed"));
        return 1;
    }
    auto make_cancel_err = [&]() {
        if (!err_out) return;
        cfire_owned_str rs = cfire_ctx_reason(ctx);
        std::string msg = "context cancelled: ";
        if (rs.ptr && rs.len > 0) {
            msg.append(rs.ptr, rs.len);
        } else {
            msg += "cancelled";
        }
        cfire_owned_str_free(&rs);
        *err_out = cfire_error_make(1, cfire::abi::view(msg));
    };
    std::unique_lock<std::mutex> lk(st->mu);
    if (cfire_ctx_is_cancelled(ctx)) {
        make_cancel_err();
        return 1;
    }
    auto* cb_state = new ChanCancelState{st};
    cfire_closure_void cl{chan_cancel_notify_fn, cb_state, chan_cancel_notify_drop};
    std::uint64_t cb_id = cfire_ctx_on_cancel(ctx, cl);
    struct CbRemover {
        cfire_ctx_t c;
        std::uint64_t id;
        ~CbRemover() { cfire_ctx_remove_cancel_cb(c, id); }
    } guard{ctx, cb_id};

    st->not_empty_cv.wait(lk, [&] {
        return !st->queue.empty() || st->closed || cfire_ctx_is_cancelled(ctx);
    });
    if (cfire_ctx_is_cancelled(ctx)) {
        make_cancel_err();
        return 1;
    }
    if (st->queue.empty()) {
        if (err_out) *err_out = cfire_error_make(1, cfire::abi::view("channel closed"));
        return 1;
    }
    void* slot = st->queue.front();
    st->queue.pop_front();
    if (elem_out && slot && st->elem_size > 0) {
        std::memcpy(elem_out, slot, st->elem_size);
    }
    sync_free_bytes(slot, st->elem_align);
    st->not_full_cv.notify_one();
    return CFIRE_OK;
}

int64_t cfire_chan_length(cfire_chan_t ch) {
    if (!ch) return 0;
    auto st = reinterpret_cast<ChanHandle*>(ch)->impl;
    if (!st) return 0;
    std::lock_guard<std::mutex> lk(st->mu);
    return static_cast<int64_t>(st->queue.size());
}

void cfire_chan_close(cfire_chan_t ch) {
    if (!ch) return;
    auto st = reinterpret_cast<ChanHandle*>(ch)->impl;
    if (!st) return;
    std::lock_guard<std::mutex> lk(st->mu);
    st->closed = true;
    st->not_empty_cv.notify_all();
    st->not_full_cv.notify_all();
}

cfire_atomic_t cfire_atomic_create(uint64_t init, uint8_t width_bytes) {
    return reinterpret_cast<cfire_atomic_t>(new AtomicImpl(init, width_bytes));
}

void cfire_atomic_retain(cfire_atomic_t a) {
    if (!a) return;
    reinterpret_cast<AtomicImpl*>(a)->refs.fetch_add(1, std::memory_order_relaxed);
}

void cfire_atomic_release(cfire_atomic_t a) {
    if (!a) return;
    auto* p = reinterpret_cast<AtomicImpl*>(a);
    if (p->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        delete p;
    }
}

uint64_t cfire_atomic_load(cfire_atomic_t a) {
    if (!a) return 0;
    auto* p = reinterpret_cast<AtomicImpl*>(a);
    return p->val.load(std::memory_order_seq_cst) & p->mask;
}

void cfire_atomic_store(cfire_atomic_t a, uint64_t v) {
    if (!a) return;
    auto* p = reinterpret_cast<AtomicImpl*>(a);
    p->val.store(v & p->mask, std::memory_order_seq_cst);
}

uint64_t cfire_atomic_fetch_add(cfire_atomic_t a, uint64_t delta) {
    if (!a) return 0;
    auto* p = reinterpret_cast<AtomicImpl*>(a);
    if (p->mask == UINT64_MAX) {
        return p->val.fetch_add(delta, std::memory_order_seq_cst);
    }
    std::uint64_t cur = p->val.load(std::memory_order_relaxed);
    while (true) {
        std::uint64_t next = (cur + delta) & p->mask;
        if (p->val.compare_exchange_weak(cur, next, std::memory_order_seq_cst, std::memory_order_relaxed)) {
            return cur & p->mask;
        }
    }
}

uint64_t cfire_atomic_add(cfire_atomic_t a, uint64_t delta) {
    if (!a) return 0;
    auto* p = reinterpret_cast<AtomicImpl*>(a);
    return (cfire_atomic_fetch_add(a, delta) + delta) & p->mask;
}

uint64_t cfire_atomic_fetch_sub(cfire_atomic_t a, uint64_t delta) {
    if (!a) return 0;
    auto* p = reinterpret_cast<AtomicImpl*>(a);
    if (p->mask == UINT64_MAX) {
        return p->val.fetch_sub(delta, std::memory_order_seq_cst);
    }
    std::uint64_t cur = p->val.load(std::memory_order_relaxed);
    while (true) {
        std::uint64_t next = (cur - delta) & p->mask;
        if (p->val.compare_exchange_weak(cur, next, std::memory_order_seq_cst, std::memory_order_relaxed)) {
            return cur & p->mask;
        }
    }
}

uint64_t cfire_atomic_sub(cfire_atomic_t a, uint64_t delta) {
    if (!a) return 0;
    auto* p = reinterpret_cast<AtomicImpl*>(a);
    return (cfire_atomic_fetch_sub(a, delta) - delta) & p->mask;
}

bool cfire_atomic_cas(cfire_atomic_t a, uint64_t expected, uint64_t desired) {
    if (!a) return false;
    auto* p = reinterpret_cast<AtomicImpl*>(a);
    std::uint64_t exp_m = expected & p->mask;
    std::uint64_t des_m = desired & p->mask;
    return p->val.compare_exchange_strong(exp_m, des_m, std::memory_order_seq_cst, std::memory_order_seq_cst);
}

} // extern "C"
