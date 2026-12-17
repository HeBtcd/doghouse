#pragma once

#include "dog/map.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>

namespace dog::detail {

template<class Block, uint32_t Width>
class Pages {
    struct Page {
        std::atomic<bool> sealed{false};
        Block data;
    };
    using Handle = std::shared_ptr<Page>;
    PersistentMap<uint64_t, Handle> archive_;
    Handle tail_;
    uint64_t size_ = 0;

public:
    Pages() = default;
    Pages(Pages&&) noexcept = default;
    Pages& operator=(Pages&&) noexcept = default;
    Pages(const Pages& other)
        : archive_(other.archive_), tail_(other.tail_), size_(other.size_) {
        if (tail_) tail_->sealed.store(true, std::memory_order_relaxed);
    }
    Pages& operator=(const Pages& other) {
        if (this != &other) *this = Pages(other);
        return *this;
    }

    uint64_t size() const noexcept { return size_; }

    const Block& block(uint64_t pos) const {
        const auto id = pos / Width;
        if (id == (size_ - 1) / Width) return tail_->data;
        return (*archive_.find(id))->data;
    }

    template<class Fill>
    void append(Fill fill) {
        const uint32_t used = uint32_t(size_ % Width);
        if (!used) {
            auto next = std::make_shared<Page>();
            fill(next->data, used);
            if (size_) archive_.set(size_ / Width - 1, tail_);
            tail_ = std::move(next);
        } else if (tail_->sealed.load(std::memory_order_relaxed)) {
            auto next = std::make_shared<Page>();
            next->data.copy_prefix(tail_->data, used);
            fill(next->data, used);
            tail_ = std::move(next);
        } else {
            fill(tail_->data, used);
        }
        ++size_;
    }

    void truncate(uint64_t count) {
        if (count >= size_) return;
        if (!count) {
            *this = Pages{};
            return;
        }
        const auto id = (count - 1) / Width;
        if (id != (size_ - 1) / Width) {
            tail_ = *archive_.find(id);
            archive_.truncate(id);
        }
        tail_->sealed.store(true, std::memory_order_relaxed);
        size_ = count;
    }
};

}
