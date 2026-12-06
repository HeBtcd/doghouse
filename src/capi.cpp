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

DOG_API dog_timeline_t* dog_timeline_create(const dog_arena_data_t* data, uint32_t stride) {
    const dogpark::ArenaData cpp_data = data ? to_cpp_data(*data) : dogpark::ArenaData{};
    return new dog_timeline_t{dog::Timeline<dogpark::ArenaSim>(dogpark::ArenaSim{}, cpp_data, stride)};
}

DOG_API void dog_timeline_destroy(dog_timeline_t* tl) {
    delete tl;
}

DOG_API void dog_timeline_step(dog_timeline_t* tl, const dog_arena_cmd_t* cmds, uint32_t count) {
    if (!tl) return;
    if (!cmds || count == 0u) {
        tl->impl.step(std::span<const dogpark::ArenaCommand>{});
        return;
    }
    if (count <= 16u) {
        dogpark::ArenaCommand buf[16]{};
        for (uint32_t i = 0; i < count; ++i) {
            buf[i] = to_cpp_cmd(cmds[i]);
        }
        tl->impl.step(std::span<const dogpark::ArenaCommand>(buf, count));
        return;
    }
    std::vector<dogpark::ArenaCommand> buf(count);
    for (uint32_t i = 0; i < count; ++i) {
        buf[i] = to_cpp_cmd(cmds[i]);
    }
    tl->impl.step(std::span<const dogpark::ArenaCommand>(buf.data(), buf.size()));
}

DOG_API void dog_timeline_seek(const dog_timeline_t* tl, uint32_t tick, dog_arena_state_t* out_state) {
    if (!tl || !out_state) return;
    *out_state = to_c_state(tl->impl.seek(tick));
}

DOG_API void dog_timeline_rewind(dog_timeline_t* tl, uint32_t tick) {
    if (!tl) return;
    tl->impl.rewind(tick);
}

DOG_API dog_timeline_t* dog_timeline_fork(const dog_timeline_t* tl, uint32_t at_tick) {
    if (!tl) return nullptr;
    return new dog_timeline_t{tl->impl.fork(at_tick)};
}

DOG_API void dog_timeline_refold(dog_timeline_t* tl, const dog_arena_data_t* new_data) {
    if (!tl || !new_data) return;
    tl->impl.refold(to_cpp_data(*new_data));
}

DOG_API void dog_timeline_head(const dog_timeline_t* tl, dog_arena_state_t* out_state) {
    if (!tl || !out_state) return;
    *out_state = to_c_state(tl->impl.head());
}

DOG_API uint32_t dog_timeline_tick(const dog_timeline_t* tl) {
    if (!tl) return 0u;
    return tl->impl.tick();
}

} // extern "C"
