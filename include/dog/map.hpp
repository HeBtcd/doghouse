#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <type_traits>
#include <utility>

namespace dog {

template<std::unsigned_integral Key, class Value>
class PersistentMap {
    struct Node { std::atomic<bool> shared{false}; };
    using Root = std::shared_ptr<Node>;
    struct Branch : Node { std::array<Root, 16> child{}; };
    struct Leaf : Node {
        Value value;
        explicit Leaf(Value v) : value(std::move(v)) {}
    };

    std::pmr::memory_resource* pool_;
    Root root_;
    unsigned height_ = 0;

    template<class N, class... Args>
    auto make(Args&&... args) const {
        return std::allocate_shared<N>(std::pmr::polymorphic_allocator<N>(pool_), std::forward<Args>(args)...);
    }

    static unsigned levels(Key key) {
        return (static_cast<unsigned>(std::bit_width(key)) + 3) / 4;
    }

    static unsigned slot(Key key, unsigned height) {
        return (key >> (4 * (height - 1))) & 15u;
    }

    static const Branch& branch(const Root& root) {
        return static_cast<const Branch&>(*root);
    }

    static const Value* value(const Root& root) {
        return root ? std::addressof(static_cast<const Leaf&>(*root).value) : nullptr;
    }

    static Root share(const Root& root) {
        if (root) root->shared.store(true, std::memory_order_relaxed);
        return root;
    }

    Branch& write(Root& root) {
        if (!root) root = make<Branch>();
        else if (root->shared.load(std::memory_order_relaxed)) {
            auto next = make<Branch>();
            const auto& src = branch(root).child;
            std::transform(src.begin(), src.end(), next->child.begin(), share);
            root = std::move(next);
        }
        return static_cast<Branch&>(*root);
    }

    void remove(Root& root, unsigned height, Key key, bool suffix) {
        if (!root) return;
        if (!height) {
            root.reset();
            return;
        }
        auto& children = write(root).child;
        const auto i = slot(key, height);
        remove(children[i], height - 1, key, suffix);
        if (suffix) std::fill(children.begin() + i + 1, children.end(), Root{});
        if (std::none_of(children.begin(), children.end(), [](auto& c) { return bool(c); })) root.reset();
    }

    void shrink() {
        while (root_ && height_) {
            const auto& children = branch(root_).child;
            if (std::any_of(children.begin()+1, children.end(), [](auto& c) { return bool(c); })) break;
            Root first = share(children[0]);
            root_ = std::move(first);
            --height_;
        }
        if (!root_) height_ = 0;
    }

    template<class Equal, class Emit>
    static void diff(const Root& a, unsigned ha, const Root& b, unsigned hb,
                     Key prefix, Equal& equal, Emit& emit) {
        if (a == b) return;
        const auto h = std::max(ha, hb);
        if (!h) {
            auto x = value(a), y = value(b);
            if (!x || !y || !equal(*x, *y)) emit(prefix, x, y);
            return;
        }
        for (unsigned i = 0; i < 16; ++i) {
            const Root empty{};
            const auto& x = a && ha == h ? branch(a).child[i] : i == 0 ? a : empty;
            const auto& y = b && hb == h ? branch(b).child[i] : i == 0 ? b : empty;
            diff(x, std::min(ha, h - 1), y, std::min(hb, h - 1),
                 Key(prefix | (Key(i) << (4 * (h - 1)))), equal, emit);
        }
    }

public:
    explicit PersistentMap(std::pmr::memory_resource* pool = std::pmr::new_delete_resource()) : pool_(pool) {}

    PersistentMap(const PersistentMap& other) noexcept
        : pool_(other.pool_), root_(share(other.root_)), height_(other.height_) {}
    PersistentMap(PersistentMap&&) noexcept = default;
    PersistentMap& operator=(PersistentMap&&) noexcept = default;
    PersistentMap& operator=(const PersistentMap& other) noexcept {
        if (this != &other) *this = PersistentMap(other);
        return *this;
    }

    const Value* find(Key key) const noexcept {
        if (levels(key) > height_) return nullptr;
        const auto* p = &root_;
        for (unsigned h = height_; h && *p; --h)
            p = &branch(*p).child[slot(key, h)];
        return value(*p);
    }

    void set(Key key, Value v) {
        const auto needed = levels(key);
        if (!root_) height_ = needed;
        while (height_ < needed) {
            auto parent = make<Branch>();
            parent->child[0] = std::move(root_);
            root_ = std::move(parent);
            ++height_;
        }
        auto* p = &root_;
        for (auto h = height_; h; --h) p = &write(*p).child[slot(key, h)];
        if constexpr (std::is_nothrow_move_assignable_v<Value>) {
            if (*p && !(*p)->shared.load(std::memory_order_relaxed)) {
                static_cast<Leaf&>(**p).value = std::move(v);
                return;
            }
        }
        *p = make<Leaf>(std::move(v));
    }

    void erase(Key key) {
        if (!find(key)) return;
        remove(root_, height_, key, false);
        shrink();
    }

    void truncate(Key stop) {
        if (levels(stop) > height_) return;
        remove(root_, height_, stop, true);
        shrink();
    }

    template<class Equal, class Emit>
    void diff_against(const PersistentMap& other, Equal&& equal, Emit&& emit) const {
        diff(root_, height_, other.root_, other.height_, Key{}, equal, emit);
    }
};

}
