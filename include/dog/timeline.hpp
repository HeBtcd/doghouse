#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>
#include "dog/world.hpp"

namespace dog {

template <typename Cmd>
class CommandLog {
public:
    CommandLog() = default;

    void append(std::span<const Cmd> cmds) {
        flat_cmds_.insert(flat_cmds_.end(), cmds.begin(), cmds.end());
        tick_offsets_.push_back(static_cast<uint32_t>(flat_cmds_.size()));
    }

    void truncate(uint32_t tick) {
        if (tick >= count()) return;
        flat_cmds_.resize(tick_offsets_[tick]);
        tick_offsets_.resize(static_cast<std::size_t>(tick) + 1u);
    }

    uint32_t count() const noexcept {
        return static_cast<uint32_t>(tick_offsets_.size() - 1u);
    }

    std::span<const Cmd> at(uint32_t tick) const {
        assert(tick < count());
        const uint32_t begin = tick_offsets_[tick];
        const uint32_t end = tick_offsets_[tick + 1u];
        return std::span<const Cmd>(flat_cmds_.data() + begin, end - begin);
    }

    CommandLog prefix_clone(uint32_t tick) const {
        const uint32_t clamped = std::min(tick, count());
        CommandLog out;
        const uint32_t cmd_end = tick_offsets_[clamped];
        out.flat_cmds_.assign(flat_cmds_.begin(), flat_cmds_.begin() + cmd_end);
        out.tick_offsets_.assign(
            tick_offsets_.begin(),
            tick_offsets_.begin() + static_cast<std::ptrdiff_t>(clamped) + 1
        );
        return out;
    }

private:
    std::vector<Cmd> flat_cmds_;
    std::vector<uint32_t> tick_offsets_{0};
};

template <LinearSim Sim>
class Timeline {
public:
    using State = typename Sim::State;
    using Command = typename Sim::Command;
    using Data = typename Sim::Data;

    Timeline(Sim sim, Data data, uint32_t stride = 64)
        : sim_(std::move(sim))
        , data_(std::move(data))
        , head_(sim_.init(data_))
        , stride_(stride > 0 ? stride : 1u) {
        checkpoints_.push_back(head_);
    }

    void step(std::span<const Command> cmds) {
        sim_.step(head_, cmds, data_);
        log_.append(cmds);
        if ((log_.count() % stride_) == 0u) {
            checkpoints_.push_back(head_);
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
        State s = checkpoints_[cp_idx];
        for (uint32_t t = base_tick; t < target; ++t) {
            sim_.step(s, log_.at(t), data_);
        }
        return s;
    }

    void rewind(uint32_t tick) {
        if (tick >= log_.count()) return;
        head_ = seek(tick);
        log_.truncate(tick);
        const std::size_t keep_cps = static_cast<std::size_t>(tick / stride_) + 1u;
        checkpoints_.resize(keep_cps);
    }

    Timeline fork(uint32_t at_tick) const {
        const uint32_t clamped = std::min(at_tick, log_.count());
        CommandLog<Command> child_log = log_.prefix_clone(clamped);
        const std::size_t keep_cps = static_cast<std::size_t>(clamped / stride_) + 1u;
        std::vector<State> child_cps(
            checkpoints_.begin(),
            checkpoints_.begin() + static_cast<std::ptrdiff_t>(keep_cps)
        );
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
        checkpoints_.clear();
        checkpoints_.reserve(static_cast<std::size_t>(n / stride_) + 1u);
        State s = sim_.init(data_);
        checkpoints_.push_back(s);
        for (uint32_t t = 0; t < n; ++t) {
            sim_.step(s, log_.at(t), data_);
            if (((t + 1u) % stride_) == 0u) {
                checkpoints_.push_back(s);
            }
        }
        head_ = std::move(s);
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
        std::vector<State> checkpoints,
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
    std::vector<State> checkpoints_;
    State head_;
    uint32_t stride_;
};

} // namespace dog
