using System;

namespace Dynamics
{
    public static class DynamicsRest
    {
        private const double TwoPi = Math.PI * 2.0;

        public static bool TryStop(
            in DynamicsState state,
            double target,
            in DynamicsDef def,
            in DynamicsPrecision precision,
            out DynamicsState result)
        {
            if (!precision.IsValid()
                || !def.IsValid()
                || !IsFinite(target)
                || !IsFinite(state.Value)
                || !IsFinite(state.Velocity))
            {
                result = state;
                return false;
            }

            double error = state.Value - target;
            bool stopped = error == 0.0 && state.Velocity == 0.0;

            if (!stopped && def.Frequency == 0.0)
            {
                stopped = state.Velocity == 0.0 && Math.Abs(error) <= precision.MaximumError;
            }
            else if (!stopped)
            {
                double omega = TwoPi * def.Frequency;
                double x = Math.Abs(error) / precision.MaximumError;
                double y = Math.Abs(state.Velocity / omega) / precision.MaximumError;
                stopped = x <= 1.0 && y <= 1.0 && x * x + y * y <= 1.0;
            }

            result = stopped ? new DynamicsState(target, 0.0) : state;
            return stopped;
        }

        private static bool IsFinite(double value)
        {
            return !double.IsNaN(value) && !double.IsInfinity(value);
        }
    }
}
