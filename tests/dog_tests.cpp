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

#include "arena.hpp"
#include "dog/capi.h"
#include "expect.hpp"
#include "dog/dual.hpp"
#include "dog/solve.hpp"
#include "dog/timeline.hpp"
#include "dog/view.hpp"
#include "dog/world.hpp"

namespace {

using namespace dogpark;

uint32_t splitmix32(uint32_t x) noexcept {
    x += 0x9e3779b9u;
    x = (x ^ (x >> 16)) * 0x85ebca6bu;
    x = (x ^ (x >> 13)) * 0xc2b2ae35u;
    return x ^ (x >> 16);
}

uint64_t splitmix64(uint64_t& state) noexcept {
    uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

std::vector<ArenaCommand> make_cmds(uint32_t stream_id, int32_t tick) {
    const uint32_t h = splitmix32(stream_id * 1315423911u ^ static_cast<uint32_t>(tick + 17));
    std::vector<ArenaCommand> out;
    const double dx = static_cast<double>(static_cast<int32_t>(h & 255u) - 128) / 128.0;
    const double dz = static_cast<double>(static_cast<int32_t>((h >> 8) & 255u) - 128) / 128.0;
    out.push_back(ArenaCommand{CommandKind::Move, dx, dz, 0});

    const uint32_t op = (h >> 16) & 15u;
    if (op < 4u) out.push_back(ArenaCommand{CommandKind::BufferAttack, 0.0, 0.0, 0});
    else if (op == 4u) out.push_back(ArenaCommand{CommandKind::ToggleDoor, 0.0, 0.0, 0});
    else if (op == 5u) out.push_back(ArenaCommand{CommandKind::StartChannel, 0.0, 0.0, 0});
    else if (op == 6u) out.push_back(ArenaCommand{CommandKind::InterruptChannel, 0.0, 0.0, 0});
    else if (op == 7u) out.push_back(ArenaCommand{CommandKind::TriggerAura, 0.0, 0.0, 0});

    if (((h >> 20) & 31u) == 0u) {
        out.push_back(ArenaCommand{CommandKind::SwapSkin, 0.0, 0.0, static_cast<int32_t>((h >> 25) % 3u)});
    }
    return out;
}

std::vector<double> build_dash_hero_x(int32_t horizon) {
    ArenaData d{};
    d.move_speed = 10.0;
    ArenaState s = ArenaSim::initial(d);
    std::vector<double> xs(static_cast<std::size_t>(horizon));
    for (int32_t t = 0; t < horizon; ++t) {
        std::array<ArenaCommand, 1> cmd{{{CommandKind::Move, 1.0, 0.0, 0}}};
        const std::span<const ArenaCommand> sp =
            (t == 0) ? std::span<const ArenaCommand>(cmd) : std::span<const ArenaCommand>{};
        s = ArenaSim::transition(s, sp, d).state;
        xs[static_cast<std::size_t>(t)] = s.hero_x;
    }
    return xs;
}

void test_dual_dynamics() {
    constexpr int32_t kHorizon = 20;
    constexpr double kDt = 0.1;
    const auto hero_x = build_dash_hero_x(kHorizon);

    auto rollout_primal = [&](double f, double d, double r) {
        std::vector<double> out(kHorizon);
        dynamics::DynamicsState<double> cam{1.5, 0.0};
        const dynamics::DynamicsDef<double> def{f, d, r};
        double prev = 1.5;
        for (int32_t t = 0; t < kHorizon; ++t) {
            const double next = hero_x[static_cast<std::size_t>(t)];
            const double delta = next - prev;
            cam = dynamics::kick(cam, delta, def);
            cam = dynamics::step(dynamics::DynamicsState<double>{next, delta / kDt}, cam, def, kDt);
            prev = next;
            out[static_cast<std::size_t>(t)] = cam.value;
        }
        return out;
    };

    const auto target = rollout_primal(1.75, 0.62, -0.28);

    auto primal_loss = [&](double f, double d, double r) {
        const auto cam = rollout_primal(f, d, r);
        double sum_sq = 0.0;
        for (int32_t t = 0; t < kHorizon; ++t) {
            const double e = cam[static_cast<std::size_t>(t)] - target[static_cast<std::size_t>(t)];
            sum_sq += e * e;
        }
        return 0.5 * sum_sq / static_cast<double>(kHorizon);
    };

    auto dual_loss = [&](double f, double d, double r) {
        using D = dog::Dual<3>;
        const dynamics::DynamicsDef<D> def{D::var(f, 0), D::var(d, 1), D::var(r, 2)};
        dynamics::DynamicsState<D> cam{D(1.5), D(0.0)};
        double prev = 1.5;
        D sum_sq(0.0);
        for (int32_t t = 0; t < kHorizon; ++t) {
            step_camera_dual<3>(cam, prev, hero_x[static_cast<std::size_t>(t)], def, kDt);
            const D err = cam.value - target[static_cast<std::size_t>(t)];
            sum_sq += err * err;
        }
        return sum_sq * (0.5 / static_cast<double>(kHorizon));
    };

    struct Regime {
        const char* name;
        double f, d, r;
        double max_rel_tol;
    };
    const Regime regimes[] = {
        {"underdamped",   2.10, 0.55,    0.25, 1e-7},
        {"near_critical", 0.01, 0.9999,  0.10, 1e-5},
        {"exact_critical",2.50, 1.00,    0.00, 1e-7},
        {"overdamped",    1.80, 1.45,   -0.35, 1e-7},
    };

    constexpr double h = 1e-6;
    for (const auto& reg : regimes) {
        const auto ad = dual_loss(reg.f, reg.d, reg.r);
        const double pl = primal_loss(reg.f, reg.d, reg.r);
        DOG_ASSERT(std::abs(ad.val - pl) < 1e-12);

        const double fd[3] = {
            (primal_loss(reg.f + h, reg.d, reg.r) - primal_loss(reg.f - h, reg.d, reg.r)) / (2.0 * h),
            (primal_loss(reg.f, reg.d + h, reg.r) - primal_loss(reg.f, reg.d - h, reg.r)) / (2.0 * h),
            (primal_loss(reg.f, reg.d, reg.r + h) - primal_loss(reg.f, reg.d, reg.r - h)) / (2.0 * h),
        };
        for (int i = 0; i < 3; ++i) {
            const double denom = std::max(1e-12, std::abs(fd[i]));
            const double rel_err = std::abs(ad.grad[static_cast<std::size_t>(i)] - fd[i]) / denom;
            if (rel_err >= reg.max_rel_tol) {
                std::cerr << "Regime " << reg.name << " grad[" << i << "] rel_err=" << rel_err << "\n";
            }
            DOG_ASSERT(rel_err < reg.max_rel_tol);
        }
    }
    std::cout << "[PASS] test_dual_dynamics\n";
}

void test_timeline_and_batch() {
    dog::Timeline<ArenaSim> arena;
    std::array<ArenaCommand, 40> actions{};
    actions.front().kind = CommandKind::ToggleDoor;
    DOG_ASSERT(arena.push(actions));
    actions.front().kind = CommandKind::Move;
    DOG_ASSERT(arena.push(*arena.input(1)));
    DOG_ASSERT(arena.head().door_open == 0 && arena.seek(1)->door_open == 1);
    DOG_ASSERT(arena.push({}) && arena.head().tick == 3 && arena.input(3)->empty());

    auto boundary = ArenaSim::initial(ArenaData{});
    boundary.tick = UINT32_MAX;
    boundary.channel_active = 1;
    boundary.channel_remaining = 10;
    auto resumed = dog::Timeline<ArenaSim>::from(boundary);
    const std::array channel{ArenaCommand{CommandKind::StartChannel, 0., 0., 0}};
    DOG_ASSERT(resumed.push(channel) && resumed.head().tick == int64_t{1} << 32);
    DOG_ASSERT(resumed.head().buf_channel_expire == int64_t{UINT32_MAX} + ArenaData{}.buffer_window_ticks);
    DOG_ASSERT(resumed.rewind(0) && resumed.head() == boundary);

    const ArenaData base_data{};
    constexpr uint32_t kTicks = 150;
    constexpr uint32_t kStride = 16;

    dog::Timeline<ArenaSim> tl(base_data, kStride);
    std::vector<ArenaState> expected;
    expected.reserve(kTicks + 1u);
    ArenaState cur = ArenaSim::initial(base_data);
    expected.push_back(cur);

    for (uint32_t t = 0; t < kTicks; ++t) {
        const auto cmds = make_cmds(1u, static_cast<int32_t>(t));
        DOG_ASSERT(tl.push(cmds));
        cur = ArenaSim::transition(cur, cmds, base_data).state;
        expected.push_back(cur);
        DOG_ASSERT(tl.head() == cur);
        DOG_ASSERT(tl.tick() == t + 1u);
    }

    for (uint32_t t = 0; t <= kTicks; ++t) {
        const ArenaState sought = tl.seek(t).value();
        DOG_ASSERT(sought == expected[t]);
    }

    // Fork at tick 50 and diverge
    constexpr uint32_t kForkTick = 50;
    auto forked = tl.fork(kForkTick).value();
    DOG_ASSERT(forked.tick() == kForkTick);
    DOG_ASSERT(forked.head() == expected[kForkTick]);

    ArenaState alt_cur = expected[kForkTick];
    for (uint32_t t = kForkTick; t < 100u; ++t) {
        const auto cmds = make_cmds(999u, static_cast<int32_t>(t));
        DOG_ASSERT(forked.push(cmds));
        alt_cur = ArenaSim::transition(alt_cur, cmds, base_data).state;
        DOG_ASSERT(forked.head() == alt_cur);
    }
    // Original timeline untouched
    DOG_ASSERT(tl.tick() == kTicks);
    DOG_ASSERT(tl.head() == expected[kTicks]);

    // Rewind original timeline to tick 50 and replay the alt branch -> exact parity
    DOG_ASSERT(tl.rewind(kForkTick));
    DOG_ASSERT(tl.tick() == kForkTick);
    DOG_ASSERT(tl.head() == expected[kForkTick]);
    for (uint32_t t = kForkTick; t < 100u; ++t) {
        DOG_ASSERT(tl.push(make_cmds(999u, static_cast<int32_t>(t))));
    }
    DOG_ASSERT(tl.head() == forked.head());

    // Refold with modified ArenaData -> matches fresh linear rollout
    ArenaData mod_data = base_data;
    mod_data.move_speed = 8.5;
    mod_data.power_scale = 2.0;
    mod_data.camera_frequency = 1.8;
    mod_data.camera_damping = 0.65;
    tl.refold(mod_data);

    ArenaState ref = ArenaSim::initial(mod_data);
    DOG_ASSERT(tl.seek(0u) == ref);
    for (uint32_t t = 0; t < 100u; ++t) {
        const auto cmds = (t < kForkTick) ? make_cmds(1u, static_cast<int32_t>(t))
                                          : make_cmds(999u, static_cast<int32_t>(t));
        ref = ArenaSim::transition(ref, cmds, mod_data).state;
        DOG_ASSERT(tl.seek(t + 1u) == ref);
    }
    DOG_ASSERT(tl.head() == ref);

    constexpr std::size_t kBatchW = 64;
    ArenaBatchSoA soa;
    soa.fork_from(expected[20], kBatchW);
    std::vector<ArenaState> worlds(kBatchW, expected[20]);
    std::vector<std::vector<ArenaCommand>> batch_cmds(kBatchW);
    for (int32_t t = 0; t < 40; ++t) {
        for (std::size_t w = 0; w < kBatchW; ++w) {
            batch_cmds[w] = make_cmds(static_cast<uint32_t>(w + 10u), 20 + t);
        }
        soa.step_all(
            [&](std::size_t w) { return std::span<const ArenaCommand>(batch_cmds[w]); },
            [&](std::size_t) -> const ArenaData& { return base_data; }
        );
        for (std::size_t w = 0; w < kBatchW; ++w) {
            worlds[w] = ArenaSim::transition(worlds[w], batch_cmds[w], base_data).state;
            DOG_ASSERT(soa.read_world(w) == worlds[w]);
        }
    }
    std::cout << "[PASS] test_timeline_and_batch\n";
}

void test_slab_and_persistent_array() {
    const ArenaData data{};
    dog::PersistentArray<ArenaState>::Pool pool(64);

    // Edge sizes: 0, 1, 32, 33
    {
        std::vector<ArenaState> empty_vec;
        auto pa0 = dog::PersistentArray<ArenaState>::build(empty_vec, pool);
        DOG_ASSERT(pa0.size() == 0u);
        auto pa0_copy = pa0.fork();
        pa0.diff_against(pa0_copy, std::equal_to<>{}, [](uint64_t, const ArenaState&, const ArenaState&) {
            DOG_ASSERT(false);
        });

        std::vector<ArenaState> one_vec(1, ArenaSim::initial(data));
        auto pa1 = dog::PersistentArray<ArenaState>::build(one_vec, pool);
        auto pa1_fork = pa1.fork();
        ArenaState s1 = pa1_fork.get(0u);
        s1.tick = 42;
        pa1_fork.set(0u, s1);
        DOG_ASSERT(pa1.get(0u).tick == 0);
        DOG_ASSERT(pa1_fork.get(0u).tick == 42);
        std::size_t diffs = 0;
        pa1_fork.diff_against(pa1, std::equal_to<>{}, [&](uint64_t idx, const ArenaState& a, const ArenaState& b) {
            DOG_ASSERT(idx == 0u && a.tick == 42 && b.tick == 0);
            ++diffs;
        });
        DOG_ASSERT(diffs == 1u);
    }
    DOG_ASSERT(pool.live_count() == 0u);

    // Main 300-entity (height 2) equivalence & diff test across 16 branches x 100 ticks
    {
        constexpr uint32_t kN = 300;
        constexpr std::size_t kBranches = 16;
        std::vector<ArenaState> root_vec(kN);
        for (uint32_t i = 0; i < kN; ++i) {
            ArenaState s = ArenaSim::initial(data);
            s.hero_hp = 100 + static_cast<int32_t>(i);
            s.skin_tier = static_cast<int32_t>(i % 3u);
            s.checksum = ArenaSim::compute_checksum(s);
            root_vec[i] = s;
        }

        const auto root = dog::PersistentArray<ArenaState>::build(root_vec, pool);
        std::vector<dog::PersistentArray<ArenaState>> branches;
        std::vector<std::vector<ArenaState>> mirrors(kBranches, root_vec);
        branches.reserve(kBranches);
        for (std::size_t b = 0; b < kBranches; ++b) {
            branches.push_back(root.fork());
        }

        uint64_t rng = 0x123456789ABCDEF0ULL;
        for (int32_t t = 0; t < 100; ++t) {
            for (std::size_t b = 0; b < kBranches; ++b) {
                for (int k = 0; k < 15; ++k) {
                    const uint32_t idx = static_cast<uint32_t>(splitmix64(rng) % kN);
                    ArenaState s = mirrors[b][idx];
                    const auto cmds = make_cmds(static_cast<uint32_t>(b) * 1000u + idx, t);
                    s = ArenaSim::transition(s, cmds, data).state;
                    mirrors[b][idx] = s;
                    branches[b].set(idx, s);
                }
            }
            if (t == 50) {
                // Mid-run fork from branch 3 into branch 7
                branches[7] = branches[3].fork();
                mirrors[7] = mirrors[3];
            }
        }

        for (std::size_t b = 0; b < kBranches; ++b) {
            for (uint32_t i = 0; i < kN; ++i) {
                DOG_ASSERT(branches[b].get(i) == mirrors[b][i]);
            }
            // Verify diff_against matches naive vector diff
            std::vector<uint32_t> expected_diff_ids;
            for (uint32_t i = 0; i < kN; ++i) {
                if (!(branches[b].get(i) == root_vec[i])) {
                    expected_diff_ids.push_back(i);
                }
            }
            std::vector<uint32_t> got_diff_ids;
            branches[b].diff_against(root, std::equal_to<>{}, [&](uint64_t idx, const ArenaState& a, const ArenaState& b_val) {
                DOG_ASSERT(a == mirrors[b][idx]);
                DOG_ASSERT(b_val == root_vec[idx]);
                got_diff_ids.push_back(static_cast<uint32_t>(idx));
            });
            std::sort(got_diff_ids.begin(), got_diff_ids.end());
            DOG_ASSERT(got_diff_ids == expected_diff_ids);
        }
    }
    DOG_ASSERT(pool.live_count() == 0u);
    std::cout << "[PASS] test_slab_and_persistent_array\n";
}

void test_indexed_delta_view() {
    constexpr uint32_t kEntities = 1000;
    constexpr int32_t kTicks = 1000;
    constexpr uint32_t kMutPerTick = 50;

    const ArenaData data{};
    std::vector<ArenaState> entities(kEntities);
    for (uint32_t i = 0; i < kEntities; ++i) {
        ArenaState s = ArenaSim::initial(data);
        s.hero_x = 0.5 + static_cast<double>(i % 20u) * 0.45;
        s.hero_z = -2.5 + static_cast<double>((i / 20u) % 10u) * 0.55;
        s.skin_tier = static_cast<int32_t>(i % 3u);
        s.checksum = ArenaSim::compute_checksum(s);
        entities[i] = s;
    }

    dog::IndexedDeltaView<ArenaViewRow> view(kEntities);
    std::vector<std::optional<ArenaViewRow>> ref(kEntities);

    struct DeltaRecord {
        uint32_t id = 0;
        bool has_old = false;
        ArenaViewRow old_row{};
        bool has_new = false;
        ArenaViewRow new_row{};
        bool operator==(const DeltaRecord&) const = default;
    };

    for (uint32_t i = 0; i < kEntities; ++i) {
        DOG_ASSERT(view.mark_dirty(i));
        ref[i] = project_arena_row(entities[i]);
    }
    view.commit(
        [&](uint32_t id) { return project_arena_row(entities[id]); },
        std::equal_to<>{},
        [](uint32_t, const ArenaViewRow*, const ArenaViewRow*) {}
    );

    uint64_t rng = 0xCAFEBABE12345678ULL;
    for (int32_t t = 0; t < kTicks; ++t) {
        for (uint32_t k = 0; k < kMutPerTick; ++k) {
            const uint32_t id = static_cast<uint32_t>(splitmix64(rng) % kEntities);
            const auto cmds = make_cmds(id, t);
            entities[id] = ArenaSim::transition(entities[id], cmds, data).state;
            if ((t % 10) == 0 && (k == 0)) {
                entities[id].hero_hp = 0; // force death / exit
            } else if ((t % 10) == 5 && (k == 0)) {
                entities[id].hero_hp = data.init_hero_hp; // force revive / enter
            }
            DOG_ASSERT(view.mark_dirty(id));
            DOG_ASSERT(view.mark_dirty(id)); // test dedup within tick
        }

        std::vector<DeltaRecord> got;
        const std::size_t emitted = view.commit(
            [&](uint32_t id) { return project_arena_row(entities[id]); },
            std::equal_to<>{},
            [&](uint32_t id, const ArenaViewRow* old_ptr, const ArenaViewRow* new_ptr) {
                DeltaRecord rec{};
                rec.id = id;
                if (old_ptr) {
                    rec.has_old = true;
                    rec.old_row = *old_ptr;
                }
                if (new_ptr) {
                    rec.has_new = true;
                    rec.new_row = *new_ptr;
                }
                got.push_back(rec);
            }
        );
        DOG_ASSERT(emitted == got.size());

        std::vector<DeltaRecord> expected;
        for (uint32_t id = 0; id < kEntities; ++id) {
            const auto row = project_arena_row(entities[id]);
            const bool active = row.has_value();
            const bool was_active = ref[id].has_value();
            if (was_active && !active) {
                expected.push_back(DeltaRecord{id, true, *ref[id], false, ArenaViewRow{}});
                ref[id].reset();
            } else if (!was_active && active) {
                expected.push_back(DeltaRecord{id, false, ArenaViewRow{}, true, *row});
                ref[id] = row;
            } else if (was_active && active && ref[id] != row) {
                expected.push_back(DeltaRecord{id, true, *ref[id], true, *row});
                ref[id] = row;
            }
        }

        DOG_ASSERT(got == expected);
    }
    std::cout << "[PASS] test_indexed_delta_view\n";
}

void test_solve_map_elites_and_adam() {
    // 1. MAP-Elites coverage & determinism
    constexpr int32_t kScriptTicks = 60;
    std::vector<std::vector<ArenaCommand>> script(kScriptTicks);
    for (int32_t t = 0; t < kScriptTicks; ++t) {
        if (t == 4) script[static_cast<std::size_t>(t)].push_back({CommandKind::ToggleDoor, 0.0, 0.0, 0});
        script[static_cast<std::size_t>(t)].push_back({CommandKind::Move, t < 30 ? 1.0 : -0.5, 0.2, 0});
        if (t % 2 == 0) script[static_cast<std::size_t>(t)].push_back({CommandKind::BufferAttack, 0.0, 0.0, 0});
        if (t % 12 == 0) script[static_cast<std::size_t>(t)].push_back({CommandKind::TriggerAura, 0.0, 0.0, 0});
    }

    auto rand_u = [](uint64_t& rng, double lo, double hi) {
        const double u = static_cast<double>(splitmix64(rng) >> 11) * (1.0 / 9007199254740992.0);
        return lo + (hi - lo) * u;
    };
    auto rand_i = [](uint64_t& rng, int32_t lo, int32_t hi) {
        return lo + static_cast<int32_t>(splitmix64(rng) % static_cast<uint64_t>(hi - lo + 1));
    };

    dog::MapElitesConfig cfg{};
    cfg.bins_x = 16;
    cfg.bins_y = 12;
    cfg.init_samples = 512;
    cfg.evaluations = 8000;
    cfg.min_x = 0.0;
    cfg.max_x = 2800.0;
    cfg.min_y = 0.0;
    cfg.max_y = 0.80;

    auto sample_fn = [&](uint64_t& rng) {
        ArenaData d{};
        d.move_speed = rand_u(rng, 1.0, 16.0);
        d.power_scale = rand_u(rng, 0.3, 3.0);
        d.windup_ticks = rand_i(rng, 1, 8);
        d.cooldown_ticks = rand_i(rng, 0, 10);
        d.aura_period_ticks = rand_i(rng, 1, 6);
        d.camera_frequency = rand_u(rng, 0.4, 8.0);
        d.camera_damping = rand_u(rng, 0.15, 2.5);
        return d;
    };
    auto mutate_fn = [&](const ArenaData& p, uint64_t& rng) {
        ArenaData d = p;
        switch (rand_i(rng, 0, 6)) {
        case 0: d.move_speed = std::clamp(d.move_speed + rand_u(rng, -3.0, 3.0), 1.0, 16.0); break;
        case 1: d.power_scale = std::clamp(d.power_scale + rand_u(rng, -0.5, 0.5), 0.3, 3.0); break;
        case 2: d.windup_ticks = std::clamp(d.windup_ticks + rand_i(rng, -2, 2), 1, 8); break;
        case 3: d.cooldown_ticks = std::clamp(d.cooldown_ticks + rand_i(rng, -2, 2), 0, 10); break;
        case 4: d.aura_period_ticks = std::clamp(d.aura_period_ticks + rand_i(rng, -2, 2), 1, 6); break;
        case 5: d.camera_frequency = std::clamp(d.camera_frequency + rand_u(rng, -1.5, 1.5), 0.4, 8.0); break;
        default: d.camera_damping = std::clamp(d.camera_damping + rand_u(rng, -0.5, 0.5), 0.15, 2.5); break;
        }
        return d;
    };
    auto eval_fn = [&](const ArenaData& d) {
        ArenaState s = ArenaSim::initial(d);
        int32_t settled = 0;
        double mob = 0.0;
        double cam_sq = 0.0;
        for (int32_t t = 0; t < kScriptTicks; ++t) {
            const double px = s.hero_x;
            s = ArenaSim::transition(s, script[static_cast<std::size_t>(t)], d).state;
            mob += std::abs(s.hero_x - px);
            if (s.camera_settled != 0) ++settled;
            const double err = s.camera_x - s.hero_x;
            cam_sq += err * err;
        }
        return dog::EvalResult{
            s.total_damage_dealt,
            static_cast<double>(settled) / static_cast<double>(kScriptTicks),
            mob - 10.0 * std::sqrt(cam_sq / static_cast<double>(kScriptTicks)),
            s.checksum
        };
    };

    const auto r1 = dog::run_map_elites<ArenaData>(cfg, sample_fn, mutate_fn, eval_fn);
    const auto r2 = dog::run_map_elites<ArenaData>(cfg, sample_fn, mutate_fn, eval_fn);
    DOG_ASSERT(r1.evals == cfg.evaluations);
    DOG_ASSERT(r1.filled >= 100u);
    DOG_ASSERT(r1.checksum_acc == r2.checksum_acc);
    DOG_ASSERT(r1.filled == r2.filled);

    // 2. Adam inverse camera RMSE < 1e-6 on realizable target
    constexpr int32_t kHorizon = 20;
    constexpr double kDt = 0.1;
    const auto hero_x = build_dash_hero_x(kHorizon);
    auto rollout_primal = [&](double f, double d, double r) {
        std::vector<double> out(kHorizon);
        dynamics::DynamicsState<double> cam{1.5, 0.0};
        const dynamics::DynamicsDef<double> def{f, d, r};
        double prev = 1.5;
        for (int32_t t = 0; t < kHorizon; ++t) {
            const double next = hero_x[static_cast<std::size_t>(t)];
            const double delta = next - prev;
            cam = dynamics::kick(cam, delta, def);
            cam = dynamics::step(dynamics::DynamicsState<double>{next, delta / kDt}, cam, def, kDt);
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
    const auto adam = dog::adam_solve<3>(
        {2.5, 1.0, 0.0},
        {0.1, 0.05, -3.0},
        {12.0, 5.0, 3.0},
        [&](const std::array<dog::Dual<3>, 3>& p) {
            const dynamics::DynamicsDef<dog::Dual<3>> def{p[0], p[1], p[2]};
            dynamics::DynamicsState<dog::Dual<3>> cam{dog::Dual<3>(1.5), dog::Dual<3>(0.0)};
            double prev = 1.5;
            dog::Dual<3> sum_sq(0.0);
            for (int32_t t = 0; t < kHorizon; ++t) {
                step_camera_dual<3>(cam, prev, hero_x[static_cast<std::size_t>(t)], def, kDt);
                const dog::Dual<3> err = cam.value - target[static_cast<std::size_t>(t)];
                sum_sq += err * err;
            }
            return sum_sq * (0.5 / static_cast<double>(kHorizon));
        },
        acfg
    );

    const auto solved = rollout_primal(adam.params[0], adam.params[1], adam.params[2]);
    double mse = 0.0;
    for (int32_t t = 0; t < kHorizon; ++t) {
        const double e = solved[static_cast<std::size_t>(t)] - target[static_cast<std::size_t>(t)];
        mse += e * e;
    }
    const double rmse = std::sqrt(mse / static_cast<double>(kHorizon));
    DOG_ASSERT(rmse < 1e-6);
    std::cout << "[PASS] test_solve_map_elites_and_adam (ME filled=" << r1.filled
              << ", Adam RMSE=" << rmse << ")\n";
}

void assert_c_matches_cpp(const dog_arena_state_t& cs, const ArenaState& s) {
    DOG_ASSERT(cs.tick == s.tick);
    DOG_ASSERT(cs.hero_x == s.hero_x);
    DOG_ASSERT(cs.hero_z == s.hero_z);
    DOG_ASSERT(cs.hero_vel_x == s.hero_vel_x);
    DOG_ASSERT(cs.hero_vel_z == s.hero_vel_z);
    DOG_ASSERT(cs.door_open == s.door_open);
    DOG_ASSERT(cs.door_blocked_count == s.door_blocked_count);
    DOG_ASSERT(cs.hero_hp == s.hero_hp);
    DOG_ASSERT(cs.dummy_hp == s.dummy_hp);
    DOG_ASSERT(cs.total_damage_dealt == s.total_damage_dealt);
    DOG_ASSERT(cs.combo_hits == s.combo_hits);
    DOG_ASSERT(cs.phase == static_cast<int32_t>(s.phase));
    DOG_ASSERT(cs.phase_elapsed == s.phase_elapsed);
    DOG_ASSERT(cs.cooldown_remaining == s.cooldown_remaining);
    DOG_ASSERT(cs.aura_active == s.aura_active);
    DOG_ASSERT(cs.aura_remaining == s.aura_remaining);
    DOG_ASSERT(cs.aura_period_counter == s.aura_period_counter);
    DOG_ASSERT(cs.channel_active == s.channel_active);
    DOG_ASSERT(cs.channel_remaining == s.channel_remaining);
    DOG_ASSERT(cs.buf_attack_expire == s.buf_attack_expire);
    DOG_ASSERT(cs.buf_channel_expire == s.buf_channel_expire);
    DOG_ASSERT(cs.pulse_count == s.pulse_count);
    DOG_ASSERT(cs.transition_count == s.transition_count);
    DOG_ASSERT(cs.completed_count == s.completed_count);
    DOG_ASSERT(cs.interrupted_count == s.interrupted_count);
    DOG_ASSERT(cs.barrier_blocked_count == s.barrier_blocked_count);
    DOG_ASSERT(cs.camera_x == s.camera_x);
    DOG_ASSERT(cs.camera_vel_x == s.camera_vel_x);
    DOG_ASSERT(cs.camera_target_x == s.camera_target_x);
    DOG_ASSERT(cs.camera_settled == s.camera_settled);
    DOG_ASSERT(cs.skin_tier == s.skin_tier);
    DOG_ASSERT(cs.checksum == s.checksum);
}

void test_capi_roundtrip() {
    const dog_arena_data_t cdata = dog_default_data();
    const ArenaData cpp_data{};
    DOG_ASSERT(cdata.init_hero_hp == cpp_data.init_hero_hp);
    DOG_ASSERT(cdata.move_speed == cpp_data.move_speed);
    DOG_ASSERT(cdata.dt == cpp_data.dt);

    dog_timeline_t* ctl = dog_timeline_create(&cdata, 8u);
    DOG_ASSERT(ctl != nullptr);
    dog::Timeline<ArenaSim> cpptl(cpp_data, 8u);

    auto to_c_cmds = [](const std::vector<ArenaCommand>& src) {
        std::vector<dog_arena_cmd_t> dst;
        dst.reserve(src.size());
        for (const auto& c : src) {
            dst.push_back(dog_arena_cmd_t{static_cast<int32_t>(c.kind), c.dir_x, c.dir_z, c.arg});
        }
        return dst;
    };

    for (uint32_t t = 0; t < 40u; ++t) {
        const auto cmds = make_cmds(7u, static_cast<int32_t>(t));
        const auto ccmds = to_c_cmds(cmds);
        DOG_ASSERT(dog_timeline_step(ctl, ccmds.data(), static_cast<uint32_t>(ccmds.size())));
        DOG_ASSERT(cpptl.push(cmds));
    }
    DOG_ASSERT(dog_timeline_tick(ctl) == static_cast<int64_t>(cpptl.tick()));

    dog_arena_state_t chead{};
    DOG_ASSERT(dog_timeline_head(ctl, &chead));
    assert_c_matches_cpp(chead, cpptl.head());

    for (uint32_t t = 0; t <= 40u; ++t) {
        dog_arena_state_t cs{};
        DOG_ASSERT(dog_timeline_seek(ctl, t, &cs));
        assert_c_matches_cpp(cs, cpptl.seek(t).value());
    }

    // Fork at tick 15
    dog_timeline_t* cfork = dog_timeline_fork(ctl, 15u);
    auto cppfork = cpptl.fork(15u).value();
    DOG_ASSERT(dog_timeline_tick(cfork) == static_cast<int64_t>(cppfork.tick()));

    for (uint32_t t = 15u; t < 30u; ++t) {
        const auto cmds = make_cmds(42u, static_cast<int32_t>(t));
        const auto ccmds = to_c_cmds(cmds);
        DOG_ASSERT(dog_timeline_step(cfork, ccmds.data(), static_cast<uint32_t>(ccmds.size())));
        DOG_ASSERT(cppfork.push(cmds));
    }
    dog_arena_state_t cfork_head{};
    DOG_ASSERT(dog_timeline_head(cfork, &cfork_head));
    assert_c_matches_cpp(cfork_head, cppfork.head());

    // Rewind ctl to tick 15 and replay
    DOG_ASSERT(dog_timeline_rewind(ctl, 15u));
    DOG_ASSERT(cpptl.rewind(15u));
    DOG_ASSERT(dog_timeline_tick(ctl) == 15u);
    for (uint32_t t = 15u; t < 30u; ++t) {
        const auto cmds = make_cmds(42u, static_cast<int32_t>(t));
        const auto ccmds = to_c_cmds(cmds);
        DOG_ASSERT(dog_timeline_step(ctl, ccmds.data(), static_cast<uint32_t>(ccmds.size())));
        DOG_ASSERT(cpptl.push(cmds));
    }
    DOG_ASSERT(dog_timeline_head(ctl, &chead));
    assert_c_matches_cpp(chead, cppfork.head());

    // Refold both
    dog_arena_data_t cmod = cdata;
    cmod.power_scale = 2.25;
    cmod.move_speed = 9.0;
    ArenaData cppmod = cpp_data;
    cppmod.power_scale = 2.25;
    cppmod.move_speed = 9.0;

    DOG_ASSERT(dog_timeline_refold(ctl, &cmod));
    cpptl.refold(cppmod);
    DOG_ASSERT(dog_timeline_head(ctl, &chead));
    assert_c_matches_cpp(chead, cpptl.head());

    dog_timeline_destroy(cfork);
    dog_timeline_destroy(ctl);
    std::cout << "[PASS] test_capi_roundtrip\n";
}

}  // namespace

int main() {
    test_dual_dynamics();
    test_timeline_and_batch();
    test_slab_and_persistent_array();
    test_indexed_delta_view();
    test_solve_map_elites_and_adam();
    test_capi_roundtrip();
    std::cout << "ALL DOGPARK TESTS PASSED\n";
    return 0;
}
