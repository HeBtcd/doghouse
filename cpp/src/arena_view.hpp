#pragma once

#include "arena_types.hpp"
#include "DogSim.h"
#include "DogReconcile.h"

#include <dynamics/dynamics.hpp>
#include <vector>

namespace blackbox_arena {

struct FCameraInput {
  bs::Vec3 target_pos{};
  double dash_kick_x = 0.0;
  double dt = 1.0 / 60.0;
};

struct FCameraMemory {
  dynamics::DynamicsState x{};
  dynamics::DynamicsState y{};
  dynamics::DynamicsState z{};
  bool settled = false;
};

struct FCameraOutput {
  bs::Vec3 pos{};
  bool settled = false;
};

/// Shell-side view projection layer using Dynamics second-order filter + TDogRingWindow/TDogLayerWindow
/// completely outside FArenaState.
struct FCameraFollowLayer : TDogLayer<FCameraMemory, FCameraInput, FCameraOutput> {
  bs::Vec3 initial_pos{};
  dynamics::DynamicsDef def{5.0, 1.0, 1.0};
  dynamics::DynamicsPrecision precision{1e-3};

  explicit FCameraFollowLayer(const bs::Vec3& in_initial_pos = {})
      : initial_pos(in_initial_pos) {}

  FCameraMemory Init() const {
    return FCameraMemory{
        {initial_pos.x, 0.0},
        {initial_pos.y, 0.0},
        {initial_pos.z, 0.0},
        false,
    };
  }

  FCameraMemory Step(FCameraMemory memory, const FCameraInput& input) const {
    const dynamics::DynamicsState mx = input.dash_kick_x != 0.0
        ? dynamics::kick(memory.x, input.dash_kick_x, def)
        : memory.x;

    const dynamics::DynamicsState nx = dynamics::step({input.target_pos.x, 0.0}, mx, def, input.dt);
    const dynamics::DynamicsState ny = dynamics::step({input.target_pos.y, 0.0}, memory.y, def, input.dt);
    const dynamics::DynamicsState nz = dynamics::step({input.target_pos.z, 0.0}, memory.z, def, input.dt);

    const auto rx = dynamics::try_stop(nx, input.target_pos.x, def, precision);
    const auto ry = dynamics::try_stop(ny, input.target_pos.y, def, precision);
    const auto rz = dynamics::try_stop(nz, input.target_pos.z, def, precision);
    return FCameraMemory{rx.state, ry.state, rz.state, rx.stopped && ry.stopped && rz.stopped};
  }

  FCameraOutput Out(const FCameraMemory& memory) const {
    return FCameraOutput{{memory.x.value, memory.y.value, memory.z.value}, memory.settled};
  }
};

inline void collect_desired_assets(const FArenaState& state, TArray<FDogDesiredAsset>& out_desired) {
  out_desired = TArray<FDogDesiredAsset>{};
  out_desired.Add(FDogDesiredAsset{TEXT("player"), TEXT("char/knight")});
  out_desired.Add(FDogDesiredAsset{
      TEXT("door"),
      state.door_unlocked != 0 ? TEXT("env/door_open") : TEXT("env/door_closed"),
  });
  if (state.e0.alive != 0) out_desired.Add(FDogDesiredAsset{TEXT("enemy_0"), TEXT("char/golem_thorns")});
  if (state.e1.alive != 0) out_desired.Add(FDogDesiredAsset{TEXT("enemy_1"), TEXT("char/golem")});
  if (state.e2.alive != 0) out_desired.Add(FDogDesiredAsset{TEXT("enemy_2"), TEXT("char/golem")});
  if (state.last_step_had_dash_impulse != 0) {
    out_desired.Add(FDogDesiredAsset{TEXT("fx_slash"), TEXT("vfx/dash_slash")});
  }
}

}  // namespace blackbox_arena
