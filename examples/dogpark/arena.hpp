#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include "dog/dual.hpp"
#include "dog/world.hpp"
#include "dynamics.hpp"

namespace dogpark {

enum class CommandKind : int32_t {
    Move = 0,
    ToggleDoor = 1,
    BufferAttack = 2,
    StartChannel = 3,
    InterruptChannel = 4,
    TriggerAura = 5,
    SwapSkin = 6
};

enum class ComboPhase : int32_t {
    Idle = 0,
    Windup = 1,
    Active = 2,
    Recover = 3
};

enum class SlotKey : int32_t {
    Hero = 0,
    DoorGate = 1,
    AuraFx = 2,
    ChannelFx = 3
};

enum class AssetKind : int32_t {
    HeroV1 = 1,
    HeroV2 = 2,
    HeroV3 = 3,
    DoorClosed = 10,
    DoorOpen = 11,
    BurnAuraFx = 20,
    BarrierChannelFx = 30
};

struct ArenaCommand {
    CommandKind kind = CommandKind::Move;
    double dir_x = 0.0;
    double dir_z = 0.0;
    int32_t arg = 0;
};

struct ArenaData {
    int32_t init_hero_hp = 120;
    int32_t init_dummy_hp = 300;
    double base_attack_power = 40.0;
    double flat_bonus = 8.0;
    double power_scale = 1.25;
    double armor_mitigation = 10.0;
    double damage_cap = 95.0;
    double move_speed = 5.0;
    double arena_min_x = 0.0;
    double arena_max_x = 9.0;
    double arena_half_z = 3.0;
    double door_x = 4.0;
    double door_half_z = 1.0;
    int32_t windup_ticks = 1;
    int32_t active_ticks = 1;
    int32_t recover_ticks = 1;
    int32_t cooldown_ticks = 2;
    int32_t buffer_window_ticks = 4;
    int32_t aura_duration_ticks = 6;
    int32_t aura_period_ticks = 2;
    int32_t channel_duration_ticks = 5;
    double camera_frequency = 2.5;
    double camera_damping = 1.0;
    double camera_response = 0.0;
    double camera_precision = 0.02;
    double dt = 0.1;
};

struct ArenaState {
    int64_t tick = 0;
    double hero_x = 0.0;
    double hero_z = 0.0;
    double hero_vel_x = 0.0;
    double hero_vel_z = 0.0;
    int32_t door_open = 0;
    int64_t door_blocked_count = 0;

    int32_t hero_hp = 0;
    int32_t dummy_hp = 0;
    double total_damage_dealt = 0.0;
    int64_t combo_hits = 0;

    ComboPhase phase = ComboPhase::Idle;
    int32_t phase_elapsed = 0;
    int32_t cooldown_remaining = 0;

    int32_t aura_active = 0;
    int32_t aura_remaining = 0;
    int32_t aura_period_counter = 0;

    int32_t channel_active = 0;
    int32_t channel_remaining = 0;

    int64_t buf_attack_expire = -1;
    int64_t buf_channel_expire = -1;

    int64_t pulse_count = 0;
    int64_t transition_count = 0;
    int64_t completed_count = 0;
    int64_t interrupted_count = 0;
    int64_t barrier_blocked_count = 0;

    double camera_x = 0.0;
    double camera_vel_x = 0.0;
    double camera_target_x = 0.0;
    int32_t camera_settled = 0;

    int32_t skin_tier = 0;
    uint32_t checksum = 0;

    bool operator==(const ArenaState&) const = default;
};

namespace detail {

inline double compute_slash_damage(const ArenaData& data) noexcept {
    const double raw = (data.base_attack_power + data.flat_bonus) * data.power_scale - data.armor_mitigation;
    const double scaled = raw * 1.1 + 3.0;
    return std::clamp(scaled, 1.0, data.damage_cap);
}

inline double compute_spark_damage(double primary_damage, const ArenaData& data) noexcept {
    return std::clamp(primary_damage * 0.25, 1.0, data.damage_cap);
}

inline double compute_burn_damage(const ArenaData& data) noexcept {
    return std::clamp(12.0 * 1.5, 1.0, data.damage_cap);
}

inline void apply_damage(double& total_damage_dealt, int32_t& dummy_hp, double damage) noexcept {
    total_damage_dealt += damage;
    const int32_t rounded = static_cast<int32_t>(std::round(damage));
    dummy_hp = std::max(0, dummy_hp - rounded);
}

inline void step_arena_core(
    int64_t& tick,
    double& hero_x,
    double& hero_z,
    double& hero_vel_x,
    double& hero_vel_z,
    int32_t& door_open,
    int64_t& door_blocked_count,
    int32_t& dummy_hp,
    double& total_damage_dealt,
    int64_t& combo_hits,
    ComboPhase& phase,
    int32_t& phase_elapsed,
    int32_t& cooldown_remaining,
    int32_t& aura_active,
    int32_t& aura_remaining,
    int32_t& aura_period_counter,
    int32_t& channel_active,
    int32_t& channel_remaining,
    int64_t& buf_attack_expire,
    int64_t& buf_channel_expire,
    int64_t& pulse_count,
    int64_t& transition_count,
    int64_t& completed_count,
    int64_t& interrupted_count,
    int64_t& barrier_blocked_count,
    double& camera_x,
    double& camera_vel_x,
    double& camera_target_x,
    int32_t& camera_settled,
    int32_t& skin_tier,
    std::span<const ArenaCommand> cmds,
    const ArenaData& data
) noexcept {
    const int64_t current_tick = tick;
    if (buf_attack_expire <= current_tick) buf_attack_expire = -1;
    if (buf_channel_expire <= current_tick) buf_channel_expire = -1;

    double move_x = 0.0;
    double move_z = 0.0;
    for (const ArenaCommand& cmd : cmds) {
        switch (cmd.kind) {
        case CommandKind::Move:
            move_x = cmd.dir_x;
            move_z = cmd.dir_z;
            break;
        case CommandKind::ToggleDoor:
            door_open = door_open == 0 ? 1 : 0;
            break;
        case CommandKind::BufferAttack:
            buf_attack_expire = current_tick + std::min<int64_t>(data.buffer_window_ticks, INT64_MAX - current_tick);
            break;
        case CommandKind::StartChannel:
            buf_channel_expire = current_tick + std::min<int64_t>(data.buffer_window_ticks, INT64_MAX - current_tick);
            break;
        case CommandKind::InterruptChannel:
            if (channel_active != 0) {
                channel_active = 0;
                channel_remaining = 0;
                interrupted_count += 1;
            }
            break;
        case CommandKind::TriggerAura:
            aura_active = 1;
            aura_remaining = data.aura_duration_ticks;
            aura_period_counter = 0;
            break;
        case CommandKind::SwapSkin:
            skin_tier = cmd.arg;
            break;
        }
    }

    if (phase == ComboPhase::Idle && cooldown_remaining == 0 && buf_attack_expire > current_tick) {
        buf_attack_expire = -1;
        phase = ComboPhase::Windup;
        phase_elapsed = 0;
    }
    if (channel_active == 0 && buf_channel_expire > current_tick) {
        buf_channel_expire = -1;
        channel_active = 1;
        channel_remaining = data.channel_duration_ticks;
    }

    bool fire_combo_slash = false;
    switch (phase) {
    case ComboPhase::Windup:
        phase_elapsed += 1;
        if (phase_elapsed >= data.windup_ticks) {
            phase = ComboPhase::Active;
            phase_elapsed = 0;
            transition_count += 1;
            fire_combo_slash = true;
        }
        break;
    case ComboPhase::Active:
        phase_elapsed += 1;
        if (phase_elapsed >= data.active_ticks) {
            phase = ComboPhase::Recover;
            phase_elapsed = 0;
            transition_count += 1;
        }
        break;
    case ComboPhase::Recover:
        phase_elapsed += 1;
        if (phase_elapsed >= data.recover_ticks) {
            phase = ComboPhase::Idle;
            phase_elapsed = 0;
            completed_count += 1;
            cooldown_remaining = data.cooldown_ticks;
        }
        break;
    case ComboPhase::Idle:
        if (cooldown_remaining > 0) cooldown_remaining -= 1;
        break;
    }

    bool fire_aura_pulse = false;
    if (aura_active != 0) {
        aura_period_counter += 1;
        if (aura_period_counter >= data.aura_period_ticks) {
            aura_period_counter = 0;
            pulse_count += 1;
            fire_aura_pulse = true;
        }
        aura_remaining -= 1;
        if (aura_remaining <= 0) {
            aura_active = 0;
            aura_remaining = 0;
            aura_period_counter = 0;
            completed_count += 1;
        }
    }

    if (channel_active != 0) {
        channel_remaining -= 1;
        if (channel_remaining <= 0) {
            channel_active = 0;
            channel_remaining = 0;
            completed_count += 1;
        }
    }

    if (fire_combo_slash) {
        const double slash_dmg = compute_slash_damage(data);
        const double spark_dmg = compute_spark_damage(slash_dmg, data);
        apply_damage(total_damage_dealt, dummy_hp, slash_dmg + spark_dmg);
        combo_hits += 1;
    }
    if (fire_aura_pulse) {
        if (channel_active != 0) {
            barrier_blocked_count += 1;
        } else {
            apply_damage(total_damage_dealt, dummy_hp, compute_burn_damage(data));
        }
    }

    const double len_sq = move_x * move_x + move_z * move_z;
    if (len_sq > 1.0) {
        const double inv_len = 1.0 / std::sqrt(len_sq);
        move_x *= inv_len;
        move_z *= inv_len;
    }
    double vx = move_x * data.move_speed;
    const double vz = move_z * data.move_speed;
    double next_x = std::clamp(hero_x + vx * data.dt, data.arena_min_x, data.arena_max_x);
    const double next_z = std::clamp(hero_z + vz * data.dt, -data.arena_half_z, data.arena_half_z);

    const bool crossing_door =
        (hero_x <= data.door_x && next_x > data.door_x) ||
        (hero_x >= data.door_x && next_x < data.door_x);
    if (crossing_door && (door_open == 0 || std::abs(next_z) > data.door_half_z)) {
        next_x = data.door_x;
        vx = 0.0;
        door_blocked_count += 1;
    }

    hero_x = next_x;
    hero_z = next_z;
    hero_vel_x = vx;
    hero_vel_z = vz;

    const dynamics::DynamicsDef<double> cam_def{
        data.camera_frequency, data.camera_damping, data.camera_response
    };
    const dynamics::DynamicsPrecision cam_prec{data.camera_precision};
    const double prev_target = camera_target_x;
    const double next_target = hero_x;
    const double delta_target = next_target - prev_target;
    dynamics::DynamicsState<double> cam_state{camera_x, camera_vel_x};
    cam_state = dynamics::kick(cam_state, delta_target, cam_def);
    const double input_vel_x = data.dt > 0.0 ? delta_target / data.dt : 0.0;
    const dynamics::DynamicsState<double> cam_input{next_target, input_vel_x};
    cam_state = dynamics::step(cam_input, cam_state, cam_def, data.dt);
    const auto snapped = dynamics::try_stop(cam_state, next_target, cam_def, cam_prec);
    camera_x = snapped.state.value;
    camera_vel_x = snapped.state.velocity;
    camera_target_x = next_target;
    camera_settled = snapped.stopped ? 1 : 0;

    tick += 1;
}

}  // namespace detail

struct ArenaSim {
    using State = ArenaState;
    using Command = std::span<const ArenaCommand>;
    using Output = void;
    using Data = ArenaData;

    static uint32_t compute_checksum(const ArenaState& s) noexcept {
        auto bits = [](double v) { return std::bit_cast<int64_t>(v); };
        const int64_t vals[] = {
            s.tick, bits(s.hero_x), bits(s.hero_z), bits(s.hero_vel_x), bits(s.hero_vel_z),
            s.door_open, s.door_blocked_count, s.hero_hp, s.dummy_hp,
            bits(s.total_damage_dealt), s.combo_hits, static_cast<int64_t>(s.phase),
            s.phase_elapsed, s.cooldown_remaining, s.aura_active, s.aura_remaining, s.aura_period_counter,
            s.channel_active, s.channel_remaining, s.buf_attack_expire, s.buf_channel_expire,
            s.pulse_count, s.transition_count, s.completed_count,
            s.interrupted_count, s.barrier_blocked_count,
            bits(s.camera_x), bits(s.camera_vel_x), bits(s.camera_target_x), s.camera_settled, s.skin_tier
        };
        uint32_t h = 2166136261u;
        for (int64_t v : vals) {
            const uint64_t u = static_cast<uint64_t>(v);
            h ^= static_cast<uint32_t>(u & 0xffffffffull);
            h *= 16777619u;
            h ^= static_cast<uint32_t>(u >> 32);
            h *= 16777619u;
        }
        return h;
    }

    static ArenaState initial(const ArenaData& data) noexcept {
        ArenaState s{};
        s.tick = 0;
        s.hero_x = 1.5;
        s.hero_z = 0.0;
        s.hero_hp = data.init_hero_hp;
        s.dummy_hp = data.init_dummy_hp;
        s.buf_attack_expire = -1;
        s.buf_channel_expire = -1;
        s.camera_x = 1.5;
        s.camera_target_x = 1.5;
        s.camera_settled = 1;
        s.checksum = compute_checksum(s);
        return s;
    }

    static dog::Result<State> transition(State s, Command cmds, const Data& data) noexcept {
        detail::step_arena_core(
            s.tick, s.hero_x, s.hero_z, s.hero_vel_x, s.hero_vel_z,
            s.door_open, s.door_blocked_count, s.dummy_hp, s.total_damage_dealt, s.combo_hits,
            s.phase, s.phase_elapsed, s.cooldown_remaining,
            s.aura_active, s.aura_remaining, s.aura_period_counter,
            s.channel_active, s.channel_remaining,
            s.buf_attack_expire, s.buf_channel_expire,
            s.pulse_count, s.transition_count, s.completed_count,
            s.interrupted_count, s.barrier_blocked_count,
            s.camera_x, s.camera_vel_x, s.camera_target_x, s.camera_settled,
            s.skin_tier, cmds, data
        );
        s.checksum = compute_checksum(s);
        return {s};
    }
};

static_assert(dog::Machine<ArenaSim>);

struct ArenaBatchSoA {
    std::size_t world_count = 0;
    std::size_t capacity = 0;
    std::unique_ptr<std::byte[]> backing;

    double* hero_x = nullptr;
    double* hero_z = nullptr;
    double* hero_vel_x = nullptr;
    double* hero_vel_z = nullptr;
    double* total_damage_dealt = nullptr;
    double* camera_x = nullptr;
    double* camera_vel_x = nullptr;
    double* camera_target_x = nullptr;

    int64_t* tick = nullptr;
    int32_t* door_open = nullptr;
    int64_t* door_blocked_count = nullptr;
    int32_t* hero_hp = nullptr;
    int32_t* dummy_hp = nullptr;
    int64_t* combo_hits = nullptr;
    int32_t* phase = nullptr;
    int32_t* phase_elapsed = nullptr;
    int32_t* cooldown_remaining = nullptr;
    int32_t* aura_active = nullptr;
    int32_t* aura_remaining = nullptr;
    int32_t* aura_period_counter = nullptr;
    int32_t* channel_active = nullptr;
    int32_t* channel_remaining = nullptr;
    int64_t* buf_attack_expire = nullptr;
    int64_t* buf_channel_expire = nullptr;
    int64_t* pulse_count = nullptr;
    int64_t* transition_count = nullptr;
    int64_t* completed_count = nullptr;
    int64_t* interrupted_count = nullptr;
    int64_t* barrier_blocked_count = nullptr;
    int32_t* camera_settled = nullptr;
    int32_t* skin_tier = nullptr;
    uint32_t* checksum = nullptr;

    void fork_from(const ArenaState& seed, std::size_t count) {
        if (count > capacity) {
            const std::size_t aligned_slots = (count + 7u) & ~std::size_t{7};
            const std::size_t dbl_bytes = aligned_slots * sizeof(double);
            const std::size_t i32_bytes = aligned_slots * sizeof(int32_t);
            const std::size_t i64_bytes = aligned_slots * sizeof(int64_t);
            const std::size_t total_bytes = 64u + 8u * dbl_bytes + 10u * i64_bytes + 14u * i32_bytes;
            backing = std::make_unique<std::byte[]>(total_bytes);
            capacity = aligned_slots;

            std::uintptr_t ptr = (reinterpret_cast<std::uintptr_t>(backing.get()) + 63u) & ~std::uintptr_t{63};
            auto next_dbl = [&]() -> double* {
                auto* p = reinterpret_cast<double*>(ptr);
                ptr += dbl_bytes;
                return p;
            };
            auto next_i64 = [&]() -> int64_t* {
                auto* p = reinterpret_cast<int64_t*>(ptr);
                ptr += i64_bytes;
                return p;
            };
            auto next_i32 = [&]() -> int32_t* {
                auto* p = reinterpret_cast<int32_t*>(ptr);
                ptr += i32_bytes;
                return p;
            };

            hero_x = next_dbl();
            hero_z = next_dbl();
            hero_vel_x = next_dbl();
            hero_vel_z = next_dbl();
            total_damage_dealt = next_dbl();
            camera_x = next_dbl();
            camera_vel_x = next_dbl();
            camera_target_x = next_dbl();

            tick = next_i64();
            door_open = next_i32();
            door_blocked_count = next_i64();
            hero_hp = next_i32();
            dummy_hp = next_i32();
            combo_hits = next_i64();
            phase = next_i32();
            phase_elapsed = next_i32();
            cooldown_remaining = next_i32();
            aura_active = next_i32();
            aura_remaining = next_i32();
            aura_period_counter = next_i32();
            channel_active = next_i32();
            channel_remaining = next_i32();
            buf_attack_expire = next_i64();
            buf_channel_expire = next_i64();
            pulse_count = next_i64();
            transition_count = next_i64();
            completed_count = next_i64();
            interrupted_count = next_i64();
            barrier_blocked_count = next_i64();
            camera_settled = next_i32();
            skin_tier = next_i32();
            checksum = reinterpret_cast<uint32_t*>(next_i32());
        }

        world_count = count;
        std::fill_n(tick, count, seed.tick);
        std::fill_n(hero_x, count, seed.hero_x);
        std::fill_n(hero_z, count, seed.hero_z);
        std::fill_n(hero_vel_x, count, seed.hero_vel_x);
        std::fill_n(hero_vel_z, count, seed.hero_vel_z);
        std::fill_n(door_open, count, seed.door_open);
        std::fill_n(door_blocked_count, count, seed.door_blocked_count);
        std::fill_n(hero_hp, count, seed.hero_hp);
        std::fill_n(dummy_hp, count, seed.dummy_hp);
        std::fill_n(total_damage_dealt, count, seed.total_damage_dealt);
        std::fill_n(combo_hits, count, seed.combo_hits);
        std::fill_n(phase, count, static_cast<int32_t>(seed.phase));
        std::fill_n(phase_elapsed, count, seed.phase_elapsed);
        std::fill_n(cooldown_remaining, count, seed.cooldown_remaining);
        std::fill_n(aura_active, count, seed.aura_active);
        std::fill_n(aura_remaining, count, seed.aura_remaining);
        std::fill_n(aura_period_counter, count, seed.aura_period_counter);
        std::fill_n(channel_active, count, seed.channel_active);
        std::fill_n(channel_remaining, count, seed.channel_remaining);
        std::fill_n(buf_attack_expire, count, seed.buf_attack_expire);
        std::fill_n(buf_channel_expire, count, seed.buf_channel_expire);
        std::fill_n(pulse_count, count, seed.pulse_count);
        std::fill_n(transition_count, count, seed.transition_count);
        std::fill_n(completed_count, count, seed.completed_count);
        std::fill_n(interrupted_count, count, seed.interrupted_count);
        std::fill_n(barrier_blocked_count, count, seed.barrier_blocked_count);
        std::fill_n(camera_x, count, seed.camera_x);
        std::fill_n(camera_vel_x, count, seed.camera_vel_x);
        std::fill_n(camera_target_x, count, seed.camera_target_x);
        std::fill_n(camera_settled, count, seed.camera_settled);
        std::fill_n(skin_tier, count, seed.skin_tier);
        std::fill_n(checksum, count, seed.checksum);
    }

    ArenaState read_world(std::size_t w) const noexcept {
        ArenaState s{};
        s.tick = tick[w];
        s.hero_x = hero_x[w];
        s.hero_z = hero_z[w];
        s.hero_vel_x = hero_vel_x[w];
        s.hero_vel_z = hero_vel_z[w];
        s.door_open = door_open[w];
        s.door_blocked_count = door_blocked_count[w];
        s.hero_hp = hero_hp[w];
        s.dummy_hp = dummy_hp[w];
        s.total_damage_dealt = total_damage_dealt[w];
        s.combo_hits = combo_hits[w];
        s.phase = static_cast<ComboPhase>(phase[w]);
        s.phase_elapsed = phase_elapsed[w];
        s.cooldown_remaining = cooldown_remaining[w];
        s.aura_active = aura_active[w];
        s.aura_remaining = aura_remaining[w];
        s.aura_period_counter = aura_period_counter[w];
        s.channel_active = channel_active[w];
        s.channel_remaining = channel_remaining[w];
        s.buf_attack_expire = buf_attack_expire[w];
        s.buf_channel_expire = buf_channel_expire[w];
        s.pulse_count = pulse_count[w];
        s.transition_count = transition_count[w];
        s.completed_count = completed_count[w];
        s.interrupted_count = interrupted_count[w];
        s.barrier_blocked_count = barrier_blocked_count[w];
        s.camera_x = camera_x[w];
        s.camera_vel_x = camera_vel_x[w];
        s.camera_target_x = camera_target_x[w];
        s.camera_settled = camera_settled[w];
        s.skin_tier = skin_tier[w];
        s.checksum = checksum[w];
        return s;
    }

    template <typename CmdsFn, typename DataFn>
    void step_all(CmdsFn&& cmds_fn, DataFn&& data_fn) noexcept {
        for (std::size_t w = 0; w < world_count; ++w) {
            auto ph = static_cast<ComboPhase>(phase[w]);
            detail::step_arena_core(
                tick[w], hero_x[w], hero_z[w], hero_vel_x[w], hero_vel_z[w],
                door_open[w], door_blocked_count[w], dummy_hp[w], total_damage_dealt[w], combo_hits[w],
                ph, phase_elapsed[w], cooldown_remaining[w],
                aura_active[w], aura_remaining[w], aura_period_counter[w],
                channel_active[w], channel_remaining[w],
                buf_attack_expire[w], buf_channel_expire[w],
                pulse_count[w], transition_count[w], completed_count[w],
                interrupted_count[w], barrier_blocked_count[w],
                camera_x[w], camera_vel_x[w], camera_target_x[w], camera_settled[w],
                skin_tier[w], cmds_fn(w), data_fn(w)
            );
            phase[w] = static_cast<int32_t>(ph);
            checksum[w] = ArenaSim::compute_checksum(read_world(w));
        }
    }

    std::size_t size() const noexcept { return world_count; }
};

struct ArenaViewRow {
    AssetKind hero_asset = AssetKind::HeroV1;
    AssetKind door_asset = AssetKind::DoorClosed;
    bool aura_active = false;
    bool channel_active = false;
    bool in_spatial_window = false;
    double hero_x = 0.0;
    double hero_z = 0.0;
    int32_t hero_hp = 0;

    bool operator==(const ArenaViewRow&) const = default;
};

inline AssetKind hero_asset_for_tier(int32_t tier) noexcept {
    if (tier == 0) return AssetKind::HeroV1;
    if (tier == 1) return AssetKind::HeroV2;
    return AssetKind::HeroV3;
}

inline std::optional<ArenaViewRow> project_arena_row(
    const ArenaState& s,
    double center_x = 4.5,
    double center_z = 0.0,
    double radius_sq = 16.0
) noexcept {
    if (s.hero_hp <= 0) return std::nullopt;
    const double dx = s.hero_x - center_x;
    const double dz = s.hero_z - center_z;
    const bool visible = (dx * dx + dz * dz) <= radius_sq;
    if (!visible) return std::nullopt;
    return ArenaViewRow{
        hero_asset_for_tier(s.skin_tier),
        s.door_open != 0 ? AssetKind::DoorOpen : AssetKind::DoorClosed,
        s.aura_active != 0,
        s.channel_active != 0,
        visible,
        s.hero_x,
        s.hero_z,
        s.hero_hp
    };
}

template <int K>
inline void step_camera_dual(
    dynamics::DynamicsState<dog::Dual<K>>& cam_state,
    double& prev_target,
    double next_target,
    const dynamics::DynamicsDef<dog::Dual<K>>& def,
    double dt
) noexcept {
    const double delta_target = next_target - prev_target;
    cam_state = dynamics::kick(cam_state, delta_target, def);
    const double input_vel = dt > 0.0 ? delta_target / dt : 0.0;
    const dynamics::DynamicsState<dog::Dual<K>> input{
        dog::Dual<K>(next_target),
        dog::Dual<K>(input_vel)
    };
    cam_state = dynamics::step(input, cam_state, def, dt);
    prev_target = next_target;
}

}  // namespace dogpark
