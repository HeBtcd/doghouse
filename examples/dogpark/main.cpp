#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#include "arena.hpp"
#include "dog/dual.hpp"
#include "dog/solve.hpp"
#include "dog/timeline.hpp"
#include "dog/view.hpp"
#include "dog/world.hpp"

namespace {

using namespace dogpark;

uint64_t splitmix64(uint64_t& state) noexcept {
    uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

uint32_t splitmix32(uint32_t x) noexcept {
    x += 0x9e3779b9u;
    x = (x ^ (x >> 16)) * 0x85ebca6bu;
    x = (x ^ (x >> 13)) * 0xc2b2ae35u;
    return x ^ (x >> 16);
}

double rand_uniform(uint64_t& rng, double lo, double hi) noexcept {
    const double u = static_cast<double>(splitmix64(rng) >> 11) * (1.0 / 9007199254740992.0);
    return lo + (hi - lo) * u;
}

int32_t rand_int(uint64_t& rng, int32_t lo, int32_t hi) noexcept {
    const uint64_t span = static_cast<uint64_t>(hi - lo + 1);
    return lo + static_cast<int32_t>(splitmix64(rng) % span);
}

uint64_t hash_mix(uint64_t h, uint64_t v) noexcept {
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
}

int32_t fill_commands(uint32_t stream_id, int32_t tick, ArenaCommand* out) noexcept {
    const uint32_t h = splitmix32(stream_id * 1315423911u ^ static_cast<uint32_t>(tick + 17));
    int32_t n = 0;
    const double dx = static_cast<double>(static_cast<int32_t>(h & 255u) - 128) / 128.0;
    const double dz = static_cast<double>(static_cast<int32_t>((h >> 8) & 255u) - 128) / 128.0;
    out[n++] = ArenaCommand{CommandKind::Move, dx, dz, 0};

    const uint32_t op = (h >> 16) & 15u;
    if (op < 4u) out[n++] = ArenaCommand{CommandKind::BufferAttack, 0.0, 0.0, 0};
    else if (op == 4u) out[n++] = ArenaCommand{CommandKind::ToggleDoor, 0.0, 0.0, 0};
    else if (op == 5u) out[n++] = ArenaCommand{CommandKind::StartChannel, 0.0, 0.0, 0};
    else if (op == 6u) out[n++] = ArenaCommand{CommandKind::InterruptChannel, 0.0, 0.0, 0};
    else if (op == 7u) out[n++] = ArenaCommand{CommandKind::TriggerAura, 0.0, 0.0, 0};

    if (((h >> 20) & 31u) == 0u) {
        out[n++] = ArenaCommand{CommandKind::SwapSkin, 0.0, 0.0, static_cast<int32_t>((h >> 25) % 3u)};
    }
    return n;
}

std::vector<std::vector<ArenaCommand>> make_combat_script(int32_t num_ticks) {
    std::vector<std::vector<ArenaCommand>> ticks(static_cast<std::size_t>(num_ticks));
    for (int32_t t = 0; t < num_ticks; ++t) {
        auto& cmds = ticks[static_cast<std::size_t>(t)];
        if (t == 0) {
            cmds.push_back({CommandKind::TriggerAura, 0.0, 0.0, 0});
            cmds.push_back({CommandKind::Move, 1.0, 0.2, 0});
            cmds.push_back({CommandKind::BufferAttack, 0.0, 0.0, 0});
        } else if (t <= 3) {
            cmds.push_back({CommandKind::Move, 1.0, 0.0, 0});
            if (t == 1 || t == 3) cmds.push_back({CommandKind::BufferAttack, 0.0, 0.0, 0});
        } else if (t == 4) {
            cmds.push_back({CommandKind::ToggleDoor, 0.0, 0.0, 0});
            cmds.push_back({CommandKind::Move, 1.0, 0.0, 0});
        } else if (t <= 17) {
            cmds.push_back({CommandKind::Move, 1.0, 0.0, 0});
            if (t % 2 == 1) cmds.push_back({CommandKind::BufferAttack, 0.0, 0.0, 0});
            if (t == 6) cmds.push_back({CommandKind::StartChannel, 0.0, 0.0, 0});
            if (t == 9) cmds.push_back({CommandKind::InterruptChannel, 0.0, 0.0, 0});
            if (t == 12) cmds.push_back({CommandKind::TriggerAura, 0.0, 0.0, 0});
        } else if (t <= 35) {
            cmds.push_back({CommandKind::Move, 0.0, 0.0, 0});
            if (t % 2 == 0) cmds.push_back({CommandKind::BufferAttack, 0.0, 0.0, 0});
            if (t == 22) cmds.push_back({CommandKind::TriggerAura, 0.0, 0.0, 0});
        } else if (t <= 45) {
            cmds.push_back({CommandKind::Move, -0.8, 0.6, 0});
            if (t % 3 == 0) cmds.push_back({CommandKind::BufferAttack, 0.0, 0.0, 0});
            if (t == 40) cmds.push_back({CommandKind::TriggerAura, 0.0, 0.0, 0});
            if (t == 43) cmds.push_back({CommandKind::StartChannel, 0.0, 0.0, 0});
        } else if (t <= 55) {
            cmds.push_back({CommandKind::Move, 0.5, -0.8, 0});
            if (t % 3 == 0) cmds.push_back({CommandKind::BufferAttack, 0.0, 0.0, 0});
            if (t == 52) cmds.push_back({CommandKind::TriggerAura, 0.0, 0.0, 0});
        } else {
            cmds.push_back({CommandKind::Move, 0.0, 0.0, 0});
            if (t % 4 == 0) cmds.push_back({CommandKind::BufferAttack, 0.0, 0.0, 0});
            if (t == 60) cmds.push_back({CommandKind::TriggerAura, 0.0, 0.0, 0});
        }
    }
    return ticks;
}

void run_soa_batch_showcase() {
    constexpr std::size_t kBranches = 1024;
    constexpr int32_t kPrefixTicks = 100;
    constexpr int32_t kBranchTicks = 500;

    const ArenaData base_data{};
    ArenaState seed = ArenaSim::initial(base_data);
    std::array<ArenaCommand, 4> cmd_buf{};

    for (int32_t t = 0; t < kPrefixTicks; ++t) {
        const int32_t n = fill_commands(0u, t, cmd_buf.data());
        seed = ArenaSim::transition(seed, std::span<const ArenaCommand>(cmd_buf.data(), static_cast<std::size_t>(n)), base_data).state;
    }

    std::vector<ArenaData> branch_data(kBranches);
    for (std::size_t w = 0; w < kBranches; ++w) {
        ArenaData d = base_data;
        const uint32_t h = splitmix32(static_cast<uint32_t>(w + 1u));
        d.move_speed = 4.0 + static_cast<double>(h & 31u) * 0.1;
        d.power_scale = 1.0 + static_cast<double>((h >> 5) & 15u) * 0.05;
        d.camera_frequency = 2.0 + static_cast<double>((h >> 9) & 15u) * 0.15;
        d.camera_damping = 0.75 + static_cast<double>((h >> 13) & 7u) * 0.08;
        branch_data[w] = d;
    }

    ArenaBatchSoA batch;
    const auto t0 = std::chrono::steady_clock::now();
    batch.fork_from(seed, kBranches);
    const auto t_fork = std::chrono::steady_clock::now();

    std::vector<ArenaCommand> per_world_cmds(kBranches * 4u);
    std::vector<int32_t> per_world_cnt(kBranches);

    for (int32_t t = 0; t < kBranchTicks; ++t) {
        for (std::size_t w = 0; w < kBranches; ++w) {
            per_world_cnt[w] = fill_commands(static_cast<uint32_t>(w + 1u), kPrefixTicks + t, &per_world_cmds[w * 4u]);
        }
        batch.step_all(
            [&](std::size_t w) {
                return std::span<const ArenaCommand>(&per_world_cmds[w * 4u], static_cast<std::size_t>(per_world_cnt[w]));
            },
            [&](std::size_t w) -> const ArenaData& { return branch_data[w]; }
        );
    }
    const auto t1 = std::chrono::steady_clock::now();

    uint64_t digest = 14695981039346656037ULL;
    for (std::size_t w = 0; w < kBranches; ++w) {
        digest = hash_mix(digest, batch.checksum[w]);
    }
    const double fork_ms = std::chrono::duration<double, std::milli>(t_fork - t0).count();
    const double step_s = std::chrono::duration<double>(t1 - t_fork).count();
    const double total_ticks = static_cast<double>(kBranches) * static_cast<double>(kBranchTicks);
    std::cout << "[1] ArenaBatchSoA (1024x500): fork=" << std::fixed << std::setprecision(3) << fork_ms
              << " ms | throughput=" << std::setprecision(2) << (total_ticks / step_s / 1e6)
              << " M ticks/s | digest=0x" << std::hex << digest << std::dec << "\n";
}

void run_persistent_branch_showcase() {
    constexpr uint32_t kEntities = 256;
    constexpr std::size_t kBranches = 128;
    constexpr int32_t kTicks = 200;
    constexpr uint32_t kActivePerTick = 13;

    const ArenaData data{};
    dog::PersistentArray<ArenaState>::Pool pool(1024);

    std::size_t diff_count = 0;
    std::size_t active_bytes = 0;
    uint64_t digest = 14695981039346656037ULL;
    const auto t0 = std::chrono::steady_clock::now();
    {
        std::vector<ArenaState> init_states(kEntities);
        for (uint32_t i = 0; i < kEntities; ++i) {
            ArenaState s = ArenaSim::initial(data);
            s.hero_x = 1.0 + static_cast<double>(i % 16u) * 0.45;
            s.hero_z = -2.0 + static_cast<double>((i / 16u) % 9u) * 0.5;
            s.camera_x = s.hero_x;
            s.camera_target_x = s.hero_x;
            s.skin_tier = static_cast<int32_t>(i % 3u);
            s.checksum = ArenaSim::compute_checksum(s);
            init_states[i] = s;
        }

        const auto root = dog::PersistentArray<ArenaState>::build(init_states, pool);
        std::vector<dog::PersistentArray<ArenaState>> branches;
        branches.reserve(kBranches);
        for (std::size_t b = 0; b < kBranches; ++b) {
            branches.push_back(root.fork());
        }

        std::array<ArenaCommand, 4> cmd_buf{};
        for (int32_t t = 0; t < kTicks; ++t) {
            for (std::size_t b = 0; b < kBranches; ++b) {
                const uint32_t base = (static_cast<uint32_t>(b) * 37u + static_cast<uint32_t>(t) * 7u) % kEntities;
                for (uint32_t k = 0; k < kActivePerTick; ++k) {
                    const uint32_t id = (base + k) % kEntities;
                    ArenaState s = branches[b].get(id);
                    const int32_t n = fill_commands(static_cast<uint32_t>(b) * 1009u + id, t, cmd_buf.data());
                    s = ArenaSim::transition(s, std::span<const ArenaCommand>(cmd_buf.data(), static_cast<std::size_t>(n)), data).state;
                    branches[b].set(id, s);
                }
            }
        }

        active_bytes = pool.allocated_bytes();
        branches[0].diff_against(root, std::equal_to<>{}, [&](uint64_t, const ArenaState&, const ArenaState&) {
            ++diff_count;
        });
        for (std::size_t b = 0; b < kBranches; ++b) {
            digest = hash_mix(digest, branches[b].get(static_cast<uint32_t>((b * 17u) % kEntities)).checksum);
        }
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "[2] PersistentArray (256-ent x 128x200 sparse): wall=" << std::fixed << std::setprecision(2) << ms
              << " ms | diff(b0,root)=" << diff_count << " | live_nodes_after_drop=" << pool.live_count()
              << " | active_pool_bytes=" << active_bytes << " | retained_pool_bytes=" << pool.allocated_bytes() << " | digest=0x" << std::hex << digest << std::dec << "\n";
}

void run_dbsp_view_showcase() {
    constexpr uint32_t kEntities = 1000;
    constexpr int32_t kTicks = 1000;
    constexpr uint32_t kMutPerTick = 50;

    const ArenaData data{};
    std::vector<ArenaState> entities(kEntities);
    for (uint32_t i = 0; i < kEntities; ++i) {
        ArenaState s = ArenaSim::initial(data);
        s.hero_x = 1.0 + static_cast<double>(i % 20u) * 0.4;
        s.hero_z = -2.5 + static_cast<double>((i / 20u) % 10u) * 0.55;
        s.skin_tier = static_cast<int32_t>(i % 3u);
        s.checksum = ArenaSim::compute_checksum(s);
        entities[i] = s;
    }

    dog::IndexedDeltaView<ArenaViewRow> view(kEntities);
    for (uint32_t i = 0; i < kEntities; ++i) {
        (void)view.mark_dirty(i);
    }
    std::size_t init_deltas = view.commit(
        [&](uint32_t id) { return project_arena_row(entities[id]); },
        std::equal_to<>{},
        [](uint32_t, const ArenaViewRow*, const ArenaViewRow*) {}
    );

    uint64_t delta_checksum = 14695981039346656037ULL;
    std::size_t total_deltas = 0;
    std::array<ArenaCommand, 4> cmd_buf{};

    const auto t0 = std::chrono::steady_clock::now();
    for (int32_t t = 0; t < kTicks; ++t) {
        for (uint32_t k = 0; k < kMutPerTick; ++k) {
            const uint32_t id = (static_cast<uint32_t>(t) * 53u + k * 19u) % kEntities;
            const int32_t n = fill_commands(id, t, cmd_buf.data());
            entities[id] = ArenaSim::transition(entities[id], std::span<const ArenaCommand>(cmd_buf.data(), static_cast<std::size_t>(n)), data).state;
            (void)view.mark_dirty(id);
        }
        total_deltas += view.commit(
            [&](uint32_t id) { return project_arena_row(entities[id]); },
            std::equal_to<>{},
            [&](uint32_t id, const ArenaViewRow* old_ptr, const ArenaViewRow* new_ptr) {
                delta_checksum = hash_mix(delta_checksum, id);
                delta_checksum = hash_mix(delta_checksum, old_ptr ? 1ULL : 0ULL);
                if (new_ptr) {
                    delta_checksum = hash_mix(delta_checksum, static_cast<uint64_t>(new_ptr->hero_asset));
                    delta_checksum = hash_mix(delta_checksum, static_cast<uint64_t>(new_ptr->door_asset));
                    delta_checksum = hash_mix(delta_checksum, new_ptr->aura_active ? 1ULL : 0ULL);
                }
            }
        );
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double us_per_tick = std::chrono::duration<double, std::micro>(t1 - t0).count() / static_cast<double>(kTicks);
    std::cout << "[3] IndexedDeltaView (1000-ent, 5%/tick, 1000 ticks): init=" << init_deltas
              << " | deltas=" << total_deltas << " | mean=" << std::fixed << std::setprecision(2) << us_per_tick
              << " us/tick | digest=0x" << std::hex << delta_checksum << std::dec << "\n";
}

void run_map_elites_and_refold_showcase() {
    constexpr int32_t kScriptTicks = 80;
    const auto script = make_combat_script(kScriptTicks);

    dog::MapElitesConfig cfg{};
    cfg.bins_x = 24;
    cfg.bins_y = 20;
    cfg.init_samples = 1024;
    cfg.evaluations = 30000;
    cfg.min_x = 0.0;
    cfg.max_x = 3600.0;
    cfg.min_y = 0.0;
    cfg.max_y = 0.80;

    auto sample_fn = [](uint64_t& rng) -> ArenaData {
        ArenaData d{};
        d.move_speed = rand_uniform(rng, 1.0, 16.0);
        d.power_scale = rand_uniform(rng, 0.3, 3.0);
        d.windup_ticks = rand_int(rng, 1, 8);
        d.cooldown_ticks = rand_int(rng, 0, 10);
        d.aura_period_ticks = rand_int(rng, 1, 6);
        d.camera_frequency = rand_uniform(rng, 0.4, 8.0);
        d.camera_damping = rand_uniform(rng, 0.15, 2.5);
        return d;
    };

    auto mutate_fn = [&](const ArenaData& parent, uint64_t& rng) -> ArenaData {
        ArenaData d = parent;
        const int32_t muts = rand_int(rng, 1, 3);
        for (int32_t m = 0; m < muts; ++m) {
            switch (rand_int(rng, 0, 6)) {
            case 0: d.move_speed = std::clamp(d.move_speed + rand_uniform(rng, -3.5, 3.5), 1.0, 16.0); break;
            case 1: d.power_scale = std::clamp(d.power_scale + rand_uniform(rng, -0.6, 0.6), 0.3, 3.0); break;
            case 2: d.windup_ticks = std::clamp(d.windup_ticks + rand_int(rng, -2, 2), 1, 8); break;
            case 3: d.cooldown_ticks = std::clamp(d.cooldown_ticks + rand_int(rng, -2, 2), 0, 10); break;
            case 4: d.aura_period_ticks = std::clamp(d.aura_period_ticks + rand_int(rng, -2, 2), 1, 6); break;
            case 5: d.camera_frequency = std::clamp(d.camera_frequency + rand_uniform(rng, -1.8, 1.8), 0.4, 8.0); break;
            default: d.camera_damping = std::clamp(d.camera_damping + rand_uniform(rng, -0.5, 0.5), 0.15, 2.5); break;
            }
        }
        return d;
    };

    auto eval_fn = [&](const ArenaData& d) -> dog::EvalResult {
        ArenaState s = ArenaSim::initial(d);
        int32_t settled = 0;
        double mobility = 0.0;
        double cam_sq = 0.0;
        for (int32_t t = 0; t < kScriptTicks; ++t) {
            const double px = s.hero_x;
            const double pz = s.hero_z;
            s = ArenaSim::transition(s, script[static_cast<std::size_t>(t)], d).state;
            const double dx = s.hero_x - px;
            const double dz = s.hero_z - pz;
            mobility += std::sqrt(dx * dx + dz * dz);
            if (s.camera_settled != 0) ++settled;
            const double err = s.camera_x - s.hero_x;
            cam_sq += err * err;
        }
        const double cam_rmse = std::sqrt(cam_sq / static_cast<double>(kScriptTicks));
        const double fit = mobility - 12.0 * cam_rmse
                         - 10.0 * static_cast<double>(s.door_blocked_count)
                         - 4.0 * static_cast<double>(s.barrier_blocked_count);
        return dog::EvalResult{
            s.total_damage_dealt,
            static_cast<double>(settled) / static_cast<double>(kScriptTicks),
            fit,
            s.checksum
        };
    };

    const auto me_t0 = std::chrono::steady_clock::now();
    const auto me = dog::run_map_elites<ArenaData>(cfg, sample_fn, mutate_fn, eval_fn);
    const auto me_t1 = std::chrono::steady_clock::now();
    const double me_wall_ms = std::chrono::duration<double, std::milli>(me_t1 - me_t0).count();

    // Pick a high-damage, crisp-camera elite and refold a live Timeline
    const dog::ArchiveCell<ArenaData>* elite = nullptr;
    for (uint32_t by = 12; by < me.bins_y; ++by) {
        for (uint32_t bx = 16; bx < me.bins_x; ++bx) {
            const auto& cell = me.grid[static_cast<std::size_t>(by) * me.bins_x + bx];
            if (cell && (!elite || cell->eval.fitness > elite->eval.fitness)) elite = &*cell;
        }
    }

    if (!elite) {
        std::cout << "[4] No elite in the requested region\n";
        return;
    }
    dog::Timeline<ArenaSim> tl(ArenaData{}, 16u);
    for (int32_t t = 0; t < kScriptTicks; ++t) {
        (void)tl.push(script[static_cast<std::size_t>(t)]);
    }
    const double base_dmg = tl.head().total_damage_dealt;
    auto forked = tl.fork(40u).value();
    forked.refold(elite->genotype);
    for (int32_t t = 40; t < kScriptTicks; ++t) {
        (void)forked.push(script[static_cast<std::size_t>(t)]);
    }
    const double cov_pct = 100.0 * static_cast<double>(me.filled) / static_cast<double>(me.bins_x * me.bins_y);
    std::cout << "[4] MAP-Elites + Timeline::refold: cells=" << me.filled << "/" << (me.bins_x * me.bins_y)
              << " (" << std::fixed << std::setprecision(1) << cov_pct << "%) | wall="
              << std::setprecision(1) << me_wall_ms << " ms | base_dmg=" << base_dmg
              << " -> refolded_elite_dmg=" << forked.head().total_damage_dealt
              << " | checksum=0x" << std::hex << forked.head().checksum << std::dec << "\n";
}

void run_adam_camera_showcase() {
    constexpr int32_t kHorizon = 20;
    ArenaData hero_data{};
    hero_data.move_speed = 10.0;
    ArenaState s = ArenaSim::initial(hero_data);
    std::vector<double> hero_x(kHorizon);
    for (int32_t t = 0; t < kHorizon; ++t) {
        std::array<ArenaCommand, 1> cmd{{{CommandKind::Move, 1.0, 0.0, 0}}};
        const std::span<const ArenaCommand> sp = (t == 0) ? std::span<const ArenaCommand>(cmd) : std::span<const ArenaCommand>{};
        s = ArenaSim::transition(s, sp, hero_data).state;
        hero_x[static_cast<std::size_t>(t)] = s.hero_x;
    }

    auto rollout_primal = [&](double f, double d, double r) {
        std::vector<double> out(kHorizon);
        dynamics::DynamicsState<double> cam{1.5, 0.0};
        const dynamics::DynamicsDef<double> def{f, d, r};
        double prev = 1.5;
        for (int32_t t = 0; t < kHorizon; ++t) {
            const double next = hero_x[static_cast<std::size_t>(t)];
            const double delta = next - prev;
            cam = dynamics::kick(cam, delta, def);
            cam = dynamics::step(dynamics::DynamicsState<double>{next, delta / hero_data.dt}, cam, def, hero_data.dt);
            prev = next;
            out[static_cast<std::size_t>(t)] = cam.value;
        }
        return out;
    };

    const auto target = rollout_primal(1.75, 0.62, -0.28);

    dog::AdamConfig acfg{};
    acfg.lr = 0.08;
    acfg.max_iters = 400;
    acfg.tol_loss = 1e-16;
    acfg.tol_grad = 1e-10;

    const auto adam_t0 = std::chrono::steady_clock::now();
    const auto res = dog::adam_solve<3>(
        {2.5, 1.0, 0.0},
        {0.1, 0.05, -3.0},
        {12.0, 5.0, 3.0},
        [&](const std::array<dog::Dual<3>, 3>& p) -> dog::Dual<3> {
            const dynamics::DynamicsDef<dog::Dual<3>> def{p[0], p[1], p[2]};
            dynamics::DynamicsState<dog::Dual<3>> cam{dog::Dual<3>(1.5), dog::Dual<3>(0.0)};
            double prev = 1.5;
            dog::Dual<3> sum_sq(0.0);
            for (int32_t t = 0; t < kHorizon; ++t) {
                step_camera_dual<3>(cam, prev, hero_x[static_cast<std::size_t>(t)], def, hero_data.dt);
                const dog::Dual<3> err = cam.value - target[static_cast<std::size_t>(t)];
                sum_sq += err * err;
            }
            return sum_sq * (0.5 / static_cast<double>(kHorizon));
        },
        acfg
    );
    const auto adam_t1 = std::chrono::steady_clock::now();
    const double adam_wall_ms = std::chrono::duration<double, std::milli>(adam_t1 - adam_t0).count();

    const auto solved = rollout_primal(res.params[0], res.params[1], res.params[2]);
    double mse = 0.0;
    for (int32_t t = 0; t < kHorizon; ++t) {
        const double e = solved[static_cast<std::size_t>(t)] - target[static_cast<std::size_t>(t)];
        mse += e * e;
    }
    const double rmse = std::sqrt(mse / static_cast<double>(kHorizon));

    std::cout << "[5] Dual<3> + Adam Inverse Camera: iters=" << res.iters
              << " | wall=" << std::fixed << std::setprecision(3) << adam_wall_ms
              << " ms | RMSE=" << std::scientific << std::setprecision(3) << rmse << std::fixed
              << " | solved=(" << std::setprecision(5) << res.params[0] << ", "
              << res.params[1] << ", " << res.params[2] << ")\n";
}

uint32_t crc32_update(uint32_t crc, const uint8_t* data, std::size_t len) noexcept {
    crc = ~crc;
    for (std::size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
        }
    }
    return ~crc;
}

void write_be32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xffu));
    out.push_back(static_cast<uint8_t>(v & 0xffu));
}

void write_png_chunk(std::vector<uint8_t>& out, const char tag[4], const uint8_t* payload, std::size_t len) {
    write_be32(out, static_cast<uint32_t>(len));
    out.insert(out.end(), tag, tag + 4);
    if (len > 0) out.insert(out.end(), payload, payload + len);
    uint32_t crc = crc32_update(0u, reinterpret_cast<const uint8_t*>(tag), 4);
    if (len > 0) crc = crc32_update(crc, payload, len);
    write_be32(out, crc);
}

bool write_png_rgba(const std::filesystem::path& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba) {
    const std::size_t stride = static_cast<std::size_t>(w) * 4u;
    const std::size_t raw_len = static_cast<std::size_t>(h) * (1u + stride);
    std::vector<uint8_t> raw(raw_len);
    for (uint32_t y = 0; y < h; ++y) {
        const std::size_t dst = static_cast<std::size_t>(y) * (1u + stride);
        raw[dst] = 0u;
        std::memcpy(&raw[dst + 1u], &rgba[static_cast<std::size_t>(y) * stride], stride);
    }

    uint32_t s1 = 1u;
    uint32_t s2 = 0u;
    for (uint8_t byte : raw) {
        s1 = (s1 + byte) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    const uint32_t adler = (s2 << 16) | s1;

    std::vector<uint8_t> zlib;
    zlib.reserve(raw_len + 64u);
    zlib.push_back(0x78u);
    zlib.push_back(0x01u);
    std::size_t pos = 0;
    while (pos < raw_len) {
        const std::size_t blk = std::min<std::size_t>(65535u, raw_len - pos);
        const bool last = (pos + blk == raw_len);
        zlib.push_back(last ? 0x01u : 0x00u);
        zlib.push_back(static_cast<uint8_t>(blk & 0xffu));
        zlib.push_back(static_cast<uint8_t>((blk >> 8) & 0xffu));
        const uint16_t nlen = static_cast<uint16_t>(~static_cast<uint16_t>(blk));
        zlib.push_back(static_cast<uint8_t>(nlen & 0xffu));
        zlib.push_back(static_cast<uint8_t>((nlen >> 8) & 0xffu));
        zlib.insert(zlib.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos), raw.begin() + static_cast<std::ptrdiff_t>(pos + blk));
        pos += blk;
    }
    write_be32(zlib, adler);

    std::vector<uint8_t> png = {0x89u, 'P', 'N', 'G', 0x0du, 0x0au, 0x1au, 0x0au};
    std::vector<uint8_t> ihdr;
    write_be32(ihdr, w);
    write_be32(ihdr, h);
    ihdr.push_back(8u);
    ihdr.push_back(6u);
    ihdr.push_back(0u);
    ihdr.push_back(0u);
    ihdr.push_back(0u);
    write_png_chunk(png, "IHDR", ihdr.data(), ihdr.size());
    write_png_chunk(png, "IDAT", zlib.data(), zlib.size());
    write_png_chunk(png, "IEND", nullptr, 0);

    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return static_cast<bool>(ofs);
}

void put_px(std::vector<uint8_t>& img, int32_t w, int32_t h, int32_t x, int32_t y, uint8_t r, uint8_t g, uint8_t b) noexcept {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4u;
    img[idx + 0u] = r;
    img[idx + 1u] = g;
    img[idx + 2u] = b;
    img[idx + 3u] = 255u;
}

void fill_disc(std::vector<uint8_t>& img, int32_t w, int32_t h, int32_t cx, int32_t cy, int32_t rad, uint8_t r, uint8_t g, uint8_t b) noexcept {
    for (int32_t dy = -rad; dy <= rad; ++dy) {
        for (int32_t dx = -rad; dx <= rad; ++dx) {
            if (dx * dx + dy * dy <= rad * rad) put_px(img, w, h, cx + dx, cy + dy, r, g, b);
        }
    }
}

void rasterize_arena(const ArenaState& st, const ArenaData& data, std::vector<uint8_t>& img, int32_t w, int32_t h) noexcept {
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            const bool grid = (x % 32 == 0) || (y % 32 == 0);
            const uint8_t base_v = grid ? 30u : 20u;
            put_px(img, w, h, x, y, base_v, static_cast<uint8_t>(base_v + 4u), static_cast<uint8_t>(base_v + 10u));
        }
    }

    auto to_px_x = [&](double wx) -> int32_t {
        const double u = (wx - data.arena_min_x) / std::max(1e-6, data.arena_max_x - data.arena_min_x);
        return static_cast<int32_t>(std::llround(16.0 + u * static_cast<double>(w - 32)));
    };
    auto to_px_y = [&](double wz) -> int32_t {
        const double v = (wz + data.arena_half_z) / std::max(1e-6, 2.0 * data.arena_half_z);
        return static_cast<int32_t>(std::llround(12.0 + v * static_cast<double>(h - 24)));
    };

    const int32_t door_px = to_px_x(data.door_x);
    const int32_t gap_top = to_px_y(-data.door_half_z);
    const int32_t gap_bot = to_px_y(data.door_half_z);
    for (int32_t y = 8; y < h - 8; ++y) {
        if (st.door_open != 0 && y >= gap_top && y <= gap_bot) continue;
        for (int32_t dx = -1; dx <= 1; ++dx) put_px(img, w, h, door_px + dx, y, 210u, 150u, 60u);
    }

    const int32_t hx = to_px_x(st.hero_x);
    const int32_t hy = to_px_y(st.hero_z);
    if (st.aura_active != 0) {
        for (int32_t a = 0; a < 24; ++a) {
            const double ang = static_cast<double>(a) * (6.283185307179586 / 24.0);
            const int32_t rx = hx + static_cast<int32_t>(std::llround(11.0 * std::cos(ang)));
            const int32_t ry = hy + static_cast<int32_t>(std::llround(11.0 * std::sin(ang)));
            fill_disc(img, w, h, rx, ry, 1, 240u, 190u, 70u);
        }
    }
    fill_disc(img, w, h, hx, hy, 5, 225u, 240u, 255u);

    const int32_t cx = to_px_x(st.camera_x);
    const int32_t cy = h / 2;
    for (int32_t d = -6; d <= 6; ++d) {
        put_px(img, w, h, cx + d, cy, 90u, 220u, 160u);
        put_px(img, w, h, cx, cy + d, 90u, 220u, 160u);
    }

    // Intentional jittering beacon at a fixed slot during ticks 10..22 to test reversal detection
    if (st.tick >= 10 && st.tick <= 22 && (st.tick % 2 == 1)) {
        fill_disc(img, w, h, w - 28, 22, 3, 240u, 240u, 240u);
    }
}

int dump_frames_mode(const std::filesystem::path& out_dir) {
    constexpr int32_t kWidth = 256;
    constexpr int32_t kHeight = 128;
    constexpr int32_t kFrames = 40;

    std::filesystem::create_directories(out_dir);
    ArenaData data{};
    data.camera_frequency = 1.35;
    data.camera_damping = 0.45;
    dog::Timeline<ArenaSim> tl(data, 16u);
    const auto script = make_combat_script(kFrames);

    std::vector<uint8_t> rgba(static_cast<std::size_t>(kWidth) * static_cast<std::size_t>(kHeight) * 4u);
    char fname[32]{};
    for (int32_t f = 0; f < kFrames; ++f) {
        rasterize_arena(tl.head(), data, rgba, kWidth, kHeight);
        std::snprintf(fname, sizeof(fname), "frame_%03d.png", f);
        if (!write_png_rgba(out_dir / fname, static_cast<uint32_t>(kWidth), static_cast<uint32_t>(kHeight), rgba)) {
            std::cerr << "Failed to write frame: " << (out_dir / fname).string() << "\n";
            return 2;
        }
        (void)tl.push(script[static_cast<std::size_t>(f)]);
    }
    std::cout << "Dumped " << kFrames << " frames (" << kWidth << "x" << kHeight << ") to " << out_dir.string() << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "--dump-frames") == 0) {
        return dump_frames_mode(std::filesystem::path(argv[2]));
    }
    const auto t0 = std::chrono::steady_clock::now();
    run_soa_batch_showcase();
    run_persistent_branch_showcase();
    run_dbsp_view_showcase();
    run_map_elites_and_refold_showcase();
    run_adam_camera_showcase();
    const auto t1 = std::chrono::steady_clock::now();
    const double total_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "Total dogpark_demo wall time: " << std::fixed << std::setprecision(2) << total_ms << " ms\n";
    return 0;
}
