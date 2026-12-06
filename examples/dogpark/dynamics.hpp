#pragma once

#include <cmath>
#include <type_traits>
#include "dog/dual.hpp"

namespace dynamics {

inline constexpr double kPi = 3.141592653589793238462643383279502884;
inline constexpr double kTwoPi = 2.0 * kPi;

template <typename T = double>
struct DynamicsDef {
  T frequency{};
  T damping{};
  T response{};

  bool is_valid() const noexcept {
    using std::isfinite;
    const double f = dog::primal(frequency);
    const double d = dog::primal(damping);
    const double r = dog::primal(response);
    return isfinite(frequency) && f >= 0.0 &&
           isfinite(damping) && d >= 0.0 &&
           isfinite(response) && std::isfinite(r);
  }
};

template <typename T>
DynamicsDef(T, T, T) -> DynamicsDef<T>;

template <typename T = double>
struct DynamicsState {
  T value{};
  T velocity{};
};

template <typename T>
DynamicsState(T, T) -> DynamicsState<T>;

struct DynamicsPrecision {
  double maximum_error = 0.02;

  bool is_valid() const noexcept {
    return std::isfinite(maximum_error) && maximum_error > 0.0;
  }
};

template <typename T = double>
struct TryStopResult {
  bool stopped = false;
  DynamicsState<T> state{};
};

template <typename T, typename DeltaT = double>
inline DynamicsState<T> kick(const DynamicsState<T>& state,
                             const DeltaT& delta_target,
                             const DynamicsDef<T>& def) noexcept {
  using std::isfinite;
  if (!def.is_valid() || !isfinite(delta_target) ||
      !isfinite(state.value) || !isfinite(state.velocity)) {
    return state;
  }
  if (dog::primal(def.frequency) == 0.0 || dog::primal(delta_target) == 0.0) {
    return state;
  }
  const T omega = kTwoPi * def.frequency;
  const T dv = def.response * def.damping * omega * delta_target;
  return DynamicsState<T>{state.value, state.velocity + dv};
}

template <typename T>
inline DynamicsState<T> step(const DynamicsState<T>& input,
                             const DynamicsState<T>& state,
                             const DynamicsDef<T>& def,
                             double dt) noexcept {
  using std::cos;
  using std::exp;
  using std::expm1;
  using std::isfinite;
  using std::sin;
  using std::sqrt;

  if (!std::isfinite(dt) || dt <= 0.0 || !def.is_valid() ||
      !isfinite(input.value) || !isfinite(input.velocity) ||
      !isfinite(state.value) || !isfinite(state.velocity)) {
    return state;
  }
  if (dog::primal(def.frequency) == 0.0) {
    return DynamicsState<T>{state.value + state.velocity * dt, state.velocity};
  }

  const T omega = kTwoPi * def.frequency;
  const T k1 = (2.0 * def.damping) / omega;
  const T k3 = (def.response * def.damping) / omega;
  const T yp0 = input.value + (k3 - k1) * input.velocity;
  const T yp_dt = input.value + input.velocity * dt + (k3 - k1) * input.velocity;
  const T z0 = state.value - yp0;
  const T v0 = state.velocity - input.velocity;

  if constexpr (std::is_same_v<T, double>) {
    if (z0 == 0.0 && v0 == 0.0) {
      return DynamicsState<T>{yp_dt, input.velocity};
    }
  }

  const T alpha = def.damping * omega;
  const T one_minus_d2 = 1.0 - def.damping * def.damping;
  // Smooth Taylor continuation in t2 = (omega*dt)^2 * (1 - zeta^2) avoids 1/sqrt(1 - zeta^2) singularity at zeta == 1.
  const T t2 = (omega * omega) * (dt * dt) * one_minus_d2;
  T z{};
  T vz{};

  if (std::abs(dog::primal(t2)) < 1e-4) {
    const T e = exp(-alpha * dt);
    const T t4 = t2 * t2;
    const T t6 = t4 * t2;
    const T c = 1.0 - t2 * 0.5 + t4 * (1.0 / 24.0) - t6 * (1.0 / 720.0);
    const T sinc_dt = dt * (1.0 - t2 * (1.0 / 6.0) + t4 * (1.0 / 120.0) - t6 * (1.0 / 5040.0));
    z = e * (z0 * c + (v0 + alpha * z0) * sinc_dt);
    vz = e * (v0 * c - (alpha * v0 + omega * omega * z0) * sinc_dt);
  } else if (dog::primal(def.damping) < 1.0) {
    const T omega_d = omega * sqrt(one_minus_d2);
    const T theta = omega_d * dt;
    const T e = exp(-alpha * dt);
    const T c = cos(theta);
    const T sinc_dt = sin(theta) / omega_d;
    z = e * (z0 * c + (v0 + alpha * z0) * sinc_dt);
    vz = e * (v0 * c - (alpha * v0 + omega * omega * z0) * sinc_dt);
  } else {
    const T s = dog::primal(def.damping) > 1e8
                    ? def.damping
                    : sqrt(def.damping * def.damping - 1.0);
    const T omega_h = omega * s;
    const T denom = alpha + omega_h;
    const T r2 = -denom;
    const T r1 = -(omega * omega) / denom;
    const T e1 = exp(r1 * dt);
    const T u = -2.0 * omega_h * dt;
    const T phi1 = dog::primal(u) == 0.0
                       ? dt * e1
                       : -e1 * expm1(u) / (2.0 * omega_h);
    z = z0 * e1 + (v0 - r1 * z0) * phi1;
    vz = v0 * e1 + (r2 * v0 - omega * omega * z0) * phi1;
  }

  return DynamicsState<T>{yp_dt + z, input.velocity + vz};
}

template <typename T>
inline TryStopResult<T> try_stop(const DynamicsState<T>& state,
                                 const T& target,
                                 const DynamicsDef<T>& def,
                                 const DynamicsPrecision& precision) noexcept {
  using std::isfinite;
  if (!precision.is_valid() || !def.is_valid() || !isfinite(target) ||
      !isfinite(state.value) || !isfinite(state.velocity)) {
    return TryStopResult<T>{false, state};
  }

  const double err = dog::primal(state.value) - dog::primal(target);
  const double vel = dog::primal(state.velocity);
  const double freq = dog::primal(def.frequency);
  bool stopped = (err == 0.0 && vel == 0.0);

  if (!stopped && freq == 0.0) {
    stopped = vel == 0.0 && std::abs(err) <= precision.maximum_error;
  } else if (!stopped) {
    const double omega = kTwoPi * freq;
    const double x = std::abs(err) / precision.maximum_error;
    const double y = std::abs(vel / omega) / precision.maximum_error;
    stopped = x <= 1.0 && y <= 1.0 && x * x + y * y <= 1.0;
  }

  if (stopped) {
    return TryStopResult<T>{true, DynamicsState<T>{target, T(0.0)}};
  }
  return TryStopResult<T>{false, state};
}

}  // namespace dynamics
