#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace dog {

template<class Projected>
class IndexedDeltaView {
public:
    explicit IndexedDeltaView(uint32_t capacity)
        : prev_(capacity), pending_(capacity) {
        dirty_.reserve(capacity);
    }

    void reset() {
        for (auto& row : prev_) row.reset();
        for (auto id : dirty_) pending_[id] = 0;
        dirty_.clear();
    }

    [[nodiscard]] bool mark_dirty(uint32_t id) {
        if (id >= prev_.size()) return false;
        if (!pending_[id]) {
            pending_[id] = 1;
            dirty_.push_back(id);
        }
        return true;
    }

    template<class Eval, class Equal, class Emit>
    std::size_t commit(Eval&& eval, Equal&& equal, Emit&& emit) {
        std::sort(dirty_.begin(), dirty_.end());
        std::size_t emitted = 0;
        for (auto id : dirty_) {
            pending_[id] = 0;
            auto& old = prev_[id];
            std::optional<Projected> next = eval(id);
            if (!old && !next) continue;
            if (old && next && equal(*old, *next)) continue;
            emit(id, old ? &*old : nullptr, next ? &*next : nullptr);
            if (next) old.emplace(std::move(*next));
            else old.reset();
            ++emitted;
        }
        dirty_.clear();
        return emitted;
    }

private:
    std::vector<std::optional<Projected>> prev_;
    std::vector<uint8_t> pending_;
    std::vector<uint32_t> dirty_;
};

}
