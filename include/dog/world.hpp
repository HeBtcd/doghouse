#pragma once

#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <span>
#include <utility>
#include <vector>

namespace dog {

template<class State, class Output = void>
struct Result {
    State state;
    Output output;
    bool operator==(const Result&) const = default;
};

template<class State>
struct Result<State, void> {
    State state;
    bool operator==(const Result&) const = default;
};

template<class M>
concept Machine = requires(const typename M::State& state, const typename M::Command& input,
                           const typename M::Data& data) {
    { M::initial(data) } -> std::same_as<typename M::State>;
    { M::transition(state, input, data) } ->
        std::same_as<Result<typename M::State, typename M::Output>>;
};

template<class T>
class SlabPool {
    struct Storage final : std::pmr::memory_resource {
        std::atomic<std::size_t> bytes{0};

        void* do_allocate(std::size_t n, std::size_t alignment) override {
            auto* p = std::pmr::new_delete_resource()->allocate(n, alignment);
            bytes.fetch_add(n, std::memory_order_relaxed);
            return p;
        }
        void do_deallocate(void* p, std::size_t n, std::size_t alignment) override {
            std::pmr::new_delete_resource()->deallocate(p, n, alignment);
            bytes.fetch_sub(n, std::memory_order_relaxed);
        }
        bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
            return this == &other;
        }
    };

    Storage storage_;
    std::pmr::synchronized_pool_resource pool_;
    std::atomic<std::size_t> live_{0};

public:
    explicit SlabPool(std::size_t chunk_capacity = 256)
        : pool_({chunk_capacity, sizeof(T)}, &storage_) {}

    template<class... Args>
    T* create(Args&&... args) {
        auto* p = std::pmr::polymorphic_allocator<>(&pool_).new_object<T>(std::forward<Args>(args)...);
        live_.fetch_add(1, std::memory_order_relaxed);
        return p;
    }

    void destroy(T* ptr) noexcept {
        std::pmr::polymorphic_allocator<>(&pool_).delete_object(ptr);
        live_.fetch_sub(1, std::memory_order_relaxed);
    }

    std::size_t live_count() const noexcept { return live_.load(std::memory_order_relaxed); }
    std::size_t allocated_bytes() const noexcept { return storage_.bytes.load(std::memory_order_relaxed); }
};

template <typename Value>
class PersistentArray {
public:
    struct Node {
        std::atomic<uint32_t> refcount{1};
        uint32_t bitmap = 0;
        uint64_t edit_id = 0;
        bool is_leaf = false;

        union Payload {
            std::array<Node*, 32> children;
            Value value;
            Payload() {}
            ~Payload() {}
        } payload;

        explicit Node(uint64_t eid, uint32_t bm) noexcept
            : refcount(1), bitmap(bm), edit_id(eid), is_leaf(false) {
            payload.children.fill(nullptr);
        }

        explicit Node(uint64_t eid, const Value& v)
            : refcount(1), bitmap(0), edit_id(eid), is_leaf(true) {
            std::construct_at(&payload.value, v);
        }

        ~Node() {
            if (is_leaf) {
                std::destroy_at(&payload.value);
            }
        }

        Node(const Node&) = delete;
        Node& operator=(const Node&) = delete;
    };

    using Pool = SlabPool<Node>;

    PersistentArray() = default;

    PersistentArray(const PersistentArray& other) noexcept
        : root_(other.root_)
        , pool_(other.pool_)
        , size_(other.size_)
        , height_(other.height_) {
        retain(root_);
    }

    PersistentArray& operator=(const PersistentArray& other) noexcept {
        if (this == &other) return *this;
        retain(other.root_);
        release(root_, pool_);
        root_ = other.root_;
        pool_ = other.pool_;
        size_ = other.size_;
        height_ = other.height_;
        return *this;
    }

    PersistentArray(PersistentArray&& other) noexcept
        : root_(other.root_)
        , pool_(other.pool_)
        , size_(other.size_)
        , height_(other.height_) {
        other.root_ = nullptr;
        other.pool_ = nullptr;
        other.size_ = 0;
        other.height_ = 0;
    }

    PersistentArray& operator=(PersistentArray&& other) noexcept {
        if (this == &other) return *this;
        release(root_, pool_);
        root_ = other.root_;
        pool_ = other.pool_;
        size_ = other.size_;
        height_ = other.height_;
        other.root_ = nullptr;
        other.pool_ = nullptr;
        other.size_ = 0;
        other.height_ = 0;
        return *this;
    }

    ~PersistentArray() {
        release(root_, pool_);
        root_ = nullptr;
    }

    static PersistentArray build(std::span<const Value> initial, Pool& pool) {
        PersistentArray arr;
        arr.pool_ = &pool;
        arr.size_ = static_cast<uint32_t>(initial.size());
        arr.height_ = compute_height(arr.size_);
        if (arr.size_ == 0) {
            return arr;
        }
        if (arr.height_ == 0) {
            arr.root_ = pool.create(uint64_t{0}, initial[0]);
            return arr;
        }
        arr.root_ = build_range(initial, 0, arr.size_, (arr.height_ - 1u) * 5u, pool);
        return arr;
    }

    PersistentArray fork() const noexcept {
        return *this;
    }

    const Value& get(uint32_t idx) const noexcept {
        assert(idx < size_ && root_ != nullptr);
        const Node* cur = root_;
        uint32_t lvl = height_;
        while (lvl > 0) {
            const uint32_t shift = (lvl - 1u) * 5u;
            const uint32_t slot = (idx >> shift) & 31u;
            cur = cur->payload.children[slot];
            --lvl;
        }
        return cur->payload.value;
    }

    void set_transient(uint32_t idx, const Value& val, uint64_t edit_id) {
        assert(idx < size_ && root_ != nullptr && pool_ != nullptr);
        root_ = set_recursive(root_, height_, idx, val, edit_id, pool_);
    }

    uint32_t size() const noexcept { return size_; }

    template <typename Equal, typename Fn>
    void diff_against(const PersistentArray& other, Equal&& equal, Fn&& on_diff) const {
        assert(size_ == other.size_);
        if (size_ == 0 || root_ == other.root_) return;
        diff_nodes(root_, other.root_, 0u, height_, equal, on_diff);
    }

private:
    static uint32_t compute_height(uint32_t n) noexcept {
        if (n <= 1u) return 0u;
        uint32_t h = 0;
        uint64_t cap = 1;
        while (cap < n) {
            cap <<= 5u;
            ++h;
        }
        return h;
    }

    static void retain(Node* n) noexcept {
        if (n) {
            n->refcount.fetch_add(1, std::memory_order_relaxed);
        }
    }

    static void release(Node* n, Pool* pool) noexcept {
        if (!n || n->refcount.fetch_sub(1, std::memory_order_acq_rel) != 1u) return;
        if (!n->is_leaf) {
            uint32_t bm = n->bitmap;
            while (bm != 0u) {
                const uint32_t slot = static_cast<uint32_t>(std::countr_zero(bm));
                release(n->payload.children[slot], pool);
                bm &= (bm - 1u);
            }
        }
        pool->destroy(n);
    }

    static Node* build_range(
        std::span<const Value> initial,
        uint32_t begin,
        uint32_t end,
        uint32_t shift,
        Pool& pool
    ) {
        Node* children[32]{};
        uint32_t bitmap = 0;
        const uint32_t step = 1u << shift;
        uint32_t cur = begin;
        for (uint32_t slot = 0; slot < 32u && cur < end; ++slot) {
            const uint32_t sub_end = std::min(end, cur + step);
            bitmap |= (1u << slot);
            if (shift == 0u) {
                children[slot] = pool.create(uint64_t{0}, initial[cur]);
            } else {
                children[slot] = build_range(initial, cur, sub_end, shift - 5u, pool);
            }
            cur = sub_end;
        }
        Node* node = pool.create(uint64_t{0}, bitmap);
        for (uint32_t slot = 0; slot < 32u; ++slot) {
            node->payload.children[slot] = children[slot];
        }
        return node;
    }

    static Node* set_recursive(
        Node* n,
        uint32_t lvl,
        uint32_t idx,
        const Value& val,
        uint64_t edit_id,
        Pool* pool
    ) {
        if (lvl == 0u) {
            if (n->refcount.load(std::memory_order_acquire) == 1u && n->edit_id == edit_id) {
                n->payload.value = val;
                return n;
            }
            Node* copy = pool->create(edit_id, val);
            release(n, pool);
            return copy;
        }

        const uint32_t shift = (lvl - 1u) * 5u;
        const uint32_t slot = (idx >> shift) & 31u;

        if (n->refcount.load(std::memory_order_acquire) == 1u && n->edit_id == edit_id) {
            n->payload.children[slot] = set_recursive(
                n->payload.children[slot], lvl - 1u, idx, val, edit_id, pool);
            return n;
        }

        Node* copy = pool->create(edit_id, n->bitmap);
        uint32_t bm = n->bitmap;
        while (bm != 0u) {
            const uint32_t s = static_cast<uint32_t>(std::countr_zero(bm));
            Node* ch = n->payload.children[s];
            copy->payload.children[s] = ch;
            if (s != slot) {
                retain(ch);
            }
            bm &= (bm - 1u);
        }
        Node* target_child = n->payload.children[slot];
        retain(target_child);
        copy->payload.children[slot] = set_recursive(
            target_child, lvl - 1u, idx, val, edit_id, pool);
        release(n, pool);
        return copy;
    }

    template <typename Equal, typename Fn>
    static void diff_nodes(
        const Node* a,
        const Node* b,
        uint32_t base_idx,
        uint32_t lvl,
        Equal& equal,
        Fn& on_diff
    ) {
        if (a == b) return;
        if (lvl == 0u) {
            if (equal(a->payload.value, b->payload.value)) return;
            on_diff(base_idx, a->payload.value, b->payload.value);
            return;
        }
        const uint32_t shift = (lvl - 1u) * 5u;
        uint32_t bm = a->bitmap | b->bitmap;
        while (bm != 0u) {
            const uint32_t slot = static_cast<uint32_t>(std::countr_zero(bm));
            diff_nodes(
                a->payload.children[slot],
                b->payload.children[slot],
                base_idx + (slot << shift),
                lvl - 1u,
                equal,
                on_diff
            );
            bm &= (bm - 1u);
        }
    }

    Node* root_ = nullptr;
    Pool* pool_ = nullptr;
    uint32_t size_ = 0;
    uint32_t height_ = 0;
};

template <typename State>
struct WorldBatch {
    std::vector<State> worlds;

    void fork_from(const State& seed, std::size_t count) {
        worlds.assign(count, seed);
    }

    template <Machine Sim, typename CmdsFn, typename DataFn>
        requires std::same_as<State, typename Sim::State>
    void step_all(CmdsFn&& cmds_fn, DataFn&& data_fn) {
        for (std::size_t w = 0; w < worlds.size(); ++w) {
            worlds[w] = Sim::transition(std::move(worlds[w]), cmds_fn(w), data_fn(w)).state;
        }
    }
};

} // namespace dog
