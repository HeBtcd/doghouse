#pragma once

#include "arena_types.hpp"
#include "arena_world.hpp"
#include "DogSim.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace blackbox_arena {

namespace detail_sim {

inline std::uint64_t collect_owner_tags(const std::vector<cadence::PhaseEntry>& phases, std::string_view owner) {
  std::uint64_t mask = 0ULL;
  for (const auto& p : phases) {
    if (p.owner == owner) {
      mask |= p.tags_mask;
    }
  }
  return mask;
}

inline bool has_phase_id(const std::vector<cadence::PhaseEntry>& phases, std::string_view id) {
  for (const auto& p : phases) {
    if (p.id == id) return true;
  }
  return false;
}

inline std::vector<std::string> build_alive_owners(const FArenaState& state) {
  std::vector<std::string> owners;
  owners.reserve(4);
  owners.emplace_back("player");
  if (state.e0.alive != 0) owners.emplace_back("enemy_0");
  if (state.e1.alive != 0) owners.emplace_back("enemy_1");
  if (state.e2.alive != 0) owners.emplace_back("enemy_2");
  return owners;
}

inline std::vector<cadence::PhaseEntry> unpack_phases(const FFixedPhases12& packed) {
  std::vector<cadence::PhaseEntry> list;
  list.reserve(12);
  for (int i = 0; i < 12; ++i) {
    const FPhaseSlot& s = packed.slots[i];
    if (s.active == 0) continue;
    list.push_back(cadence::PhaseEntry{
        arena_world::phase_id_str(s.id_code),
        arena_world::owner_str(s.owner_code),
        arena_world::phase_id_str(s.parent_code),
        arena_world::kind_str(s.kind_code),
        arena_world::stage_str(s.stage_code),
        s.elapsed_ticks,
        s.duration_ticks,
        s.period_ticks,
        s.period_elapsed,
        s.tags_mask,
        s.interrupt_mask,
        s.stacks,
        s.max_stacks,
    });
  }
  return list;
}

inline void pack_phases(const std::vector<cadence::PhaseEntry>& entries, FFixedPhases12& packed) {
  std::memset(&packed, 0, sizeof(packed));
  const std::size_t limit = std::min<std::size_t>(12, entries.size());
  for (std::size_t i = 0; i < limit; ++i) {
    const auto& e = entries[i];
    FPhaseSlot& s = packed.slots[i];
    s.active = 1;
    s.id_code = arena_world::phase_id_code(e.id);
    s.owner_code = arena_world::owner_code(e.owner);
    s.parent_code = arena_world::phase_id_code(e.parent_id);
    s.kind_code = arena_world::kind_code(e.kind);
    s.stage_code = arena_world::stage_code(e.stage);
    s.elapsed_ticks = e.elapsed_ticks;
    s.duration_ticks = e.duration_ticks;
    s.period_ticks = e.period_ticks;
    s.period_elapsed = e.period_elapsed;
    s.tags_mask = e.tags_mask;
    s.interrupt_mask = e.interrupt_mask;
    s.stacks = e.stacks;
    s.max_stacks = e.max_stacks;
  }
}

inline std::vector<cadence::InputEntry> unpack_inputs(const FFixedInputs4& packed) {
  std::vector<cadence::InputEntry> list;
  list.reserve(4);
  for (int i = 0; i < 4; ++i) {
    const FInputSlot& s = packed.slots[i];
    if (s.active == 0) continue;
    list.push_back(cadence::InputEntry{arena_world::action_str(s.action_code), s.expire_tick});
  }
  return list;
}

inline void pack_inputs(const std::vector<cadence::InputEntry>& entries, FFixedInputs4& packed) {
  std::memset(&packed, 0, sizeof(packed));
  const std::size_t limit = std::min<std::size_t>(4, entries.size());
  for (std::size_t i = 0; i < limit; ++i) {
    FInputSlot& s = packed.slots[i];
    s.active = 1;
    s.action_code = arena_world::action_code(entries[i].action);
    s.expire_tick = entries[i].expire_tick;
  }
}

inline std::uint64_t mix_transitions_hash(std::uint64_t h, const std::vector<ledger::IntentTransition>& transitions) {
  constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
  if (h == 0ULL) h = 14695981039346656037ULL;
  for (const auto& t : transitions) {
    h ^= std::bit_cast<std::uint64_t>(t.final_amount);
    h *= kFnvPrime;
    h ^= static_cast<std::uint64_t>(t.depth + (t.cancelled ? 17 : 3));
    h *= kFnvPrime;
  }
  return h;
}

inline void apply_burn_pulse(FArenaState& state, std::string_view owner, const FArenaData& data) {
  const std::vector<ledger::Intent> initial = {
      {"burn_pulse", "burn", "player", std::string(owner), data.burn_damage_per_pulse, data.damage_fire_mask, 0},
  };
  const auto res = ledger::resolve_intents(initial, data.combat_interceptors, 4, 8);
  for (const auto& r : res.resolved) {
    if (r.target == "enemy_0") state.e0.hp = std::max(0.0, state.e0.hp - r.amount);
    else if (r.target == "enemy_1") state.e1.hp = std::max(0.0, state.e1.hp - r.amount);
    else if (r.target == "enemy_2") state.e2.hp = std::max(0.0, state.e2.hp - r.amount);
    state.total_burn_damage += r.amount;
  }
  state.intent_cue_count += static_cast<std::int32_t>(res.transitions.size());
  state.last_transition_hash = mix_transitions_hash(state.last_transition_hash, res.transitions);
}

inline void resolve_dash_slash_impact(
    FArenaState& state,
    std::vector<cadence::PhaseEntry>& phases,
    const FArenaData& data) {
  std::vector<ledger::Modifier> active_mods;
  active_mods.reserve(2);
  for (const auto& m : data.player_modifiers) {
    if (m.id == "enchant_flat" && state.player.has_weapon_enchant == 0) continue;
    if (m.id == "fury_mult" && state.player.has_fury_buff == 0) continue;
    active_mods.push_back(m);
  }

  const auto slots = ledger::aggregate_slots(active_mods, "player", "attack_power", 2);
  const double atk_power = ledger::eval_formula(state.player.base_attack_power, slots, data.attack_formula);

  std::vector<ledger::Intent> intents;
  intents.reserve(3);
  bool hit_e0 = false;
  bool hit_e1 = false;
  bool hit_e2 = false;

  const bs::Vec3 p_pos = from_flat(state.player.kcc.pos);
  const double range_sq = data.slash_range * data.slash_range;
  const std::uint64_t dmg_tags = data.damage_physical_mask | data.damage_fire_mask;

  if (state.e0.alive != 0 && (from_flat(state.e0.pos) - p_pos).length_sq() <= range_sq) {
    hit_e0 = true;
    intents.push_back({"slash_e0", "damage", "player", "enemy_0", atk_power, dmg_tags, 0});
  }
  if (state.e1.alive != 0 && (from_flat(state.e1.pos) - p_pos).length_sq() <= range_sq) {
    hit_e1 = true;
    intents.push_back({"slash_e1", "damage", "player", "enemy_1", atk_power, dmg_tags, 0});
  }
  if (state.e2.alive != 0 && (from_flat(state.e2.pos) - p_pos).length_sq() <= range_sq) {
    hit_e2 = true;
    intents.push_back({"slash_e2", "damage", "player", "enemy_2", atk_power, dmg_tags, 0});
  }

  if (intents.empty()) return;

  const auto res = ledger::resolve_intents(intents, data.combat_interceptors, 4, 16);
  for (const auto& r : res.resolved) {
    if (r.kind == "damage") {
      if (r.target == "enemy_0") state.e0.hp = std::max(0.0, state.e0.hp - r.amount);
      else if (r.target == "enemy_1") state.e1.hp = std::max(0.0, state.e1.hp - r.amount);
      else if (r.target == "enemy_2") state.e2.hp = std::max(0.0, state.e2.hp - r.amount);
      state.total_damage_dealt += r.amount;
    } else if (r.kind == "reflect" && r.target == "player") {
      state.player.hp = std::max(1.0, state.player.hp - r.amount);
      state.total_reflected_damage += r.amount;
    }
  }

  state.intent_cue_count += static_cast<std::int32_t>(res.transitions.size());
  state.last_transition_hash = mix_transitions_hash(state.last_transition_hash, res.transitions);

  if (hit_e0) {
    const auto intr = cadence::interrupt_phases(phases, "enemy_0", data.stun_exact_mask);
    phases = intr.entries;
    for (const auto& ev : intr.events) {
      if (ev.event_type == cadence::PhaseEventType::Interrupted) {
        state.channel_interrupt_cascade_count += 1;
      }
    }
    const cadence::PhaseEntry stun0{"stun_e0", "enemy_0", "", "stun", "stunned", 0, 30, 0, 0, data.stun_implied_mask, 0ULL, 1, 1};
    const cadence::PhaseEntry burn0{"burn_e0", "enemy_0", "", "burn", "ticking", 0, 60, 15, 0, data.cue_burn_mask, 0ULL, 1, 1};
    phases = cadence::apply_phase(phases, stun0, cadence::ApplyPolicy::Refresh);
    phases = cadence::apply_phase(phases, burn0, cadence::ApplyPolicy::Refresh);
  }
  if (hit_e1) {
    const cadence::PhaseEntry burn1{"burn_e1", "enemy_1", "", "burn", "ticking", 0, 60, 15, 0, data.cue_burn_mask, 0ULL, 1, 1};
    phases = cadence::apply_phase(phases, burn1, cadence::ApplyPolicy::Refresh);
  }
  if (hit_e2) {
    const cadence::PhaseEntry burn2{"burn_e2", "enemy_2", "", "burn", "ticking", 0, 60, 15, 0, data.cue_burn_mask, 0ULL, 1, 1};
    phases = cadence::apply_phase(phases, burn2, cadence::ApplyPolicy::Refresh);
  }
}

inline void step_enemy_nav(
    FEnemyFlat& enemy,
    const bs::Vec3& goal,
    std::uint32_t area_mask,
    const FArenaData& data,
    bs::Vec2& out_pref_vel,
    std::int32_t& out_poly_count) {
  out_poly_count = 0;
  if (enemy.alive == 0) {
    out_pref_vel = {};
    return;
  }

  const bool stunned = (enemy.tags_mask & data.stun_implied_mask) != 0ULL;
  if (stunned) {
    out_pref_vel = {};
    return;
  }

  const bs::Vec3 e_pos = from_flat(enemy.pos);
  const auto path = bs::find_path(data.nav_mesh, e_pos, goal, area_mask);
  if (!path.found || path.waypoints.empty()) {
    out_pref_vel = {};
    return;
  }

  out_poly_count = static_cast<std::int32_t>(path.poly_path.size());
  const std::size_t w_count = std::min<std::size_t>(6, path.waypoints.size());
  enemy.waypoint_count = static_cast<std::int32_t>(w_count);
  for (std::size_t i = 0; i < w_count; ++i) {
    enemy.waypoints.w[i] = to_flat(path.waypoints[i]);
  }

  const bs::Vec3 target_wp = path.waypoints[path.waypoints.size() > 1 ? 1 : 0];
  const bs::Vec2 to_target{target_wp.x - e_pos.x, target_wp.z - e_pos.z};
  const double dist = to_target.length();
  if (dist <= 0.25) {
    enemy.waypoint_index = static_cast<std::int32_t>(w_count > 0 ? w_count - 1 : 0);
    out_pref_vel = {};
    return;
  }
  enemy.waypoint_index = path.waypoints.size() > 1 ? 1 : 0;
  out_pref_vel = to_target * (data.orca_max_speed / dist);
}

inline void step_enemies_nav_and_orca(FArenaState& state, const FArenaData& data) {
  const bs::Vec3 goal{2.8, 0.0, 2.0};
  bs::Vec2 pref0{};
  bs::Vec2 pref1{};
  bs::Vec2 pref2{};
  std::int32_t poly_count0 = 0;
  std::int32_t unused_poly = 0;

  step_enemy_nav(state.e0, goal, state.area_mask, data, pref0, poly_count0);
  step_enemy_nav(state.e1, goal + bs::Vec3{0.0, 0.0, 0.9}, state.area_mask, data, pref1, unused_poly);
  step_enemy_nav(state.e2, goal + bs::Vec3{0.0, 0.0, -0.9}, state.area_mask, data, pref2, unused_poly);

  if (poly_count0 > 0) state.last_path_poly_count = poly_count0;

  std::vector<bs::OrcaAgent> agents;
  agents.reserve(3);
  if (state.e0.alive != 0) agents.push_back({"enemy_0", {state.e0.pos.x, state.e0.pos.z}, from_flat(state.e0.vel), pref0});
  if (state.e1.alive != 0) agents.push_back({"enemy_1", {state.e1.pos.x, state.e1.pos.z}, from_flat(state.e1.vel), pref1});
  if (state.e2.alive != 0) agents.push_back({"enemy_2", {state.e2.pos.x, state.e2.pos.z}, from_flat(state.e2.vel), pref2});

  const auto vels = bs::step_avoidance(
      agents, data.orca_radius, data.orca_neighbor_dist, data.orca_time_horizon, data.orca_max_speed, data.dt);

  std::size_t idx = 0;
  if (state.e0.alive != 0) {
    const bs::Vec2 v = vels[idx++];
    state.e0.vel = to_flat(v);
    state.e0.pos = {state.e0.pos.x + v.x * data.dt, 0.0, state.e0.pos.z + v.y * data.dt};
  }
  if (state.e1.alive != 0) {
    const bs::Vec2 v = vels[idx++];
    state.e1.vel = to_flat(v);
    state.e1.pos = {state.e1.pos.x + v.x * data.dt, 0.0, state.e1.pos.z + v.y * data.dt};
  }
  if (state.e2.alive != 0) {
    const bs::Vec2 v = vels[idx++];
    state.e2.vel = to_flat(v);
    state.e2.pos = {state.e2.pos.x + v.x * data.dt, 0.0, state.e2.pos.z + v.y * data.dt};
  }

  const double sep01 = bs::Vec2{state.e0.pos.x - state.e1.pos.x, state.e0.pos.z - state.e1.pos.z}.length();
  const double sep02 = bs::Vec2{state.e0.pos.x - state.e2.pos.x, state.e0.pos.z - state.e2.pos.z}.length();
  const double sep12 = bs::Vec2{state.e1.pos.x - state.e2.pos.x, state.e1.pos.z - state.e2.pos.z}.length();
  const double min_sep = std::min(sep01, std::min(sep02, sep12));
  if (min_sep < state.min_enemy_separation) {
    state.min_enemy_separation = min_sep;
  }
}

}  // namespace detail_sim

/// Pure deterministic 5-library composed simulation core (TDogLinearSim).
/// Zero external global writes, zero clocks, zero RNG, zero suspends.
struct FArenaSim : TDogLinearSim<FArenaState, FArenaCmd, FArenaData> {
  static constexpr int32 StepsPerSecond = 60;

  static FArenaState Init(const FArenaData&) {
    FArenaState s{};
    std::memset(&s, 0, sizeof(s));
    s.tick = 0;
    s.area_mask = 1u;
    s.door_unlocked = 0;
    s.switch_toggle_tick = -1;
    s.min_enemy_separation = 100.0;
    s.max_player_height = 0.01;

    s.player.kcc.pos = {-5.0, 0.01, 1.0};
    s.player.kcc.ground_normal = {0.0, 1.0, 0.0};
    s.player.kcc.grounded = 1;
    s.player.kcc.platform_id = ArenaIds::kPlatformFloor;
    s.player.facing = {0.0, 0.0, 1.0};
    s.player.hp = 250.0;
    s.player.max_hp = 250.0;
    s.player.base_attack_power = 50.0;
    s.player.has_fury_buff = 1;
    s.player.has_weapon_enchant = 1;

    s.e0.pos = {8.0, 0.0, 1.2};
    s.e0.hp = 500.0;
    s.e0.armor_scale = 0.75;
    s.e0.alive = 1;
    s.e0.has_thorns = 1;

    s.e1.pos = {8.0, 0.0, 2.0};
    s.e1.hp = 500.0;
    s.e1.armor_scale = 0.80;
    s.e1.alive = 1;

    s.e2.pos = {8.0, 0.0, 2.8};
    s.e2.hp = 500.0;
    s.e2.armor_scale = 0.85;
    s.e2.alive = 1;

    return s;
  }

  static void Step(FArenaState& state, TConstArrayView<FArenaCmd> commands, const FArenaData& data) {
    state.last_step_had_dash_impulse = 0;

    bs::Vec3 move_dir{};
    bool jump = false;
    bool toggle_switch = false;
    bool slash = false;
    bool enemy_start_chan = false;
    bool enemy_try_cast = false;

    for (const FArenaCmd& c : commands) {
      move_dir = move_dir + c.move_dir;
      if (c.jump) jump = true;
      if (c.toggle_switch) toggle_switch = true;
      if (c.slash) slash = true;
      if (c.enemy_start_channel) enemy_start_chan = true;
      if (c.enemy_try_cast_while_stunned) enemy_try_cast = true;
    }

    if (toggle_switch && state.door_unlocked == 0) {
      state.door_unlocked = 1;
      state.area_mask = 3u;
      state.switch_toggle_tick = state.tick;
    }

    auto phases = detail_sim::unpack_phases(state.phases);
    auto inputs = detail_sim::unpack_inputs(state.inputs);

    if (enemy_start_chan && state.e0.alive != 0) {
      const cadence::PhaseEntry parent{
          "e0_chan", "enemy_0", "", "channel", "casting", 0, 100, 0, 0, 0ULL, data.stun_exact_mask, 1, 1};
      const cadence::PhaseEntry child{
          "e0_chan_aura", "enemy_0", "e0_chan", "channel_aura", "active", 0, 100, 0, 0, 0ULL, 0ULL, 1, 1};
      phases = cadence::apply_phase(phases, parent, cadence::ApplyPolicy::Replace);
      phases = cadence::apply_phase(phases, child, cadence::ApplyPolicy::Replace);
    }

    if (slash) {
      const cadence::InputEntry inp{"slash", state.tick + 15};
      inputs = cadence::buffer_push(inputs, inp);
    }

    const std::uint64_t p_tags = detail_sim::collect_owner_tags(phases, "player");
    const std::uint64_t e0_tags = detail_sim::collect_owner_tags(phases, "enemy_0");
    const std::uint64_t e1_tags = detail_sim::collect_owner_tags(phases, "enemy_1");
    const std::uint64_t e2_tags = detail_sim::collect_owner_tags(phases, "enemy_2");
    state.player.tags_mask = p_tags;
    state.e0.tags_mask = e0_tags;
    state.e1.tags_mask = e1_tags;
    state.e2.tags_mask = e2_tags;

    if (enemy_try_cast && state.e0.alive != 0) {
      const bool can_cast = ledger::matches_tags(e0_tags, 0ULL, 0ULL, data.stun_implied_mask);
      if (!can_cast) {
        state.stun_blocked_cast_count += 1;
      }
    }

    const bool player_can_cast = ledger::matches_tags(p_tags, 0ULL, 0ULL, data.stun_implied_mask);
    const bool on_cooldown = detail_sim::has_phase_id(phases, "p_dash_slash_cd");
    const bool in_skill = detail_sim::has_phase_id(phases, "p_dash_slash");
    if (player_can_cast && !on_cooldown && !in_skill) {
      const auto consumed = cadence::buffer_consume(inputs, "slash", state.tick);
      inputs = consumed.inputs;
      if (consumed.consumed) {
        state.buffered_slash_consumed_count += slash ? 0 : 1;
        const cadence::PhaseEntry skill_entry{
            "p_dash_slash", "player", "", "dash_slash", "windup", 0, 4, 0, 0, data.skill_melee_mask, data.stun_exact_mask, 1, 1};
        const cadence::PhaseEntry cd_entry{
            "p_dash_slash_cd", "player", "", "cooldown", "active", 0, 20, 0, 0, 0ULL, 0ULL, 1, 1};
        phases = cadence::apply_phase(phases, skill_entry, cadence::ApplyPolicy::Replace);
        phases = cadence::apply_phase(phases, cd_entry, cadence::ApplyPolicy::Replace);
        state.skill_windup_count += 1;
      }
    }
    inputs = cadence::buffer_prune(inputs, state.tick);

    const auto alive_owners = detail_sim::build_alive_owners(state);
    const auto step_res = cadence::step_phases(phases, data.stage_rules, alive_owners, 4);
    phases = step_res.entries;

    bool trigger_dash_slash_impact = false;
    for (const auto& ev : step_res.events) {
      if (ev.id == "p_dash_slash" && ev.event_type == cadence::PhaseEventType::Transitioned) {
        if (ev.next_stage == "active") {
          state.skill_active_count += 1;
          trigger_dash_slash_impact = true;
        } else if (ev.next_stage == "recovery") {
          state.skill_recovery_count += 1;
        }
      } else if (ev.kind == "burn" && ev.event_type == cadence::PhaseEventType::Pulse) {
        state.burn_pulse_count += 1;
        detail_sim::apply_burn_pulse(state, ev.owner, data);
      } else if (ev.kind == "burn" && ev.event_type == cadence::PhaseEventType::Completed) {
        state.burn_completed_count += 1;
      }
    }

    bs::Vec3 effective_move = move_dir;
    if (trigger_dash_slash_impact) {
      effective_move = {1.0, 0.0, 0.0};
      state.last_step_had_dash_impulse = 1;
    }
    if (effective_move.length_sq() > 1e-9) {
      const bs::Vec3 h_facing = bs::Vec3{effective_move.x, 0.0, effective_move.z}.normalized();
      if (h_facing.length_sq() > 1e-9) {
        state.player.facing = to_flat(h_facing);
      }
    }

    bs::KccState kcc{
        from_flat(state.player.kcc.pos),
        from_flat(state.player.kcc.vel),
        state.player.kcc.grounded != 0,
        from_flat(state.player.kcc.ground_normal),
        state.player.kcc.slope_angle,
        arena_world::platform_id_from_index(state.player.kcc.platform_id),
    };
    bs::KccConfig kcc_cfg = data.player_kcc_config;
    if (trigger_dash_slash_impact) {
      kcc_cfg.move_speed = 12.0;
    }
    const bs::KccInput kcc_inp{effective_move, jump, {}};
    bs::step_kcc(kcc, kcc_inp, kcc_cfg, *data.spatial, data.dt);

    state.player.kcc.pos = to_flat(kcc.pos);
    state.player.kcc.vel = to_flat(kcc.vel);
    state.player.kcc.grounded = kcc.grounded ? 1 : 0;
    state.player.kcc.ground_normal = to_flat(kcc.ground_normal);
    state.player.kcc.slope_angle = kcc.slope_angle;
    state.player.kcc.platform_id = arena_world::platform_index_from_id(kcc.platform_id);
    if (kcc.pos.y > state.max_player_height) {
      state.max_player_height = kcc.pos.y;
    }

    if (trigger_dash_slash_impact) {
      detail_sim::resolve_dash_slash_impact(state, phases, data);
    }

    detail_sim::step_enemies_nav_and_orca(state, data);

    state.player.tags_mask = detail_sim::collect_owner_tags(phases, "player");
    state.e0.tags_mask = detail_sim::collect_owner_tags(phases, "enemy_0");
    state.e1.tags_mask = detail_sim::collect_owner_tags(phases, "enemy_1");
    state.e2.tags_mask = detail_sim::collect_owner_tags(phases, "enemy_2");
    detail_sim::pack_phases(phases, state.phases);
    detail_sim::pack_inputs(inputs, state.inputs);
    state.tick += 1;
  }
};

}  // namespace blackbox_arena
