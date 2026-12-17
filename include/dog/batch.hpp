#pragma once

#include <algorithm>
#include <execution>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>
#include "dog/world.hpp"

namespace dog {

template<class Seed, class Job, class Run>
auto parallel_map(const Seed& seed, std::span<const Job> jobs, const Run& run) {
    using Value = std::remove_cvref_t<std::invoke_result_t<const Run&, const Seed&, const Job&>>;
    if constexpr (std::is_default_constructible_v<Value> && std::is_move_assignable_v<Value> &&
                  !std::is_same_v<Value, bool>) {
        std::vector<Value> results(jobs.size());
        std::transform(std::execution::par, jobs.begin(), jobs.end(), results.begin(),
                       [&](const Job& job) { return run(seed, job); });
        return results;
    } else {
        std::vector<std::optional<Value>> slots(jobs.size());
        std::for_each(std::execution::par, slots.begin(), slots.end(), [&](auto& slot) {
            slot.emplace(run(seed, jobs[static_cast<std::size_t>(&slot - slots.data())]));
        });
        std::vector<Value> results;
        results.reserve(jobs.size());
        for (auto& slot : slots) results.push_back(std::move(*slot));
        return results;
    }
}

template<Machine Sim, class CmdsFn, class DataFn>
void step_parallel(WorldBatch<typename Sim::State>& batch,
                   const CmdsFn& commands, const DataFn& data) {
    auto& worlds = batch.worlds;
    std::for_each(std::execution::par, worlds.begin(), worlds.end(), [&](auto& world) {
        const auto index = static_cast<std::size_t>(&world - worlds.data());
        world = Sim::transition(std::move(world), commands(index), data(index)).state;
    });
}

}
