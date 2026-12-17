#pragma once

#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>

#include "dog/timeline.hpp"

namespace dog {

template<class State, class Output>
struct Result {
    State state;
    Output output;
    bool operator==(const Result&) const = default;
};

template<class M>
concept Machine = std::is_empty_v<M> && requires(
    const typename M::State& state, const typename M::Command& input,
    const typename M::Data& data
) {
    requires std::equality_comparable<typename M::State>;
    requires std::equality_comparable<typename M::Output>;
    requires std::default_initializable<typename M::Output>;
    { M::initial(data) } noexcept -> std::same_as<typename M::State>;
    { M::transition(state, input, data) } noexcept ->
        std::same_as<Result<typename M::State, typename M::Output>>;
};

template<Machine M>
class Stream {
public:
    using State = typename M::State;
    using Command = typename M::Command;
    using Data = typename M::Data;
    using Output = typename M::Output;
    using Entry = Result<State, Output>;

private:
    struct Adapter {
        using State = Entry;
        using Command = typename M::Command;
        using Data = typename M::Data;

        Entry init(const Data& data) const { return {M::initial(data), {}}; }
        void step(Entry& current, std::span<const Command> batch, const Data& data) const {
            for (const auto& cmd : batch)
                current = M::transition(current.state, cmd, data);
        }
    };

    Timeline<Adapter> history_;
    explicit Stream(Timeline<Adapter>&& history) : history_(std::move(history)) {}

public:
    explicit Stream(const Data& data = {}, uint32_t stride = 64)
        : history_(Adapter{}, data, stride) {}

    uint32_t tick() const noexcept { return history_.tick(); }
    const State& head() const noexcept { return history_.head().state; }
    const Output& output() const noexcept { return history_.head().output; }
    const Data& data() const noexcept { return history_.data(); }

    [[nodiscard]] bool push(Command cmd) {
        if (tick() == std::numeric_limits<uint32_t>::max()) return false;
        history_.step({&cmd, 1});
        return true;
    }

    std::optional<Command> input(uint32_t step) const {
        if (!step || step > tick()) return std::nullopt;
        return history_.log().at(step - 1).front();
    }

    std::optional<Entry> at(uint32_t step) const {
        if (step > tick()) return std::nullopt;
        return history_.seek(step);
    }

    std::optional<Entry> evaluate(uint32_t through, const Data& params) const {
        if (through > tick()) return std::nullopt;
        Entry result{M::initial(params), {}};
        for (uint32_t n = 0; n < through; ++n) {
            result = M::transition(result.state, history_.log().at(n).front(), params);
        }
        return result;
    }

    std::optional<Stream> fork(uint32_t step) const {
        if (step > tick()) return std::nullopt;
        return Stream(history_.fork(step));
    }

    [[nodiscard]] bool rewind(uint32_t step) {
        if (step > tick()) return false;
        history_.rewind(step);
        return true;
    }

    void refold(const Data& params) { history_.refold(params); }

    template<class Visitor>
    [[nodiscard]] bool visit(uint32_t after, uint32_t through, Visitor&& emit) const {
        if (after > through || through > tick()) return false;
        if (after == through) return true;
        auto current = history_.seek(after);
        for (auto n = after; n < through; ++n) {
            const auto& cmd = history_.log().at(n).front();
            current = M::transition(current.state, cmd, data());
            emit(n + 1, cmd, std::as_const(current));
        }
        return true;
    }
};

}
