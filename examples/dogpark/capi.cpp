#include "dog/capi.h"
#include "dog/timeline.hpp"
#include "arena.hpp"

#include <span>
#include <vector>

namespace {

dogpark::ArenaData to_cpp_data(const dog_arena_data_t& d) {
    dogpark::ArenaData out{};
    out.init_hero_hp = d.init_hero_hp;
    out.init_dummy_hp = d.init_dummy_hp;
    out.base_attack_power = d.base_attack_power;
    out.flat_bonus = d.flat_bonus;
    out.power_scale = d.power_scale;
    out.armor_mitigation = d.armor_mitigation;
    out.damage_cap = d.damage_cap;
    out.move_speed = d.move_speed;
    out.arena_min_x = d.arena_min_x;
    out.arena_max_x = d.arena_max_x;
    out.arena_half_z = d.arena_half_z;
    out.door_x = d.door_x;
    out.door_half_z = d.door_half_z;
    out.windup_ticks = d.windup_ticks;
    out.active_ticks = d.active_ticks;
    out.recover_ticks = d.recover_ticks;
    out.cooldown_ticks = d.cooldown_ticks;
    out.buffer_window_ticks = d.buffer_window_ticks;
    out.aura_duration_ticks = d.aura_duration_ticks;
    out.aura_period_ticks = d.aura_period_ticks;
    out.channel_duration_ticks = d.channel_duration_ticks;
    out.camera_frequency = d.camera_frequency;
    out.camera_damping = d.camera_damping;
    out.camera_response = d.camera_response;
    out.camera_precision = d.camera_precision;
    out.dt = d.dt;
    return out;
}

dog_arena_data_t to_c_data(const dogpark::ArenaData& d) {
    dog_arena_data_t out{};
    out.init_hero_hp = d.init_hero_hp;
    out.init_dummy_hp = d.init_dummy_hp;
    out.base_attack_power = d.base_attack_power;
    out.flat_bonus = d.flat_bonus;
    out.power_scale = d.power_scale;
    out.armor_mitigation = d.armor_mitigation;
    out.damage_cap = d.damage_cap;
    out.move_speed = d.move_speed;
    out.arena_min_x = d.arena_min_x;
    out.arena_max_x = d.arena_max_x;
    out.arena_half_z = d.arena_half_z;
    out.door_x = d.door_x;
    out.door_half_z = d.door_half_z;
    out.windup_ticks = d.windup_ticks;
    out.active_ticks = d.active_ticks;
    out.recover_ticks = d.recover_ticks;
    out.cooldown_ticks = d.cooldown_ticks;
    out.buffer_window_ticks = d.buffer_window_ticks;
    out.aura_duration_ticks = d.aura_duration_ticks;
    out.aura_period_ticks = d.aura_period_ticks;
    out.channel_duration_ticks = d.channel_duration_ticks;
    out.camera_frequency = d.camera_frequency;
    out.camera_damping = d.camera_damping;
    out.camera_response = d.camera_response;
    out.camera_precision = d.camera_precision;
    out.dt = d.dt;
    return out;
}

dog_arena_state_t to_c_state(const dogpark::ArenaState& s) {
    dog_arena_state_t out{};
    out.tick = s.tick;
    out.hero_x = s.hero_x;
    out.hero_z = s.hero_z;
    out.hero_vel_x = s.hero_vel_x;
    out.hero_vel_z = s.hero_vel_z;
    out.door_open = s.door_open;
    out.door_blocked_count = s.door_blocked_count;
    out.hero_hp = s.hero_hp;
    out.dummy_hp = s.dummy_hp;
    out.total_damage_dealt = s.total_damage_dealt;
    out.combo_hits = s.combo_hits;
    out.phase = static_cast<int32_t>(s.phase);
    out.phase_elapsed = s.phase_elapsed;
    out.cooldown_remaining = s.cooldown_remaining;
    out.aura_active = s.aura_active;
    out.aura_remaining = s.aura_remaining;
    out.aura_period_counter = s.aura_period_counter;
    out.channel_active = s.channel_active;
    out.channel_remaining = s.channel_remaining;
    out.buf_attack_expire = s.buf_attack_expire;
    out.buf_channel_expire = s.buf_channel_expire;
    out.pulse_count = s.pulse_count;
    out.transition_count = s.transition_count;
    out.completed_count = s.completed_count;
    out.interrupted_count = s.interrupted_count;
    out.barrier_blocked_count = s.barrier_blocked_count;
    out.camera_x = s.camera_x;
    out.camera_vel_x = s.camera_vel_x;
    out.camera_target_x = s.camera_target_x;
    out.camera_settled = s.camera_settled;
    out.skin_tier = s.skin_tier;
    out.checksum = s.checksum;
    return out;
}

dogpark::ArenaCommand to_cpp_cmd(const dog_arena_cmd_t& c) {
    dogpark::ArenaCommand out{};
    out.kind = static_cast<dogpark::CommandKind>(c.kind);
    out.dir_x = c.dir_x;
    out.dir_z = c.dir_z;
    out.arg = c.arg;
    return out;
}

} // namespace

struct dog_timeline_t {
    dog::Timeline<dogpark::ArenaSim> impl;
};

extern "C" {

DOG_API dog_arena_data_t dog_default_data(void) {
    return to_c_data(dogpark::ArenaData{});
}

DOG_API dog_timeline_t* dog_timeline_create(const dog_arena_data_t* data, uint64_t stride) try {
    if (!data) return nullptr;
    return new dog_timeline_t{dog::Timeline<dogpark::ArenaSim>(to_cpp_data(*data), stride)};
} catch (...) {
    return nullptr;
}

DOG_API void dog_timeline_destroy(dog_timeline_t* tl) {
    delete tl;
}

DOG_API int dog_timeline_step(dog_timeline_t* tl, const dog_arena_cmd_t* cmds, uint32_t count) try {
    if (!tl || (!cmds && count) || tl->impl.tick() == INT64_MAX) return 0;
    dogpark::ArenaCommand local[16];
    std::vector<dogpark::ArenaCommand> large;
    if (count > 16) large.resize(count);
    auto* buf = count > 16 ? large.data() : local;
    for (uint32_t i = 0; i < count; ++i) buf[i] = to_cpp_cmd(cmds[i]);
    return tl->impl.push({buf, count});
} catch (...) {
    return 0;
}

DOG_API int dog_timeline_seek(const dog_timeline_t* tl, uint64_t tick, dog_arena_state_t* out_state) {
    if (!tl || !out_state) return 0;
    const auto state = tl->impl.seek(tick);
    if (!state) return 0;
    *out_state = to_c_state(*state);
    return 1;
}

DOG_API int dog_timeline_rewind(dog_timeline_t* tl, uint64_t tick) try {
    return tl && tl->impl.rewind(tick);
} catch (...) {
    return 0;
}

DOG_API dog_timeline_t* dog_timeline_fork(const dog_timeline_t* tl, uint64_t at_tick) try {
    if (!tl) return nullptr;
    auto branch = tl->impl.fork(at_tick);
    return branch ? new dog_timeline_t{std::move(*branch)} : nullptr;
} catch (...) {
    return nullptr;
}

DOG_API int dog_timeline_refold(dog_timeline_t* tl, const dog_arena_data_t* new_data) try {
    if (!tl || !new_data) return 0;
    tl->impl.refold(to_cpp_data(*new_data));
    return 1;
} catch (...) {
    return 0;
}

DOG_API int dog_timeline_head(const dog_timeline_t* tl, dog_arena_state_t* out_state) {
    if (!tl || !out_state) return 0;
    *out_state = to_c_state(tl->impl.head());
    return 1;
}

DOG_API int64_t dog_timeline_tick(const dog_timeline_t* tl) {
    if (!tl) return -1;
    return static_cast<int64_t>(tl->impl.tick());
}

}
