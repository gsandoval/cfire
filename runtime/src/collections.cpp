// runtime/src/collections.cpp — C-ABI collection containers for core:collections (libcfire_collections.a)

#include "../abi/cfire_collections_abi.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <list>
#include <map>
#include <new>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

inline auto norm_size(size_t sz) noexcept -> size_t {
    return sz == 0 ? 1u : sz;
}

inline auto norm_align(size_t al) noexcept -> size_t {
    if (al < sizeof(void*)) al = sizeof(void*);
    return al;
}

inline auto col_alloc(size_t size, size_t align) noexcept -> void* {
    const size_t sz = norm_size(size);
    const size_t al = norm_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        return std::malloc(sz);
    }
    return ::operator new(sz, std::align_val_t(al), std::nothrow);
}

inline void col_free(void* ptr, size_t size, size_t align) noexcept {
    if (!ptr) return;
    (void)size;
    const size_t al = norm_align(align);
    if (al <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
        std::free(ptr);
    } else {
        ::operator delete(ptr, std::align_val_t(al));
    }
}

inline void retain_closure(cfire_closure_void& cl) noexcept {
    if (cl.ctx && cl.drop) {
#if defined(_MSC_VER)
        _InterlockedIncrement64(reinterpret_cast<volatile long long*>(cl.ctx));
#else
        __atomic_fetch_add(reinterpret_cast<uint64_t*>(cl.ctx), 1ULL, __ATOMIC_RELAXED);
#endif
    }
}

inline void release_closure(cfire_closure_void& cl) noexcept {
    if (cl.drop) {
        cl.drop(cl.ctx);
    }
    cl.fn = nullptr;
    cl.ctx = nullptr;
    cl.drop = nullptr;
}

class PredHandle {
public:
    PredHandle() = default;
    explicit PredHandle(cfire_col_pred p, bool take_ownership = true) noexcept : pred_(p) {
        if (!take_ownership) {
            retain_closure(pred_.cl);
        }
    }
    PredHandle(const PredHandle& o) noexcept : pred_(o.pred_) {
        retain_closure(pred_.cl);
    }
    PredHandle(PredHandle&& o) noexcept : pred_(o.pred_) {
        o.pred_ = cfire_col_pred{nullptr, {nullptr, nullptr, nullptr}};
    }
    auto operator=(const PredHandle& o) noexcept -> PredHandle& {
        if (this == &o) return *this;
        release_closure(pred_.cl);
        pred_ = o.pred_;
        retain_closure(pred_.cl);
        return *this;
    }
    auto operator=(PredHandle&& o) noexcept -> PredHandle& {
        if (this == &o) return *this;
        release_closure(pred_.cl);
        pred_ = o.pred_;
        o.pred_ = cfire_col_pred{nullptr, {nullptr, nullptr, nullptr}};
        return *this;
    }
    ~PredHandle() {
        release_closure(pred_.cl);
    }

    [[nodiscard]] auto has() const noexcept -> bool { return pred_.tramp != nullptr; }
    [[nodiscard]] auto raw() const noexcept -> const cfire_col_pred& { return pred_; }

    [[nodiscard]] auto call_hash(const void* elem) const -> uint64_t {
        if (!pred_.tramp) return 0u;
        auto fn = reinterpret_cast<cfire_col_hash_fn>(pred_.tramp);
        return fn(elem, reinterpret_cast<void*>(pred_.cl.fn), pred_.cl.ctx);
    }

    [[nodiscard]] auto call_eq(const void* a, const void* b) const -> bool {
        if (!pred_.tramp) return false;
        auto fn = reinterpret_cast<cfire_col_eq_fn>(pred_.tramp);
        return fn(a, b, reinterpret_cast<void*>(pred_.cl.fn), pred_.cl.ctx);
    }

    [[nodiscard]] auto call_less(const void* a, const void* b) const -> bool {
        if (!pred_.tramp) return false;
        auto fn = reinterpret_cast<cfire_col_less_fn>(pred_.tramp);
        return fn(a, b, reinterpret_cast<void*>(pred_.cl.fn), pred_.cl.ctx);
    }

private:
    cfire_col_pred pred_{nullptr, {nullptr, nullptr, nullptr}};
};

// Move-only type-erased element box with 24-byte inline SBO
class RawVal {
public:
    static constexpr size_t kSboBytes = 24u;

    RawVal() noexcept = default;

    RawVal(const RawVal&) = delete;
    auto operator=(const RawVal&) -> RawVal& = delete;

    RawVal(RawVal&& o) noexcept
        : ops_(o.ops_), heap_(o.heap_), active_(o.active_), is_heap_(o.is_heap_) {
        if (!is_heap_ && active_) {
            std::memcpy(sbo_, o.sbo_, norm_size(ops_.size));
        }
        o.heap_ = nullptr;
        o.active_ = false;
        o.is_heap_ = false;
    }

    auto operator=(RawVal&& o) noexcept -> RawVal& {
        if (this == &o) return *this;
        destroy();
        ops_ = o.ops_;
        heap_ = o.heap_;
        active_ = o.active_;
        is_heap_ = o.is_heap_;
        if (!is_heap_ && active_) {
            std::memcpy(sbo_, o.sbo_, norm_size(ops_.size));
        }
        o.heap_ = nullptr;
        o.active_ = false;
        o.is_heap_ = false;
        return *this;
    }

    ~RawVal() {
        destroy();
    }

    [[nodiscard]] static auto from_take(cfire_col_type_ops ops, void* src) -> RawVal {
        RawVal r;
        r.alloc_storage(ops);
        std::memcpy(r.data(), src, norm_size(ops.size));
        r.active_ = true;
        return r;
    }

    [[nodiscard]] static auto from_clone(cfire_col_type_ops ops, const void* src) -> RawVal {
        RawVal r;
        r.alloc_storage(ops);
        clone_bytes(ops, r.data(), src);
        r.active_ = true;
        return r;
    }

    [[nodiscard]] static auto from_default(cfire_col_type_ops ops) -> RawVal {
        RawVal r;
        r.alloc_storage(ops);
        default_bytes(ops, r.data());
        r.active_ = true;
        return r;
    }

    [[nodiscard]] auto clone() const -> RawVal {
        return from_clone(ops_, data());
    }

    void replace_take(void* src) {
        if (active_ && ops_.drop_fn) {
            ops_.drop_fn(data());
        }
        std::memcpy(data(), src, norm_size(ops_.size));
        active_ = true;
    }

    void move_out(void* dst) noexcept {
        if (!active_) return;
        std::memcpy(dst, data(), norm_size(ops_.size));
        if (is_heap_ && heap_) {
            col_free(heap_, ops_.size, ops_.align);
            heap_ = nullptr;
        }
        active_ = false;
        is_heap_ = false;
    }

    [[nodiscard]] auto data() noexcept -> void* {
        return is_heap_ ? heap_ : static_cast<void*>(sbo_);
    }
    [[nodiscard]] auto data() const noexcept -> const void* {
        return is_heap_ ? heap_ : static_cast<const void*>(sbo_);
    }

    static void clone_bytes(const cfire_col_type_ops& ops, void* dst, const void* src) {
        if (ops.clone_fn) {
            ops.clone_fn(dst, src);
        } else {
            std::memcpy(dst, src, norm_size(ops.size));
        }
    }

    static void default_bytes(const cfire_col_type_ops& ops, void* dst) {
        if (ops.default_fn) {
            ops.default_fn(dst);
        } else {
            std::memset(dst, 0, norm_size(ops.size));
        }
    }

private:
    void alloc_storage(cfire_col_type_ops ops) {
        ops_ = ops;
        const size_t sz = norm_size(ops.size);
        const size_t al = ops.align == 0 ? 1u : ops.align;
        if (sz <= kSboBytes && al <= alignof(std::max_align_t)) {
            is_heap_ = false;
            heap_ = nullptr;
        } else {
            is_heap_ = true;
            heap_ = col_alloc(sz, al);
        }
    }

    void destroy() noexcept {
        if (active_) {
            if (ops_.drop_fn) {
                ops_.drop_fn(data());
            }
            active_ = false;
        }
        if (is_heap_ && heap_) {
            col_free(heap_, ops_.size, ops_.align);
            heap_ = nullptr;
        }
        is_heap_ = false;
    }

    cfire_col_type_ops ops_{};
    alignas(std::max_align_t) unsigned char sbo_[kSboBytes]{};
    void* heap_ = nullptr;
    bool active_ = false;
    bool is_heap_ = false;
};

struct LookupKey {
    const void* ptr = nullptr;
};

inline auto to_ptr(const RawVal& r) noexcept -> const void* { return r.data(); }
inline auto to_ptr(const LookupKey& k) noexcept -> const void* { return k.ptr; }

struct DynHash {
    using is_transparent = void;
    PredHandle pred;

    template <typename K>
    [[nodiscard]] auto operator()(const K& k) const -> size_t {
        return static_cast<size_t>(pred.call_hash(to_ptr(k)));
    }
};

struct DynEq {
    using is_transparent = void;
    PredHandle pred;

    template <typename A, typename B>
    [[nodiscard]] auto operator()(const A& a, const B& b) const -> bool {
        return pred.call_eq(to_ptr(a), to_ptr(b));
    }
};

struct DynLess {
    using is_transparent = void;
    PredHandle pred;

    template <typename A, typename B>
    [[nodiscard]] auto operator()(const A& a, const B& b) const -> bool {
        return pred.call_less(to_ptr(a), to_ptr(b));
    }
};

[[nodiscard]] auto pack_owned_vec_from_vals(
    const cfire_col_type_ops& ops,
    const std::vector<const RawVal*>& items
) -> cfire_owned_vec {
    cfire_owned_vec out{nullptr, 0u, 0u};
    const size_t n = items.size();
    if (n == 0u) return out;
    const size_t sz = norm_size(ops.size);
    const size_t al = ops.align == 0 ? 1u : ops.align;
    void* buf = col_alloc(n * sz, al);
    if (!buf) return out;
    auto* bytes = static_cast<unsigned char*>(buf);
    for (size_t i = 0; i < n; ++i) {
        RawVal::clone_bytes(ops, bytes + i * sz, items[i]->data());
    }
    out.ptr = buf;
    out.len = n;
    out.cap = n;
    return out;
}

[[nodiscard]] auto pack_entries_vec(
    const cfire_col_type_ops& key_ops,
    const cfire_col_type_ops& val_ops,
    const std::vector<std::pair<const RawVal*, const RawVal*>>& entries,
    size_t entry_size,
    size_t entry_align,
    size_t key_off,
    size_t val_off
) -> cfire_owned_vec {
    cfire_owned_vec out{nullptr, 0u, 0u};
    const size_t n = entries.size();
    if (n == 0u || entry_size == 0u) return out;
    void* buf = col_alloc(n * entry_size, entry_align);
    if (!buf) return out;
    std::memset(buf, 0, n * entry_size);
    auto* bytes = static_cast<unsigned char*>(buf);
    for (size_t i = 0; i < n; ++i) {
        unsigned char* dst = bytes + i * entry_size;
        RawVal::clone_bytes(key_ops, dst + key_off, entries[i].first->data());
        RawVal::clone_bytes(val_ops, dst + val_off, entries[i].second->data());
    }
    out.ptr = buf;
    out.len = n;
    out.cap = n;
    return out;
}

} // namespace

// --- Opaque Struct Definitions ---

struct cfire_col_set {
    cfire_col_type_ops elem_ops;
    PredHandle hash_pred;
    PredHandle eq_pred;
    std::unordered_set<RawVal, DynHash, DynEq> set;

    cfire_col_set(cfire_col_type_ops eo, PredHandle hp, PredHandle ep)
        : elem_ops(eo),
          hash_pred(hp),
          eq_pred(ep),
          set(0, DynHash{hp}, DynEq{ep}) {}
};

struct cfire_col_map {
    cfire_col_type_ops key_ops;
    cfire_col_type_ops val_ops;
    PredHandle hash_pred;
    PredHandle eq_pred;
    std::unordered_map<RawVal, RawVal, DynHash, DynEq> map;

    cfire_col_map(cfire_col_type_ops ko, cfire_col_type_ops vo, PredHandle hp, PredHandle ep)
        : key_ops(ko),
          val_ops(vo),
          hash_pred(hp),
          eq_pred(ep),
          map(0, DynHash{hp}, DynEq{ep}) {}
};

struct cfire_col_sorted_set {
    struct DualNode {
        RawVal val;
        uint64_t seq = 0;
    };
    using ListT = std::list<DualNode>;
    using NodeIter = ListT::iterator;

    struct NodeHash {
        using is_transparent = void;
        PredHandle pred;
        auto operator()(const NodeIter& it) const -> size_t {
            return static_cast<size_t>(pred.call_hash(it->val.data()));
        }
        auto operator()(const LookupKey& k) const -> size_t {
            return static_cast<size_t>(pred.call_hash(k.ptr));
        }
    };
    struct NodeEq {
        using is_transparent = void;
        PredHandle pred;
        auto operator()(const NodeIter& a, const NodeIter& b) const -> bool {
            return pred.call_eq(a->val.data(), b->val.data());
        }
        auto operator()(const NodeIter& a, const LookupKey& b) const -> bool {
            return pred.call_eq(a->val.data(), b.ptr);
        }
        auto operator()(const LookupKey& a, const NodeIter& b) const -> bool {
            return pred.call_eq(a.ptr, b->val.data());
        }
    };
    struct NodeOrder {
        PredHandle pred;
        auto operator()(const NodeIter& a, const NodeIter& b) const -> bool {
            if (pred.call_less(a->val.data(), b->val.data())) return true;
            if (pred.call_less(b->val.data(), a->val.data())) return false;
            return a->seq < b->seq;
        }
    };

    cfire_col_type_ops elem_ops;
    PredHandle less_pred;
    bool dual_mode = false;
    PredHandle hash_pred;
    PredHandle eq_pred;
    std::set<RawVal, DynLess> fast;
    ListT dual_nodes;
    std::unordered_set<NodeIter, NodeHash, NodeEq> dual_uniq;
    std::set<NodeIter, NodeOrder> dual_ord;
    uint64_t next_seq = 0;

    cfire_col_sorted_set(cfire_col_type_ops eo, PredHandle lp, bool dm, PredHandle hp, PredHandle ep)
        : elem_ops(eo),
          less_pred(lp),
          dual_mode(dm),
          hash_pred(hp),
          eq_pred(ep),
          fast(DynLess{lp}),
          dual_uniq(0, NodeHash{hp}, NodeEq{ep}),
          dual_ord(NodeOrder{lp}) {}

    void insert_cloned_fast_or_dual(const RawVal& src) {
        insert_rv(src.clone());
    }

    auto insert_rv(RawVal rv) -> bool {
        if (!dual_mode) {
            return fast.insert(std::move(rv)).second;
        }
        LookupKey lk{rv.data()};
        if (dual_uniq.find(lk) != dual_uniq.end()) return false;
        auto nit = dual_nodes.emplace(dual_nodes.end(), DualNode{std::move(rv), next_seq++});
        dual_uniq.insert(nit);
        dual_ord.insert(nit);
        return true;
    }

    auto upsert_rv(RawVal rv) -> bool {
        if (!dual_mode) {
            LookupKey lk{rv.data()};
            auto it = fast.find(lk);
            if (it == fast.end()) {
                fast.insert(std::move(rv));
                return true;
            }
            fast.erase(it);
            fast.insert(std::move(rv));
            return false;
        }
        LookupKey lk{rv.data()};
        auto it = dual_uniq.find(lk);
        if (it != dual_uniq.end()) {
            NodeIter nit = *it;
            dual_ord.erase(nit);
            nit->val = std::move(rv);
            dual_ord.insert(nit);
            return false;
        }
        auto nit = dual_nodes.emplace(dual_nodes.end(), DualNode{std::move(rv), next_seq++});
        dual_uniq.insert(nit);
        dual_ord.insert(nit);
        return true;
    }

    [[nodiscard]] auto contains_ptr(const void* p) const -> bool {
        LookupKey lk{p};
        if (!dual_mode) return fast.find(lk) != fast.end();
        return dual_uniq.find(lk) != dual_uniq.end();
    }

    [[nodiscard]] auto length() const noexcept -> int64_t {
        return static_cast<int64_t>(dual_mode ? dual_nodes.size() : fast.size());
    }
};

struct cfire_col_sorted_map {
    struct DualNode {
        RawVal key;
        RawVal val;
        uint64_t seq = 0;
    };
    using ListT = std::list<DualNode>;
    using NodeIter = ListT::iterator;

    struct NodeHash {
        using is_transparent = void;
        PredHandle pred;
        auto operator()(const NodeIter& it) const -> size_t {
            return static_cast<size_t>(pred.call_hash(it->key.data()));
        }
        auto operator()(const LookupKey& k) const -> size_t {
            return static_cast<size_t>(pred.call_hash(k.ptr));
        }
    };
    struct NodeEq {
        using is_transparent = void;
        PredHandle pred;
        auto operator()(const NodeIter& a, const NodeIter& b) const -> bool {
            return pred.call_eq(a->key.data(), b->key.data());
        }
        auto operator()(const NodeIter& a, const LookupKey& b) const -> bool {
            return pred.call_eq(a->key.data(), b.ptr);
        }
        auto operator()(const LookupKey& a, const NodeIter& b) const -> bool {
            return pred.call_eq(a.ptr, b->key.data());
        }
    };
    struct NodeOrder {
        PredHandle pred;
        auto operator()(const NodeIter& a, const NodeIter& b) const -> bool {
            if (pred.call_less(a->key.data(), b->key.data())) return true;
            if (pred.call_less(b->key.data(), a->key.data())) return false;
            return a->seq < b->seq;
        }
    };

    cfire_col_type_ops key_ops;
    cfire_col_type_ops val_ops;
    PredHandle less_pred;
    bool dual_mode = false;
    PredHandle hash_pred;
    PredHandle eq_pred;
    std::map<RawVal, RawVal, DynLess> fast;
    ListT dual_nodes;
    std::unordered_set<NodeIter, NodeHash, NodeEq> dual_uniq;
    std::set<NodeIter, NodeOrder> dual_ord;
    uint64_t next_seq = 0;

    cfire_col_sorted_map(cfire_col_type_ops ko, cfire_col_type_ops vo, PredHandle lp, bool dm, PredHandle hp, PredHandle ep)
        : key_ops(ko),
          val_ops(vo),
          less_pred(lp),
          dual_mode(dm),
          hash_pred(hp),
          eq_pred(ep),
          fast(DynLess{lp}),
          dual_uniq(0, NodeHash{hp}, NodeEq{ep}),
          dual_ord(NodeOrder{lp}) {}

    [[nodiscard]] auto find_val_ptr(const void* key) -> RawVal* {
        LookupKey lk{key};
        if (!dual_mode) {
            auto it = fast.find(lk);
            return it == fast.end() ? nullptr : &it->second;
        }
        auto it = dual_uniq.find(lk);
        return it == dual_uniq.end() ? nullptr : &((*it)->val);
    }

    [[nodiscard]] auto length() const noexcept -> int64_t {
        return static_cast<int64_t>(dual_mode ? dual_nodes.size() : fast.size());
    }
};

struct cfire_col_pq {
    struct HeapCmp {
        PredHandle pred;
        bool is_min = false;
        auto operator()(const RawVal& a, const RawVal& b) const -> bool {
            return is_min ? pred.call_less(b.data(), a.data()) : pred.call_less(a.data(), b.data());
        }
    };

    cfire_col_type_ops elem_ops;
    PredHandle less_pred;
    bool is_min = false;
    std::vector<RawVal> heap;

    cfire_col_pq(cfire_col_type_ops eo, PredHandle lp, bool min_mode)
        : elem_ops(eo), less_pred(lp), is_min(min_mode) {}

    [[nodiscard]] auto cmp() const -> HeapCmp { return HeapCmp{less_pred, is_min}; }
};

struct cfire_col_deque {
    cfire_col_type_ops elem_ops;
    std::deque<RawVal> deq;

    explicit cfire_col_deque(cfire_col_type_ops eo) : elem_ops(eo) {}
};

struct cfire_col_iter {
    bool is_kv = false;
    size_t idx = 0;
    std::vector<RawVal> elems;
    std::vector<std::pair<RawVal, RawVal>> kvs;
};

// --- C-ABI Implementations ---

extern "C" {

// === Set ===
cfire_col_set_t cfire_col_set_new(cfire_col_type_ops elem_ops, cfire_col_pred hash_pred, cfire_col_pred eq_pred) {
    return new cfire_col_set(elem_ops, PredHandle(hash_pred, true), PredHandle(eq_pred, true));
}

cfire_col_set_t cfire_col_set_clone(cfire_col_set_t s) {
    if (!s) return nullptr;
    auto* out = new cfire_col_set(s->elem_ops, s->hash_pred, s->eq_pred);
    for (const auto& item : s->set) {
        out->set.insert(item.clone());
    }
    return out;
}

void cfire_col_set_free(cfire_col_set_t s) {
    delete s;
}

bool cfire_col_set_insert_take(cfire_col_set_t s, void* val) {
    if (!s || !val) return false;
    RawVal rv = RawVal::from_take(s->elem_ops, val);
    return s->set.insert(std::move(rv)).second;
}

bool cfire_col_set_upsert_take(cfire_col_set_t s, void* val) {
    if (!s || !val) return false;
    RawVal rv = RawVal::from_take(s->elem_ops, val);
    LookupKey lk{rv.data()};
    auto it = s->set.find(lk);
    if (it == s->set.end()) {
        s->set.insert(std::move(rv));
        return true;
    }
    s->set.erase(it);
    s->set.insert(std::move(rv));
    return false;
}

bool cfire_col_set_contains(cfire_col_set_t s, const void* val) {
    if (!s || !val) return false;
    return s->set.find(LookupKey{val}) != s->set.end();
}

bool cfire_col_set_remove(cfire_col_set_t s, const void* val) {
    if (!s || !val) return false;
    auto it = s->set.find(LookupKey{val});
    if (it == s->set.end()) return false;
    s->set.erase(it);
    return true;
}

int64_t cfire_col_set_length(cfire_col_set_t s) {
    return s ? static_cast<int64_t>(s->set.size()) : 0;
}

bool cfire_col_set_is_empty(cfire_col_set_t s) {
    return !s || s->set.empty();
}

void cfire_col_set_clear(cfire_col_set_t s) {
    if (s) s->set.clear();
}

void cfire_col_set_extend(cfire_col_set_t s, cfire_col_set_t other) {
    if (!s || !other || s == other) return;
    for (const auto& item : other->set) {
        s->set.insert(item.clone());
    }
}

cfire_col_set_t cfire_col_set_union(cfire_col_set_t a, cfire_col_set_t b) {
    if (!a) return cfire_col_set_clone(b);
    cfire_col_set_t out = cfire_col_set_clone(a);
    if (b) {
        for (const auto& item : b->set) {
            out->set.insert(item.clone());
        }
    }
    return out;
}

cfire_col_set_t cfire_col_set_intersection(cfire_col_set_t a, cfire_col_set_t b) {
    if (!a) return nullptr;
    auto* out = new cfire_col_set(a->elem_ops, a->hash_pred, a->eq_pred);
    if (!b) return out;
    for (const auto& item : a->set) {
        if (cfire_col_set_contains(b, item.data())) {
            out->set.insert(item.clone());
        }
    }
    return out;
}

cfire_col_set_t cfire_col_set_difference(cfire_col_set_t a, cfire_col_set_t b) {
    if (!a) return nullptr;
    if (!b) return cfire_col_set_clone(a);
    auto* out = new cfire_col_set(a->elem_ops, a->hash_pred, a->eq_pred);
    for (const auto& item : a->set) {
        if (!cfire_col_set_contains(b, item.data())) {
            out->set.insert(item.clone());
        }
    }
    return out;
}

cfire_col_set_t cfire_col_set_symmetric_difference(cfire_col_set_t a, cfire_col_set_t b) {
    if (!a) return cfire_col_set_clone(b);
    cfire_col_set_t out = cfire_col_set_difference(a, b);
    if (b) {
        for (const auto& item : b->set) {
            if (!cfire_col_set_contains(a, item.data())) {
                out->set.insert(item.clone());
            }
        }
    }
    return out;
}

bool cfire_col_set_is_subset(cfire_col_set_t a, cfire_col_set_t b) {
    if (!a || a->set.empty()) return true;
    if (!b) return false;
    for (const auto& item : a->set) {
        if (!cfire_col_set_contains(b, item.data())) return false;
    }
    return true;
}

bool cfire_col_set_is_superset(cfire_col_set_t a, cfire_col_set_t b) {
    return cfire_col_set_is_subset(b, a);
}

bool cfire_col_set_is_disjoint(cfire_col_set_t a, cfire_col_set_t b) {
    if (!a || !b) return true;
    if (a->set.size() <= b->set.size()) {
        for (const auto& item : a->set) {
            if (cfire_col_set_contains(b, item.data())) return false;
        }
    } else {
        for (const auto& item : b->set) {
            if (cfire_col_set_contains(a, item.data())) return false;
        }
    }
    return true;
}

cfire_owned_vec cfire_col_set_to_vec(cfire_col_set_t s) {
    if (!s || s->set.empty()) return cfire_owned_vec{nullptr, 0u, 0u};
    std::vector<const RawVal*> ptrs;
    ptrs.reserve(s->set.size());
    for (const auto& item : s->set) ptrs.push_back(&item);
    return pack_owned_vec_from_vals(s->elem_ops, ptrs);
}

cfire_col_iter_t cfire_col_set_iter_new(cfire_col_set_t s) {
    auto* it = new cfire_col_iter();
    it->is_kv = false;
    if (s) {
        it->elems.reserve(s->set.size());
        for (const auto& item : s->set) it->elems.push_back(item.clone());
    }
    return it;
}

// === Map ===
cfire_col_map_t cfire_col_map_new(
    cfire_col_type_ops key_ops,
    cfire_col_type_ops val_ops,
    cfire_col_pred hash_pred,
    cfire_col_pred eq_pred
) {
    return new cfire_col_map(key_ops, val_ops, PredHandle(hash_pred, true), PredHandle(eq_pred, true));
}

cfire_col_map_t cfire_col_map_clone(cfire_col_map_t m) {
    if (!m) return nullptr;
    auto* out = new cfire_col_map(m->key_ops, m->val_ops, m->hash_pred, m->eq_pred);
    for (const auto& kv : m->map) {
        out->map.emplace(kv.first.clone(), kv.second.clone());
    }
    return out;
}

void cfire_col_map_free(cfire_col_map_t m) {
    delete m;
}

const void* cfire_col_map_get_ptr(cfire_col_map_t m, const void* key) {
    if (!m || !key) return nullptr;
    auto it = m->map.find(LookupKey{key});
    return it == m->map.end() ? nullptr : it->second.data();
}

void* cfire_col_map_get_or_insert_mut(cfire_col_map_t m, const void* key) {
    if (!m || !key) return nullptr;
    if (auto it = m->map.find(LookupKey{key}); it != m->map.end()) {
        return it->second.data();
    }
    auto [it, _inserted] = m->map.emplace(
        RawVal::from_clone(m->key_ops, key),
        RawVal::from_default(m->val_ops));
    return it->second.data();
}

bool cfire_col_map_contains(cfire_col_map_t m, const void* key) {
    if (!m || !key) return false;
    return m->map.find(LookupKey{key}) != m->map.end();
}

bool cfire_col_map_get_clone(cfire_col_map_t m, const void* key, void* out_val) {
    const void* p = cfire_col_map_get_ptr(m, key);
    if (!p) return false;
    RawVal::clone_bytes(m->val_ops, out_val, p);
    return true;
}

bool cfire_col_map_insert_take(cfire_col_map_t m, void* key, void* val, void* out_prev) {
    if (!m || !key || !val) return false;
    RawVal k_rv = RawVal::from_take(m->key_ops, key);
    RawVal v_rv = RawVal::from_take(m->val_ops, val);
    auto it = m->map.find(LookupKey{k_rv.data()});
    if (it != m->map.end()) {
        if (out_prev) {
            it->second.move_out(out_prev);
        }
        it->second = std::move(v_rv);
        return true;
    }
    m->map.emplace(std::move(k_rv), std::move(v_rv));
    return false;
}

bool cfire_col_map_remove_take(cfire_col_map_t m, const void* key, void* out_prev) {
    if (!m || !key) return false;
    auto it = m->map.find(LookupKey{key});
    if (it == m->map.end()) return false;
    if (out_prev) {
        it->second.move_out(out_prev);
    }
    m->map.erase(it);
    return true;
}

cfire_owned_vec cfire_col_map_keys_vec(cfire_col_map_t m) {
    if (!m || m->map.empty()) return cfire_owned_vec{nullptr, 0u, 0u};
    std::vector<const RawVal*> ptrs;
    ptrs.reserve(m->map.size());
    for (const auto& kv : m->map) ptrs.push_back(&kv.first);
    return pack_owned_vec_from_vals(m->key_ops, ptrs);
}

cfire_owned_vec cfire_col_map_values_vec(cfire_col_map_t m) {
    if (!m || m->map.empty()) return cfire_owned_vec{nullptr, 0u, 0u};
    std::vector<const RawVal*> ptrs;
    ptrs.reserve(m->map.size());
    for (const auto& kv : m->map) ptrs.push_back(&kv.second);
    return pack_owned_vec_from_vals(m->val_ops, ptrs);
}

cfire_owned_vec cfire_col_map_entries_vec(
    cfire_col_map_t m,
    size_t entry_size,
    size_t entry_align,
    size_t key_off,
    size_t val_off
) {
    if (!m || m->map.empty()) return cfire_owned_vec{nullptr, 0u, 0u};
    std::vector<std::pair<const RawVal*, const RawVal*>> pairs;
    pairs.reserve(m->map.size());
    for (const auto& kv : m->map) pairs.emplace_back(&kv.first, &kv.second);
    return pack_entries_vec(m->key_ops, m->val_ops, pairs, entry_size, entry_align, key_off, val_off);
}

int64_t cfire_col_map_length(cfire_col_map_t m) {
    return m ? static_cast<int64_t>(m->map.size()) : 0;
}

bool cfire_col_map_is_empty(cfire_col_map_t m) {
    return !m || m->map.empty();
}

void cfire_col_map_clear(cfire_col_map_t m) {
    if (m) m->map.clear();
}

cfire_col_iter_t cfire_col_map_iter_new(cfire_col_map_t m) {
    auto* it = new cfire_col_iter();
    it->is_kv = true;
    if (m) {
        it->kvs.reserve(m->map.size());
        for (const auto& kv : m->map) {
            it->kvs.emplace_back(kv.first.clone(), kv.second.clone());
        }
    }
    return it;
}

// === SortedSet ===
cfire_col_sorted_set_t cfire_col_sorted_set_new(
    cfire_col_type_ops elem_ops,
    cfire_col_pred less_pred,
    bool has_unique,
    cfire_col_pred hash_pred,
    cfire_col_pred eq_pred
) {
    return new cfire_col_sorted_set(
        elem_ops,
        PredHandle(less_pred, true),
        has_unique,
        PredHandle(hash_pred, true),
        PredHandle(eq_pred, true));
}

cfire_col_sorted_set_t cfire_col_sorted_set_clone(cfire_col_sorted_set_t s) {
    if (!s) return nullptr;
    auto* out = new cfire_col_sorted_set(s->elem_ops, s->less_pred, s->dual_mode, s->hash_pred, s->eq_pred);
    if (!s->dual_mode) {
        for (const auto& item : s->fast) out->fast.insert(item.clone());
    } else {
        out->next_seq = s->next_seq;
        for (const auto& node : s->dual_nodes) {
            auto nit = out->dual_nodes.emplace(
                out->dual_nodes.end(),
                cfire_col_sorted_set::DualNode{node.val.clone(), node.seq});
            out->dual_uniq.insert(nit);
            out->dual_ord.insert(nit);
        }
    }
    return out;
}

void cfire_col_sorted_set_free(cfire_col_sorted_set_t s) {
    delete s;
}

bool cfire_col_sorted_set_insert_take(cfire_col_sorted_set_t s, void* val) {
    if (!s || !val) return false;
    return s->insert_rv(RawVal::from_take(s->elem_ops, val));
}

bool cfire_col_sorted_set_upsert_take(cfire_col_sorted_set_t s, void* val) {
    if (!s || !val) return false;
    return s->upsert_rv(RawVal::from_take(s->elem_ops, val));
}

bool cfire_col_sorted_set_contains(cfire_col_sorted_set_t s, const void* val) {
    return s && val && s->contains_ptr(val);
}

bool cfire_col_sorted_set_remove(cfire_col_sorted_set_t s, const void* val) {
    if (!s || !val) return false;
    LookupKey lk{val};
    if (!s->dual_mode) {
        auto it = s->fast.find(lk);
        if (it == s->fast.end()) return false;
        s->fast.erase(it);
        return true;
    }
    auto it = s->dual_uniq.find(lk);
    if (it == s->dual_uniq.end()) return false;
    auto nit = *it;
    s->dual_ord.erase(nit);
    s->dual_uniq.erase(it);
    s->dual_nodes.erase(nit);
    return true;
}

bool cfire_col_sorted_set_first_clone(cfire_col_sorted_set_t s, void* out) {
    if (!s || !out || s->length() == 0) return false;
    const void* src = s->dual_mode ? (*s->dual_ord.begin())->val.data() : s->fast.begin()->data();
    RawVal::clone_bytes(s->elem_ops, out, src);
    return true;
}

bool cfire_col_sorted_set_last_clone(cfire_col_sorted_set_t s, void* out) {
    if (!s || !out || s->length() == 0) return false;
    const void* src = s->dual_mode ? (*std::prev(s->dual_ord.end()))->val.data() : std::prev(s->fast.end())->data();
    RawVal::clone_bytes(s->elem_ops, out, src);
    return true;
}

int64_t cfire_col_sorted_set_length(cfire_col_sorted_set_t s) {
    return s ? s->length() : 0;
}

bool cfire_col_sorted_set_is_empty(cfire_col_sorted_set_t s) {
    return !s || s->length() == 0;
}

void cfire_col_sorted_set_clear(cfire_col_sorted_set_t s) {
    if (!s) return;
    if (!s->dual_mode) {
        s->fast.clear();
    } else {
        s->dual_ord.clear();
        s->dual_uniq.clear();
        s->dual_nodes.clear();
    }
}

void cfire_col_sorted_set_extend(cfire_col_sorted_set_t s, cfire_col_sorted_set_t other) {
    if (!s || !other || s == other) return;
    if (!other->dual_mode) {
        for (const auto& item : other->fast) s->insert_cloned_fast_or_dual(item);
    } else {
        for (const auto& nit : other->dual_ord) s->insert_cloned_fast_or_dual(nit->val);
    }
}

static auto make_empty_sorted_set_like(cfire_col_sorted_set_t a) -> cfire_col_sorted_set_t {
    return new cfire_col_sorted_set(a->elem_ops, a->less_pred, a->dual_mode, a->hash_pred, a->eq_pred);
}

cfire_col_sorted_set_t cfire_col_sorted_set_union(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b) {
    if (!a) return cfire_col_sorted_set_clone(b);
    cfire_col_sorted_set_t out = cfire_col_sorted_set_clone(a);
    cfire_col_sorted_set_extend(out, b);
    return out;
}

cfire_col_sorted_set_t cfire_col_sorted_set_intersection(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b) {
    if (!a) return nullptr;
    cfire_col_sorted_set_t out = make_empty_sorted_set_like(a);
    if (!b) return out;
    if (!a->dual_mode) {
        for (const auto& item : a->fast) {
            if (b->contains_ptr(item.data())) out->insert_cloned_fast_or_dual(item);
        }
    } else {
        for (const auto& nit : a->dual_ord) {
            if (b->contains_ptr(nit->val.data())) out->insert_cloned_fast_or_dual(nit->val);
        }
    }
    return out;
}

cfire_col_sorted_set_t cfire_col_sorted_set_difference(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b) {
    if (!a) return nullptr;
    if (!b) return cfire_col_sorted_set_clone(a);
    cfire_col_sorted_set_t out = make_empty_sorted_set_like(a);
    if (!a->dual_mode) {
        for (const auto& item : a->fast) {
            if (!b->contains_ptr(item.data())) out->insert_cloned_fast_or_dual(item);
        }
    } else {
        for (const auto& nit : a->dual_ord) {
            if (!b->contains_ptr(nit->val.data())) out->insert_cloned_fast_or_dual(nit->val);
        }
    }
    return out;
}

cfire_col_sorted_set_t cfire_col_sorted_set_symmetric_difference(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b) {
    if (!a) return cfire_col_sorted_set_clone(b);
    cfire_col_sorted_set_t out = cfire_col_sorted_set_difference(a, b);
    if (b) {
        if (!b->dual_mode) {
            for (const auto& item : b->fast) {
                if (!a->contains_ptr(item.data())) out->insert_cloned_fast_or_dual(item);
            }
        } else {
            for (const auto& nit : b->dual_ord) {
                if (!a->contains_ptr(nit->val.data())) out->insert_cloned_fast_or_dual(nit->val);
            }
        }
    }
    return out;
}

bool cfire_col_sorted_set_is_subset(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b) {
    if (!a || a->length() == 0) return true;
    if (!b) return false;
    if (!a->dual_mode) {
        for (const auto& item : a->fast) {
            if (!b->contains_ptr(item.data())) return false;
        }
    } else {
        for (const auto& nit : a->dual_ord) {
            if (!b->contains_ptr(nit->val.data())) return false;
        }
    }
    return true;
}

bool cfire_col_sorted_set_is_superset(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b) {
    return cfire_col_sorted_set_is_subset(b, a);
}

bool cfire_col_sorted_set_is_disjoint(cfire_col_sorted_set_t a, cfire_col_sorted_set_t b) {
    if (!a || !b) return true;
    if (a->length() <= b->length()) {
        if (!a->dual_mode) {
            for (const auto& item : a->fast) if (b->contains_ptr(item.data())) return false;
        } else {
            for (const auto& nit : a->dual_ord) if (b->contains_ptr(nit->val.data())) return false;
        }
    } else {
        if (!b->dual_mode) {
            for (const auto& item : b->fast) if (a->contains_ptr(item.data())) return false;
        } else {
            for (const auto& nit : b->dual_ord) if (a->contains_ptr(nit->val.data())) return false;
        }
    }
    return true;
}

cfire_owned_vec cfire_col_sorted_set_to_vec(cfire_col_sorted_set_t s) {
    if (!s || s->length() == 0) return cfire_owned_vec{nullptr, 0u, 0u};
    std::vector<const RawVal*> ptrs;
    ptrs.reserve(static_cast<size_t>(s->length()));
    if (!s->dual_mode) {
        for (const auto& item : s->fast) ptrs.push_back(&item);
    } else {
        for (const auto& nit : s->dual_ord) ptrs.push_back(&nit->val);
    }
    return pack_owned_vec_from_vals(s->elem_ops, ptrs);
}

cfire_col_iter_t cfire_col_sorted_set_iter_new(cfire_col_sorted_set_t s) {
    auto* it = new cfire_col_iter();
    it->is_kv = false;
    if (s) {
        it->elems.reserve(static_cast<size_t>(s->length()));
        if (!s->dual_mode) {
            for (const auto& item : s->fast) it->elems.push_back(item.clone());
        } else {
            for (const auto& nit : s->dual_ord) it->elems.push_back(nit->val.clone());
        }
    }
    return it;
}

// === SortedMap ===
cfire_col_sorted_map_t cfire_col_sorted_map_new(
    cfire_col_type_ops key_ops,
    cfire_col_type_ops val_ops,
    cfire_col_pred less_pred,
    bool has_unique,
    cfire_col_pred hash_pred,
    cfire_col_pred eq_pred
) {
    return new cfire_col_sorted_map(
        key_ops,
        val_ops,
        PredHandle(less_pred, true),
        has_unique,
        PredHandle(hash_pred, true),
        PredHandle(eq_pred, true));
}

cfire_col_sorted_map_t cfire_col_sorted_map_clone(cfire_col_sorted_map_t m) {
    if (!m) return nullptr;
    auto* out = new cfire_col_sorted_map(m->key_ops, m->val_ops, m->less_pred, m->dual_mode, m->hash_pred, m->eq_pred);
    if (!m->dual_mode) {
        for (const auto& kv : m->fast) out->fast.emplace(kv.first.clone(), kv.second.clone());
    } else {
        out->next_seq = m->next_seq;
        for (const auto& node : m->dual_nodes) {
            auto nit = out->dual_nodes.emplace(
                out->dual_nodes.end(),
                cfire_col_sorted_map::DualNode{node.key.clone(), node.val.clone(), node.seq});
            out->dual_uniq.insert(nit);
            out->dual_ord.insert(nit);
        }
    }
    return out;
}

void cfire_col_sorted_map_free(cfire_col_sorted_map_t m) {
    delete m;
}

const void* cfire_col_sorted_map_get_ptr(cfire_col_sorted_map_t m, const void* key) {
    if (!m || !key) return nullptr;
    RawVal* vp = m->find_val_ptr(key);
    return vp ? vp->data() : nullptr;
}

void* cfire_col_sorted_map_get_or_insert_mut(cfire_col_sorted_map_t m, const void* key) {
    if (!m || !key) return nullptr;
    if (RawVal* existing = m->find_val_ptr(key)) {
        return existing->data();
    }
    RawVal k_rv = RawVal::from_clone(m->key_ops, key);
    RawVal v_rv = RawVal::from_default(m->val_ops);
    if (!m->dual_mode) {
        auto [it, _ins] = m->fast.emplace(std::move(k_rv), std::move(v_rv));
        return it->second.data();
    }
    auto nit = m->dual_nodes.emplace(
        m->dual_nodes.end(),
        cfire_col_sorted_map::DualNode{std::move(k_rv), std::move(v_rv), m->next_seq++});
    m->dual_uniq.insert(nit);
    m->dual_ord.insert(nit);
    return nit->val.data();
}

bool cfire_col_sorted_map_contains(cfire_col_sorted_map_t m, const void* key) {
    return cfire_col_sorted_map_get_ptr(m, key) != nullptr;
}

bool cfire_col_sorted_map_get_clone(cfire_col_sorted_map_t m, const void* key, void* out_val) {
    const void* p = cfire_col_sorted_map_get_ptr(m, key);
    if (!p) return false;
    RawVal::clone_bytes(m->val_ops, out_val, p);
    return true;
}

bool cfire_col_sorted_map_insert_take(cfire_col_sorted_map_t m, void* key, void* val, void* out_prev) {
    if (!m || !key || !val) return false;
    RawVal k_rv = RawVal::from_take(m->key_ops, key);
    RawVal v_rv = RawVal::from_take(m->val_ops, val);
    if (RawVal* existing = m->find_val_ptr(k_rv.data())) {
        if (out_prev) {
            existing->move_out(out_prev);
        }
        *existing = std::move(v_rv);
        return true;
    }
    if (!m->dual_mode) {
        m->fast.emplace(std::move(k_rv), std::move(v_rv));
    } else {
        auto nit = m->dual_nodes.emplace(
            m->dual_nodes.end(),
            cfire_col_sorted_map::DualNode{std::move(k_rv), std::move(v_rv), m->next_seq++});
        m->dual_uniq.insert(nit);
        m->dual_ord.insert(nit);
    }
    return false;
}

bool cfire_col_sorted_map_remove_take(cfire_col_sorted_map_t m, const void* key, void* out_prev) {
    if (!m || !key) return false;
    LookupKey lk{key};
    if (!m->dual_mode) {
        auto it = m->fast.find(lk);
        if (it == m->fast.end()) return false;
        if (out_prev) it->second.move_out(out_prev);
        m->fast.erase(it);
        return true;
    }
    auto it = m->dual_uniq.find(lk);
    if (it == m->dual_uniq.end()) return false;
    auto nit = *it;
    if (out_prev) nit->val.move_out(out_prev);
    m->dual_ord.erase(nit);
    m->dual_uniq.erase(it);
    m->dual_nodes.erase(nit);
    return true;
}

bool cfire_col_sorted_map_first_entry_clone(
    cfire_col_sorted_map_t m,
    void* out_entry,
    size_t entry_size,
    size_t key_off,
    size_t val_off
) {
    if (!m || !out_entry || m->length() == 0) return false;
    const RawVal* kp = m->dual_mode ? &(*m->dual_ord.begin())->key : &m->fast.begin()->first;
    const RawVal* vp = m->dual_mode ? &(*m->dual_ord.begin())->val : &m->fast.begin()->second;
    std::memset(out_entry, 0, entry_size);
    auto* dst = static_cast<unsigned char*>(out_entry);
    RawVal::clone_bytes(m->key_ops, dst + key_off, kp->data());
    RawVal::clone_bytes(m->val_ops, dst + val_off, vp->data());
    return true;
}

bool cfire_col_sorted_map_last_entry_clone(
    cfire_col_sorted_map_t m,
    void* out_entry,
    size_t entry_size,
    size_t key_off,
    size_t val_off
) {
    if (!m || !out_entry || m->length() == 0) return false;
    const RawVal* kp = m->dual_mode ? &(*std::prev(m->dual_ord.end()))->key : &std::prev(m->fast.end())->first;
    const RawVal* vp = m->dual_mode ? &(*std::prev(m->dual_ord.end()))->val : &std::prev(m->fast.end())->second;
    std::memset(out_entry, 0, entry_size);
    auto* dst = static_cast<unsigned char*>(out_entry);
    RawVal::clone_bytes(m->key_ops, dst + key_off, kp->data());
    RawVal::clone_bytes(m->val_ops, dst + val_off, vp->data());
    return true;
}

cfire_owned_vec cfire_col_sorted_map_keys_vec(cfire_col_sorted_map_t m) {
    if (!m || m->length() == 0) return cfire_owned_vec{nullptr, 0u, 0u};
    std::vector<const RawVal*> ptrs;
    ptrs.reserve(static_cast<size_t>(m->length()));
    if (!m->dual_mode) {
        for (const auto& kv : m->fast) ptrs.push_back(&kv.first);
    } else {
        for (const auto& nit : m->dual_ord) ptrs.push_back(&nit->key);
    }
    return pack_owned_vec_from_vals(m->key_ops, ptrs);
}

cfire_owned_vec cfire_col_sorted_map_values_vec(cfire_col_sorted_map_t m) {
    if (!m || m->length() == 0) return cfire_owned_vec{nullptr, 0u, 0u};
    std::vector<const RawVal*> ptrs;
    ptrs.reserve(static_cast<size_t>(m->length()));
    if (!m->dual_mode) {
        for (const auto& kv : m->fast) ptrs.push_back(&kv.second);
    } else {
        for (const auto& nit : m->dual_ord) ptrs.push_back(&nit->val);
    }
    return pack_owned_vec_from_vals(m->val_ops, ptrs);
}

cfire_owned_vec cfire_col_sorted_map_entries_vec(
    cfire_col_sorted_map_t m,
    size_t entry_size,
    size_t entry_align,
    size_t key_off,
    size_t val_off
) {
    if (!m || m->length() == 0) return cfire_owned_vec{nullptr, 0u, 0u};
    std::vector<std::pair<const RawVal*, const RawVal*>> pairs;
    pairs.reserve(static_cast<size_t>(m->length()));
    if (!m->dual_mode) {
        for (const auto& kv : m->fast) pairs.emplace_back(&kv.first, &kv.second);
    } else {
        for (const auto& nit : m->dual_ord) pairs.emplace_back(&nit->key, &nit->val);
    }
    return pack_entries_vec(m->key_ops, m->val_ops, pairs, entry_size, entry_align, key_off, val_off);
}

int64_t cfire_col_sorted_map_length(cfire_col_sorted_map_t m) {
    return m ? m->length() : 0;
}

bool cfire_col_sorted_map_is_empty(cfire_col_sorted_map_t m) {
    return !m || m->length() == 0;
}

void cfire_col_sorted_map_clear(cfire_col_sorted_map_t m) {
    if (!m) return;
    if (!m->dual_mode) {
        m->fast.clear();
    } else {
        m->dual_ord.clear();
        m->dual_uniq.clear();
        m->dual_nodes.clear();
    }
}

cfire_col_iter_t cfire_col_sorted_map_iter_new(cfire_col_sorted_map_t m) {
    auto* it = new cfire_col_iter();
    it->is_kv = true;
    if (m) {
        it->kvs.reserve(static_cast<size_t>(m->length()));
        if (!m->dual_mode) {
            for (const auto& kv : m->fast) it->kvs.emplace_back(kv.first.clone(), kv.second.clone());
        } else {
            for (const auto& nit : m->dual_ord) it->kvs.emplace_back(nit->key.clone(), nit->val.clone());
        }
    }
    return it;
}

// === PriorityQueue / MinQueue ===
cfire_col_pq_t cfire_col_pq_new(cfire_col_type_ops elem_ops, cfire_col_pred less_pred, bool is_min) {
    return new cfire_col_pq(elem_ops, PredHandle(less_pred, true), is_min);
}

cfire_col_pq_t cfire_col_pq_clone(cfire_col_pq_t q) {
    if (!q) return nullptr;
    auto* out = new cfire_col_pq(q->elem_ops, q->less_pred, q->is_min);
    out->heap.reserve(q->heap.size());
    for (const auto& item : q->heap) out->heap.push_back(item.clone());
    return out;
}

void cfire_col_pq_free(cfire_col_pq_t q) {
    delete q;
}

void cfire_col_pq_push_take(cfire_col_pq_t q, void* val) {
    if (!q || !val) return;
    q->heap.push_back(RawVal::from_take(q->elem_ops, val));
    std::push_heap(q->heap.begin(), q->heap.end(), q->cmp());
}

bool cfire_col_pq_peek_clone(cfire_col_pq_t q, void* out) {
    if (!q || !out || q->heap.empty()) return false;
    RawVal::clone_bytes(q->elem_ops, out, q->heap.front().data());
    return true;
}

bool cfire_col_pq_pop_take(cfire_col_pq_t q, void* out) {
    if (!q || !out || q->heap.empty()) return false;
    std::pop_heap(q->heap.begin(), q->heap.end(), q->cmp());
    q->heap.back().move_out(out);
    q->heap.pop_back();
    return true;
}

int64_t cfire_col_pq_length(cfire_col_pq_t q) {
    return q ? static_cast<int64_t>(q->heap.size()) : 0;
}

bool cfire_col_pq_is_empty(cfire_col_pq_t q) {
    return !q || q->heap.empty();
}

void cfire_col_pq_clear(cfire_col_pq_t q) {
    if (q) q->heap.clear();
}

cfire_owned_vec cfire_col_pq_to_sorted_vec(cfire_col_pq_t q) {
    cfire_owned_vec out{nullptr, 0u, 0u};
    if (!q || q->heap.empty()) return out;
    cfire_col_pq_t tmp = cfire_col_pq_clone(q);
    const size_t n = tmp->heap.size();
    const size_t sz = norm_size(tmp->elem_ops.size);
    const size_t al = tmp->elem_ops.align == 0 ? 1u : tmp->elem_ops.align;
    void* buf = col_alloc(n * sz, al);
    if (!buf) {
        delete tmp;
        return out;
    }
    auto* bytes = static_cast<unsigned char*>(buf);
    auto cmp = tmp->cmp();
    for (size_t i = 0; i < n; ++i) {
        std::pop_heap(tmp->heap.begin(), tmp->heap.end(), cmp);
        tmp->heap.back().move_out(bytes + i * sz);
        tmp->heap.pop_back();
    }
    delete tmp;
    out.ptr = buf;
    out.len = n;
    out.cap = n;
    return out;
}

// === Deque ===
cfire_col_deque_t cfire_col_deque_new(cfire_col_type_ops elem_ops) {
    return new cfire_col_deque(elem_ops);
}

cfire_col_deque_t cfire_col_deque_clone(cfire_col_deque_t d) {
    if (!d) return nullptr;
    auto* out = new cfire_col_deque(d->elem_ops);
    for (const auto& item : d->deq) out->deq.push_back(item.clone());
    return out;
}

void cfire_col_deque_free(cfire_col_deque_t d) {
    delete d;
}

void cfire_col_deque_push_back_take(cfire_col_deque_t d, void* val) {
    if (!d || !val) return;
    d->deq.push_back(RawVal::from_take(d->elem_ops, val));
}

void cfire_col_deque_push_front_take(cfire_col_deque_t d, void* val) {
    if (!d || !val) return;
    d->deq.push_front(RawVal::from_take(d->elem_ops, val));
}

bool cfire_col_deque_pop_back_take(cfire_col_deque_t d, void* out) {
    if (!d || !out || d->deq.empty()) return false;
    d->deq.back().move_out(out);
    d->deq.pop_back();
    return true;
}

bool cfire_col_deque_pop_front_take(cfire_col_deque_t d, void* out) {
    if (!d || !out || d->deq.empty()) return false;
    d->deq.front().move_out(out);
    d->deq.pop_front();
    return true;
}

bool cfire_col_deque_front_clone(cfire_col_deque_t d, void* out) {
    if (!d || !out || d->deq.empty()) return false;
    RawVal::clone_bytes(d->elem_ops, out, d->deq.front().data());
    return true;
}

bool cfire_col_deque_back_clone(cfire_col_deque_t d, void* out) {
    if (!d || !out || d->deq.empty()) return false;
    RawVal::clone_bytes(d->elem_ops, out, d->deq.back().data());
    return true;
}

bool cfire_col_deque_get_clone(cfire_col_deque_t d, int64_t idx, void* out) {
    if (!d || !out || idx < 0 || static_cast<size_t>(idx) >= d->deq.size()) return false;
    RawVal::clone_bytes(d->elem_ops, out, d->deq[static_cast<size_t>(idx)].data());
    return true;
}

const void* cfire_col_deque_at_ptr(cfire_col_deque_t d, size_t idx) {
    if (!d || idx >= d->deq.size()) return nullptr;
    return d->deq[idx].data();
}

int64_t cfire_col_deque_length(cfire_col_deque_t d) {
    return d ? static_cast<int64_t>(d->deq.size()) : 0;
}

bool cfire_col_deque_is_empty(cfire_col_deque_t d) {
    return !d || d->deq.empty();
}

void cfire_col_deque_clear(cfire_col_deque_t d) {
    if (d) d->deq.clear();
}

// === Iterator ===
bool cfire_col_iter_next_elem(cfire_col_iter_t it, const void** out_elem) {
    if (!it || it->is_kv || it->idx >= it->elems.size()) return false;
    if (out_elem) *out_elem = it->elems[it->idx].data();
    ++it->idx;
    return true;
}

bool cfire_col_iter_next_kv(cfire_col_iter_t it, const void** out_key, const void** out_val) {
    if (!it || !it->is_kv || it->idx >= it->kvs.size()) return false;
    if (out_key) *out_key = it->kvs[it->idx].first.data();
    if (out_val) *out_val = it->kvs[it->idx].second.data();
    ++it->idx;
    return true;
}

void cfire_col_iter_free(cfire_col_iter_t it) {
    delete it;
}

// ---------------------------------------------------------------------------
// Phase 8 Wave 8B-2d: Pointer-and-scalar LLVM ABI wrappers (`cfire_ll_col_*`)
// ---------------------------------------------------------------------------

cfire_col_set_t cfire_ll_col_set_new(
    const cfire_col_type_ops* elem_ops,
    const cfire_col_pred* hash_pred,
    const cfire_col_pred* eq_pred
) {
    cfire_col_pred z{ nullptr, { nullptr, nullptr, nullptr } };
    return cfire_col_set_new(*elem_ops, hash_pred ? *hash_pred : z, eq_pred ? *eq_pred : z);
}

cfire_col_map_t cfire_ll_col_map_new(
    const cfire_col_type_ops* key_ops,
    const cfire_col_type_ops* val_ops,
    const cfire_col_pred* hash_pred,
    const cfire_col_pred* eq_pred
) {
    cfire_col_pred z{ nullptr, { nullptr, nullptr, nullptr } };
    return cfire_col_map_new(*key_ops, *val_ops, hash_pred ? *hash_pred : z, eq_pred ? *eq_pred : z);
}

cfire_col_sorted_set_t cfire_ll_col_sorted_set_new(
    const cfire_col_type_ops* elem_ops,
    const cfire_col_pred* less_pred,
    int8_t has_unique,
    const cfire_col_pred* hash_pred,
    const cfire_col_pred* eq_pred
) {
    cfire_col_pred z{ nullptr, { nullptr, nullptr, nullptr } };
    return cfire_col_sorted_set_new(
        *elem_ops, less_pred ? *less_pred : z, has_unique != 0,
        hash_pred ? *hash_pred : z, eq_pred ? *eq_pred : z);
}

cfire_col_sorted_map_t cfire_ll_col_sorted_map_new(
    const cfire_col_type_ops* key_ops,
    const cfire_col_type_ops* val_ops,
    const cfire_col_pred* less_pred,
    int8_t has_unique,
    const cfire_col_pred* hash_pred,
    const cfire_col_pred* eq_pred
) {
    cfire_col_pred z{ nullptr, { nullptr, nullptr, nullptr } };
    return cfire_col_sorted_map_new(
        *key_ops, *val_ops, less_pred ? *less_pred : z, has_unique != 0,
        hash_pred ? *hash_pred : z, eq_pred ? *eq_pred : z);
}

cfire_col_pq_t cfire_ll_col_pq_new(
    const cfire_col_type_ops* elem_ops,
    const cfire_col_pred* less_pred,
    int8_t is_min
) {
    cfire_col_pred z{ nullptr, { nullptr, nullptr, nullptr } };
    return cfire_col_pq_new(*elem_ops, less_pred ? *less_pred : z, is_min != 0);
}

cfire_col_deque_t cfire_ll_col_deque_new(const cfire_col_type_ops* elem_ops) {
    return cfire_col_deque_new(*elem_ops);
}

void cfire_ll_col_set_to_vec(cfire_col_set_t s, cfire_owned_vec* out) {
    if (out) *out = cfire_col_set_to_vec(s);
}

void cfire_ll_col_sorted_set_to_vec(cfire_col_sorted_set_t s, cfire_owned_vec* out) {
    if (out) *out = cfire_col_sorted_set_to_vec(s);
}

void cfire_ll_col_map_keys_vec(cfire_col_map_t m, cfire_owned_vec* out) {
    if (out) *out = cfire_col_map_keys_vec(m);
}

void cfire_ll_col_map_values_vec(cfire_col_map_t m, cfire_owned_vec* out) {
    if (out) *out = cfire_col_map_values_vec(m);
}

void cfire_ll_col_map_entries_vec(cfire_col_map_t m, size_t esz, size_t eal, size_t koff, size_t voff, cfire_owned_vec* out) {
    if (out) *out = cfire_col_map_entries_vec(m, esz, eal, koff, voff);
}

void cfire_ll_col_sorted_map_keys_vec(cfire_col_sorted_map_t m, cfire_owned_vec* out) {
    if (out) *out = cfire_col_sorted_map_keys_vec(m);
}

void cfire_ll_col_sorted_map_values_vec(cfire_col_sorted_map_t m, cfire_owned_vec* out) {
    if (out) *out = cfire_col_sorted_map_values_vec(m);
}

void cfire_ll_col_sorted_map_entries_vec(cfire_col_sorted_map_t m, size_t esz, size_t eal, size_t koff, size_t voff, cfire_owned_vec* out) {
    if (out) *out = cfire_col_sorted_map_entries_vec(m, esz, eal, koff, voff);
}

void cfire_ll_col_pq_to_sorted_vec(cfire_col_pq_t q, cfire_owned_vec* out) {
    if (out) *out = cfire_col_pq_to_sorted_vec(q);
}

} // extern "C"
