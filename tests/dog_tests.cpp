#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <vector>

#include "arena.hpp"
#include "dog/capi.h"
#include "dog/batch.hpp"
#include "dog/dual.hpp"
#include "dog/frame.hpp"
#include "dog/stream.hpp"
#include "dog/solve.hpp"
#include "dog/timeline.hpp"
#include "dog/view.hpp"
#include "dog/world.hpp"

namespace {

using namespace dogpark;

#define DOG_ASSERT(cond)                                                              \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::cerr << "ASSERTION FAILED (" << __FILE__ << ":" << __LINE__ << "): " \
                      << #cond << "\n";                                               \
            std::abort();                                                             \
        }                                                                             \
    } while (false)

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
    const ArenaSim sim;
    ArenaData d{};
    d.move_speed = 10.0;
    ArenaState s = sim.init(d);
    std::vector<double> xs(static_cast<std::size_t>(horizon));
    for (int32_t t = 0; t < horizon; ++t) {
        std::array<ArenaCommand, 1> cmd{{{CommandKind::Move, 1.0, 0.0, 0}}};
        const std::span<const ArenaCommand> sp =
            (t == 0) ? std::span<const ArenaCommand>(cmd) : std::span<const ArenaCommand>{};
        sim.step(s, sp, d);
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
    const ArenaSim sim;
    const ArenaData base_data{};
    constexpr uint32_t kTicks = 150;
    constexpr uint32_t kStride = 16;

    dog::Timeline<ArenaSim> tl(sim, base_data, kStride);
    std::vector<ArenaState> expected;
    expected.reserve(kTicks + 1u);
    ArenaState cur = sim.init(base_data);
    expected.push_back(cur);

    for (uint32_t t = 0; t < kTicks; ++t) {
        const auto cmds = make_cmds(1u, static_cast<int32_t>(t));
        tl.step(cmds);
        sim.step(cur, cmds, base_data);
        expected.push_back(cur);
        DOG_ASSERT(tl.head() == cur);
        DOG_ASSERT(tl.tick() == t + 1u);
    }

    for (uint32_t t = 0; t <= kTicks; ++t) {
        const ArenaState sought = tl.seek(t);
        DOG_ASSERT(sought == expected[t]);
    }

    // Fork at tick 50 and diverge
    constexpr uint32_t kForkTick = 50;
    auto forked = tl.fork(kForkTick);
    DOG_ASSERT(forked.tick() == kForkTick);
    DOG_ASSERT(forked.head() == expected[kForkTick]);

    ArenaState alt_cur = expected[kForkTick];
    for (uint32_t t = kForkTick; t < 100u; ++t) {
        const auto cmds = make_cmds(999u, static_cast<int32_t>(t));
        forked.step(cmds);
        sim.step(alt_cur, cmds, base_data);
        DOG_ASSERT(forked.head() == alt_cur);
    }
    // Original timeline untouched
    DOG_ASSERT(tl.tick() == kTicks);
    DOG_ASSERT(tl.head() == expected[kTicks]);

    // Rewind original timeline to tick 50 and replay the alt branch -> exact parity
    tl.rewind(kForkTick);
    DOG_ASSERT(tl.tick() == kForkTick);
    DOG_ASSERT(tl.head() == expected[kForkTick]);
    for (uint32_t t = kForkTick; t < 100u; ++t) {
        tl.step(make_cmds(999u, static_cast<int32_t>(t)));
    }
    DOG_ASSERT(tl.head() == forked.head());

    // Refold with modified ArenaData -> matches fresh linear rollout
    ArenaData mod_data = base_data;
    mod_data.move_speed = 8.5;
    mod_data.power_scale = 2.0;
    mod_data.camera_frequency = 1.8;
    mod_data.camera_damping = 0.65;
    tl.refold(mod_data);

    ArenaState ref = sim.init(mod_data);
    DOG_ASSERT(tl.seek(0u) == ref);
    for (uint32_t t = 0; t < 100u; ++t) {
        const auto cmds = (t < kForkTick) ? make_cmds(1u, static_cast<int32_t>(t))
                                          : make_cmds(999u, static_cast<int32_t>(t));
        sim.step(ref, cmds, mod_data);
        DOG_ASSERT(tl.seek(t + 1u) == ref);
    }
    DOG_ASSERT(tl.head() == ref);

    // ArenaBatchSoA vs WorldBatch<ArenaState> exact parity
    constexpr std::size_t kBatchW = 64;
    ArenaBatchSoA soa;
    soa.fork_from(expected[20], kBatchW);
    dog::WorldBatch<ArenaState> wb;
    wb.fork_from(expected[20], kBatchW);
    std::vector<std::vector<ArenaCommand>> batch_cmds(kBatchW);
    for (int32_t t = 0; t < 40; ++t) {
        for (std::size_t w = 0; w < kBatchW; ++w) {
            batch_cmds[w] = make_cmds(static_cast<uint32_t>(w + 10u), 20 + t);
        }
        soa.step_all(
            [&](std::size_t w) { return std::span<const ArenaCommand>(batch_cmds[w]); },
            [&](std::size_t) -> const ArenaData& { return base_data; }
        );
        wb.step_all(
            sim,
            [&](std::size_t w) { return std::span<const ArenaCommand>(batch_cmds[w]); },
            [&](std::size_t) -> const ArenaData& { return base_data; }
        );
        for (std::size_t w = 0; w < kBatchW; ++w) {
            DOG_ASSERT(soa.read_world(w) == wb.worlds[w]);
        }
    }
    std::cout << "[PASS] test_timeline_and_batch\n";
}

void test_slab_and_persistent_array() {
    const ArenaSim sim;
    const ArenaData data{};
    dog::PersistentArray<ArenaState>::Pool pool(64);

    // Edge sizes: 0, 1, 32, 33
    {
        std::vector<ArenaState> empty_vec;
        auto pa0 = dog::PersistentArray<ArenaState>::build(empty_vec, pool);
        DOG_ASSERT(pa0.size() == 0u);
        auto pa0_copy = pa0.fork();
        pa0.diff_against(pa0_copy, [](uint32_t, const ArenaState&, const ArenaState&) {
            DOG_ASSERT(false);
        });

        std::vector<ArenaState> one_vec(1, sim.init(data));
        auto pa1 = dog::PersistentArray<ArenaState>::build(one_vec, pool);
        auto pa1_fork = pa1.fork();
        ArenaState s1 = pa1_fork.get(0u);
        s1.tick = 42;
        pa1_fork.set_transient(0u, s1, 1ULL);
        DOG_ASSERT(pa1.get(0u).tick == 0);
        DOG_ASSERT(pa1_fork.get(0u).tick == 42);
        std::size_t diffs = 0;
        pa1_fork.diff_against(pa1, [&](uint32_t idx, const ArenaState& a, const ArenaState& b) {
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
            ArenaState s = sim.init(data);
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
        uint64_t edit_id = 10;
        for (int32_t t = 0; t < 100; ++t) {
            for (std::size_t b = 0; b < kBranches; ++b) {
                ++edit_id;
                for (int k = 0; k < 15; ++k) {
                    const uint32_t idx = static_cast<uint32_t>(splitmix64(rng) % kN);
                    ArenaState s = mirrors[b][idx];
                    const auto cmds = make_cmds(static_cast<uint32_t>(b) * 1000u + idx, t);
                    sim.step(s, cmds, data);
                    mirrors[b][idx] = s;
                    branches[b].set_transient(idx, s, edit_id);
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
            branches[b].diff_against(root, [&](uint32_t idx, const ArenaState& a, const ArenaState& b_val) {
                DOG_ASSERT(a == mirrors[b][idx]);
                DOG_ASSERT(b_val == root_vec[idx]);
                got_diff_ids.push_back(idx);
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

    const ArenaSim sim;
    const ArenaData data{};
    std::vector<ArenaState> entities(kEntities);
    for (uint32_t i = 0; i < kEntities; ++i) {
        ArenaState s = sim.init(data);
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
        view.mark_dirty(i);
        ArenaViewRow r{};
        if (project_arena_row(entities[i], r)) {
            ref[i] = r;
        }
    }
    view.commit(
        [&](uint32_t id, ArenaViewRow& out) { return project_arena_row(entities[id], out); },
        [](uint32_t, const ArenaViewRow*, const ArenaViewRow*) {}
    );

    uint64_t rng = 0xCAFEBABE12345678ULL;
    for (int32_t t = 0; t < kTicks; ++t) {
        for (uint32_t k = 0; k < kMutPerTick; ++k) {
            const uint32_t id = static_cast<uint32_t>(splitmix64(rng) % kEntities);
            const auto cmds = make_cmds(id, t);
            sim.step(entities[id], cmds, data);
            if ((t % 10) == 0 && (k == 0)) {
                entities[id].hero_hp = 0; // force death / exit
            } else if ((t % 10) == 5 && (k == 0)) {
                entities[id].hero_hp = data.init_hero_hp; // force revive / enter
            }
            view.mark_dirty(id);
            view.mark_dirty(id); // test dedup within tick
        }

        std::vector<DeltaRecord> got;
        const std::size_t emitted = view.commit(
            [&](uint32_t id, ArenaViewRow& out) { return project_arena_row(entities[id], out); },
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
            ArenaViewRow next{};
            const bool active = project_arena_row(entities[id], next);
            const bool was_active = ref[id].has_value();
            if (was_active && !active) {
                expected.push_back(DeltaRecord{id, true, *ref[id], false, ArenaViewRow{}});
                ref[id].reset();
            } else if (!was_active && active) {
                expected.push_back(DeltaRecord{id, false, ArenaViewRow{}, true, next});
                ref[id] = next;
            } else if (was_active && active && !(*ref[id] == next)) {
                expected.push_back(DeltaRecord{id, true, *ref[id], true, next});
                ref[id] = next;
            }
        }

        DOG_ASSERT(got == expected);
    }
    std::cout << "[PASS] test_indexed_delta_view\n";
}

void test_solve_map_elites_and_adam() {
    // 1. MAP-Elites coverage & determinism
    constexpr int32_t kScriptTicks = 60;
    const ArenaSim sim;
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
        ArenaState s = sim.init(d);
        int32_t settled = 0;
        double mob = 0.0;
        double cam_sq = 0.0;
        for (int32_t t = 0; t < kScriptTicks; ++t) {
            const double px = s.hero_x;
            sim.step(s, script[static_cast<std::size_t>(t)], d);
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
    DOG_ASSERT(cs.camera_x == s.camera_x);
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
    dog::Timeline<ArenaSim> cpptl(ArenaSim{}, cpp_data, 8u);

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
        dog_timeline_step(ctl, ccmds.data(), static_cast<uint32_t>(ccmds.size()));
        cpptl.step(cmds);
    }
    DOG_ASSERT(dog_timeline_tick(ctl) == cpptl.tick());

    dog_arena_state_t chead{};
    dog_timeline_head(ctl, &chead);
    assert_c_matches_cpp(chead, cpptl.head());

    for (uint32_t t = 0; t <= 40u; ++t) {
        dog_arena_state_t cs{};
        dog_timeline_seek(ctl, t, &cs);
        assert_c_matches_cpp(cs, cpptl.seek(t));
    }

    // Fork at tick 15
    dog_timeline_t* cfork = dog_timeline_fork(ctl, 15u);
    auto cppfork = cpptl.fork(15u);
    DOG_ASSERT(dog_timeline_tick(cfork) == cppfork.tick());

    for (uint32_t t = 15u; t < 30u; ++t) {
        const auto cmds = make_cmds(42u, static_cast<int32_t>(t));
        const auto ccmds = to_c_cmds(cmds);
        dog_timeline_step(cfork, ccmds.data(), static_cast<uint32_t>(ccmds.size()));
        cppfork.step(cmds);
    }
    dog_arena_state_t cfork_head{};
    dog_timeline_head(cfork, &cfork_head);
    assert_c_matches_cpp(cfork_head, cppfork.head());

    // Rewind ctl to tick 15 and replay
    dog_timeline_rewind(ctl, 15u);
    cpptl.rewind(15u);
    DOG_ASSERT(dog_timeline_tick(ctl) == 15u);
    for (uint32_t t = 15u; t < 30u; ++t) {
        const auto cmds = make_cmds(42u, static_cast<int32_t>(t));
        const auto ccmds = to_c_cmds(cmds);
        dog_timeline_step(ctl, ccmds.data(), static_cast<uint32_t>(ccmds.size()));
        cpptl.step(cmds);
    }
    dog_timeline_head(ctl, &chead);
    assert_c_matches_cpp(chead, cppfork.head());

    // Refold both
    dog_arena_data_t cmod = cdata;
    cmod.power_scale = 2.25;
    cmod.move_speed = 9.0;
    ArenaData cppmod = cpp_data;
    cppmod.power_scale = 2.25;
    cppmod.move_speed = 9.0;

    dog_timeline_refold(ctl, &cmod);
    cpptl.refold(cppmod);
    dog_timeline_head(ctl, &chead);
    assert_c_matches_cpp(chead, cpptl.head());

    dog_timeline_destroy(cfork);
    dog_timeline_destroy(ctl);
    std::cout << "[PASS] test_capi_roundtrip\n";
}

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
    State init(Data) const { return {}; }
    void step(State& s, std::span<const Command> commands, Data value) const {
        for (auto i : commands) s.set_transient(i, value, 1);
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
            dog::step_parallel(batch, SparseWorld{},
                [&](std::size_t i) { return std::span<const uint32_t>(&locations[i], 1); },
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
            DOG_ASSERT(child->at(n)->state == int(n));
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
static_assert(!dog::Machine<Captured>);

void test_stream() {
    for (auto stride : {1u, 7u, 64u, 257u}) {
        dog::Stream<Accumulator> s(2, stride);
        DOG_ASSERT(!s.input(0) && !s.input(1) && s.at(0)->state == 0);
        for (int n = 1; n <= 1024; ++n) DOG_ASSERT(s.push(n));
        DOG_ASSERT(!s.at(1025) && !s.rewind(1025) && !s.fork(1025) && s.tick() == 1024);
        for (int n = 0; n <= 1024; ++n) {
            const auto entry = s.at(static_cast<uint32_t>(n));
            DOG_ASSERT(entry && entry->state == n * (n + 1) && entry->output == n * 2);
        }
        auto f = s.fork(8);
        DOG_ASSERT(f && f->rewind(7) && f->push(13) && f->input(8) == 13);
        f->refold(3);
        DOG_ASSERT(f->head() == 123 && f->output() == 39 && s.at(8)->state == 72);
        DOG_ASSERT(f->rewind(0) && !f->output() && !f->input(1));
        std::vector<int> seen;
        const auto record = [&](uint32_t n, int input, const auto& entry) {
            DOG_ASSERT(input == static_cast<int>(n) && entry.output == input * 2);
            seen.push_back(input);
        };
        DOG_ASSERT(s.visit(7, 9, record) && s.visit(9, 9, record) && s.visit(9, 10, record));
        DOG_ASSERT(!s.visit(8, 3, record) && !s.visit(9, 1025, record));
        DOG_ASSERT((seen == std::vector<int>{8, 9, 10}));
        s.refold(3);
        for (int n = 0; n <= 1024; ++n) {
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

}  // namespace

int main() {
    test_paged_history();
    test_parallel_worlds();
    test_stream();
    test_dual_dynamics();
    test_timeline_and_batch();
    test_slab_and_persistent_array();
    test_indexed_delta_view();
    test_solve_map_elites_and_adam();
    test_capi_roundtrip();
    std::cout << "ALL DOGHOUSE TESTS PASSED\n";
    return 0;
}
