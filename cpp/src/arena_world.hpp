#pragma once

#include "arena_types.hpp"

#include <blackbox_spatial/spatial.hpp>
#include <cadence/cadence.hpp>
#include <ledger/ledger.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace blackbox_arena {

struct FArenaData {
  bs::World world;
  std::shared_ptr<bs::BvhSpatialQuery> bvh;
  std::shared_ptr<bs::DeterministicSpatialQuery> spatial;
  bs::NavMeshData nav_mesh;
  bs::KccConfig player_kcc_config{};
  ledger::TagRegistry tags;
  std::vector<cadence::StageRule> stage_rules;
  std::vector<ledger::Modifier> player_modifiers;
  std::vector<ledger::FormulaOp> attack_formula;
  std::vector<ledger::Interceptor> combat_interceptors;

  std::uint64_t stun_exact_mask = 0;
  std::uint64_t stun_implied_mask = 0;
  std::uint64_t skill_melee_mask = 0;
  std::uint64_t damage_physical_mask = 0;
  std::uint64_t damage_fire_mask = 0;
  std::uint64_t cue_hit_mask = 0;
  std::uint64_t cue_reflect_mask = 0;
  std::uint64_t cue_burn_mask = 0;
  std::uint64_t cue_stun_mask = 0;

  double dt = 1.0 / 60.0;
  double orca_radius = 0.4;
  double orca_neighbor_dist = 6.0;
  double orca_time_horizon = 1.5;
  double orca_max_speed = 3.5;
  double slash_range = 3.2;
  double burn_damage_per_pulse = 8.0;
};

namespace arena_world {

inline bs::Shape make_box(const bs::Vec3& center, const bs::Vec3& half) {
  bs::Shape s;
  s.kind = bs::ShapeKind::Box;
  s.center = center;
  s.half = half;
  s.rotation = bs::Quat::identity();
  return s;
}

inline FArenaData create_default() {
  FArenaData d;
  d.world.protocol = "dog.world";
  d.world.frame = {"y", "right", 1.0};
  d.world.source = {"hand", "blackbox-arena", "hand-v1"};
  d.world.materials = {{"concrete", 0.8, 0.0}};
  d.world.bodies = {
      {"box_floor", 0, "concrete", make_box({0.0, -0.5, 0.0}, {30.0, 0.5, 30.0})},
      {"door_leaf", 1, "concrete", make_box({5.0, 1.5, 2.0}, {0.25, 1.5, 1.8})},
      {"stair_1", 0, "concrete", make_box({-5.0, 0.125, 2.5}, {1.5, 0.125, 0.5})},
      {"stair_2", 0, "concrete", make_box({-5.0, 0.25, 3.5}, {1.5, 0.25, 0.5})},
      {"stair_3", 0, "concrete", make_box({-5.0, 0.375, 4.5}, {1.5, 0.375, 0.5})},
      {"stair_4", 0, "concrete", make_box({-5.0, 0.50, 5.5}, {1.5, 0.50, 1.0})},
      {"wall_north", 0, "concrete", make_box({5.0, 1.5, -2.0}, {0.4, 1.5, 2.0})},
      {"wall_pillar", 0, "concrete", make_box({-1.5, 1.5, 3.6}, {0.45, 1.5, 0.45})},
      {"wall_south", 0, "concrete", make_box({5.0, 1.5, 10.0}, {0.4, 1.5, 2.0})},
  };

  d.bvh = std::make_shared<bs::BvhSpatialQuery>(d.world);
  d.spatial = std::make_shared<bs::DeterministicSpatialQuery>(*d.bvh);

  d.nav_mesh.protocol = "dog.nav";
  d.nav_mesh.vertices = {
      0, 0, 0,
      4, 0, 0,
      4, 0, 4,
      0, 0, 4,
      6, 0, 0,
      6, 0, 4,
      10, 0, 0,
      10, 0, 4,
      4, 0, 8,
      0, 0, 8,
      10, 0, 8,
  };
  d.nav_mesh.polys = {
      {0, {0, 1, 2, 3}, {-1, 1, 2, -1}, 1u, 0u},
      {1, {1, 4, 5, 2}, {-1, 4, -1, 0}, 2u, 0u},
      {2, {3, 2, 8, 9}, {0, 3, -1, -1}, 1u, 0u},
      {3, {2, 5, 7, 10, 8}, {-1, 4, -1, -1, 2}, 1u, 0u},
      {4, {4, 6, 7, 5}, {-1, -1, 3, 1}, 1u, 0u},
  };

  d.player_kcc_config = {0.35, 1.8, 45.0, 0.35, 20.0, 5.0, 7.0};

  std::vector<std::string> tag_names = {
      "Status.Debuff.Stun",
      "Skill.Melee",
      "Damage.Physical",
      "Damage.Fire",
      "Cue.Hit",
      "Cue.Reflect",
      "Cue.Burn",
      "Cue.Stun",
  };
  d.tags = ledger::compile_tag_registry(tag_names);
  d.stun_exact_mask = d.tags.exact_mask("Status.Debuff.Stun");
  d.stun_implied_mask = d.tags.implied_mask("Status.Debuff.Stun");
  d.skill_melee_mask = d.tags.implied_mask("Skill.Melee");
  d.damage_physical_mask = d.tags.implied_mask("Damage.Physical");
  d.damage_fire_mask = d.tags.implied_mask("Damage.Fire");
  d.cue_hit_mask = d.tags.implied_mask("Cue.Hit");
  d.cue_reflect_mask = d.tags.implied_mask("Cue.Reflect");
  d.cue_burn_mask = d.tags.implied_mask("Cue.Burn");
  d.cue_stun_mask = d.tags.implied_mask("Cue.Stun");

  d.stage_rules = {
      {"dash_slash", "windup", "active", 3, 0, d.skill_melee_mask, d.stun_exact_mask},
      {"dash_slash", "active", "recovery", 5, 0, d.skill_melee_mask, 0ULL},
      {"dash_slash", "recovery", "", 0, 0, 0ULL, 0ULL},
  };

  d.player_modifiers = {
      {"enchant_flat", "player", "attack_power", 0, ledger::ModifierOp::Add, 20.0, 10},
      {"fury_mult", "player", "attack_power", 1, ledger::ModifierOp::Mul, 1.5, 20},
  };

  d.attack_formula = {
      ledger::FormulaOp::load_base(),
      ledger::FormulaOp::load_slot(0),
      ledger::FormulaOp::add(),
      ledger::FormulaOp::load_slot(1),
      ledger::FormulaOp::mul(),
      ledger::FormulaOp::floor(),
  };

  d.combat_interceptors = {
      {"armor_e0", 10, "damage", "enemy_0", 0ULL, 0ULL, ledger::InterceptorOp::scale(0.75)},
      {"armor_e1", 10, "damage", "enemy_1", 0ULL, 0ULL, ledger::InterceptorOp::scale(0.80)},
      {"armor_e2", 10, "damage", "enemy_2", 0ULL, 0ULL, ledger::InterceptorOp::scale(0.85)},
      {"thorns_e0", 20, "damage", "enemy_0", 0ULL, 0ULL, ledger::InterceptorOp::spawn("reflect", d.cue_reflect_mask, 0.25, true)},
  };

  return d;
}

inline std::uint8_t platform_index_from_id(std::string_view id) {
  if (id == "box_floor") return ArenaIds::kPlatformFloor;
  if (id == "stair_1") return ArenaIds::kPlatformStair1;
  if (id == "stair_2") return ArenaIds::kPlatformStair2;
  if (id == "stair_3") return ArenaIds::kPlatformStair3;
  if (id == "stair_4") return ArenaIds::kPlatformStair4;
  if (id == "wall_pillar") return ArenaIds::kPlatformWallPillar;
  return ArenaIds::kPlatformNone;
}

inline std::string platform_id_from_index(std::uint8_t idx) {
  switch (idx) {
    case ArenaIds::kPlatformFloor: return "box_floor";
    case ArenaIds::kPlatformStair1: return "stair_1";
    case ArenaIds::kPlatformStair2: return "stair_2";
    case ArenaIds::kPlatformStair3: return "stair_3";
    case ArenaIds::kPlatformStair4: return "stair_4";
    case ArenaIds::kPlatformWallPillar: return "wall_pillar";
    default: return "";
  }
}

inline std::string phase_id_str(std::uint8_t code) {
  switch (code) {
    case ArenaIds::kPhasePlayerDashSlash: return "p_dash_slash";
    case ArenaIds::kPhasePlayerDashSlashCd: return "p_dash_slash_cd";
    case ArenaIds::kPhasePlayerFury: return "p_fury";
    case ArenaIds::kPhaseEnemy0Chan: return "e0_chan";
    case ArenaIds::kPhaseEnemy0ChanAura: return "e0_chan_aura";
    case ArenaIds::kPhaseEnemy0Burn: return "burn_e0";
    case ArenaIds::kPhaseEnemy1Burn: return "burn_e1";
    case ArenaIds::kPhaseEnemy2Burn: return "burn_e2";
    case ArenaIds::kPhaseEnemy0Stun: return "stun_e0";
    case ArenaIds::kPhaseEnemy1Stun: return "stun_e1";
    case ArenaIds::kPhaseEnemy2Stun: return "stun_e2";
    default: return "";
  }
}

inline std::uint8_t phase_id_code(std::string_view s) {
  if (s == "p_dash_slash") return ArenaIds::kPhasePlayerDashSlash;
  if (s == "p_dash_slash_cd") return ArenaIds::kPhasePlayerDashSlashCd;
  if (s == "p_fury") return ArenaIds::kPhasePlayerFury;
  if (s == "e0_chan") return ArenaIds::kPhaseEnemy0Chan;
  if (s == "e0_chan_aura") return ArenaIds::kPhaseEnemy0ChanAura;
  if (s == "burn_e0") return ArenaIds::kPhaseEnemy0Burn;
  if (s == "burn_e1") return ArenaIds::kPhaseEnemy1Burn;
  if (s == "burn_e2") return ArenaIds::kPhaseEnemy2Burn;
  if (s == "stun_e0") return ArenaIds::kPhaseEnemy0Stun;
  if (s == "stun_e1") return ArenaIds::kPhaseEnemy1Stun;
  if (s == "stun_e2") return ArenaIds::kPhaseEnemy2Stun;
  return ArenaIds::kPhaseNone;
}

inline std::string owner_str(std::uint8_t code) {
  switch (code) {
    case ArenaIds::kOwnerPlayer: return "player";
    case ArenaIds::kOwnerEnemy0: return "enemy_0";
    case ArenaIds::kOwnerEnemy1: return "enemy_1";
    case ArenaIds::kOwnerEnemy2: return "enemy_2";
    default: return "";
  }
}

inline std::uint8_t owner_code(std::string_view s) {
  if (s == "player") return ArenaIds::kOwnerPlayer;
  if (s == "enemy_0") return ArenaIds::kOwnerEnemy0;
  if (s == "enemy_1") return ArenaIds::kOwnerEnemy1;
  if (s == "enemy_2") return ArenaIds::kOwnerEnemy2;
  return 0;
}

inline std::string kind_str(std::uint8_t code) {
  switch (code) {
    case ArenaIds::kKindDashSlash: return "dash_slash";
    case ArenaIds::kKindCooldown: return "cooldown";
    case ArenaIds::kKindBuff: return "buff";
    case ArenaIds::kKindChannel: return "channel";
    case ArenaIds::kKindChannelAura: return "channel_aura";
    case ArenaIds::kKindBurn: return "burn";
    case ArenaIds::kKindStun: return "stun";
    default: return "";
  }
}

inline std::uint8_t kind_code(std::string_view s) {
  if (s == "dash_slash") return ArenaIds::kKindDashSlash;
  if (s == "cooldown") return ArenaIds::kKindCooldown;
  if (s == "buff") return ArenaIds::kKindBuff;
  if (s == "channel") return ArenaIds::kKindChannel;
  if (s == "channel_aura") return ArenaIds::kKindChannelAura;
  if (s == "burn") return ArenaIds::kKindBurn;
  if (s == "stun") return ArenaIds::kKindStun;
  return ArenaIds::kKindNone;
}

inline std::string stage_str(std::uint8_t code) {
  switch (code) {
    case ArenaIds::kStageWindup: return "windup";
    case ArenaIds::kStageActive: return "active";
    case ArenaIds::kStageRecovery: return "recovery";
    case ArenaIds::kStageCasting: return "casting";
    case ArenaIds::kStageTicking: return "ticking";
    case ArenaIds::kStageStunned: return "stunned";
    default: return "";
  }
}

inline std::uint8_t stage_code(std::string_view s) {
  if (s == "windup") return ArenaIds::kStageWindup;
  if (s == "active") return ArenaIds::kStageActive;
  if (s == "recovery") return ArenaIds::kStageRecovery;
  if (s == "casting") return ArenaIds::kStageCasting;
  if (s == "ticking") return ArenaIds::kStageTicking;
  if (s == "stunned") return ArenaIds::kStageStunned;
  return ArenaIds::kStageNone;
}

inline std::string action_str(std::uint8_t code) {
  return code == ArenaIds::kActionSlash ? "slash" : "";
}

inline std::uint8_t action_code(std::string_view s) {
  return s == "slash" ? ArenaIds::kActionSlash : ArenaIds::kActionNone;
}

}  // namespace arena_world

}  // namespace blackbox_arena
