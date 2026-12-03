#pragma once

#include <cmath>

namespace dynamics {

inline constexpr double kPi = 3.141592653589793238462643383279502884;
inline constexpr double kTwoPi = 2.0 * kPi;

struct DynamicsDef {
  double frequency;
  double damping;
  double response;

  bool is_valid() const noexcept {
    return std::isfinite(frequency) && frequency >= 0.0 &&
           std::isfinite(damping) && damping >= 0.0 &&
           std::isfinite(response);
  }
};

struct DynamicsState {
  double value;
  double velocity;
};

struct DynamicsPrecision {
  double maximum_error;

  bool is_valid() const noexcept {
    return std::isfinite(maximum_error) && maximum_error > 0.0;
  }
};

struct TryStopResult {
  bool stopped;
  DynamicsState state;
};

inline DynamicsState kick(const DynamicsState& state,
                          double delta_target,
                          const DynamicsDef& def) noexcept {
  if (!def.is_valid() || !std::isfinite(delta_target) ||
      !std::isfinite(state.value) || !std::isfinite(state.velocity)) {
    return state;
  }
  if (def.frequency == 0.0 || delta_target == 0.0) {
    return state;
  }
  double omega = kTwoPi * def.frequency;
  double dv = def.response * def.damping * omega * delta_target;
  return DynamicsState{state.value, state.velocity + dv};
}

inline DynamicsState step(const DynamicsState& input,
                          const DynamicsState& state,
                          const DynamicsDef& def,
                          double dt) noexcept {
  if (!std::isfinite(dt) || dt <= 0.0 || !def.is_valid() ||
      !std::isfinite(input.value) || !std::isfinite(input.velocity) ||
      !std::isfinite(state.value) || !std::isfinite(state.velocity)) {
    return state;
  }
  if (def.frequency == 0.0) {
    return DynamicsState{state.value + state.velocity * dt, state.velocity};
  }

  double omega = kTwoPi * def.frequency;
  double k1 = 2.0 * def.damping / omega;
  double k3 = def.response * def.damping / omega;
  double yp0 = input.value + (k3 - k1) * input.velocity;
  double yp_dt = input.value + input.velocity * dt + (k3 - k1) * input.velocity;
  double z0 = state.value - yp0;
  double v0 = state.velocity - input.velocity;

  if (z0 == 0.0 && v0 == 0.0) {
    return DynamicsState{yp_dt, input.velocity};
  }

  double alpha = def.damping * omega;
  double z;
  double vz;

  if (def.damping < 1.0) {
    double omega_d = omega * std::sqrt(1.0 - def.damping * def.damping);
    double theta = omega_d * dt;
    double e = std::exp(-alpha * dt);
    double c = std::cos(theta);
    double sinc_dt;
    if (theta < 1e-4) {
      double t2 = theta * theta;
      sinc_dt = dt * (1.0 - t2 / 6.0 + (t2 * t2) / 120.0);
    } else {
      sinc_dt = std::sin(theta) / omega_d;
    }
    z = e * (z0 * c + (v0 + alpha * z0) * sinc_dt);
    vz = e * (v0 * c - (alpha * v0 + omega * omega * z0) * sinc_dt);
  } else if (def.damping == 1.0) {
    double e = std::exp(-omega * dt);
    z = e * (z0 + (v0 + omega * z0) * dt);
    vz = e * (v0 - omega * (v0 + omega * z0) * dt);
  } else {
    double s = def.damping > 1e8 ? def.damping
                                 : std::sqrt(def.damping * def.damping - 1.0);
    double omega_h = omega * s;
    double denom = alpha + omega_h;
    double r2 = -denom;
    double r1 = -(omega * omega) / denom;
    double e1 = std::exp(r1 * dt);
    double u = -2.0 * omega_h * dt;
    double phi1 = u == 0.0 ? dt * e1 : -e1 * std::expm1(u) / (2.0 * omega_h);
    z = z0 * e1 + (v0 - r1 * z0) * phi1;
    vz = v0 * e1 + (r2 * v0 - omega * omega * z0) * phi1;
  }

  return DynamicsState{yp_dt + z, input.velocity + vz};
}

inline TryStopResult try_stop(const DynamicsState& state,
                              double target,
                              const DynamicsDef& def,
                              const DynamicsPrecision& precision) noexcept {
  if (!precision.is_valid() || !def.is_valid() || !std::isfinite(target) ||
      !std::isfinite(state.value) || !std::isfinite(state.velocity)) {
    return TryStopResult{false, state};
  }

  double error = state.value - target;
  bool stopped = (error == 0.0 && state.velocity == 0.0);

  if (!stopped && def.frequency == 0.0) {
    stopped =
        state.velocity == 0.0 && std::abs(error) <= precision.maximum_error;
  } else if (!stopped) {
    double omega = kTwoPi * def.frequency;
    double x = std::abs(error) / precision.maximum_error;
    double y = std::abs(state.velocity / omega) / precision.maximum_error;
    stopped = x <= 1.0 && y <= 1.0 && x * x + y * y <= 1.0;
  }

  if (stopped) {
    return TryStopResult{true, DynamicsState{target, 0.0}};
  }
  return TryStopResult{false, state};
}

}
