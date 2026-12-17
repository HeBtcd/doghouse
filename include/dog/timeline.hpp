#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <span>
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
                b.commands.insert(b.commands.end(), cmds.begin(), cmds.end());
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

template <LinearSim Sim>
class Timeline {
public:
    using State = typename Sim::State;
    using Command = typename Sim::Command;
    using Data = typename Sim::Data;

private:
    static constexpr uint32_t width = 8;
    struct Block {
        std::vector<State> checkpoints;
        void copy_prefix(const Block& from, uint32_t n) {
            checkpoints.reserve(width);
            checkpoints.assign(from.checkpoints.begin(), from.checkpoints.begin() + n);
        }
    };
    using Checkpoints = detail::Pages<Block, width>;

    void checkpoint() {
        checkpoints_.append([&](Block& b, uint32_t slot) {
            if (!slot) b.checkpoints.reserve(width);
            b.checkpoints.push_back(head_);
        });
    }

public:
    Timeline(Sim sim, Data data, uint32_t stride = 64)
        : sim_(std::move(sim))
        , data_(std::move(data))
        , head_(sim_.init(data_))
        , stride_(stride > 0 ? stride : 1u) {
        checkpoint();
    }

    void step(std::span<const Command> cmds) {
        sim_.step(head_, cmds, data_);
        log_.append(cmds);
        if ((log_.count() % stride_) == 0u) {
            checkpoint();
        }
    }

    State seek(uint32_t tick) const {
        const uint32_t total = log_.count();
        const uint32_t target = std::min(tick, total);
        if (target == total) {
            return head_;
        }
        const uint32_t cp_idx = target / stride_;
        const uint32_t base_tick = cp_idx * stride_;
        State s = checkpoints_.block(cp_idx).checkpoints[cp_idx % width];
        for (uint32_t t = base_tick; t < target; ++t) {
            sim_.step(s, log_.at(t), data_);
        }
        return s;
    }

    void rewind(uint32_t tick) {
        if (tick >= log_.count()) return;
        head_ = seek(tick);
        log_.truncate(tick);
        checkpoints_.truncate(uint64_t(tick / stride_) + 1);
    }

    Timeline fork(uint32_t at_tick) const {
        const uint32_t clamped = std::min(at_tick, log_.count());
        CommandLog<Command> child_log = log_.prefix_clone(clamped);
        Checkpoints child_cps = checkpoints_;
        child_cps.truncate(uint64_t(clamped / stride_) + 1);
        State child_head = seek(clamped);
        return Timeline(
            sim_,
            data_,
            std::move(child_log),
            std::move(child_cps),
            std::move(child_head),
            stride_
        );
    }

    void refold(const Data& new_data) {
        data_ = new_data;
        const uint32_t n = log_.count();
        checkpoints_ = {};
        head_ = sim_.init(data_);
        checkpoint();
        for (uint32_t t = 0; t < n; ++t) {
            sim_.step(head_, log_.at(t), data_);
            if ((t + 1u) % stride_ == 0u) checkpoint();
        }
    }

    const State& head() const noexcept { return head_; }
    uint32_t tick() const noexcept { return log_.count(); }
    const Data& data() const noexcept { return data_; }
    const CommandLog<Command>& log() const noexcept { return log_; }

private:
    Timeline(
        Sim sim,
        Data data,
        CommandLog<Command> log,
        Checkpoints checkpoints,
        State head,
        uint32_t stride
    )
        : sim_(std::move(sim))
        , data_(std::move(data))
        , log_(std::move(log))
        , checkpoints_(std::move(checkpoints))
        , head_(std::move(head))
        , stride_(stride) {}

    Sim sim_;
    Data data_;
    CommandLog<Command> log_;
    Checkpoints checkpoints_;
    State head_;
    uint32_t stride_;
};

} // namespace dog
