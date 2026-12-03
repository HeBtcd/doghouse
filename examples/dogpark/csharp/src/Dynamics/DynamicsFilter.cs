using System;

namespace Dynamics
{
    public static class DynamicsFilter
    {
        private const double TwoPi = Math.PI * 2.0;

        public static DynamicsState Kick(
            in DynamicsState state,
            double deltaTarget,
            in DynamicsDef def)
        {
            if (!def.IsValid()
                || !IsFinite(deltaTarget)
                || !IsFinite(state.Value)
                || !IsFinite(state.Velocity))
            {
                return state;
            }

            if (def.Frequency == 0.0 || deltaTarget == 0.0)
            {
                return state;
            }

            double omega = TwoPi * def.Frequency;
            double dv = def.Response * def.Damping * omega * deltaTarget;
            return new DynamicsState(state.Value, state.Velocity + dv);
        }

        public static DynamicsState Step(
            in DynamicsState input,
            in DynamicsState state,
            in DynamicsDef def,
            double dt)
        {
            if (!IsFinite(dt)
                || dt <= 0.0
                || !def.IsValid()
                || !IsFinite(input.Value)
                || !IsFinite(input.Velocity)
                || !IsFinite(state.Value)
                || !IsFinite(state.Velocity))
            {
                return state;
            }

            if (def.Frequency == 0.0)
            {
                return new DynamicsState(state.Value + state.Velocity * dt, state.Velocity);
            }

            double omega = TwoPi * def.Frequency;
            double k1 = 2.0 * def.Damping / omega;
            double k3 = def.Response * def.Damping / omega;
            double yp0 = input.Value + (k3 - k1) * input.Velocity;
            double ypDt = input.Value + input.Velocity * dt + (k3 - k1) * input.Velocity;
            double z0 = state.Value - yp0;
            double v0 = state.Velocity - input.Velocity;

            if (z0 == 0.0 && v0 == 0.0)
            {
                return new DynamicsState(ypDt, input.Velocity);
            }

            double alpha = def.Damping * omega;
            double z;
            double vz;

            if (def.Damping < 1.0)
            {
                double omegaD = omega * Math.Sqrt(1.0 - def.Damping * def.Damping);
                double theta = omegaD * dt;
                double e = Math.Exp(-alpha * dt);
                double c = Math.Cos(theta);
                double sincDt;
                if (theta < 1e-4)
                {
                    double t2 = theta * theta;
                    sincDt = dt * (1.0 - t2 / 6.0 + (t2 * t2) / 120.0);
                }
                else
                {
                    sincDt = Math.Sin(theta) / omegaD;
                }
                z = e * (z0 * c + (v0 + alpha * z0) * sincDt);
                vz = e * (v0 * c - (alpha * v0 + omega * omega * z0) * sincDt);
            }
            else if (def.Damping == 1.0)
            {
                double e = Math.Exp(-omega * dt);
                z = e * (z0 + (v0 + omega * z0) * dt);
                vz = e * (v0 - omega * (v0 + omega * z0) * dt);
            }
            else
            {
                double s = def.Damping > 1e8 ? def.Damping : Math.Sqrt(def.Damping * def.Damping - 1.0);
                double omegaH = omega * s;
                double denom = alpha + omegaH;
                double r2 = -denom;
                double r1 = -(omega * omega) / denom;
                double e1 = Math.Exp(r1 * dt);
                double u = -2.0 * omegaH * dt;
                double phi1 = u == 0.0 ? dt * e1 : -e1 * Expm1(u) / (2.0 * omegaH);
                z = z0 * e1 + (v0 - r1 * z0) * phi1;
                vz = v0 * e1 + (r2 * v0 - omega * omega * z0) * phi1;
            }

            return new DynamicsState(ypDt + z, input.Velocity + vz);
        }

        private static double Expm1(double x)
        {
            if (Math.Abs(x) <= 0.5)
            {
                double u = Math.Exp(x);
                if (u == 1.0)
                {
                    return x;
                }
                return (u - 1.0) * x / Math.Log(u);
            }
            return Math.Exp(x) - 1.0;
        }

        private static bool IsFinite(double value)
        {
            return !double.IsNaN(value) && !double.IsInfinity(value);
        }
    }
}
