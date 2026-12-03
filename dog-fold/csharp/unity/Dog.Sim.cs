#nullable enable
using System;
using System.Collections;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Dog.Sim
{
    public readonly struct Unit : IEquatable<Unit>
    {
        public static readonly Unit Value = default;
        public bool Equals(Unit other) => true;
        public override bool Equals(object? obj) => obj is Unit;
        public override int GetHashCode() => 0;
    }

    public interface ILinearSim<TState, TCommand, TData>
    {
        int StepsPerSecond { get; }
        TState Init(in TData data);
        void Step(ref TState state, ReadOnlySpan<TCommand> commands, in TData data);
        TState Clone(in TState state);
    }

    public interface ILinearSim<TState, TCommand>
    {
        int StepsPerSecond { get; }
        TState Init();
        void Step(ref TState state, ReadOnlySpan<TCommand> commands);
        TState Clone(in TState state);
    }

    public sealed class LinearSimUnitAdapter<TState, TCommand> : ILinearSim<TState, TCommand, Unit>
    {
        private readonly ILinearSim<TState, TCommand> inner;

        public LinearSimUnitAdapter(ILinearSim<TState, TCommand> inner)
        {
            this.inner = inner ?? throw new ArgumentNullException(nameof(inner));
        }

        public int StepsPerSecond => inner.StepsPerSecond;
        public TState Init(in Unit data) => inner.Init();
        public void Step(ref TState state, ReadOnlySpan<TCommand> commands, in Unit data) => inner.Step(ref state, commands);
        public TState Clone(in TState state) => inner.Clone(in state);
    }

    public interface ILayer<TMemory, TInput, TOutput>
    {
        TMemory Init { get; }
        TMemory Step(TMemory memory, TInput input);
        TOutput Out(TMemory memory);
    }

    public sealed class RingWindow<T> : IEnumerable<T>
    {
        private readonly T[] buffer;
        private int head;
        private int count;

        public RingWindow(int capacity)
        {
            if (capacity <= 0) throw new ArgumentOutOfRangeException(nameof(capacity), "capacity must be positive");
            buffer = new T[capacity];
        }

        public int Capacity => buffer.Length;
        public int Count => count;
        public bool IsEmpty => count == 0;
        public bool IsFull => count == buffer.Length;

        public void Push(T item)
        {
            buffer[head] = item;
            head = (head + 1) % buffer.Length;
            if (count < buffer.Length) count++;
        }

        public void Clear()
        {
            Array.Clear(buffer, 0, buffer.Length);
            head = 0;
            count = 0;
        }

        public T this[int index]
        {
            get
            {
                if ((uint)index >= (uint)count) throw new ArgumentOutOfRangeException(nameof(index));
                var start = count < buffer.Length ? 0 : head;
                return buffer[(start + index) % buffer.Length];
            }
        }

        public T Latest => count > 0 ? this[count - 1] : throw new InvalidOperationException("RingWindow is empty");
        public T Oldest => count > 0 ? this[0] : throw new InvalidOperationException("RingWindow is empty");

        public int CopyTo(Span<T> destination)
        {
            if (destination.Length < count) throw new ArgumentException("Destination span is too small", nameof(destination));
            for (var i = 0; i < count; i++) destination[i] = this[i];
            return count;
        }

        public RingWindow<T> Clone()
        {
            var copy = new RingWindow<T>(buffer.Length);
            for (var i = 0; i < count; i++) copy.Push(this[i]);
            return copy;
        }

        public Enumerator GetEnumerator() => new Enumerator(this);
        IEnumerator<T> IEnumerable<T>.GetEnumerator() => new Enumerator(this);
        IEnumerator IEnumerable.GetEnumerator() => new Enumerator(this);

        public struct Enumerator : IEnumerator<T>
        {
            private readonly RingWindow<T> window;
            private int index;

            internal Enumerator(RingWindow<T> window)
            {
                this.window = window;
                index = -1;
            }

            public T Current => window[index];
            object? IEnumerator.Current => Current;
            public bool MoveNext() => ++index < window.count;
            public void Reset() => index = -1;
            public void Dispose() { }
        }
    }

    public sealed class LayerWindow<TMemory, TInput, TOutput>
    {
        private readonly ILayer<TMemory, TInput, TOutput> layer;

        public LayerWindow(ILayer<TMemory, TInput, TOutput> layer, int windowCapacity)
        {
            this.layer = layer ?? throw new ArgumentNullException(nameof(layer));
            Inputs = new RingWindow<TInput>(windowCapacity);
        }

        public RingWindow<TInput> Inputs { get; }

        public void Push(TInput input) => Inputs.Push(input);

        public void Clear() => Inputs.Clear();

        public TOutput Eval() => Run.View(layer, Inputs);
    }

    [AttributeUsage(AttributeTargets.Class | AttributeTargets.Struct, Inherited = false)]
    public sealed class SimShellAttribute : Attribute
    {
    }

    public static class FlatSnapshot
    {
        public static byte[] Write<T>(in T value) where T : unmanaged
        {
            var bytes = new byte[Unsafe.SizeOf<T>()];
            Write(in value, bytes);
            return bytes;
        }

        public static int Write<T>(in T value, Span<byte> destination) where T : unmanaged
        {
            var size = Unsafe.SizeOf<T>();
            if (destination.Length < size) throw new ArgumentException("Destination span is too small", nameof(destination));
#if NET8_0_OR_GREATER
            MemoryMarshal.Write(destination, in value);
#else
            var copy = value;
            MemoryMarshal.Write(destination, ref copy);
#endif
            return size;
        }

        public static T Read<T>(ReadOnlySpan<byte> source) where T : unmanaged
        {
            var size = Unsafe.SizeOf<T>();
            if (source.Length != size) throw new ArgumentException($"Expected {size} bytes, got {source.Length}", nameof(source));
            return MemoryMarshal.Read<T>(source);
        }
    }

    public sealed class Log<T> : IReadOnlyList<IReadOnlyList<T>>
    {
        private const int ChunkShift = 6;
        private const int ChunkSize = 1 << ChunkShift;
        private const int ChunkMask = ChunkSize - 1;

        public static readonly Log<T> Empty = new Log<T>(Array.Empty<T[][]>(), Array.Empty<T[]>(), 0);

        private readonly T[][][] chunks;
        private readonly T[][] tail;

        private Log(T[][][] chunks, T[][] tail, int count)
        {
            this.chunks = chunks;
            this.tail = tail;
            Count = count;
        }

        public int Count { get; }

        public ReadOnlySpan<T> HeadSpan =>
            Count == 0
                ? ReadOnlySpan<T>.Empty
                : tail.Length > 0
                    ? tail[tail.Length - 1]
                    : chunks[chunks.Length - 1][ChunkSize - 1];

        public IReadOnlyList<T> this[int tick]
        {
            get
            {
                if ((uint)tick >= (uint)Count) throw new ArgumentOutOfRangeException(nameof(tick));
                return new ReadOnlyCollection<T>(TickArray(tick));
            }
        }

        public Log<T> Append(IReadOnlyList<T> commands)
        {
            if (commands == null) throw new ArgumentNullException(nameof(commands));
            if (commands.Count == 0) return AppendCopied(Array.Empty<T>());
            var copy = new T[commands.Count];
            for (var i = 0; i < copy.Length; i++) copy[i] = commands[i];
            return AppendCopied(copy);
        }

        public Log<T> AppendSpan(ReadOnlySpan<T> commands)
        {
            var copy = commands.Length == 0 ? Array.Empty<T>() : commands.ToArray();
            return AppendCopied(copy);
        }

        private Log<T> AppendCopied(T[] copy)
        {
            var nextTail = new T[tail.Length + 1][];
            Array.Copy(tail, nextTail, tail.Length);
            nextTail[tail.Length] = copy;
            if (nextTail.Length < ChunkSize)
            {
                return new Log<T>(chunks, nextTail, Count + 1);
            }
            var nextChunks = new T[chunks.Length + 1][][];
            Array.Copy(chunks, nextChunks, chunks.Length);
            nextChunks[chunks.Length] = nextTail;
            return new Log<T>(nextChunks, Array.Empty<T[]>(), Count + 1);
        }

        public Log<T> Prefix(int tick)
        {
            if (tick < 0 || tick > Count) throw new ArgumentOutOfRangeException(nameof(tick));
            if (tick == Count) return this;
            if (tick == 0) return Empty;
            var fullChunks = tick >> ChunkShift;
            var rem = tick & ChunkMask;
            var nextChunks = fullChunks == chunks.Length ? chunks : SliceChunks(fullChunks);
            if (rem == 0) return new Log<T>(nextChunks, Array.Empty<T[]>(), tick);
            var source = fullChunks < chunks.Length ? chunks[fullChunks] : tail;
            var nextTail = new T[rem][];
            Array.Copy(source, nextTail, rem);
            return new Log<T>(nextChunks, nextTail, tick);
        }

        private T[][][] SliceChunks(int fullChunks)
        {
            if (fullChunks == 0) return Array.Empty<T[][]>();
            var copy = new T[fullChunks][][];
            Array.Copy(chunks, copy, fullChunks);
            return copy;
        }

        internal T[] TickArray(int tick)
        {
            var fullCount = chunks.Length << ChunkShift;
            return tick < fullCount ? chunks[tick >> ChunkShift][tick & ChunkMask] : tail[tick - fullCount];
        }

        public ReadOnlySpan<T> TickSpan(int tick)
        {
            if ((uint)tick >= (uint)Count) throw new ArgumentOutOfRangeException(nameof(tick));
            return TickArray(tick);
        }

        public IEnumerator<IReadOnlyList<T>> GetEnumerator()
        {
            for (var i = 0; i < Count; i++)
            {
                yield return new ReadOnlyCollection<T>(TickArray(i));
            }
        }

        IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    }

    public sealed class CheckpointLog<TState, TCommand>
    {
        public const int DefaultStride = 64;

        private readonly struct Entry
        {
            public readonly int Tick;
            public readonly TState State;

            public Entry(int tick, TState state)
            {
                Tick = tick;
                State = state;
            }
        }

        private readonly List<Entry> checkpoints = new List<Entry>();
        private Log<TCommand> log = Log<TCommand>.Empty;

        public CheckpointLog(int stride = DefaultStride)
        {
            if (stride <= 0) throw new ArgumentOutOfRangeException(nameof(stride), "stride must be positive");
            Stride = stride;
        }

        public int Stride { get; }
        public int Count => log.Count;
        public int CheckpointCount => checkpoints.Count;
        public Log<TCommand> Log => log;

        public void Reset()
        {
            log = Log<TCommand>.Empty;
            checkpoints.Clear();
        }

        public void Reset(in TState initialState)
        {
            log = Log<TCommand>.Empty;
            checkpoints.Clear();
            checkpoints.Add(new Entry(0, initialState));
        }

        public void Reset<TData>(ILinearSim<TState, TCommand, TData> sim, in TData data, in TState initialState)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            Reset(sim.Clone(in initialState));
        }

        public void Append(IReadOnlyList<TCommand> commands, in TState stateAfterStep)
        {
            if (commands == null) throw new ArgumentNullException(nameof(commands));
            log = log.Append(commands);
            if (log.Count % Stride == 0) SetCheckpoint(log.Count, in stateAfterStep);
        }

        public void AppendSpan(ReadOnlySpan<TCommand> commands, in TState stateAfterStep)
        {
            log = log.AppendSpan(commands);
            if (log.Count % Stride == 0) SetCheckpoint(log.Count, in stateAfterStep);
        }

        public void Step<TData>(ILinearSim<TState, TCommand, TData> sim, ref TState state, IReadOnlyList<TCommand> commands, in TData data)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            if (commands == null) throw new ArgumentNullException(nameof(commands));
            EnsureTickZeroCheckpoint(sim, in state);
            log = log.Append(commands);
            sim.Step(ref state, log.HeadSpan, in data);
            if (log.Count % Stride == 0) SetCheckpoint(log.Count, sim.Clone(in state));
        }

        public void StepSpan<TData>(ILinearSim<TState, TCommand, TData> sim, ref TState state, ReadOnlySpan<TCommand> commands, in TData data)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            EnsureTickZeroCheckpoint(sim, in state);
            log = log.AppendSpan(commands);
            sim.Step(ref state, log.HeadSpan, in data);
            if (log.Count % Stride == 0) SetCheckpoint(log.Count, sim.Clone(in state));
        }

        public void Step(ILinearSim<TState, TCommand> sim, ref TState state, IReadOnlyList<TCommand> commands)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            var unit = Unit.Value;
            Step(new LinearSimUnitAdapter<TState, TCommand>(sim), ref state, commands, in unit);
        }

        public void StepSpan(ILinearSim<TState, TCommand> sim, ref TState state, ReadOnlySpan<TCommand> commands)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            var unit = Unit.Value;
            StepSpan(new LinearSimUnitAdapter<TState, TCommand>(sim), ref state, commands, in unit);
        }

        public void Truncate(int tick)
        {
            if (tick < 0 || tick > log.Count) throw new ArgumentOutOfRangeException(nameof(tick));
            log = log.Prefix(tick);
            while (checkpoints.Count > 0 && checkpoints[checkpoints.Count - 1].Tick > tick)
            {
                checkpoints.RemoveAt(checkpoints.Count - 1);
            }
        }

        public void Rewind(int tick) => Truncate(tick);

        public bool TryGetNearestCheckpoint(int tick, out int checkpointTick, out TState checkpointState)
        {
            if (tick < 0 || tick > log.Count) throw new ArgumentOutOfRangeException(nameof(tick));
            var lo = 0;
            var hi = checkpoints.Count - 1;
            var best = -1;
            while (lo <= hi)
            {
                var mid = lo + ((hi - lo) >> 1);
                if (checkpoints[mid].Tick <= tick)
                {
                    best = mid;
                    lo = mid + 1;
                }
                else
                {
                    hi = mid - 1;
                }
            }
            if (best >= 0)
            {
                checkpointTick = checkpoints[best].Tick;
                checkpointState = checkpoints[best].State;
                return true;
            }
            checkpointTick = 0;
            checkpointState = default!;
            return false;
        }

        public TState Seek<TData>(ILinearSim<TState, TCommand, TData> sim, in TData data, int tick) =>
            Seek(sim, in data, tick, out _);

        public TState Seek<TData>(ILinearSim<TState, TCommand, TData> sim, in TData data, int tick, out int stepsExecuted)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            if (tick < 0 || tick > log.Count) throw new ArgumentOutOfRangeException(nameof(tick));
            TState state;
            int startTick;
            if (TryGetNearestCheckpoint(tick, out var cpTick, out var cpState))
            {
                state = sim.Clone(in cpState);
                startTick = cpTick;
            }
            else
            {
                state = sim.Init(in data);
                startTick = 0;
            }
            stepsExecuted = tick - startTick;
            for (var i = startTick; i < tick; i++)
            {
                sim.Step(ref state, log.TickArray(i), in data);
            }
            return state;
        }

        public TState Seek(ILinearSim<TState, TCommand> sim, int tick) =>
            Seek(sim, tick, out _);

        public TState Seek(ILinearSim<TState, TCommand> sim, int tick, out int stepsExecuted)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            var unit = Unit.Value;
            return Seek(new LinearSimUnitAdapter<TState, TCommand>(sim), in unit, tick, out stepsExecuted);
        }

        public TState Rebuild<TData>(ILinearSim<TState, TCommand, TData> sim, in TData data)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            checkpoints.Clear();
            var state = sim.Init(in data);
            checkpoints.Add(new Entry(0, sim.Clone(in state)));
            var total = log.Count;
            for (var i = 0; i < total; i++)
            {
                sim.Step(ref state, log.TickArray(i), in data);
                var nextTick = i + 1;
                if (nextTick % Stride == 0) SetCheckpoint(nextTick, sim.Clone(in state));
            }
            return state;
        }

        public TState Rebuild(ILinearSim<TState, TCommand> sim)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            var unit = Unit.Value;
            return Rebuild(new LinearSimUnitAdapter<TState, TCommand>(sim), in unit);
        }

        public void Load<TData>(Log<TCommand> sourceLog, ILinearSim<TState, TCommand, TData> sim, in TData data)
        {
            if (sourceLog == null) throw new ArgumentNullException(nameof(sourceLog));
            log = sourceLog;
            Rebuild(sim, in data);
        }

        private void EnsureTickZeroCheckpoint<TData>(ILinearSim<TState, TCommand, TData> sim, in TState state)
        {
            if (log.Count == 0 && (checkpoints.Count == 0 || checkpoints[0].Tick != 0))
            {
                SetCheckpoint(0, sim.Clone(in state));
            }
        }

        private void SetCheckpoint(int tick, in TState state)
        {
            if (checkpoints.Count > 0)
            {
                var last = checkpoints[checkpoints.Count - 1];
                if (last.Tick == tick)
                {
                    checkpoints[checkpoints.Count - 1] = new Entry(tick, state);
                    return;
                }
                if (tick < last.Tick)
                {
                    throw new ArgumentOutOfRangeException(nameof(tick), "checkpoint tick must be monotonic");
                }
            }
            checkpoints.Add(new Entry(tick, state));
        }
    }

    public readonly struct Sync<TState>
    {
        public Sync(bool ok, int firstDivergentTick, TState direct)
        {
            Ok = ok;
            FirstDivergentTick = firstDivergentTick;
            Direct = direct;
        }

        public bool Ok { get; }
        public int FirstDivergentTick { get; }
        public TState Direct { get; }
    }

    public static class Run
    {
        public static TState Seek<TState, TCommand, TData>(ILinearSim<TState, TCommand, TData> sim, in TData data, Log<TCommand> log, int tick)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            if (log == null) throw new ArgumentNullException(nameof(log));
            if (tick < 0 || tick > log.Count) throw new ArgumentOutOfRangeException(nameof(tick));

            var state = sim.Init(in data);
            for (var i = 0; i < tick; i++)
            {
                sim.Step(ref state, log.TickArray(i), in data);
            }
            return state;
        }

        public static TState Seek<TState, TCommand>(ILinearSim<TState, TCommand> sim, Log<TCommand> log, int tick)
        {
            var unit = Unit.Value;
            return Seek(new LinearSimUnitAdapter<TState, TCommand>(sim), in unit, log, tick);
        }

        public static TState Seek<TState, TCommand, TData>(ILinearSim<TState, TCommand, TData> sim, in TData data, CheckpointLog<TState, TCommand> log, int tick)
        {
            if (log == null) throw new ArgumentNullException(nameof(log));
            return log.Seek(sim, in data, tick);
        }

        public static TState Seek<TState, TCommand>(ILinearSim<TState, TCommand> sim, CheckpointLog<TState, TCommand> log, int tick)
        {
            if (log == null) throw new ArgumentNullException(nameof(log));
            return log.Seek(sim, tick);
        }

        public static Sync<TState> Synctest<TState, TCommand, TData, TSnapshot>(
            ILinearSim<TState, TCommand, TData> sim,
            in TData data,
            Log<TCommand> log,
            Func<TState, TSnapshot> serialize,
            Func<TSnapshot, TState> deserialize)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            if (log == null) throw new ArgumentNullException(nameof(log));
            if (serialize == null) throw new ArgumentNullException(nameof(serialize));
            if (deserialize == null) throw new ArgumentNullException(nameof(deserialize));

            var first = sim.Init(in data);
            var second = sim.Init(in data);
            if (!Same(first, second)) return new Sync<TState>(false, 0, first);

            var count = log.Count;
            var half = count / 2;
            TState resumed = default!;
            var hasResumed = false;

            if (half == 0)
            {
                resumed = deserialize(serialize(first));
                hasResumed = true;
                if (!Same(first, resumed)) return new Sync<TState>(false, 0, first);
            }

            for (var tick = 0; tick < count; tick++)
            {
                ReadOnlySpan<TCommand> cmds = log.TickArray(tick);
                sim.Step(ref first, cmds, in data);
                sim.Step(ref second, cmds, in data);
                if (hasResumed) sim.Step(ref resumed, cmds, in data);

                var nextTick = tick + 1;
                if (!Same(first, second)) return new Sync<TState>(false, nextTick, first);
                if (hasResumed && !Same(first, resumed)) return new Sync<TState>(false, nextTick, first);

                if (nextTick == half)
                {
                    resumed = deserialize(serialize(first));
                    hasResumed = true;
                    if (!Same(first, resumed)) return new Sync<TState>(false, nextTick, first);
                }
            }

            return new Sync<TState>(true, -1, first);
        }

        public static Sync<TState> Synctest<TState, TCommand, TData, TSnapshot>(
            ILinearSim<TState, TCommand, TData> sim,
            in TData data,
            Log<TCommand> log,
            Func<TState, TSnapshot> serialize,
            Func<TSnapshot, TState> deserialize,
            int stride)
        {
            if (sim == null) throw new ArgumentNullException(nameof(sim));
            if (log == null) throw new ArgumentNullException(nameof(log));
            if (serialize == null) throw new ArgumentNullException(nameof(serialize));
            if (deserialize == null) throw new ArgumentNullException(nameof(deserialize));
            if (stride <= 0) throw new ArgumentOutOfRangeException(nameof(stride), "stride must be positive");

            var first = sim.Init(in data);
            var second = sim.Init(in data);
            if (!Same(first, second)) return new Sync<TState>(false, 0, first);

            var resumed = deserialize(serialize(first));
            if (!Same(first, resumed)) return new Sync<TState>(false, 0, first);

            var count = log.Count;
            for (var tick = 0; tick < count; tick++)
            {
                ReadOnlySpan<TCommand> cmds = log.TickArray(tick);
                sim.Step(ref first, cmds, in data);
                sim.Step(ref second, cmds, in data);
                sim.Step(ref resumed, cmds, in data);

                var nextTick = tick + 1;
                if (!Same(first, second) || !Same(first, resumed)) return new Sync<TState>(false, nextTick, first);

                if (nextTick < count && nextTick % stride == 0)
                {
                    resumed = deserialize(serialize(first));
                    if (!Same(first, resumed)) return new Sync<TState>(false, nextTick, first);
                }
            }

            return new Sync<TState>(true, -1, first);
        }

        public static Sync<TState> Synctest<TState, TCommand, TData>(ILinearSim<TState, TCommand, TData> sim, in TData data, Log<TCommand> log)
            => Synctest(sim, in data, log, (TState s) => sim.Clone(in s), (TState s) => s);

        public static Sync<TState> Synctest<TState, TCommand, TSnapshot>(
            ILinearSim<TState, TCommand> sim,
            Log<TCommand> log,
            Func<TState, TSnapshot> serialize,
            Func<TSnapshot, TState> deserialize)
        {
            var unit = Unit.Value;
            return Synctest(new LinearSimUnitAdapter<TState, TCommand>(sim), in unit, log, serialize, deserialize);
        }

        public static Sync<TState> Synctest<TState, TCommand>(ILinearSim<TState, TCommand> sim, Log<TCommand> log)
        {
            var unit = Unit.Value;
            var adapter = new LinearSimUnitAdapter<TState, TCommand>(sim);
            return Synctest(adapter, in unit, log, (TState s) => adapter.Clone(in s), (TState s) => s);
        }

        public static TOutput View<TMemory, TInput, TOutput>(ILayer<TMemory, TInput, TOutput> layer, RingWindow<TInput> window)
        {
            if (layer == null) throw new ArgumentNullException(nameof(layer));
            if (window == null) throw new ArgumentNullException(nameof(window));
            var memory = layer.Init;
            for (var i = 0; i < window.Count; i++) memory = layer.Step(memory, window[i]);
            return layer.Out(memory);
        }

        public static bool Same(object? a, object? b) => Same(a, b, 0);

        private static bool Same(object? a, object? b, int depth)
        {
            if (ReferenceEquals(a, b)) return true;
            if (a is null || b is null) return false;
            var type = a.GetType();
            if (type != b.GetType()) return false;
            if (depth > 64) throw new InvalidOperationException("state is deeper than 64 levels or cyclic");
            if (type.IsPrimitive || type.IsEnum || a is string || a is decimal) return a.Equals(b);
            if (a is IEnumerable left && b is IEnumerable right)
            {
                var l = left.GetEnumerator();
                var r = right.GetEnumerator();
                while (true)
                {
                    var hasLeft = l.MoveNext();
                    if (hasLeft != r.MoveNext()) return false;
                    if (!hasLeft) return true;
                    if (!Same(l.Current, r.Current, depth + 1)) return false;
                }
            }
            for (var t = type; t != null && t != typeof(object) && t != typeof(ValueType); t = t.BaseType)
            {
                foreach (var field in t.GetFields(System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.DeclaredOnly))
                {
                    if (!Same(field.GetValue(a), field.GetValue(b), depth + 1)) return false;
                }
            }
            return true;
        }
    }
}

#if !NET5_0_OR_GREATER
namespace System.Runtime.CompilerServices
{
    internal static class IsExternalInit
    {
    }
}
#endif
