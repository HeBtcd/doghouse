namespace Dynamics
{
    public readonly struct DynamicsState
    {
        public readonly double Value;
        public readonly double Velocity;

        public DynamicsState(double value, double velocity)
        {
            Value = value;
            Velocity = velocity;
        }
    }
}
