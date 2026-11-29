#nullable enable
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;

namespace Dog.Sim
{
    [SimShell]
    public abstract class SimShellCore<TState, TCommand, TData> : MonoBehaviour
    {
        private readonly List<TCommand> pending = new List<TCommand>();
        private ILinearSim<TState, TCommand, TData> sim = null!;
        private TData data = default!;
        private TState state = default!;
        private CheckpointLog<TState, TCommand> checkpoints = null!;
        private int holds;

        public CheckpointLog<TState, TCommand> Checkpoints => checkpoints;
        public Log<TCommand> Log => checkpoints != null ? checkpoints.Log : Log<TCommand>.Empty;
        public TState State => state;
        public TData Data => data;
        public int Tick => Log.Count;
        public bool Viewing => holds > 0;
        public CaptureFence CaptureFence { get; } = new CaptureFence();

        protected virtual int CheckpointStride => CheckpointLog<TState, TCommand>.DefaultStride;
        protected abstract ILinearSim<TState, TCommand, TData> CreateCore();
        protected abstract TData LoadData();
        protected virtual void Read(List<TCommand> commands) { }
        protected abstract void Project(TState state);

        public void Send(TCommand command) => pending.Add(command);

        public TState Seek(int tick) => checkpoints.Seek(sim, in data, tick);

        public void Rewind(int tick)
        {
            checkpoints.Truncate(tick);
            state = checkpoints.Seek(sim, in data, tick);
            Project(state);
        }

        public void ReloadData(TData newData)
        {
            data = newData;
            state = checkpoints.Rebuild(sim, in data);
            Project(state);
        }

        public IEnumerator View(int tick, int warm)
        {
            if (tick < 0 || tick > Log.Count) throw new ArgumentOutOfRangeException(nameof(tick));
            if (warm < 0) throw new ArgumentOutOfRangeException(nameof(warm));
            holds++;
            try
            {
                var log = Log.Prefix(tick);
                var from = Math.Max(0, tick - warm);
                var cursor = checkpoints.Seek(sim, in data, from);
                var stepCount = tick - from;
                Frames.Cut(from);
                Project(cursor);
                for (var i = 0; i < stepCount; i++)
                {
                    yield return null;
                    sim.Step(ref cursor, log.TickSpan(from + i), in data);
                    Project(cursor);
                }
                checkpoints.Truncate(tick);
                state = cursor;
            }
            finally
            {
                holds--;
            }
        }

        protected virtual void Awake()
        {
            sim = CreateCore();
            data = LoadData();
            Time.fixedDeltaTime = 1f / sim.StepsPerSecond;
            state = sim.Init(in data);
            checkpoints = new CheckpointLog<TState, TCommand>(CheckpointStride);
            checkpoints.Reset(sim, in data, in state);
            Project(state);
        }

        protected virtual void Update()
        {
            if (holds == 0) Read(pending);
        }

        protected virtual void FixedUpdate()
        {
            if (holds > 0) return;
            checkpoints.Step(sim, ref state, pending, in data);
            pending.Clear();
            Project(state);
        }
    }

    [SimShell]
    public abstract class SimShell<TState, TCommand, TData> : SimShellCore<TState, TCommand, TData>
    {
        protected abstract ILinearSim<TState, TCommand, TData> Create();

        protected sealed override ILinearSim<TState, TCommand, TData> CreateCore() => Create();
    }

    [SimShell]
    public abstract class SimShell<TState, TCommand> : SimShellCore<TState, TCommand, Unit>
    {
        protected abstract ILinearSim<TState, TCommand> Create();

        protected sealed override ILinearSim<TState, TCommand, Unit> CreateCore() =>
            new LinearSimUnitAdapter<TState, TCommand>(Create());

        protected sealed override Unit LoadData() => Unit.Value;
    }

    [SimShell]
    public static class Frames
    {
        public static int Cut(int tick)
        {
            var aligned = 0;
            foreach (var camera in UnityEngine.Object.FindObjectsByType<Camera>(FindObjectsInactive.Include, FindObjectsSortMode.None))
            {
                if (Cut(camera, tick)) aligned++;
            }
            return aligned;
        }

        public static bool Cut(Camera camera, int tick)
        {
            var aligned = false;
            foreach (var component in camera.GetComponents<Component>())
            {
                if (component == null) continue;
                var type = component.GetType();
                var reset = type.GetProperty("resetHistory", typeof(bool));
                if (reset == null || !reset.CanWrite) continue;
                reset.SetValue(component, true);
                var settings = type.GetField("m_TaaSettings", BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
                var offset = settings?.FieldType.GetField("jitterFrameCountOffset", BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
                if (settings == null || offset == null || offset.FieldType != typeof(int)) continue;
                var boxed = settings.GetValue(component);
                offset.SetValue(boxed, tick);
                settings.SetValue(component, boxed);
                aligned = true;
            }
            return aligned;
        }

        public static RenderTexture Target(Camera camera, int width, int height)
        {
            var target = camera.targetTexture;
            if (target != null && target.width == width && target.height == height) return target;
            if (target != null && target.name == "Dog.Frames")
            {
                camera.targetTexture = null;
                UnityEngine.Object.Destroy(target);
            }
            target = new RenderTexture(width, height, 24, RenderTextureFormat.ARGB32) { name = "Dog.Frames" };
            target.Create();
            camera.targetTexture = target;
            return target;
        }

        public static Texture2D Render(Camera camera, int width, int height)
        {
            var target = Target(camera, width, height);
            camera.Render();
            return Read(target);
        }

        public static Texture2D Render(Camera camera, int width, int height, CropRect crop)
        {
            var target = Target(camera, width, height);
            camera.Render();
            return Read(target, crop);
        }

        public static Texture2D Render(Camera camera, CaptureRequest request)
        {
            if (request == null) throw new ArgumentNullException(nameof(request));
            var target = Target(camera, request.Width, request.Height);
            camera.Render();
            return request.Crop.HasValue ? Read(target, request.Crop.Value) : Read(target);
        }

        public static Texture2D Capture(Camera camera, CaptureRequest request, UnityCaptureRig? rig = null)
        {
            if (camera == null) throw new ArgumentNullException(nameof(camera));
            if (request == null) throw new ArgumentNullException(nameof(request));
            var activeRig = rig ?? new UnityCaptureRig();
            var primaryLayer = request.Layers.Count > 0 ? request.Layers[0] : CaptureLayer.Color;
            return activeRig.CaptureLayerTexture(camera, request, primaryLayer);
        }

        public static DogFrameOutput Capture(
            Camera camera,
            CaptureRequest request,
            string outDir,
            int tick,
            CaptureFence fence,
            UnityCaptureRig? rig = null,
            UnityTelemetryProbe? telemetryProbe = null)
        {
            if (camera == null) throw new ArgumentNullException(nameof(camera));
            if (request == null) throw new ArgumentNullException(nameof(request));
            var activeRig = rig ?? new UnityCaptureRig();
            return activeRig.CaptureToDirectory(camera, request, outDir, tick, fence, telemetryProbe);
        }

        public static Texture2D Read(RenderTexture target)
        {
            var active = RenderTexture.active;
            RenderTexture.active = target;
            var image = new Texture2D(target.width, target.height, TextureFormat.RGBA32, false);
            image.ReadPixels(new Rect(0, 0, target.width, target.height), 0, 0);
            image.Apply();
            RenderTexture.active = active;
            return image;
        }

        public static Texture2D Read(RenderTexture target, CropRect crop)
        {
            var full = Read(target);
            try
            {
                return Crop(full, crop);
            }
            finally
            {
                UnityEngine.Object.Destroy(full);
            }
        }

        public static Texture2D Crop(Texture2D source, CropRect crop)
        {
            if (source == null) throw new ArgumentNullException(nameof(source));
            var raw = source.GetRawTextureData<byte>().ToArray();
            var croppedBytes = crop.CropRgba(raw, source.width, source.height);
            var cropped = new Texture2D(crop.Width, crop.Height, TextureFormat.RGBA32, false);
            cropped.LoadRawTextureData(croppedBytes);
            cropped.Apply();
            return cropped;
        }

        public static FrameTelemetry CreateTelemetry(
            int tick,
            bool settled,
            int drawCalls = 0,
            int setPassCalls = 0,
            long triangles = 0,
            long vramBytes = 0,
            long frameTimeNs = 0) =>
            new FrameTelemetry(tick, drawCalls, setPassCalls, triangles, vramBytes, frameTimeNs, settled);
    }
}
