#pragma once

#include <algorithm>
#include <execution>
#include <span>
#include <type_traits>
#include <vector>
#include "dog/stream.hpp"

namespace dog {

template<class Seed, class Job, class Run>
auto parallel_map(const Seed& seed, std::span<const Job> jobs, const Run& run) {
    using Value = std::remove_cvref_t<std::invoke_result_t<const Run&, const Seed&, const Job&>>;
    std::vector<std::conditional_t<std::is_same_v<Value, bool>, uint8_t, Value>> results(jobs.size());
    std::transform(std::execution::par, jobs.begin(), jobs.end(), results.begin(),
                   [&](const Job& job) { return run(seed, job); });
    return results;
}

template<LinearSim Sim, class CmdsFn, class DataFn>
void step_parallel(WorldBatch<typename Sim::State>& batch, const Sim& sim,
                   const CmdsFn& commands, const DataFn& data) {
    auto& worlds = batch.worlds;
    std::for_each(std::execution::par, worlds.begin(), worlds.end(), [&](auto& world) {
        const auto index = static_cast<std::size_t>(&world - worlds.data());
        sim.step(world, commands(index), data(index));
    });
}

}
