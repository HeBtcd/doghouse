#pragma once

#include "dog/map.hpp"
#include <atomic>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <span>
#include <utility>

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

class SlabPool final : public std::pmr::memory_resource {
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
        : pool_({chunk_capacity, 0}, &storage_) {}

private:
    void* do_allocate(std::size_t n, std::size_t alignment) override {
        auto* p = pool_.allocate(n, alignment);
        live_.fetch_add(1, std::memory_order_relaxed);
        return p;
    }

    void do_deallocate(void* p, std::size_t n, std::size_t alignment) override {
        pool_.deallocate(p, n, alignment);
        live_.fetch_sub(1, std::memory_order_relaxed);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }

public:
    std::size_t live_count() const noexcept { return live_.load(std::memory_order_relaxed); }
    std::size_t allocated_bytes() const noexcept { return storage_.bytes.load(std::memory_order_relaxed); }
};

template<class Value>
class PersistentArray {
    PersistentMap<uint64_t, Value> values_;
    std::size_t size_ = 0;

public:
    using Pool = SlabPool;

    static PersistentArray build(std::span<const Value> initial, Pool& pool) {
        PersistentArray result;
        result.values_ = PersistentMap<uint64_t, Value>(&pool);
        result.size_ = initial.size();
        for (std::size_t i = 0; i < initial.size(); ++i) result.values_.set(i, initial[i]);
        return result;
    }

    PersistentArray fork() const noexcept { return *this; }
    std::size_t size() const noexcept { return size_; }

    const Value& get(std::size_t index) const noexcept {
        assert(index < size_);
        return *values_.find(index);
    }

    void set(std::size_t index, const Value& value) {
        assert(index < size_);
        values_.set(index, value);
    }

    template<class Equal, class Emit>
    void diff_against(const PersistentArray& other, Equal&& equal, Emit&& emit) const {
        assert(size_ == other.size_);
        values_.diff_against(other.values_, equal, [&](uint64_t i, const Value* a, const Value* b) {
            emit(i, *a, *b);
        });
    }
};

}
