namespace Dynamics
{
    public readonly struct DynamicsDef
    {
        public readonly double Frequency;
        public readonly double Damping;
        public readonly double Response;

        public DynamicsDef(double frequency, double damping, double response)
        {
            Frequency = frequency;
            Damping = damping;
            Response = response;
        }

        public bool IsValid()
        {
            return IsFinite(Frequency)
                && Frequency >= 0.0
                && IsFinite(Damping)
                && Damping >= 0.0
                && IsFinite(Response);
        }

        private static bool IsFinite(double value)
        {
            return !double.IsNaN(value) && !double.IsInfinity(value);
        }
    }
}
