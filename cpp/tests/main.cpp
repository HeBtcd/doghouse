#include "arena_sim.hpp"
#include "arena_view.hpp"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using namespace blackbox_arena;

void require(bool cond, const char* msg) {
  if (!cond) {
    throw std::runtime_error(msg);
  }
}

TDogLog<FArenaCmd> build_scenario_log() {
  TDogLog<FArenaCmd> log;
  const bs::Vec3 move_to_combat = bs::Vec3{6.5, 0.0, -4.0}.normalized();

  for (int t = 0; t < 300; ++t) {
    bs::Vec3 move_dir{};
    if (t < 60) move_dir = {0.0, 0.0, 1.0};
    else if (t < 160) move_dir = move_to_combat;

    FArenaCmd cmd;
    cmd.move_dir = move_dir;
    cmd.jump = false;
    cmd.toggle_switch = (t == 60);
    cmd.slash = (t == 160 || t == 172);
    cmd.enemy_start_channel = (t == 142);
    cmd.enemy_try_cast_while_stunned = (t == 175);

    log = log.Append(TArray<FArenaCmd>{cmd});
  }
  return log;
}

void verify_scenario_300_ticks(const FArenaSim& sim, const FArenaData& data, const TDogLog<FArenaCmd>& log) {
  constexpr std::size_t kStateSize = sizeof(FArenaState);
  FArenaState state = sim.Init(data);

  FCameraFollowLayer layer(from_flat(state.player.kcc.pos));
  TDogLayerWindow<FCameraFollowLayer> cam_window(48, layer);

  bool saw_stair_platform = false;
  int poly_before = 0;
  int poly_after = 0;
  bool saw_door_blocked = false;
  bool saw_door_open = false;
  bs::Vec3 cam_pos_59{};

  for (int t = 0; t < 300; ++t) {
    sim.Step(state, log.At(t), data);
    require(sizeof(FArenaState) == kStateSize, "FArenaState size must remain constant");

    cam_window.Push(FCameraInput{
        from_flat(state.player.kcc.pos),
        state.last_step_had_dash_impulse != 0 ? 4.0 : 0.0,
        data.dt,
    });
    require(cam_window.GetInputs().Num() <= 48, "TDogRingWindow exceeded capacity");
    const FCameraOutput cam_out = cam_window.Eval();

    if (t == 59) {
      saw_stair_platform = state.player.kcc.platform_id == ArenaIds::kPlatformStair4 && state.player.kcc.pos.y >= 0.99;
      poly_before = state.last_path_poly_count;
      const std::uint32_t mask_blocked = state.door_unlocked != 0 ? 1u : 3u;
      const auto ray_blocked = data.spatial->raycast({1.0, 1.0, 2.0}, {1.0, 0.0, 0.0}, 8.0, mask_blocked);
      saw_door_blocked = ray_blocked.has_value() && ray_blocked->body_id == "door_leaf";
      cam_pos_59 = cam_out.pos;
    }
    if (t == 65) {
      poly_after = state.last_path_poly_count;
      const std::uint32_t mask_open = state.door_unlocked != 0 ? 1u : 3u;
      const auto ray_open = data.spatial->raycast({1.0, 1.0, 2.0}, {1.0, 0.0, 0.0}, 8.0, mask_open);
      saw_door_open = !ray_open.has_value();
    }
  }

  const FCameraOutput final_cam = cam_window.Eval();
  require(cam_pos_59.z > 3.0 && cam_pos_59.y > 0.3, "Camera smoothing must track stairs");
  require((final_cam.pos - from_flat(state.player.kcc.pos)).length() < 0.1, "Camera must settle near player");
  require(final_cam.settled, "dynamics::try_stop must settle camera when player stops");

  require(state.tick == 300, "Expected tick == 300");
  require(saw_stair_platform, "Player must climb stairs onto stair_4");
  require(state.max_player_height >= 0.99, "Max player height >= 0.99");
  require(state.door_unlocked == 1 && state.area_mask == 3u && state.switch_toggle_tick == 60, "Door switch flipped AreaMask");
  require(saw_door_blocked && saw_door_open, "BVH door_leaf layer mask toggles cleanly");
  require(poly_before == 4 && poly_after == 3, "NavMesh re-routes 4->3 polys without re-bake");
  require(state.min_enemy_separation >= 2.0 * data.orca_radius - 0.05, "ORCA min enemy separation");

  require(state.skill_windup_count >= 2 && state.skill_active_count >= 2 && state.skill_recovery_count >= 2,
          "Multi-stage windup->active->recovery cycles");
  require(state.buffered_slash_consumed_count >= 1, "Buffered slash consumed from Cadence input buffer");
  require(state.channel_interrupt_cascade_count == 2, "Parent+child channel interrupt cascade on stun");
  require(state.stun_blocked_cast_count >= 1, "Status.Debuff.Stun blocks cast");
  require(state.total_damage_dealt > 0.0, "Ledger damage dealt > 0");
  require(state.total_reflected_damage > 0.0, "Ledger thorns reflect > 0");
  require(state.intent_cue_count >= 4, "Ledger transition cues >= 4");
  require(state.burn_pulse_count >= 4, "Burn DOT pulses >= 4");
  require(state.burn_completed_count >= 1, "Burn DOT expires and completes");

  for (int i = 0; i < 12; ++i) {
    require(state.phases.slots[i].active == 0, "All finite phases must expire by tick 300");
  }

  std::cout << std::fixed << std::setprecision(2)
            << "[C++20 Scenario] Tick=" << state.tick
            << " MaxY=" << state.max_player_height
            << " NavPolys=" << poly_before << "->" << poly_after
            << " MinSep=" << std::setprecision(3) << state.min_enemy_separation
            << " Buffered=" << state.buffered_slash_consumed_count
            << " Cascade=" << state.channel_interrupt_cascade_count
            << " StunBlocked=" << state.stun_blocked_cast_count
            << std::setprecision(2)
            << " Dmg=" << state.total_damage_dealt
            << " Reflect=" << state.total_reflected_damage
            << " BurnPulses=" << state.burn_pulse_count
            << " Cues=" << state.intent_cue_count << "\n";
}

void verify_midpoint_flat_snapshot_synctest(const FArenaSim& sim, const FArenaData& data, const TDogLog<FArenaCmd>& log) {
  const FDogSync sync = DogSynctest(sim, data, log);
  require(sync.bOk && sync.FirstDivergentTick == -1, "300-tick midpoint FDogFlatSnapshot DogSynctest failed");

  // Negative check: corrupt midpoint snapshot
  const FDogSync lossy = DogSynctest(
      sim,
      data,
      log,
      [](const FArenaState& s) {
        FArenaState copy = s;
        copy.e0.hp += 10.0;
        return FDogFlatSnapshot::Write(copy);
      },
      [](const TArray<uint8>& bytes) { return FDogFlatSnapshot::Read<FArenaState>(bytes); });
  require(!lossy.bOk && lossy.FirstDivergentTick == 150, "Corrupted midpoint snapshot must diverge at tick 150");

  std::cout << "[C++20 Synctest] 300-tick midpoint FDogFlatSnapshot DogSynctest bit-exact (StateBytes="
            << sizeof(FArenaState) << ", negative check caught tick 150)\n";
}

void verify_reconciler_view_isolation(const FArenaSim& sim, const FArenaData& data, const TDogLog<FArenaCmd>& log) {
  int32 next_handle = 1;
  int32 next_inst = 1;
  std::vector<int32> cancelled_handles;
  std::unordered_map<std::string, std::vector<FString>> pool;
  std::vector<std::pair<FString, FString>> returned_to_pool;

  TDogReconciler<int32, FString> reconciler(
      [&](const FString&, const FString&) { return next_handle++; },
      [&](const int32& handle) { cancelled_handles.push_back(handle); },
      [&](const FString& asset_id, const FString& inst) {
        returned_to_pool.emplace_back(asset_id, inst);
        pool[asset_id].push_back(inst);
      },
      [&](const FString& asset_id, FString& out_inst) {
        auto it = pool.find(asset_id);
        if (it != pool.end() && !it->second.empty()) {
          out_inst = it->second.back();
          it->second.pop_back();
          return true;
        }
        return false;
      });

  TArray<FDogDesiredAsset> desired;
  const FArenaState s164 = DogSeek(sim, data, log, 164);
  collect_desired_assets(s164, desired);
  reconciler.Reconcile(desired);
  require(reconciler.GetPendingLoads() == 6 && !reconciler.IsCaptureReady(), "Initial reconcile starts 6 loads");

  reconciler.CompleteLoad(reconciler.FindSlot(TEXT("player"))->Handle, FString("inst-") + std::to_string(next_inst++));
  reconciler.CompleteLoad(reconciler.FindSlot(TEXT("door"))->Handle, FString("inst-") + std::to_string(next_inst++));
  const int32 fx_handle = reconciler.FindSlot(TEXT("fx_slash"))->Handle;

  const FArenaState s10 = DogSeek(sim, data, log, 10);
  collect_desired_assets(s10, desired);
  reconciler.Reconcile(desired);
  require(std::find(cancelled_handles.begin(), cancelled_handles.end(), fx_handle) != cancelled_handles.end(),
          "Seek jump cancels fx_slash load");
  require(!reconciler.CompleteLoad(fx_handle, TEXT("stale-fx")), "Stale CompleteLoad returns false");
  require(!returned_to_pool.empty() && returned_to_pool.back().first == TEXT("vfx/dash_slash"),
          "Stale cancelled instance returned to pool");
  require(reconciler.GetPendingLoads() >= 1 && !reconciler.IsCaptureReady(), "PendingLoads > 0 before completion");

  std::vector<int32> pending;
  for (const auto& kv : reconciler.GetSlots()) {
    if (kv.second.State == EDogSlotState::Loading) pending.push_back(kv.second.Handle);
  }
  for (int32 h : pending) {
    require(reconciler.CompleteLoad(h, FString("inst-") + std::to_string(next_inst++)), "CompleteLoad pending");
  }
  require(reconciler.GetPendingLoads() == 0 && reconciler.IsCaptureReady(), "PendingLoads == 0 capture fence");

  const FString pooled_fx_inst = returned_to_pool.back().second;
  collect_desired_assets(s164, desired);
  reconciler.Reconcile(desired);
  const auto* fx_slot = reconciler.FindSlot(TEXT("fx_slash"));
  require(fx_slot != nullptr && fx_slot->State == EDogSlotState::Ready && fx_slot->Instance == pooled_fx_inst,
          "Pooled fx_slash reused synchronously");

  pending.clear();
  for (const auto& kv : reconciler.GetSlots()) {
    if (kv.second.State == EDogSlotState::Loading) pending.push_back(kv.second.Handle);
  }
  for (int32 h : pending) {
    require(reconciler.CompleteLoad(h, FString("inst-") + std::to_string(next_inst++)), "CompleteLoad swapped door");
  }
  require(reconciler.GetPendingLoads() == 0 && reconciler.IsCaptureReady(), "Capture fence after pool reuse");

  std::cout << "[C++20 Reconciler] Seek cancellation + pool reuse (" << pooled_fx_inst
            << ") + PendingLoads==0 fence passed\n";
}

}  // namespace

int main() {
  try {
    const FArenaSim sim{};
    const FArenaData data = arena_world::create_default();
    const TDogLog<FArenaCmd> log = build_scenario_log();

    verify_scenario_300_ticks(sim, data, log);
    verify_midpoint_flat_snapshot_synctest(sim, data, log);
    verify_reconciler_view_isolation(sim, data, log);

    std::cout << "BLACKBOX-ARENA C++20 ALL E2E CHECKS PASSED\n";
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "FAILED: " << ex.what() << "\n";
    return 1;
  }
}
