#pragma once

#include <stdint.h>

#ifdef _WIN32
  #ifdef DOG_CAPI_EXPORTS
    #define DOG_API __declspec(dllexport)
  #else
    #define DOG_API __declspec(dllimport)
  #endif
#else
  #define DOG_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dog_arena_cmd_t {
    int32_t kind; /* 0=Move, 1=ToggleDoor, 2=BufferAttack, 3=StartChannel, 4=InterruptChannel, 5=TriggerAura, 6=SwapSkin */
    double dir_x;
    double dir_z;
    int32_t arg;
} dog_arena_cmd_t;

typedef struct dog_arena_data_t {
    int32_t init_hero_hp;
    int32_t init_dummy_hp;
    double base_attack_power;
    double flat_bonus;
    double power_scale;
    double armor_mitigation;
    double damage_cap;
    double move_speed;
    double arena_min_x;
    double arena_max_x;
    double arena_half_z;
    double door_x;
    double door_half_z;
    int32_t windup_ticks;
    int32_t active_ticks;
    int32_t recover_ticks;
    int32_t cooldown_ticks;
    int32_t buffer_window_ticks;
    int32_t aura_duration_ticks;
    int32_t aura_period_ticks;
    int32_t channel_duration_ticks;
    double camera_frequency;
    double camera_damping;
    double camera_response;
    double camera_precision;
    double dt;
} dog_arena_data_t;

typedef struct dog_arena_state_t {
    int32_t tick;
    double hero_x;
    double hero_z;
    double hero_vel_x;
    double hero_vel_z;
    int32_t door_open;
    int32_t door_blocked_count;

    int32_t hero_hp;
    int32_t dummy_hp;
    double total_damage_dealt;
    int32_t combo_hits;

    int32_t phase; /* 0=Idle, 1=Windup, 2=Active, 3=Recover */
    int32_t phase_elapsed;
    int32_t cooldown_remaining;

    int32_t aura_active;
    int32_t aura_remaining;
    int32_t aura_period_counter;

    int32_t channel_active;
    int32_t channel_remaining;

    int32_t buf_attack_expire;
    int32_t buf_channel_expire;

    int32_t pulse_count;
    int32_t transition_count;
    int32_t completed_count;
    int32_t interrupted_count;
    int32_t barrier_blocked_count;

    double camera_x;
    double camera_vel_x;
    double camera_target_x;
    int32_t camera_settled;

    int32_t skin_tier;
    uint32_t checksum;
} dog_arena_state_t;

typedef struct dog_timeline_t dog_timeline_t;

DOG_API dog_arena_data_t dog_default_data(void);
DOG_API dog_timeline_t* dog_timeline_create(const dog_arena_data_t* data, uint32_t stride);
DOG_API void dog_timeline_destroy(dog_timeline_t* tl);
DOG_API void dog_timeline_step(dog_timeline_t* tl, const dog_arena_cmd_t* cmds, uint32_t count);
DOG_API void dog_timeline_seek(const dog_timeline_t* tl, uint32_t tick, dog_arena_state_t* out_state);
DOG_API void dog_timeline_rewind(dog_timeline_t* tl, uint32_t tick);
DOG_API dog_timeline_t* dog_timeline_fork(const dog_timeline_t* tl, uint32_t at_tick);
DOG_API void dog_timeline_refold(dog_timeline_t* tl, const dog_arena_data_t* new_data);
DOG_API void dog_timeline_head(const dog_timeline_t* tl, dog_arena_state_t* out_state);
DOG_API uint32_t dog_timeline_tick(const dog_timeline_t* tl);

#ifdef __cplusplus
}
#endif
