#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace dog {

template <typename Projected>
class IndexedDeltaView {
public:
    explicit IndexedDeltaView(uint32_t capacity)
        : capacity_(capacity)
        , active_(capacity, 0u)
        , prev_(capacity)
        , seen_gen_(capacity, 0u) {
        dirty_.reserve(capacity);
    }

    void reset() {
        std::fill(active_.begin(), active_.end(), uint8_t{0});
        std::fill(seen_gen_.begin(), seen_gen_.end(), uint32_t{0});
        dirty_.clear();
        gen_ = 1u;
    }

    void mark_dirty(uint32_t id) {
        if (id >= capacity_) return;
        if (seen_gen_[id] != gen_) {
            seen_gen_[id] = gen_;
            dirty_.push_back(id);
        }
    }

    template <typename EvalFn, typename EmitFn>
    std::size_t commit(EvalFn&& eval_fn, EmitFn&& emit_fn) {
        if (dirty_.empty()) return 0;

        std::sort(dirty_.begin(), dirty_.end());
        std::size_t emitted = 0;

        for (uint32_t id : dirty_) {
            Projected next{};
            const bool is_active = static_cast<bool>(eval_fn(id, next));
            const bool was_active = (active_[id] != 0u);

            if (was_active && !is_active) {
                emit_fn(id, &prev_[id], nullptr);
                active_[id] = 0u;
                ++emitted;
            } else if (!was_active && is_active) {
                emit_fn(id, nullptr, &next);
                prev_[id] = std::move(next);
                active_[id] = 1u;
                ++emitted;
            } else if (was_active && is_active) {
                if (!(prev_[id] == next)) {
                    emit_fn(id, &prev_[id], &next);
                    prev_[id] = std::move(next);
                    ++emitted;
                }
            }
        }

        dirty_.clear();
        if (++gen_ == 0u) {
            std::fill(seen_gen_.begin(), seen_gen_.end(), uint32_t{0});
            gen_ = 1u;
        }
        return emitted;
    }

private:
    uint32_t capacity_ = 0;
    std::vector<uint8_t> active_;
    std::vector<Projected> prev_;
    std::vector<uint32_t> seen_gen_;
    std::vector<uint32_t> dirty_;
    uint32_t gen_ = 1u;
};

} // namespace dog
