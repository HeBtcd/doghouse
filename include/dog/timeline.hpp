#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>
#include "dog/world.hpp"
#include "dog/pages.hpp"

namespace dog {

template <typename Cmd>
class CommandLog {
    static constexpr uint32_t width = 64;
    struct Block {
        std::vector<Cmd> commands;
        std::array<std::size_t, width + 1> offsets{};
        void copy_prefix(const Block& from, uint32_t n) {
            std::copy_n(from.offsets.begin(), n + 1, offsets.begin());
            commands.reserve(std::max<std::size_t>(width, offsets[n] + 1));
            commands.assign(from.commands.begin(), from.commands.begin() + offsets[n]);
        }
    };
    detail::Pages<Block, width> pages_;

public:
    void append(std::span<const Cmd> cmds) {
        pages_.append([&](Block& b, uint32_t slot) {
            if (!cmds.empty()) {
                if (!slot) b.commands.reserve(std::max<std::size_t>(width, cmds.size()));
                const auto less = std::less<const Cmd*>{};
                const auto* begin = b.commands.data();
                if (!b.commands.empty() && !less(cmds.data(), begin) && less(cmds.data(), begin + b.commands.size())) {
                    const std::vector<Cmd> copy(cmds.begin(), cmds.end());
                    b.commands.insert(b.commands.end(), copy.begin(), copy.end());
                } else {
                    b.commands.insert(b.commands.end(), cmds.begin(), cmds.end());
                }
            }
            b.offsets[slot + 1] = b.commands.size();
        });
    }

    void truncate(uint32_t tick) { pages_.truncate(tick); }

    uint32_t count() const noexcept { return static_cast<uint32_t>(pages_.size()); }

    std::span<const Cmd> at(uint32_t tick) const {
        assert(tick < count());
        const auto& b = pages_.block(tick);
        const auto slot = tick % width;
        const auto first = b.offsets[slot];
        return std::span<const Cmd>(b.commands).subspan(first, b.offsets[slot + 1] - first);
    }

    CommandLog prefix_clone(uint32_t tick) const {
        CommandLog out(*this);
        out.truncate(tick);
        return out;
    }
};

namespace detail {

template<class T, uint32_t Width>
class Values {
    struct Block {
        std::vector<T> data;
        void copy_prefix(const Block& from, uint32_t n) {
            data.reserve(Width);
            data.insert(data.end(), from.data.begin(), from.data.begin() + n);
        }
    };
    Pages<Block, Width> pages_;

public:
    void append(const T& item) {
        pages_.append([&](Block& b, uint32_t slot) {
            if (!slot) b.data.reserve(Width);
            b.data.push_back(item);
        });
    }

    uint32_t count() const noexcept { return static_cast<uint32_t>(pages_.size()); }
    void truncate(uint32_t n) { pages_.truncate(n); }
    decltype(auto) at(uint32_t i) const { return pages_.block(i).data[i % Width]; }
};

template<class Command>
struct Inputs : Values<Command, 64> {};

template<class T, std::size_t N>
struct Inputs<std::span<const T, N>> : CommandLog<T> {
    std::span<const T, N> at(uint32_t i) const {
        return std::span<const T, N>(CommandLog<T>::at(i));
    }
};

}

template<Machine M>
class Timeline {
public:
    using State = typename M::State;
    using Command = typename M::Command;
    using Data = typename M::Data;
    using Output = typename M::Output;
    using Entry = Result<State, Output>;

    explicit Timeline(Data data = {}, uint32_t stride = 64)
        : data_(std::move(data)), initial_(M::initial(std::as_const(data_))), stride_(stride) {}

    uint32_t tick() const noexcept { return log_.count(); }
    const Data& data() const noexcept { return data_; }
    const State& head() const noexcept { return last_ ? last_->state : initial_; }
    const std::optional<Entry>& last() const noexcept { return last_; }
    decltype(auto) output() const requires (!std::is_void_v<Output>) {
        return (last_.value().output);
    }

    [[nodiscard]] bool push(const Command& cmd) {
        if (tick() == std::numeric_limits<uint32_t>::max()) return false;
        auto next = M::transition(head(), cmd, std::as_const(data_));
        log_.append(cmd);
        last_.emplace(std::move(next));
        checkpoint(tick(), *last_);
        return true;
    }

    std::optional<Command> input(uint32_t step) const {
        if (!step || step > tick()) return std::nullopt;
        return log_.at(step - 1);
    }

    std::optional<Entry> at(uint32_t step) const {
        if (!step || step > tick()) return std::nullopt;
        if (step == tick()) return last_;
        const auto n = stride_ ? step / stride_ : 0;
        const auto base = n * stride_;
        if (base == step) return checkpoints_.at(n - 1);
        const State& start = n ? checkpoints_.at(n - 1).state : initial_;
        return fold(start, base, step, data_, discard);
    }

    std::optional<State> seek(uint32_t step) const {
        if (!step) return initial_;
        if (auto entry = at(step)) return std::move(entry->state);
        return std::nullopt;
    }

    std::optional<Entry> evaluate(uint32_t through, const Data& params) const {
        if (!through || through > tick()) return std::nullopt;
        return fold(M::initial(params), 0, through, params, discard);
    }

    template<class Visitor>
    [[nodiscard]] bool visit(uint32_t after, uint32_t through, Visitor&& emit) const {
        if (after > through || through > tick()) return false;
        if (after != through) fold(*seek(after), after, through, data_, emit);
        return true;
    }

    [[nodiscard]] bool rewind(uint32_t step) {
        if (step > tick()) return false;
        if (step != tick()) {
            last_ = at(step);
            log_.truncate(step);
            checkpoints_.truncate(stride_ ? step / stride_ : 0);
        }
        return true;
    }

    std::optional<Timeline> fork(uint32_t step) const {
        if (step > tick()) return std::nullopt;
        Timeline branch = *this;
        if (step != tick()) (void)branch.rewind(step);
        return branch;
    }

    void refold(const Data& params) {
        Timeline replacement(params, stride_);
        replacement.log_ = log_;
        replacement.last_ = fold(replacement.initial_, 0, tick(), replacement.data_,
            [&](uint32_t n, const Command&, const Entry& entry) { replacement.checkpoint(n, entry); });
        *this = std::move(replacement);
    }

private:
    static void discard(uint32_t, const Command&, const Entry&) {}

    template<class Visitor>
    std::optional<Entry> fold(const State& start, uint32_t after, uint32_t through,
                              const Data& params, Visitor&& emit) const {
        std::optional<Entry> current;
        for (auto n = after; n < through; ++n) {
            const auto& cmd = log_.at(n);
            current.emplace(M::transition(current ? current->state : start, cmd, params));
            emit(n + 1, cmd, std::as_const(*current));
        }
        return current;
    }

    void checkpoint(uint32_t step, const Entry& entry) {
        if (stride_ && step % stride_ == 0) checkpoints_.append(entry);
    }

    Data data_;
    State initial_;
    uint32_t stride_;
    std::optional<Entry> last_;
    detail::Inputs<Command> log_;
    detail::Values<Entry, 8> checkpoints_;
};

}
