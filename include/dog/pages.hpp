#pragma once

#include <array>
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
    struct Index;
    using Root = std::shared_ptr<const Index>;
    struct Index {
        std::array<Root, 16> child{};
        std::array<Handle, 16> leaf{};
    };

    Root root_;
    Handle tail_;
    uint32_t level_ = 0;
    uint64_t size_ = 0;

    static Root insert(const Root& root, uint32_t level, uint32_t id, const Handle& page) {
        auto copy = root ? std::make_shared<Index>(*root) : std::make_shared<Index>();
        if (level == 0) copy->leaf[id & 15] = page;
        else {
            auto& next = copy->child[(id >> level) & 15];
            next = insert(next, level - 4, id, page);
        }
        return copy;
    }

    static Root keep(const Root& root, uint32_t level, uint32_t last) {
        const uint32_t slot = (last >> level) & 15;
        auto copy = std::make_shared<Index>();
        if (level == 0) {
            for (uint32_t i = 0; i <= slot; ++i) copy->leaf[i] = root->leaf[i];
        } else {
            for (uint32_t i = 0; i < slot; ++i) copy->child[i] = root->child[i];
            const uint32_t mask = (1u << level) - 1;
            copy->child[slot] = (last & mask) == mask ? root->child[slot]
                : keep(root->child[slot], level - 4, last);
        }
        return copy;
    }

    const Handle& archived(uint32_t id) const {
        const auto* node = root_.get();
        for (uint32_t level = level_; level; level -= 4)
            node = node->child[(id >> level) & 15].get();
        return node->leaf[id & 15];
    }

    void archive(uint32_t id) {
        if ((uint64_t(id) >> (level_ + 4)) != 0) {
            auto parent = std::make_shared<Index>();
            parent->child[0] = root_;
            root_ = parent;
            level_ += 4;
        }
        tail_->sealed.store(true, std::memory_order_relaxed);
        root_ = insert(root_, level_, id, tail_);
    }

public:
    Pages() = default;
    Pages(Pages&&) noexcept = default;
    Pages& operator=(Pages&&) noexcept = default;
    Pages(const Pages& other)
        : root_(other.root_), tail_(other.tail_), level_(other.level_), size_(other.size_) {
        if (tail_) tail_->sealed.store(true, std::memory_order_relaxed);
    }
    Pages& operator=(const Pages& other) {
        if (this != &other) *this = Pages(other);
        return *this;
    }

    uint64_t size() const noexcept { return size_; }

    const Block& block(uint32_t pos) const {
        const uint32_t id = pos / Width;
        if (id == (size_ - 1) / Width) return tail_->data;
        return archived(id)->data;
    }

    template<class Fill>
    void append(Fill fill) {
        const uint32_t used = uint32_t(size_ % Width);
        if (!used) {
            auto next = std::make_shared<Page>();
            fill(next->data, used);
            if (size_) archive(uint32_t(size_ / Width - 1));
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
        const uint32_t id = uint32_t((count - 1) / Width);
        if (id != (size_ - 1) / Width) {
            tail_ = archived(id);
            if (!id) {
                root_.reset();
                level_ = 0;
            } else {
                while (level_ && ((id - 1) >> level_) == 0) {
                    auto left = root_->child[0];
                    root_ = std::move(left);
                    level_ -= 4;
                }
                root_ = keep(root_, level_, id - 1);
            }
        }
        tail_->sealed.store(true, std::memory_order_relaxed);
        size_ = count;
    }
};

}
