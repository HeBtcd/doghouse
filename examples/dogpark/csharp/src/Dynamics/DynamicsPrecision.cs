namespace Dynamics
{
    public readonly struct DynamicsPrecision
    {
        public readonly double MaximumError;

        public DynamicsPrecision(double maximumError)
        {
            MaximumError = maximumError;
        }

        public bool IsValid()
        {
            return !double.IsNaN(MaximumError)
                && !double.IsInfinity(MaximumError)
                && MaximumError > 0.0;
        }
    }
}
