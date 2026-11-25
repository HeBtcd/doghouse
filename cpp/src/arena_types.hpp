#pragma once

#include <blackbox_spatial/math.hpp>
#include <cstdint>
#include <type_traits>

namespace blackbox_arena {

namespace bs = blackbox_spatial;

struct ArenaIds {
  static constexpr std::uint8_t kPlatformNone = 0;
  static constexpr std::uint8_t kPlatformFloor = 1;
  static constexpr std::uint8_t kPlatformStair1 = 2;
  static constexpr std::uint8_t kPlatformStair2 = 3;
  static constexpr std::uint8_t kPlatformStair3 = 4;
  static constexpr std::uint8_t kPlatformStair4 = 5;
  static constexpr std::uint8_t kPlatformWallPillar = 6;

  static constexpr std::uint8_t kActionNone = 0;
  static constexpr std::uint8_t kActionSlash = 1;

  static constexpr std::uint8_t kOwnerPlayer = 1;
  static constexpr std::uint8_t kOwnerEnemy0 = 2;
  static constexpr std::uint8_t kOwnerEnemy1 = 3;
  static constexpr std::uint8_t kOwnerEnemy2 = 4;

  static constexpr std::uint8_t kPhaseNone = 0;
  static constexpr std::uint8_t kPhasePlayerDashSlash = 1;
  static constexpr std::uint8_t kPhasePlayerDashSlashCd = 2;
  static constexpr std::uint8_t kPhasePlayerFury = 3;
  static constexpr std::uint8_t kPhaseEnemy0Chan = 4;
  static constexpr std::uint8_t kPhaseEnemy0ChanAura = 5;
  static constexpr std::uint8_t kPhaseEnemy0Burn = 6;
  static constexpr std::uint8_t kPhaseEnemy1Burn = 7;
  static constexpr std::uint8_t kPhaseEnemy2Burn = 8;
  static constexpr std::uint8_t kPhaseEnemy0Stun = 9;
  static constexpr std::uint8_t kPhaseEnemy1Stun = 10;
  static constexpr std::uint8_t kPhaseEnemy2Stun = 11;

  static constexpr std::uint8_t kKindNone = 0;
  static constexpr std::uint8_t kKindDashSlash = 1;
  static constexpr std::uint8_t kKindCooldown = 2;
  static constexpr std::uint8_t kKindBuff = 3;
  static constexpr std::uint8_t kKindChannel = 4;
  static constexpr std::uint8_t kKindChannelAura = 5;
  static constexpr std::uint8_t kKindBurn = 6;
  static constexpr std::uint8_t kKindStun = 7;

  static constexpr std::uint8_t kStageNone = 0;
  static constexpr std::uint8_t kStageWindup = 1;
  static constexpr std::uint8_t kStageActive = 2;
  static constexpr std::uint8_t kStageRecovery = 3;
  static constexpr std::uint8_t kStageCasting = 4;
  static constexpr std::uint8_t kStageTicking = 5;
  static constexpr std::uint8_t kStageStunned = 6;
};

struct FlatVec2 {
  double x = 0.0;
  double y = 0.0;
  bool operator==(const FlatVec2&) const = default;
};

struct FlatVec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  bool operator==(const FlatVec3&) const = default;
};

inline FlatVec2 to_flat(const bs::Vec2& v) { return {v.x, v.y}; }
inline FlatVec3 to_flat(const bs::Vec3& v) { return {v.x, v.y, v.z}; }
inline bs::Vec2 from_flat(const FlatVec2& v) { return {v.x, v.y}; }
inline bs::Vec3 from_flat(const FlatVec3& v) { return {v.x, v.y, v.z}; }

struct FKccFlat {
  FlatVec3 pos{};
  FlatVec3 vel{};
  FlatVec3 ground_normal{};
  double slope_angle = 0.0;
  std::uint8_t grounded = 0;
  std::uint8_t platform_id = 0;
  bool operator==(const FKccFlat&) const = default;
};

struct FPlayerFlat {
  FKccFlat kcc{};
  FlatVec3 facing{};
  double hp = 0.0;
  double max_hp = 0.0;
  double base_attack_power = 0.0;
  std::uint64_t tags_mask = 0;
  std::uint8_t has_fury_buff = 0;
  std::uint8_t has_weapon_enchant = 0;
  bool operator==(const FPlayerFlat&) const = default;
};

struct FWaypoints6 {
  FlatVec3 w[6]{};
  bool operator==(const FWaypoints6&) const = default;
};

struct FEnemyFlat {
  FlatVec3 pos{};
  FlatVec2 vel{};
  double hp = 0.0;
  double armor_scale = 0.0;
  std::uint64_t tags_mask = 0;
  FWaypoints6 waypoints{};
  std::int32_t waypoint_count = 0;
  std::int32_t waypoint_index = 0;
  std::uint8_t alive = 0;
  std::uint8_t has_thorns = 0;
  bool operator==(const FEnemyFlat&) const = default;
};

struct FPhaseSlot {
  std::int32_t elapsed_ticks = 0;
  std::int32_t duration_ticks = 0;
  std::int32_t period_ticks = 0;
  std::int32_t period_elapsed = 0;
  std::uint64_t tags_mask = 0;
  std::uint64_t interrupt_mask = 0;
  std::int32_t stacks = 0;
  std::int32_t max_stacks = 0;
  std::uint8_t active = 0;
  std::uint8_t id_code = 0;
  std::uint8_t owner_code = 0;
  std::uint8_t parent_code = 0;
  std::uint8_t kind_code = 0;
  std::uint8_t stage_code = 0;
  bool operator==(const FPhaseSlot&) const = default;
};

struct FFixedPhases12 {
  FPhaseSlot slots[12]{};
  bool operator==(const FFixedPhases12&) const = default;
};

struct FInputSlot {
  std::int32_t expire_tick = 0;
  std::uint8_t active = 0;
  std::uint8_t action_code = 0;
  bool operator==(const FInputSlot&) const = default;
};

struct FFixedInputs4 {
  FInputSlot slots[4]{};
  bool operator==(const FFixedInputs4&) const = default;
};

struct FArenaState {
  std::int32_t tick = 0;
  std::uint32_t area_mask = 1u;
  FPlayerFlat player{};
  FEnemyFlat e0{};
  FEnemyFlat e1{};
  FEnemyFlat e2{};
  FFixedPhases12 phases{};
  FFixedInputs4 inputs{};
  std::int32_t switch_toggle_tick = -1;
  std::int32_t buffered_slash_consumed_count = 0;
  std::int32_t skill_windup_count = 0;
  std::int32_t skill_active_count = 0;
  std::int32_t skill_recovery_count = 0;
  std::int32_t stun_blocked_cast_count = 0;
  std::int32_t channel_interrupt_cascade_count = 0;
  std::int32_t burn_pulse_count = 0;
  std::int32_t burn_completed_count = 0;
  std::int32_t intent_cue_count = 0;
  std::int32_t last_path_poly_count = 0;
  double total_damage_dealt = 0.0;
  double total_reflected_damage = 0.0;
  double total_burn_damage = 0.0;
  double min_enemy_separation = 100.0;
  double max_player_height = 0.01;
  std::uint64_t last_transition_hash = 0;
  std::uint8_t door_unlocked = 0;
  std::uint8_t last_step_had_dash_impulse = 0;

  bool operator==(const FArenaState&) const = default;
};

static_assert(std::is_trivially_copyable_v<FArenaState>,
              "FArenaState must be trivially copyable for FDogFlatSnapshot");

struct FArenaCmd {
  bs::Vec3 move_dir{};
  bool jump = false;
  bool toggle_switch = false;
  bool slash = false;
  bool enemy_start_channel = false;
  bool enemy_try_cast_while_stunned = false;
};

}  // namespace blackbox_arena
