#pragma once
#include "../cfire_prelude.hpp"

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cfire::collections {

namespace detail {

template <typename T>
concept Hashable = requires(const T& v) {
    { cfire::detail::KeyHash<T>{}(v) } -> std::convertible_to<std::size_t>;
};

template <typename T>
concept EqComparable = requires(const T& a, const T& b) {
    { a == b } -> std::convertible_to<bool>;
};

template <typename T>
concept LessComparable = requires(const T& a, const T& b) {
    { a < b } -> std::convertible_to<bool>;
};

template <typename T>
using ErasedHash = std::function<std::size_t(const T&)>;

template <typename T>
using ErasedEq = std::function<bool(const T&, const T&)>;

template <typename T>
using ErasedLess = std::function<bool(const T&, const T&)>;

template <typename T>
struct SafeHash {
    using is_transparent = void;
    ErasedHash<T> fn{};

    [[nodiscard]] auto operator()(const T& v) const -> std::size_t {
        if (fn) return fn(v);
        if constexpr (Hashable<T>) {
            return cfire::detail::KeyHash<T>{}(v);
        } else {
            cfire::panic("collections: key type is not hashable; pass 'hash:' and 'eq:' or 'unique_by:'", "", 0);
        }
    }

    template <typename U>
        requires(!std::same_as<std::decay_t<U>, T> && std::same_as<T, std::string> && std::convertible_to<U, std::string_view>)
    [[nodiscard]] auto operator()(const U& v) const -> std::size_t {
        if (fn) return fn(std::string(std::string_view(v)));
        return std::hash<std::string_view>{}(std::string_view(v));
    }
};

template <typename T>
struct SafeEq {
    using is_transparent = void;
    ErasedEq<T> fn{};

    [[nodiscard]] auto operator()(const T& a, const T& b) const -> bool {
        if (fn) return fn(a, b);
        if constexpr (EqComparable<T>) {
            return static_cast<bool>(a == b);
        } else {
            cfire::panic("collections: key type is not equatable; pass 'eq:' or 'unique_by:'", "", 0);
        }
    }

    template <typename A, typename B>
        requires((!std::same_as<std::decay_t<A>, T> || !std::same_as<std::decay_t<B>, T>) &&
                 std::same_as<T, std::string> &&
                 std::convertible_to<A, std::string_view> &&
                 std::convertible_to<B, std::string_view>)
    [[nodiscard]] auto operator()(const A& a, const B& b) const -> bool {
        if (fn) {
            if constexpr (std::same_as<std::decay_t<A>, T> && std::same_as<std::decay_t<B>, T>) {
                return fn(a, b);
            } else if constexpr (std::same_as<std::decay_t<A>, T>) {
                return fn(a, std::string(std::string_view(b)));
            } else if constexpr (std::same_as<std::decay_t<B>, T>) {
                return fn(std::string(std::string_view(a)), b);
            } else {
                return fn(std::string(std::string_view(a)), std::string(std::string_view(b)));
            }
        }
        return std::string_view(a) == std::string_view(b);
    }
};

template <typename T>
struct SafeLess {
    using is_transparent = void;
    ErasedLess<T> fn{};

    [[nodiscard]] auto operator()(const T& a, const T& b) const -> bool {
        if (fn) return fn(a, b);
        if constexpr (LessComparable<T>) {
            return static_cast<bool>(a < b);
        } else {
            cfire::panic("collections: key type is not ordered; pass 'less:' or 'by:'", "", 0);
        }
    }

    template <typename A, typename B>
        requires((!std::same_as<std::decay_t<A>, T> || !std::same_as<std::decay_t<B>, T>) &&
                 std::same_as<T, std::string> &&
                 std::convertible_to<A, std::string_view> &&
                 std::convertible_to<B, std::string_view>)
    [[nodiscard]] auto operator()(const A& a, const B& b) const -> bool {
        if (fn) {
            if constexpr (std::same_as<std::decay_t<A>, T>) {
                return fn(a, std::string(std::string_view(b)));
            } else if constexpr (std::same_as<std::decay_t<B>, T>) {
                return fn(std::string(std::string_view(a)), b);
            } else {
                return fn(std::string(std::string_view(a)), std::string(std::string_view(b)));
            }
        }
        return std::string_view(a) < std::string_view(b);
    }
};

template <typename T, bool Invert = false>
struct SafeHeapLess {
    SafeLess<T> less{};

    [[nodiscard]] auto operator()(const T& a, const T& b) const -> bool {
        if constexpr (Invert) {
            return less(b, a);
        } else {
            return less(a, b);
        }
    }
};

template <typename Key>
struct ContainerOpts {
    ErasedLess<Key> less{};
    ErasedHash<Key> hash{};
    ErasedEq<Key> eq{};
    bool has_unique = false;
    bool has_explicit_hash = false;
};

} // namespace detail

template <typename Fn> struct OptLess { Fn fn; };
template <typename Fn> struct OptBy { Fn fn; };
template <typename Fn> struct OptUniqueBy { Fn fn; };
template <typename Fn> struct OptEq { Fn fn; };
template <typename Fn> struct OptHash { Fn fn; };

template <typename Fn> [[nodiscard]] inline auto opt_less(Fn fn) { return OptLess<std::decay_t<Fn>>{std::move(fn)}; }
template <typename Fn> [[nodiscard]] inline auto opt_by(Fn fn) { return OptBy<std::decay_t<Fn>>{std::move(fn)}; }
template <typename Fn> [[nodiscard]] inline auto opt_unique_by(Fn fn) { return OptUniqueBy<std::decay_t<Fn>>{std::move(fn)}; }
template <typename Fn> [[nodiscard]] inline auto opt_eq(Fn fn) { return OptEq<std::decay_t<Fn>>{std::move(fn)}; }
template <typename Fn> [[nodiscard]] inline auto opt_hash(Fn fn) { return OptHash<std::decay_t<Fn>>{std::move(fn)}; }

namespace detail {

template <typename Key, typename Fn>
inline void apply_option(ContainerOpts<Key>& opts, OptLess<Fn>&& o) {
    opts.less = std::move(o.fn);
}

template <typename Key, typename Fn>
inline void apply_option(ContainerOpts<Key>& opts, OptBy<Fn>&& o) {
    auto proj = std::make_shared<std::decay_t<Fn>>(std::move(o.fn));
    opts.less = [proj](const Key& a, const Key& b) -> bool {
        return (*proj)(a) < (*proj)(b);
    };
}

template <typename Key, typename Fn>
inline void apply_option(ContainerOpts<Key>& opts, OptUniqueBy<Fn>&& o) {
    auto proj = std::make_shared<std::decay_t<Fn>>(std::move(o.fn));
    opts.has_unique = true;
    opts.has_explicit_hash = true;
    opts.hash = [proj](const Key& x) -> std::size_t {
        auto u = (*proj)(x);
        using U = std::decay_t<decltype(u)>;
        return cfire::detail::KeyHash<U>{}(u);
    };
    opts.eq = [proj](const Key& a, const Key& b) -> bool {
        return static_cast<bool>((*proj)(a) == (*proj)(b));
    };
}

template <typename Key, typename Fn>
inline void apply_option(ContainerOpts<Key>& opts, OptEq<Fn>&& o) {
    opts.has_unique = true;
    opts.eq = std::move(o.fn);
    if (!opts.has_explicit_hash) {
        opts.hash = [](const Key&) -> std::size_t { return 0; };
    }
}

template <typename Key, typename Fn>
inline void apply_option(ContainerOpts<Key>& opts, OptHash<Fn>&& o) {
    opts.has_explicit_hash = true;
    opts.hash = [h = std::move(o.fn)](const Key& x) mutable -> std::size_t {
        return static_cast<std::size_t>(h(x));
    };
}

} // namespace detail

// --- Unordered Hash Set (`collections.Set[T]`) ---
template <typename T>
class Set {
public:
    using value_type = T;
    using storage_t = std::unordered_set<T, detail::SafeHash<T>, detail::SafeEq<T>>;

    Set() = default;
    explicit Set(const detail::ContainerOpts<T>& opts)
        : set_(0, detail::SafeHash<T>{opts.hash}, detail::SafeEq<T>{opts.eq}) {}

    auto insert(const T& val) -> bool { return set_.insert(val).second; }
    auto insert(T&& val) -> bool { return set_.insert(std::move(val)).second; }

    auto upsert(const T& val) -> bool {
        auto it = set_.find(val);
        if (it == set_.end()) {
            set_.insert(val);
            return true;
        }
        set_.erase(it);
        set_.insert(val);
        return false;
    }

    auto upsert(T&& val) -> bool {
        auto it = set_.find(val);
        if (it == set_.end()) {
            set_.insert(std::move(val));
            return true;
        }
        set_.erase(it);
        set_.insert(std::move(val));
        return false;
    }

    [[nodiscard]] auto contains(const T& val) const -> bool { return set_.find(val) != set_.end(); }
    auto remove(const T& val) -> bool { return set_.erase(val) > 0; }
    [[nodiscard]] auto size() const -> std::size_t { return set_.size(); }
    [[nodiscard]] auto length() const -> std::int64_t { return static_cast<std::int64_t>(set_.size()); }
    [[nodiscard]] auto len() const -> std::size_t { return set_.size(); }
    auto begin() const { return set_.begin(); }
    auto end() const { return set_.end(); }
    [[nodiscard]] auto empty() const -> bool { return set_.empty(); }
    [[nodiscard]] auto is_empty() const -> bool { return set_.empty(); }
    void clear() { set_.clear(); }

    void extend(const Set& other) {
        for (const auto& item : other.set_) set_.insert(item);
    }

    [[nodiscard]] auto union_cf_(const Set& other) const -> Set {
        Set out = *this;
        out.extend(other);
        return out;
    }

    [[nodiscard]] auto intersection(const Set& other) const -> Set {
        Set out(set_.hash_function(), set_.key_eq());
        for (const auto& item : set_) {
            if (other.contains(item)) out.insert(item);
        }
        return out;
    }

    [[nodiscard]] auto difference(const Set& other) const -> Set {
        Set out(set_.hash_function(), set_.key_eq());
        for (const auto& item : set_) {
            if (!other.contains(item)) out.insert(item);
        }
        return out;
    }

    [[nodiscard]] auto symmetric_difference(const Set& other) const -> Set {
        Set out = difference(other);
        for (const auto& item : other.set_) {
            if (!contains(item)) out.insert(item);
        }
        return out;
    }

    [[nodiscard]] auto is_subset(const Set& other) const -> bool {
        for (const auto& item : set_) {
            if (!other.contains(item)) return false;
        }
        return true;
    }

    [[nodiscard]] auto is_superset(const Set& other) const -> bool {
        return other.is_subset(*this);
    }

    [[nodiscard]] auto is_disjoint(const Set& other) const -> bool {
        if (set_.size() <= other.set_.size()) {
            for (const auto& item : set_) {
                if (other.contains(item)) return false;
            }
        } else {
            for (const auto& item : other.set_) {
                if (contains(item)) return false;
            }
        }
        return true;
    }

    [[nodiscard]] auto to_slice() const -> std::vector<T> {
        std::vector<T> out;
        out.reserve(set_.size());
        for (const auto& item : set_) out.push_back(item);
        return out;
    }

private:
    Set(detail::SafeHash<T> h, detail::SafeEq<T> eq)
        : set_(0, std::move(h), std::move(eq)) {}

    storage_t set_{};
};

// --- Unordered Hash Map (`collections.Map[K, V]`) ---
template <typename K, typename V>
class Map {
public:
    static constexpr bool is_cfire_map = true;
    using key_type = K;
    using mapped_type = V;
    using storage_t = std::unordered_map<K, V, detail::SafeHash<K>, detail::SafeEq<K>>;

    Map() = default;
    explicit Map(const detail::ContainerOpts<K>& opts)
        : map_(0, detail::SafeHash<K>{opts.hash}, detail::SafeEq<K>{opts.eq}) {}

    template <typename KeyArg>
    auto operator[](KeyArg&& k) -> V& {
        if constexpr (std::is_same_v<K, std::string> && std::is_convertible_v<KeyArg, std::string_view>) {
            std::string_view sv(k);
            if (auto it = map_.find(sv); it != map_.end()) return it->second;
            return map_.emplace(std::string(sv), V{}).first->second;
        } else {
            return map_[std::forward<KeyArg>(k)];
        }
    }

    template <typename KeyArg>
    [[nodiscard]] auto find_ptr(const KeyArg& k) const -> const V* {
        if constexpr (std::is_same_v<K, std::string> && std::is_convertible_v<KeyArg, std::string_view>) {
            std::string_view sv(k);
            if (auto it = map_.find(sv); it != map_.end()) return &it->second;
        } else {
            if (auto it = map_.find(k); it != map_.end()) return &it->second;
        }
        return nullptr;
    }

    template <typename KeyArg>
    auto operator[](const KeyArg& k) const -> const V& {
        if (const V* p = find_ptr(k)) return *p;
        cfire::panic("map key not found", "", 0);
    }

    template <typename KeyArg>
    [[nodiscard]] auto contains(const KeyArg& k) const -> bool {
        if constexpr (std::is_same_v<K, std::string> && std::is_convertible_v<KeyArg, std::string_view>) {
            return map_.find(std::string_view(k)) != map_.end();
        } else {
            return map_.find(k) != map_.end();
        }
    }

    template <typename KeyArg>
    [[nodiscard]] auto get(const KeyArg& k) const -> std::optional<V> {
        if (const V* p = find_ptr(k)) return *p;
        return std::nullopt;
    }

    template <typename KeyArg, typename ValArg>
    auto insert(KeyArg&& k, ValArg&& v) -> std::optional<V> {
        auto prev = get(k);
        if constexpr (std::is_same_v<K, std::string> && std::is_convertible_v<KeyArg, std::string_view>) {
            std::string_view sv(k);
            if (auto it = map_.find(sv); it != map_.end()) {
                it->second = static_cast<V>(std::forward<ValArg>(v));
            } else {
                map_.emplace(std::string(sv), static_cast<V>(std::forward<ValArg>(v)));
            }
        } else {
            if (auto it = map_.find(k); it != map_.end()) {
                it->second = static_cast<V>(std::forward<ValArg>(v));
            } else {
                map_.emplace(std::forward<KeyArg>(k), static_cast<V>(std::forward<ValArg>(v)));
            }
        }
        return prev;
    }

    template <typename KeyArg, typename ValArg>
    auto upsert(KeyArg&& k, ValArg&& v) -> std::optional<V> {
        return insert(std::forward<KeyArg>(k), std::forward<ValArg>(v));
    }

    template <typename KeyArg>
    auto erase(const KeyArg& k) -> std::size_t {
        if constexpr (std::is_same_v<K, std::string> && std::is_convertible_v<KeyArg, std::string_view>) {
            std::string_view sv(k);
            if (auto it = map_.find(sv); it != map_.end()) {
                map_.erase(it);
                return 1;
            }
            return 0;
        } else {
            return map_.erase(k);
        }
    }

    template <typename KeyArg>
    auto remove(const KeyArg& k) -> std::optional<V> {
        auto prev = get(k);
        if (prev) (void)erase(k);
        return prev;
    }

    [[nodiscard]] auto keys() const -> std::vector<K> {
        std::vector<K> out;
        out.reserve(map_.size());
        for (const auto& kv : map_) out.push_back(kv.first);
        return out;
    }

    [[nodiscard]] auto values() const -> std::vector<V> {
        std::vector<V> out;
        out.reserve(map_.size());
        for (const auto& kv : map_) out.push_back(kv.second);
        return out;
    }

    [[nodiscard]] auto entries() const -> std::vector<cfire::MapEntry<K, V>> {
        std::vector<cfire::MapEntry<K, V>> out;
        out.reserve(map_.size());
        for (const auto& kv : map_) out.push_back(cfire::MapEntry<K, V>{kv.first, kv.second});
        return out;
    }

    [[nodiscard]] auto size() const noexcept -> std::size_t { return map_.size(); }
    [[nodiscard]] auto length() const noexcept -> std::int64_t { return static_cast<std::int64_t>(map_.size()); }
    [[nodiscard]] auto empty() const noexcept -> bool { return map_.empty(); }
    [[nodiscard]] auto is_empty() const noexcept -> bool { return map_.empty(); }
    void clear() noexcept { map_.clear(); }
    operator std::unordered_map<K, V>() const
        requires std::is_default_constructible_v<std::hash<K>>
              && std::is_copy_constructible_v<std::hash<K>>
              && std::is_invocable_r_v<std::size_t, const std::hash<K>&, const K&>
    {
        return std::unordered_map<K, V>(map_.begin(), map_.end());
    }
    auto begin() noexcept { return map_.begin(); }
    auto end() noexcept { return map_.end(); }
    auto begin() const noexcept { return map_.begin(); }
    auto end() const noexcept { return map_.end(); }

private:
    storage_t map_{};
};

// --- Ordered Set (`collections.SortedSet[T]`) ---
// Supports natural `<`, `less:`, or `by:` ordering, plus optional independent uniqueness via `unique_by:` / `eq:` / `hash:`.
template <typename T>
class SortedSet {
private:
    struct DualNode {
        T val;
        std::uint64_t seq = 0;
    };
    using ListT = std::list<DualNode>;
    using NodeIter = typename ListT::const_iterator;

    struct IterHash {
        using is_transparent = void;
        detail::SafeHash<T> h{};
        auto operator()(const NodeIter& it) const -> std::size_t { return h(it->val); }
        template <typename KArg>
            requires(!std::same_as<std::decay_t<KArg>, NodeIter>)
        auto operator()(const KArg& k) const -> std::size_t { return h(k); }
    };
    struct IterEq {
        using is_transparent = void;
        detail::SafeEq<T> eq{};
        auto operator()(const NodeIter& a, const NodeIter& b) const -> bool { return eq(a->val, b->val); }
        template <typename KArg>
            requires(!std::same_as<std::decay_t<KArg>, NodeIter>)
        auto operator()(const NodeIter& a, const KArg& b) const -> bool { return eq(a->val, b); }
        template <typename KArg>
            requires(!std::same_as<std::decay_t<KArg>, NodeIter>)
        auto operator()(const KArg& a, const NodeIter& b) const -> bool { return eq(a, b->val); }
    };
    struct IterOrder {
        detail::SafeLess<T> less{};
        auto operator()(const NodeIter& a, const NodeIter& b) const -> bool {
            if (less(a->val, b->val)) return true;
            if (less(b->val, a->val)) return false;
            return a->seq < b->seq;
        }
    };

    struct DualStore {
        ListT nodes{};
        std::unordered_set<NodeIter, IterHash, IterEq> uniq_idx;
        std::set<NodeIter, IterOrder> ord_idx;
        detail::ErasedHash<T> h{};
        detail::ErasedEq<T> eq{};
        detail::ErasedLess<T> less{};
        std::uint64_t next_seq = 0;

        explicit DualStore(detail::ErasedHash<T> h_in, detail::ErasedEq<T> eq_in, detail::ErasedLess<T> less_in)
            : uniq_idx(0, IterHash{detail::SafeHash<T>{h_in}}, IterEq{detail::SafeEq<T>{eq_in}}),
              ord_idx(IterOrder{detail::SafeLess<T>{less_in}}),
              h(std::move(h_in)),
              eq(std::move(eq_in)),
              less(std::move(less_in)) {}

        DualStore(const DualStore& o)
            : uniq_idx(0, IterHash{detail::SafeHash<T>{o.h}}, IterEq{detail::SafeEq<T>{o.eq}}),
              ord_idx(IterOrder{detail::SafeLess<T>{o.less}}),
              h(o.h),
              eq(o.eq),
              less(o.less),
              next_seq(o.next_seq) {
            for (const auto& node : o.nodes) {
                auto it = nodes.emplace(nodes.end(), node);
                uniq_idx.insert(it);
                ord_idx.insert(it);
            }
        }

        DualStore(DualStore&&) noexcept = default;
        auto operator=(const DualStore&) -> DualStore& = delete;
        auto operator=(DualStore&&) noexcept -> DualStore& = default;

        [[nodiscard]] auto find_by_key(const T& v) const -> std::optional<NodeIter> {
            auto it = uniq_idx.find(v);
            if (it == uniq_idx.end()) return std::nullopt;
            return *it;
        }
    };

    bool dual_mode_ = false;
    std::set<T, detail::SafeLess<T>> fast_{};
    std::unique_ptr<DualStore> dual_{};

public:
    using value_type = T;
    using fast_iter = typename std::set<T, detail::SafeLess<T>>::const_iterator;
    using dual_iter = typename std::set<NodeIter, IterOrder>::const_iterator;

    class const_iterator {
    public:
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using pointer = const T*;
        using reference = const T&;

        const_iterator() = default;
        explicit const_iterator(fast_iter it) : is_dual_(false), fi_(it) {}
        explicit const_iterator(dual_iter it) : is_dual_(true), di_(it) {}

        [[nodiscard]] auto operator*() const -> reference {
            return is_dual_ ? (*di_)->val : *fi_;
        }
        [[nodiscard]] auto operator->() const -> pointer {
            return is_dual_ ? &((*di_)->val) : &(*fi_);
        }
        auto operator++() -> const_iterator& {
            if (is_dual_) ++di_;
            else ++fi_;
            return *this;
        }
        auto operator++(int) -> const_iterator {
            auto c = *this;
            ++(*this);
            return c;
        }
        auto operator--() -> const_iterator& {
            if (is_dual_) --di_;
            else --fi_;
            return *this;
        }
        friend auto operator==(const const_iterator& a, const const_iterator& b) -> bool {
            if (a.is_dual_ != b.is_dual_) return false;
            return a.is_dual_ ? (a.di_ == b.di_) : (a.fi_ == b.fi_);
        }

    private:
        bool is_dual_ = false;
        fast_iter fi_{};
        dual_iter di_{};
    };
    using iterator = const_iterator;

    SortedSet() = default;
    explicit SortedSet(const detail::ContainerOpts<T>& opts)
        : dual_mode_(opts.has_unique),
          fast_(detail::SafeLess<T>{opts.less}),
          dual_(opts.has_unique ? std::make_unique<DualStore>(opts.hash, opts.eq, opts.less) : nullptr) {}

    SortedSet(const SortedSet& o)
        : dual_mode_(o.dual_mode_),
          fast_(o.fast_),
          dual_(o.dual_ ? std::make_unique<DualStore>(*o.dual_) : nullptr) {}

    SortedSet(SortedSet&&) noexcept = default;

    auto operator=(const SortedSet& o) -> SortedSet& {
        if (this == &o) return *this;
        dual_mode_ = o.dual_mode_;
        fast_ = o.fast_;
        dual_ = o.dual_ ? std::make_unique<DualStore>(*o.dual_) : nullptr;
        return *this;
    }

    auto operator=(SortedSet&&) noexcept -> SortedSet& = default;

    auto insert(const T& val) -> bool {
        if (!dual_mode_) return fast_.insert(val).second;
        if (dual_->find_by_key(val).has_value()) return false;
        auto nit = dual_->nodes.emplace(dual_->nodes.end(), DualNode{val, dual_->next_seq++});
        dual_->uniq_idx.insert(nit);
        dual_->ord_idx.insert(nit);
        return true;
    }

    auto insert(T&& val) -> bool {
        if (!dual_mode_) return fast_.insert(std::move(val)).second;
        if (dual_->find_by_key(val).has_value()) return false;
        auto nit = dual_->nodes.emplace(dual_->nodes.end(), DualNode{std::move(val), dual_->next_seq++});
        dual_->uniq_idx.insert(nit);
        dual_->ord_idx.insert(nit);
        return true;
    }

    auto upsert(const T& val) -> bool {
        if (!dual_mode_) {
            auto it = fast_.find(val);
            if (it == fast_.end()) {
                fast_.insert(val);
                return true;
            }
            fast_.erase(it);
            fast_.insert(val);
            return false;
        }
        if (auto existing = dual_->find_by_key(val)) {
            NodeIter nit = *existing;
            dual_->ord_idx.erase(nit);
            const_cast<DualNode&>(*nit).val = val;
            dual_->ord_idx.insert(nit);
            return false;
        }
        auto nit = dual_->nodes.emplace(dual_->nodes.end(), DualNode{val, dual_->next_seq++});
        dual_->uniq_idx.insert(nit);
        dual_->ord_idx.insert(nit);
        return true;
    }

    auto upsert(T&& val) -> bool {
        if (!dual_mode_) {
            auto it = fast_.find(val);
            if (it == fast_.end()) {
                fast_.insert(std::move(val));
                return true;
            }
            fast_.erase(it);
            fast_.insert(std::move(val));
            return false;
        }
        if (auto existing = dual_->find_by_key(val)) {
            NodeIter nit = *existing;
            dual_->ord_idx.erase(nit);
            const_cast<DualNode&>(*nit).val = std::move(val);
            dual_->ord_idx.insert(nit);
            return false;
        }
        auto nit = dual_->nodes.emplace(dual_->nodes.end(), DualNode{std::move(val), dual_->next_seq++});
        dual_->uniq_idx.insert(nit);
        dual_->ord_idx.insert(nit);
        return true;
    }

    [[nodiscard]] auto contains(const T& val) const -> bool {
        if (!dual_mode_) return fast_.find(val) != fast_.end();
        return dual_->find_by_key(val).has_value();
    }

    auto remove(const T& val) -> bool {
        if (!dual_mode_) return fast_.erase(val) > 0;
        auto existing = dual_->find_by_key(val);
        if (!existing) return false;
        NodeIter nit = *existing;
        dual_->ord_idx.erase(nit);
        dual_->uniq_idx.erase(nit);
        dual_->nodes.erase(nit);
        return true;
    }

    [[nodiscard]] auto first() const -> std::optional<T> {
        if (empty()) return std::nullopt;
        if (!dual_mode_) return *fast_.begin();
        return (*dual_->ord_idx.begin())->val;
    }

    [[nodiscard]] auto last() const -> std::optional<T> {
        if (empty()) return std::nullopt;
        if (!dual_mode_) return *std::prev(fast_.end());
        return (*std::prev(dual_->ord_idx.end()))->val;
    }

    [[nodiscard]] auto size() const -> std::size_t {
        return dual_mode_ ? dual_->nodes.size() : fast_.size();
    }
    [[nodiscard]] auto length() const -> std::int64_t {
        return static_cast<std::int64_t>(size());
    }
    [[nodiscard]] auto empty() const -> bool { return size() == 0; }
    [[nodiscard]] auto is_empty() const -> bool { return size() == 0; }

    void clear() {
        if (!dual_mode_) fast_.clear();
        else {
            dual_->ord_idx.clear();
            dual_->uniq_idx.clear();
            dual_->nodes.clear();
        }
    }

    void extend(const SortedSet& other) {
        for (const auto& item : other) insert(item);
    }

    [[nodiscard]] auto union_cf_(const SortedSet& other) const -> SortedSet {
        SortedSet out = *this;
        out.extend(other);
        return out;
    }

    [[nodiscard]] auto intersection(const SortedSet& other) const -> SortedSet {
        SortedSet out = make_empty_like();
        for (const auto& item : *this) {
            if (other.contains(item)) out.insert(item);
        }
        return out;
    }

    [[nodiscard]] auto difference(const SortedSet& other) const -> SortedSet {
        SortedSet out = make_empty_like();
        for (const auto& item : *this) {
            if (!other.contains(item)) out.insert(item);
        }
        return out;
    }

    [[nodiscard]] auto symmetric_difference(const SortedSet& other) const -> SortedSet {
        SortedSet out = difference(other);
        for (const auto& item : other) {
            if (!contains(item)) out.insert(item);
        }
        return out;
    }

    [[nodiscard]] auto is_subset(const SortedSet& other) const -> bool {
        for (const auto& item : *this) {
            if (!other.contains(item)) return false;
        }
        return true;
    }

    [[nodiscard]] auto is_superset(const SortedSet& other) const -> bool {
        return other.is_subset(*this);
    }

    [[nodiscard]] auto is_disjoint(const SortedSet& other) const -> bool {
        if (size() <= other.size()) {
            for (const auto& item : *this) {
                if (other.contains(item)) return false;
            }
        } else {
            for (const auto& item : other) {
                if (contains(item)) return false;
            }
        }
        return true;
    }

    [[nodiscard]] auto to_slice() const -> std::vector<T> {
        std::vector<T> out;
        out.reserve(size());
        for (const auto& item : *this) out.push_back(item);
        return out;
    }

    [[nodiscard]] auto begin() const -> const_iterator {
        return dual_mode_ ? const_iterator(dual_->ord_idx.begin()) : const_iterator(fast_.begin());
    }
    [[nodiscard]] auto end() const -> const_iterator {
        return dual_mode_ ? const_iterator(dual_->ord_idx.end()) : const_iterator(fast_.end());
    }

private:
    [[nodiscard]] auto make_empty_like() const -> SortedSet {
        SortedSet out;
        out.dual_mode_ = dual_mode_;
        if (dual_mode_) {
            out.dual_ = std::make_unique<DualStore>(dual_->h, dual_->eq, dual_->less);
        } else {
            out.fast_ = std::set<T, detail::SafeLess<T>>(fast_.key_comp());
        }
        return out;
    }
};

// --- Ordered Map (`collections.SortedMap[K, V]`) ---
// Supports natural `<`, `less:`, or `by:` ordering on keys `K`, plus optional independent uniqueness via `unique_by:` / `eq:` / `hash:`.
template <typename K, typename V>
class SortedMap {
private:
    struct DualNode {
        std::pair<const K, V> kv;
        std::uint64_t seq = 0;

        template <typename KA, typename VA>
        DualNode(KA&& k, VA&& v, std::uint64_t s)
            : kv(std::forward<KA>(k), std::forward<VA>(v)), seq(s) {}
    };
    using ListT = std::list<DualNode>;
    using NodeIter = typename ListT::iterator;

    struct IterHash {
        using is_transparent = void;
        detail::SafeHash<K> h{};
        auto operator()(const NodeIter& it) const -> std::size_t { return h(it->kv.first); }
        template <typename KArg>
            requires(!std::same_as<std::decay_t<KArg>, NodeIter>)
        auto operator()(const KArg& k) const -> std::size_t { return h(k); }
    };
    struct IterEq {
        using is_transparent = void;
        detail::SafeEq<K> eq{};
        auto operator()(const NodeIter& a, const NodeIter& b) const -> bool { return eq(a->kv.first, b->kv.first); }
        template <typename KArg>
            requires(!std::same_as<std::decay_t<KArg>, NodeIter>)
        auto operator()(const NodeIter& a, const KArg& b) const -> bool { return eq(a->kv.first, b); }
        template <typename KArg>
            requires(!std::same_as<std::decay_t<KArg>, NodeIter>)
        auto operator()(const KArg& a, const NodeIter& b) const -> bool { return eq(a, b->kv.first); }
    };
    struct IterOrder {
        detail::SafeLess<K> less{};
        auto operator()(const NodeIter& a, const NodeIter& b) const -> bool {
            if (less(a->kv.first, b->kv.first)) return true;
            if (less(b->kv.first, a->kv.first)) return false;
            return a->seq < b->seq;
        }
    };

    struct DualStore {
        ListT nodes{};
        std::unordered_set<NodeIter, IterHash, IterEq> uniq_idx;
        std::set<NodeIter, IterOrder> ord_idx;
        detail::ErasedHash<K> h{};
        detail::ErasedEq<K> eq{};
        detail::ErasedLess<K> less{};
        std::uint64_t next_seq = 0;

        explicit DualStore(detail::ErasedHash<K> h_in, detail::ErasedEq<K> eq_in, detail::ErasedLess<K> less_in)
            : uniq_idx(0, IterHash{detail::SafeHash<K>{h_in}}, IterEq{detail::SafeEq<K>{eq_in}}),
              ord_idx(IterOrder{detail::SafeLess<K>{less_in}}),
              h(std::move(h_in)),
              eq(std::move(eq_in)),
              less(std::move(less_in)) {}

        DualStore(const DualStore& o)
            : uniq_idx(0, IterHash{detail::SafeHash<K>{o.h}}, IterEq{detail::SafeEq<K>{o.eq}}),
              ord_idx(IterOrder{detail::SafeLess<K>{o.less}}),
              h(o.h),
              eq(o.eq),
              less(o.less),
              next_seq(o.next_seq) {
            for (const auto& node : o.nodes) {
                auto it = nodes.emplace(nodes.end(), node.kv.first, node.kv.second, node.seq);
                uniq_idx.insert(it);
                ord_idx.insert(it);
            }
        }

        DualStore(DualStore&&) noexcept = default;
        auto operator=(const DualStore&) -> DualStore& = delete;
        auto operator=(DualStore&&) noexcept -> DualStore& = default;

        template <typename KeyArg>
        [[nodiscard]] auto find_by_key(const KeyArg& k) -> std::optional<NodeIter> {
            auto it = uniq_idx.find(k);
            if (it == uniq_idx.end()) return std::nullopt;
            return *it;
        }
    };

    bool dual_mode_ = false;
    std::map<K, V, detail::SafeLess<K>, std::allocator<std::pair<const K, V>>> fast_{};
    std::unique_ptr<DualStore> dual_{};

public:
    static constexpr bool is_cfire_map = true;
    using key_type = K;
    using mapped_type = V;
    using fast_map_t = std::map<K, V, detail::SafeLess<K>>;
    using fast_iter = typename fast_map_t::iterator;
    using fast_citer = typename fast_map_t::const_iterator;
    using dual_iter = typename std::set<NodeIter, IterOrder>::const_iterator;

    class iterator {
    public:
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type = std::pair<const K, V>;
        using difference_type = std::ptrdiff_t;
        using pointer = std::pair<const K, V>*;
        using reference = std::pair<const K, V>&;

        iterator() = default;
        explicit iterator(fast_iter it) : is_dual_(false), fi_(it) {}
        explicit iterator(dual_iter it) : is_dual_(true), di_(it) {}

        [[nodiscard]] auto operator*() const -> reference { return is_dual_ ? (*di_)->kv : *fi_; }
        [[nodiscard]] auto operator->() const -> pointer { return is_dual_ ? &((*di_)->kv) : &(*fi_); }
        auto operator++() -> iterator& {
            if (is_dual_) ++di_;
            else ++fi_;
            return *this;
        }
        friend auto operator==(const iterator& a, const iterator& b) -> bool {
            if (a.is_dual_ != b.is_dual_) return false;
            return a.is_dual_ ? (a.di_ == b.di_) : (a.fi_ == b.fi_);
        }

    private:
        bool is_dual_ = false;
        fast_iter fi_{};
        dual_iter di_{};
    };

    class const_iterator {
    public:
        using iterator_category = std::bidirectional_iterator_tag;
        using value_type = std::pair<const K, V>;
        using difference_type = std::ptrdiff_t;
        using pointer = const std::pair<const K, V>*;
        using reference = const std::pair<const K, V>&;

        const_iterator() = default;
        explicit const_iterator(fast_citer it) : is_dual_(false), fi_(it) {}
        explicit const_iterator(dual_iter it) : is_dual_(true), di_(it) {}

        [[nodiscard]] auto operator*() const -> reference { return is_dual_ ? (*di_)->kv : *fi_; }
        [[nodiscard]] auto operator->() const -> pointer { return is_dual_ ? &((*di_)->kv) : &(*fi_); }
        auto operator++() -> const_iterator& {
            if (is_dual_) ++di_;
            else ++fi_;
            return *this;
        }
        friend auto operator==(const const_iterator& a, const const_iterator& b) -> bool {
            if (a.is_dual_ != b.is_dual_) return false;
            return a.is_dual_ ? (a.di_ == b.di_) : (a.fi_ == b.fi_);
        }

    private:
        bool is_dual_ = false;
        fast_citer fi_{};
        dual_iter di_{};
    };

    SortedMap() = default;
    explicit SortedMap(const detail::ContainerOpts<K>& opts)
        : dual_mode_(opts.has_unique),
          fast_(detail::SafeLess<K>{opts.less}),
          dual_(opts.has_unique ? std::make_unique<DualStore>(opts.hash, opts.eq, opts.less) : nullptr) {}

    SortedMap(const SortedMap& o)
        : dual_mode_(o.dual_mode_),
          fast_(o.fast_),
          dual_(o.dual_ ? std::make_unique<DualStore>(*o.dual_) : nullptr) {}

    SortedMap(SortedMap&&) noexcept = default;

    auto operator=(const SortedMap& o) -> SortedMap& {
        if (this == &o) return *this;
        dual_mode_ = o.dual_mode_;
        fast_ = o.fast_;
        dual_ = o.dual_ ? std::make_unique<DualStore>(*o.dual_) : nullptr;
        return *this;
    }

    auto operator=(SortedMap&&) noexcept -> SortedMap& = default;

    template <typename KeyArg>
    auto operator[](KeyArg&& k) -> V& {
        if (!dual_mode_) {
            return fast_[std::forward<KeyArg>(k)];
        }
        if (auto existing = dual_->find_by_key(k)) {
            return (*existing)->kv.second;
        }
        auto nit = dual_->nodes.emplace(dual_->nodes.end(), K(std::forward<KeyArg>(k)), V{}, dual_->next_seq++);
        dual_->uniq_idx.insert(nit);
        dual_->ord_idx.insert(nit);
        return nit->kv.second;
    }

    template <typename KeyArg>
    [[nodiscard]] auto find_ptr(const KeyArg& k) const -> const V* {
        if (!dual_mode_) {
            auto it = fast_.find(k);
            return it == fast_.end() ? nullptr : &it->second;
        }
        if (auto existing = const_cast<DualStore*>(dual_.get())->find_by_key(k)) {
            return &((*existing)->kv.second);
        }
        return nullptr;
    }

    template <typename KeyArg>
    auto operator[](const KeyArg& k) const -> const V& {
        if (const V* p = find_ptr(k)) return *p;
        cfire::panic("map key not found", "", 0);
    }

    template <typename KeyArg>
    [[nodiscard]] auto contains(const KeyArg& k) const -> bool {
        return find_ptr(k) != nullptr;
    }

    template <typename KeyArg>
    [[nodiscard]] auto get(const KeyArg& k) const -> std::optional<V> {
        if (const V* p = find_ptr(k)) return *p;
        return std::nullopt;
    }

    template <typename KeyArg, typename ValArg>
    auto insert(KeyArg&& k, ValArg&& v) -> std::optional<V> {
        auto prev = get(k);
        if (!dual_mode_) {
            auto it = fast_.find(k);
            if (it != fast_.end()) {
                it->second = static_cast<V>(std::forward<ValArg>(v));
            } else {
                fast_.emplace(std::forward<KeyArg>(k), static_cast<V>(std::forward<ValArg>(v)));
            }
            return prev;
        }
        if (auto existing = dual_->find_by_key(k)) {
            (*existing)->kv.second = static_cast<V>(std::forward<ValArg>(v));
            return prev;
        }
        auto nit = dual_->nodes.emplace(
            dual_->nodes.end(),
            std::forward<KeyArg>(k),
            static_cast<V>(std::forward<ValArg>(v)),
            dual_->next_seq++);
        dual_->uniq_idx.insert(nit);
        dual_->ord_idx.insert(nit);
        return prev;
    }

    template <typename KeyArg, typename ValArg>
    auto upsert(KeyArg&& k, ValArg&& v) -> std::optional<V> {
        return insert(std::forward<KeyArg>(k), std::forward<ValArg>(v));
    }

    template <typename KeyArg>
    auto erase(const KeyArg& k) -> std::size_t {
        if (!dual_mode_) return fast_.erase(k);
        auto existing = dual_->find_by_key(k);
        if (!existing) return 0;
        NodeIter nit = *existing;
        dual_->ord_idx.erase(nit);
        dual_->uniq_idx.erase(nit);
        dual_->nodes.erase(nit);
        return 1;
    }

    template <typename KeyArg>
    auto remove(const KeyArg& k) -> std::optional<V> {
        auto prev = get(k);
        if (prev) (void)erase(k);
        return prev;
    }

    [[nodiscard]] auto first() const -> std::optional<cfire::MapEntry<K, V>> {
        if (empty()) return std::nullopt;
        const auto& kv = *begin();
        return cfire::MapEntry<K, V>{kv.first, kv.second};
    }

    [[nodiscard]] auto last() const -> std::optional<cfire::MapEntry<K, V>> {
        if (empty()) return std::nullopt;
        if (!dual_mode_) {
            const auto& kv = *std::prev(fast_.end());
            return cfire::MapEntry<K, V>{kv.first, kv.second};
        }
        const auto& kv = (*std::prev(dual_->ord_idx.end()))->kv;
        return cfire::MapEntry<K, V>{kv.first, kv.second};
    }

    [[nodiscard]] auto keys() const -> std::vector<K> {
        std::vector<K> out;
        out.reserve(size());
        for (const auto& kv : *this) out.push_back(kv.first);
        return out;
    }

    [[nodiscard]] auto values() const -> std::vector<V> {
        std::vector<V> out;
        out.reserve(size());
        for (const auto& kv : *this) out.push_back(kv.second);
        return out;
    }

    [[nodiscard]] auto entries() const -> std::vector<cfire::MapEntry<K, V>> {
        std::vector<cfire::MapEntry<K, V>> out;
        out.reserve(size());
        for (const auto& kv : *this) out.push_back(cfire::MapEntry<K, V>{kv.first, kv.second});
        return out;
    }

    [[nodiscard]] auto size() const noexcept -> std::size_t {
        return dual_mode_ ? dual_->nodes.size() : fast_.size();
    }
    [[nodiscard]] auto length() const noexcept -> std::int64_t {
        return static_cast<std::int64_t>(size());
    }
    [[nodiscard]] auto empty() const noexcept -> bool { return size() == 0; }
    [[nodiscard]] auto is_empty() const noexcept -> bool { return size() == 0; }

    void clear() noexcept {
        if (!dual_mode_) fast_.clear();
        else {
            dual_->ord_idx.clear();
            dual_->uniq_idx.clear();
            dual_->nodes.clear();
        }
    }

    [[nodiscard]] auto begin() noexcept -> iterator {
        return dual_mode_ ? iterator(dual_->ord_idx.begin()) : iterator(fast_.begin());
    }
    [[nodiscard]] auto end() noexcept -> iterator {
        return dual_mode_ ? iterator(dual_->ord_idx.end()) : iterator(fast_.end());
    }
    [[nodiscard]] auto begin() const noexcept -> const_iterator {
        return dual_mode_ ? const_iterator(dual_->ord_idx.begin()) : const_iterator(fast_.begin());
    }
    [[nodiscard]] auto end() const noexcept -> const_iterator {
        return dual_mode_ ? const_iterator(dual_->ord_idx.end()) : const_iterator(fast_.end());
    }
};

// --- Priority Queues (`PriorityQueue[T]` max-first, `MinQueue[T]` min-first) ---
template <typename T, typename Compare = detail::SafeHeapLess<T, false>>
class PriorityQueue {
public:
    PriorityQueue() = default;
    explicit PriorityQueue(const detail::ContainerOpts<T>& opts)
        : cmp_(Compare{detail::SafeLess<T>{opts.less}}), pq_(cmp_) {}

    void push(const T& val) { pq_.push(val); }
    void push(T&& val) { pq_.push(std::move(val)); }

    [[nodiscard]] auto peek() const -> std::optional<T> {
        if (pq_.empty()) return std::nullopt;
        return pq_.top();
    }

    [[nodiscard]] auto top() const -> T {
        if (pq_.empty()) cfire::panic("PriorityQueue::top() called on empty queue", "", 0);
        return pq_.top();
    }

    auto pop() -> std::optional<T> {
        if (pq_.empty()) return std::nullopt;
        T val = std::move(const_cast<T&>(pq_.top()));
        pq_.pop();
        return val;
    }

    [[nodiscard]] auto size() const -> std::size_t { return pq_.size(); }
    [[nodiscard]] auto length() const -> std::int64_t { return static_cast<std::int64_t>(pq_.size()); }
    [[nodiscard]] auto len() const -> std::size_t { return pq_.size(); }
    [[nodiscard]] auto empty() const -> bool { return pq_.empty(); }
    [[nodiscard]] auto is_empty() const -> bool { return pq_.empty(); }
    void clear() { pq_ = std::priority_queue<T, std::vector<T>, Compare>(cmp_); }

    [[nodiscard]] auto to_sorted_snapshot() const -> std::vector<T> {
        auto copy = pq_;
        std::vector<T> out;
        out.reserve(copy.size());
        while (!copy.empty()) {
            out.push_back(copy.top());
            copy.pop();
        }
        return out;
    }

private:
    Compare cmp_{};
    std::priority_queue<T, std::vector<T>, Compare> pq_{};
};

template <typename T>
using MinQueue = PriorityQueue<T, detail::SafeHeapLess<T, true>>;

// --- Double-Ended Queue (`Deque[T]`) ---
template <typename T>
class Deque {
public:
    Deque() = default;

    void push_back(const T& val) { deq_.push_back(val); }
    void push_back(T&& val) { deq_.push_back(std::move(val)); }
    void push_front(const T& val) { deq_.push_front(val); }
    void push_front(T&& val) { deq_.push_front(std::move(val)); }

    auto pop_back() -> std::optional<T> {
        if (deq_.empty()) return std::nullopt;
        T val = std::move(deq_.back());
        deq_.pop_back();
        return val;
    }

    auto pop_front() -> std::optional<T> {
        if (deq_.empty()) return std::nullopt;
        T val = std::move(deq_.front());
        deq_.pop_front();
        return val;
    }

    [[nodiscard]] auto front() const -> std::optional<T> {
        if (deq_.empty()) return std::nullopt;
        return deq_.front();
    }

    [[nodiscard]] auto back() const -> std::optional<T> {
        if (deq_.empty()) return std::nullopt;
        return deq_.back();
    }

    [[nodiscard]] auto get(std::int64_t idx) const -> std::optional<T> {
        if (idx < 0 || static_cast<std::size_t>(idx) >= deq_.size()) return std::nullopt;
        return deq_[static_cast<std::size_t>(idx)];
    }

    [[nodiscard]] auto size() const -> std::size_t { return deq_.size(); }
    [[nodiscard]] auto length() const -> std::int64_t { return static_cast<std::int64_t>(deq_.size()); }
    [[nodiscard]] auto len() const -> std::size_t { return deq_.size(); }
    auto begin() { return deq_.begin(); }
    auto end() { return deq_.end(); }
    auto begin() const { return deq_.begin(); }
    auto end() const { return deq_.end(); }
    [[nodiscard]] auto empty() const -> bool { return deq_.empty(); }
    [[nodiscard]] auto is_empty() const -> bool { return deq_.empty(); }
    void clear() { deq_.clear(); }

private:
    std::deque<T> deq_{};
};

// --- Uniform `make(...)` Factories ---
template <typename T, typename... Opts>
[[nodiscard]] inline auto make_set(Opts&&... args) -> Set<T> {
    detail::ContainerOpts<T> opts;
    (detail::apply_option(opts, std::forward<Opts>(args)), ...);
    return Set<T>(opts);
}

template <typename K, typename V, typename... Opts>
[[nodiscard]] inline auto make_map(Opts&&... args) -> Map<K, V> {
    detail::ContainerOpts<K> opts;
    (detail::apply_option(opts, std::forward<Opts>(args)), ...);
    return Map<K, V>(opts);
}

template <typename T, typename... Opts>
[[nodiscard]] inline auto make_sorted_set(Opts&&... args) -> SortedSet<T> {
    detail::ContainerOpts<T> opts;
    (detail::apply_option(opts, std::forward<Opts>(args)), ...);
    return SortedSet<T>(opts);
}

template <typename K, typename V, typename... Opts>
[[nodiscard]] inline auto make_sorted_map(Opts&&... args) -> SortedMap<K, V> {
    detail::ContainerOpts<K> opts;
    (detail::apply_option(opts, std::forward<Opts>(args)), ...);
    return SortedMap<K, V>(opts);
}

template <typename T>
[[nodiscard]] inline auto make_deque() -> Deque<T> { return Deque<T>{}; }

template <typename T, typename... Opts>
[[nodiscard]] inline auto make_priority_queue(Opts&&... args) -> PriorityQueue<T> {
    detail::ContainerOpts<T> opts;
    (detail::apply_option(opts, std::forward<Opts>(args)), ...);
    return PriorityQueue<T>(opts);
}

template <typename T, typename... Opts>
[[nodiscard]] inline auto make_min_queue(Opts&&... args) -> MinQueue<T> {
    detail::ContainerOpts<T> opts;
    (detail::apply_option(opts, std::forward<Opts>(args)), ...);
    return MinQueue<T>(opts);
}

} // namespace cfire::collections

// --- `core:sort` (In-Place Slice Sorting & Binary Search) ---
namespace cfire::sort {

template <typename T>
inline void slice(std::vector<T>& s) {
    std::ranges::sort(s);
}

template <typename T, typename Pred>
inline void slice_by(std::vector<T>& s, Pred&& comp) {
    std::ranges::sort(s, std::forward<Pred>(comp));
}

template <typename T, typename U = T>
[[nodiscard]] inline auto binary_search(std::span<const T> s, const U& val) -> std::optional<std::size_t> {
    auto it = std::ranges::lower_bound(s, val);
    if (it != s.end() && *it == val) {
        return static_cast<std::size_t>(std::distance(s.begin(), it));
    }
    return std::nullopt;
}

template <typename T, typename U = T>
[[nodiscard]] inline auto binary_search(const std::vector<T>& s, const U& val) -> std::optional<std::size_t> {
    return binary_search(std::span<const T>(s.data(), s.size()), val);
}

} // namespace cfire::sort

// --- `std::formatter` Specializations for `core:collections` Containers ---
#if defined(__cpp_lib_format_ranges) && __cpp_lib_format_ranges >= 202207L
template <typename T>
inline constexpr auto std::format_kind<cfire::collections::Deque<T>> = std::range_format::disabled;
template <typename T>
inline constexpr auto std::format_kind<cfire::collections::Set<T>> = std::range_format::disabled;
template <typename T>
inline constexpr auto std::format_kind<cfire::collections::SortedSet<T>> = std::range_format::disabled;
template <typename K, typename V>
inline constexpr auto std::format_kind<cfire::collections::Map<K, V>> = std::range_format::disabled;
template <typename K, typename V>
inline constexpr auto std::format_kind<cfire::collections::SortedMap<K, V>> = std::range_format::disabled;
#endif

template <typename T>
struct std::formatter<cfire::collections::Deque<T>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const cfire::collections::Deque<T>& d, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '[';
        bool first = true;
        for (const auto& item : d) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = cfire::detail::format_value_to(std::move(out), item);
        }
        *out++ = ']';
        return out;
    }
};

template <typename T>
struct std::formatter<cfire::collections::Set<T>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const cfire::collections::Set<T>& s, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '{';
        bool first = true;
        for (const auto& item : s) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = cfire::detail::format_value_to(std::move(out), item);
        }
        *out++ = '}';
        return out;
    }
};

template <typename T>
struct std::formatter<cfire::collections::SortedSet<T>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const cfire::collections::SortedSet<T>& s, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '{';
        bool first = true;
        for (const auto& item : s) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = cfire::detail::format_value_to(std::move(out), item);
        }
        *out++ = '}';
        return out;
    }
};

template <typename K, typename V>
struct std::formatter<cfire::collections::Map<K, V>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const cfire::collections::Map<K, V>& m, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '{';
        bool first = true;
        for (const auto& [k, v] : m) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = cfire::detail::format_value_to(std::move(out), k);
            out = std::format_to(std::move(out), ": ");
            out = cfire::detail::format_value_to(std::move(out), v);
        }
        *out++ = '}';
        return out;
    }
};

template <typename K, typename V>
struct std::formatter<cfire::collections::SortedMap<K, V>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const cfire::collections::SortedMap<K, V>& m, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '{';
        bool first = true;
        for (const auto& [k, v] : m) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = cfire::detail::format_value_to(std::move(out), k);
            out = std::format_to(std::move(out), ": ");
            out = cfire::detail::format_value_to(std::move(out), v);
        }
        *out++ = '}';
        return out;
    }
};

template <typename T, typename Compare>
struct std::formatter<cfire::collections::PriorityQueue<T, Compare>, char> {
    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it != '}') throw std::format_error("invalid format spec");
        return it;
    }
    template <typename FormatContext>
    auto format(const cfire::collections::PriorityQueue<T, Compare>& q, FormatContext& ctx) const {
        auto out = ctx.out();
        *out++ = '[';
        const auto items = q.to_sorted_snapshot();
        bool first = true;
        for (const auto& item : items) {
            if (!first) out = std::format_to(std::move(out), ", ");
            first = false;
            out = cfire::detail::format_value_to(std::move(out), item);
        }
        *out++ = ']';
        return out;
    }
};
