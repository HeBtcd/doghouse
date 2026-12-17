#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <optional>
#include <vector>

#include "expect.hpp"
#include "dog/batch.hpp"
#include "dog/dual.hpp"
#include "dog/frame.hpp"
#include "dog/stream.hpp"
#include "dog/solve.hpp"
#include "dog/timeline.hpp"
#include "dog/view.hpp"
#include "dog/world.hpp"

namespace {

struct Accumulator {
    using Data = int;
    using State = int;
    using Command = int;
    using Output = int;
    static State initial(Data) noexcept { return 0; }
    static dog::Result<State, Output> transition(State current, Command input, Data gain) noexcept {
        return {current + input * gain, input * gain};
    }
};

struct Captured : Accumulator { int hidden{}; };

struct SparseWorld {
    using State = dog::PersistentArray<int>;
    using Command = uint32_t;
    using Data = int;
    using Output = void;
    static State initial(Data) { return {}; }
    static dog::Result<State> transition(State s, Command index, Data value) {
        s.set_transient(index, value, 1);
        return {std::move(s)};
    }
};

void test_parallel_worlds() {
    using Array = SparseWorld::State;
    Array::Pool pool(32);
    {
        std::vector<int> initial(129);
        auto root = Array::build(initial, pool);
        dog::WorldBatch<Array> batch;
        batch.fork_from(root, 512);
        std::vector<uint32_t> locations(batch.worlds.size());
        for (uint32_t round = 0; round < 8; ++round) {
            for (std::size_t i = 0; i < locations.size(); ++i)
                locations[i] = static_cast<uint32_t>((i + round * 17) % initial.size());
            dog::step_parallel<SparseWorld>(batch,
                [&](std::size_t i) { return locations[i]; },
                [round](std::size_t i) { return int(i + 1 + round * 1000); });
            for (std::size_t i = 0; i < locations.size(); ++i) {
                DOG_ASSERT(batch.worlds[i].get(locations[i]) == int(i + 1 + round * 1000));
                DOG_ASSERT(root.get(locations[i]) == 0);
            }
        }
    }
    DOG_ASSERT(pool.live_count() == 0);
    std::cout << "[PASS] test_parallel_worlds\n";
}

void test_paged_history() {
    dog::CommandLog<int> commands;
    for (int n = 0; n < 18001; ++n) {
        std::array<int, 3> sample{n,n+1,n+2};
        commands.append(std::span<const int>(sample).first(std::size_t(n%4)));
    }
    const std::array<int, 2> extra{-1,-2};
    for (auto k : {0u,1u,63u,64u,65u,127u,128u,1023u,1024u,1025u,16384u,16399u,18001u}) {
        auto copy = commands.prefix_clone(k);
        copy.append(extra);
        DOG_ASSERT(copy.count() == k + 1 && copy.at(k)[0] == -1);
        for (uint32_t i = 0; i < k; ++i) {
            DOG_ASSERT(copy.at(i).size() == i%4);
            if (i%4) {
                DOG_ASSERT(copy.at(i).back() == int(i + i%4 - 1));
                if (i/64 + 1 < k/64) DOG_ASSERT(copy.at(i).data() == commands.at(i).data());
            }
        }
    }
    using History = dog::Stream<Accumulator>;
    History base(1, 3);
    for (int i = 0; i < 60000; ++i) DOG_ASSERT(base.push(1));
    std::vector<uint32_t> points{0,1,63,64,65,127,128,1023,1024,1025,1088,
                                16383,16384,16385,16448,49152,59999,60000};
    auto outcomes = dog::parallel_map(base, std::span<const uint32_t>(points),
        [](const History& src, uint32_t n) {
            auto child = src.fork(n);
            DOG_ASSERT(child && child->head() == int(n));
            for (int j = 0; j < 2049; ++j) DOG_ASSERT(child->push(-1));
            DOG_ASSERT(child->seek(n) == int(n));
            DOG_ASSERT(child->at(n).has_value() == (n != 0));
            DOG_ASSERT(child->at(n + 1111)->state == int(n)-1111);
            DOG_ASSERT(child->rewind(n+1) && child->push(3));
            return child->head();
        });
    for (std::size_t i = 0; i < points.size(); ++i) DOG_ASSERT(outcomes[i] == int(points[i]) + 2);
    auto survivor = base.fork(59999);
    DOG_ASSERT(base.rewind(127));
    for (int i = 0; i < 20000; ++i) DOG_ASSERT(base.push(2));
    DOG_ASSERT(base.head() == 40127 && base.at(16385)->state == 32643);
    DOG_ASSERT(survivor->head() == 59999 && survivor->at(16400)->state == 16400);
    survivor->refold(2);
    DOG_ASSERT(survivor->at(51111) == survivor->evaluate(51111, 2));
    DOG_ASSERT(!survivor->evaluate(60000, 2));
    DOG_ASSERT(base.input(128) == 2 && survivor->input(128) == 1);
    std::cout << "[PASS] test_paged_history\n";
}
static_assert(dog::Machine<Accumulator>);
static_assert(dog::Machine<Captured>);

void test_stream() {
    for (auto stride : {0u, 1u, 7u, 64u, 257u}) {
        dog::Stream<Accumulator> s(2, stride);
        DOG_ASSERT(!s.input(0) && !s.input(1) && s.seek(0) == 0 && !s.at(0) && !s.last() && !s.evaluate(0, 2));
        for (int n = 1; n <= 1024; ++n) DOG_ASSERT(s.push(n));
        DOG_ASSERT(!s.at(1025) && !s.rewind(1025) && !s.fork(1025) && s.tick() == 1024);
        for (int n = 1; n <= 1024; ++n) {
            const auto entry = s.at(static_cast<uint32_t>(n));
            DOG_ASSERT(entry && entry->state == n * (n + 1) && entry->output == n * 2);
        }
        auto f = s.fork(8);
        DOG_ASSERT(f && f->rewind(7) && f->push(13) && f->input(8) == 13);
        f->refold(3);
        DOG_ASSERT(f->head() == 123 && f->output() == 39 && s.at(8)->state == 72);
        DOG_ASSERT(f->rewind(0) && !f->last() && !f->input(1) && f->head() == 0);
        std::vector<int> seen;
        const auto record = [&](uint32_t n, int input, const auto& entry) {
            DOG_ASSERT(input == static_cast<int>(n) && entry.output == input * 2);
            seen.push_back(input);
        };
        DOG_ASSERT(s.visit(7, 9, record) && s.visit(9, 9, record) && s.visit(9, 10, record));
        DOG_ASSERT(!s.visit(8, 3, record) && !s.visit(9, 1025, record));
        DOG_ASSERT((seen == std::vector<int>{8, 9, 10}));
        s.refold(3);
        for (int n = 1; n <= 1024; ++n) {
            const auto entry = s.at(static_cast<uint32_t>(n));
            DOG_ASSERT(entry && entry->state == 3 * n * (n + 1) / 2 && entry->output == n * 3);
        }
    }
    const dog::FrameStamp old{1, 5, 1, 0, 1920, 1080, 0, 0};
    auto next = old;
    ++next.frame;
    DOG_ASSERT(next.follows(old));
    next.step += 3;
    DOG_ASSERT(next.follows(old));
    for (int i = 0; i < 8; ++i) {
        auto changed = next;
        switch (i) {
        case 0: ++changed.frame; break;
        case 1: changed.step = 4; break;
        case 2: ++changed.view; break;
        case 3: ++changed.eye; break;
        case 4: ++changed.epoch; break;
        case 5: ++changed.generation; break;
        case 6: ++changed.width; break;
        case 7: ++changed.height; break;
        }
        DOG_ASSERT(!changed.follows(old));
    }
    std::cout << "[PASS] test_stream\n";
}

struct EventMachine {
    struct State { int amount; };
    struct Output {
        explicit Output(int value) : delta(value) {}
        int delta;
    };
    using Data = int;
    using Command = int;

    static State initial(Data base) { return {base}; }
    static dog::Result<State, Output> transition(State s, Command delta, Data) {
        return {{s.amount + delta}, Output(delta)};
    }
};

void test_history_boundaries() {
    dog::Stream<EventMachine> history(8, 2);
    DOG_ASSERT(!history.last() && history.seek(0)->amount == 8);
    DOG_ASSERT(history.push(0) && history.last()->output.delta == 0);
    DOG_ASSERT(history.push(1) && history.push(-1));
    DOG_ASSERT(history.at(2)->state.amount == 9 && history.head().amount == 8);
    DOG_ASSERT(history.evaluate(3, 10)->state.amount == 10);
    DOG_ASSERT(!history.seek(4) && !history.fork(4) && !history.rewind(4));
    std::vector<int> events;
    DOG_ASSERT(history.visit(0, 3, [&](auto, auto, const auto& entry) { events.push_back(entry.output.delta); }));
    DOG_ASSERT((events == std::vector<int>{0, 1, -1}));
    DOG_ASSERT(history.rewind(0) && !history.last() && !history.at(0));

    const std::array<int, 3> jobs{1, -1, 4};
    auto outputs = dog::parallel_map(history, std::span<const int>(jobs), [](const auto& h, int delta) {
        return EventMachine::transition(h.head(), delta, h.data()).output;
    });
    DOG_ASSERT(outputs[0].delta == 1 && outputs[1].delta == -1 && outputs[2].delta == 4);
    auto flags = dog::parallel_map(0, std::span<const int>(jobs), [](int x, int y) { return y > x; });
    static_assert(std::same_as<decltype(flags), std::vector<bool>>);
    DOG_ASSERT(flags[0] && !flags[1] && flags[2]);
}

void test_observations() {
    using A = dog::PersistentArray<double>;
    A::Pool pool;
    auto a = A::build(std::array{0.0}, pool);
    auto b = a.fork();
    b.set_transient(0, -0.0, 1);
    const auto signed_equal = [](double x, double y) { return x == y && std::signbit(x) == std::signbit(y); };
    int changes = 0;
    auto count = [&](auto, auto, auto) { ++changes; };
    a.diff_against(b, std::equal_to<>{}, count);
    DOG_ASSERT(changes == 0);
    a.diff_against(b, signed_equal, count);
    DOG_ASSERT(changes == 1);

    dog::IndexedDeltaView<double> view(1);
    DOG_ASSERT(!view.mark_dirty(1) && view.mark_dirty(0));
    std::optional<double> sample = 0.0;
    const auto read = [&](uint32_t) { return sample; };
    DOG_ASSERT(view.commit(read, signed_equal, count) == 1);
    sample = -0.0;
    DOG_ASSERT(view.mark_dirty(0) && view.mark_dirty(0));
    DOG_ASSERT(view.commit(read, signed_equal, count) == 1);
    sample.reset();
    DOG_ASSERT(view.mark_dirty(0) && view.commit(read, signed_equal, count) == 1);
    DOG_ASSERT(changes == 4);

    const std::array frames{
        dog::FrameStamp{1, 3, 1, 0, 1920, 1080},
        dog::FrameStamp{2, 3, 1, 1, 1920, 1080},
        dog::FrameStamp{3, 5, 1, 1, 1280, 720}
    };
    auto next = frames.back();
    ++next.frame;
    const auto pixels = [](const auto& newer, const auto& older) { return newer.follows(older); };
    const auto exposure = [](const auto& newer, const auto& older) { return newer.same_view(older); };
    DOG_ASSERT(dog::history_suffix(frames, next, pixels).size() == 1);
    DOG_ASSERT(dog::history_suffix(frames, next, exposure).size() == 2);
    ++next.eye;
    DOG_ASSERT(dog::history_suffix(frames, next, exposure).empty());
}

template<class F>
concept AdamCallable = requires(F f) { dog::adam_solve<1>({0.}, {-2.}, {2.}, f); };

void test_solver_boundaries() {
    using Scalar = decltype([](const std::array<double, 1>& p) { return p[0] * p[0]; });
    static_assert(!AdamCallable<Scalar>);
    const auto shifted = [](const auto& p) { return (p[0] - 1.0) * (p[0] - 1.0) - 2.0; };
    auto result = dog::adam_solve<1>({0.}, {-2.}, {2.}, shifted);
    DOG_ASSERT(result.iters > 1 && std::abs(result.params[0] - 1.0) < 1e-6);
    dog::AdamConfig config;
    config.max_iters = 0;
    DOG_ASSERT(!dog::adam_solve<1>({0.}, {-2.}, {2.}, shifted, config).final_loss);

    const auto x = dog::Dual<2>::var(0.0, 0);
    DOG_ASSERT(std::isnan(dog::max(0.0, x).grad[0]) && std::isnan(dog::max(x, 0.0).grad[0]));
    DOG_ASSERT(std::isnan(dog::abs(x).grad[0]) && dog::abs(x).grad[1] == 0.0);
    DOG_ASSERT(dog::min(x, x).grad[0] == 1.0 && std::isnan(dog::clamp(x, 0., 1.).grad[0]));

    dog::MapElitesConfig grid;
    grid.bins_x = grid.bins_y = 2;
    grid.evaluations = 3;
    int n = 0;
    auto sample = [&](uint64_t&) { return ++n; };
    auto mutate = [](int i, uint64_t&) { return i; };
    auto eval = [](int i) { return dog::EvalResult{0.5 * i, 1.0, double(i), 0}; };
    const auto archive = dog::run_map_elites<int>(grid, sample, mutate, eval);
    DOG_ASSERT(archive.evals == 3 && archive.outside == 1 && archive.grid[3]->genotype == 2);
    grid.bins_x = 0;
    try {
        (void)dog::run_map_elites<int>(grid, sample, mutate, eval);
        DOG_ASSERT(false);
    } catch (const std::invalid_argument&) {
        DOG_ASSERT(n == 3);
    }
}

}

int main() {
    test_history_boundaries();
    test_observations();
    test_solver_boundaries();
    test_paged_history();
    test_parallel_worlds();
    test_stream();
}
