#nullable enable
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Threading;
using Unity.Profiling;
using UnityEngine;

namespace Dog.Sim
{
    [SimShell]
    public sealed class UnityCaptureProbe
    {
        private readonly CaptureFence fence;

        public UnityCaptureProbe(CaptureFence? fence = null)
        {
            this.fence = fence ?? new CaptureFence();
        }

        public CaptureFence Fence => fence;
        public Func<int>? PendingShadersProvider { get; set; }
        public CaptureReadiness Readiness => fence.Readiness;
        public bool IsSettled => fence.IsSettled;

        public void Poll(int pendingAssets = 0, bool stepWarmup = false)
        {
            fence.PendingAssets = Math.Max(0, pendingAssets);
            var loadingMips = Texture.streamingTextureLoadingCount;
            fence.PendingMips = loadingMips > (ulong)int.MaxValue ? int.MaxValue : (int)loadingMips;
            fence.PendingShaders = Math.Max(0, PendingShadersProvider != null ? PendingShadersProvider() : 0);
            if (stepWarmup && fence.PendingAssets == 0 && fence.PendingMips == 0 && fence.PendingShaders == 0)
            {
                fence.StepWarmup(1);
            }
        }

        public void Poll<TKey, TAsset, THandle, TInstance>(
            Reconciler<TKey, TAsset, THandle, TInstance>? reconciler,
            bool stepWarmup = false)
            where TKey : notnull
            where TAsset : notnull
            where THandle : notnull
        {
            Poll(reconciler != null ? reconciler.PendingLoads : 0, stepWarmup);
        }
    }

    [SimShell]
    public sealed class UnityTelemetryProbe : IDisposable
    {
        private readonly ProfilerRecorder drawCalls;
        private readonly ProfilerRecorder setPassCalls;
        private readonly ProfilerRecorder triangles;
        private readonly ProfilerRecorder gfxMemory;
        private readonly ProfilerRecorder totalMemory;
        private readonly Stopwatch stopwatch = new Stopwatch();
        private bool disposed;

        public UnityTelemetryProbe()
        {
            drawCalls = ProfilerRecorder.StartNew(ProfilerCategory.Render, "Draw Calls Count", 1, ProfilerRecorderOptions.Default);
            setPassCalls = ProfilerRecorder.StartNew(ProfilerCategory.Render, "SetPass Calls Count", 1, ProfilerRecorderOptions.Default);
            triangles = ProfilerRecorder.StartNew(ProfilerCategory.Render, "Triangles Count", 1, ProfilerRecorderOptions.Default);
            gfxMemory = ProfilerRecorder.StartNew(ProfilerCategory.Memory, "Gfx Used Memory", 1, ProfilerRecorderOptions.Default);
            totalMemory = ProfilerRecorder.StartNew(ProfilerCategory.Memory, "Total Used Memory", 1, ProfilerRecorderOptions.Default);
        }

        public void BeginFrame()
        {
            stopwatch.Restart();
        }

        public FrameTelemetry EndFrame(int tick, bool settled)
        {
            stopwatch.Stop();
            var frameTimeNs = (long)(stopwatch.ElapsedTicks * (1_000_000_000.0 / Stopwatch.Frequency));
            return Sample(tick, settled, frameTimeNs);
        }

        public FrameTelemetry Sample(int tick, bool settled, long frameTimeNs = 0)
        {
            var dc = drawCalls.Valid ? (int)Math.Max(0L, drawCalls.LastValue) : 0;
            var sp = setPassCalls.Valid ? (int)Math.Max(0L, setPassCalls.LastValue) : 0;
            var tris = triangles.Valid ? Math.Max(0L, triangles.LastValue) : 0L;
            var vram = gfxMemory.Valid && gfxMemory.LastValue > 0L
                ? gfxMemory.LastValue
                : (totalMemory.Valid ? Math.Max(0L, totalMemory.LastValue) : 0L);
            return new FrameTelemetry(
                Math.Max(0, tick),
                dc,
                sp,
                tris,
                vram,
                Math.Max(0L, frameTimeNs),
                settled);
        }

        public void Dispose()
        {
            if (disposed) return;
            disposed = true;
            if (drawCalls.Valid) drawCalls.Dispose();
            if (setPassCalls.Valid) setPassCalls.Dispose();
            if (triangles.Valid) triangles.Dispose();
            if (gfxMemory.Valid) gfxMemory.Dispose();
            if (totalMemory.Valid) totalMemory.Dispose();
        }
    }

    [SimShell]
    public sealed class UnityCaptureRig
    {
        private static readonly Dictionary<CaptureLayer, string> explicitPassRequirements = new Dictionary<CaptureLayer, string>
        {
            { CaptureLayer.Albedo, "unlit albedo replacement shader or render override" },
            { CaptureLayer.Normal, "world-normal replacement shader or render override using DepthTextureMode.DepthNormals" },
            { CaptureLayer.Roughness, "roughness replacement shader or render override" },
            { CaptureLayer.Depth, "depth replacement shader or render override using DepthTextureMode.Depth" },
            { CaptureLayer.Linear, "linear-depth replacement shader or render override using DepthTextureMode.Depth" },
            { CaptureLayer.Overdraw, "overdraw replacement shader or render override" },
            { CaptureLayer.Collider, "collider replacement shader or render override" },
            { CaptureLayer.Id, "stable object-id replacement shader or render override" },
            { CaptureLayer.Emission, "emission replacement shader or render override" }
        };

        private readonly Dictionary<string, List<GameObject>> keyRegistry = new Dictionary<string, List<GameObject>>(StringComparer.Ordinal);
        private readonly Dictionary<CaptureLayer, (Shader? Shader, string Tag)> layerShaders = new Dictionary<CaptureLayer, (Shader?, string)>();
        private readonly Dictionary<CaptureLayer, Action<Camera, CaptureRequest>> layerOverrides = new Dictionary<CaptureLayer, Action<Camera, CaptureRequest>>();

        public static bool HasBuiltInColorPass(CaptureLayer layer) =>
            layer == CaptureLayer.Color || layer == CaptureLayer.Ui || layer == CaptureLayer.Gameplay;

        public static bool RequiresExplicitPass(CaptureLayer layer) => explicitPassRequirements.ContainsKey(layer);

        public static string ExplicitPassRequirement(CaptureLayer layer) =>
            explicitPassRequirements.TryGetValue(layer, out var requirement) ? requirement : "built-in color pass";

        public int UiLayerMask { get; set; } = 1 << 5;
        public int GameplayLayerMask { get; set; } = ~(1 << 5);

        public void RegisterObject(string key, GameObject target)
        {
            if (key == null) throw new ArgumentNullException(nameof(key));
            if (target == null) throw new ArgumentNullException(nameof(target));
            if (!keyRegistry.TryGetValue(key, out var list))
            {
                list = new List<GameObject>();
                keyRegistry[key] = list;
            }
            if (!list.Contains(target)) list.Add(target);
        }

        public bool UnregisterObject(string key, GameObject? target = null)
        {
            if (key == null) throw new ArgumentNullException(nameof(key));
            if (target == null) return keyRegistry.Remove(key);
            if (!keyRegistry.TryGetValue(key, out var list)) return false;
            var removed = list.Remove(target);
            if (list.Count == 0) keyRegistry.Remove(key);
            return removed;
        }

        public void ClearObjects() => keyRegistry.Clear();

        public void SetLayerShader(CaptureLayer layer, Shader? shader, string replacementTag = "")
        {
            if (shader == null)
            {
                layerShaders.Remove(layer);
            }
            else
            {
                layerShaders[layer] = (shader, replacementTag ?? string.Empty);
            }
        }

        public void SetLayerRenderOverride(CaptureLayer layer, Action<Camera, CaptureRequest>? renderOverride)
        {
            if (renderOverride == null)
            {
                layerOverrides.Remove(layer);
            }
            else
            {
                layerOverrides[layer] = renderOverride;
            }
        }

        public Texture2D CaptureLayerTexture(Camera camera, CaptureRequest request, CaptureLayer layer)
        {
            if (camera == null) throw new ArgumentNullException(nameof(camera));
            if (request == null) throw new ArgumentNullException(nameof(request));

            var origMask = camera.cullingMask;
            var origDepthMode = camera.depthTextureMode;
            var hidden = new List<(GameObject Target, bool WasActive)>();

            for (var i = 0; i < request.HiddenKeys.Count; i++)
            {
                if (!keyRegistry.TryGetValue(request.HiddenKeys[i], out var targets)) continue;
                for (var j = 0; j < targets.Count; j++)
                {
                    var go = targets[j];
                    if (go == null) continue;
                    hidden.Add((go, go.activeSelf));
                    if (go.activeSelf) go.SetActive(false);
                }
            }

            try
            {
                switch (layer)
                {
                    case CaptureLayer.Ui:
                        camera.cullingMask = origMask & UiLayerMask;
                        break;
                    case CaptureLayer.Gameplay:
                        camera.cullingMask = origMask & GameplayLayerMask;
                        break;
                    default:
                        camera.cullingMask = origMask;
                        break;
                }

                if (layer == CaptureLayer.Depth || layer == CaptureLayer.Linear)
                {
                    camera.depthTextureMode |= DepthTextureMode.Depth;
                }
                else if (layer == CaptureLayer.Normal)
                {
                    camera.depthTextureMode |= DepthTextureMode.DepthNormals;
                }

                var target = Frames.Target(camera, request.Width, request.Height);
                if (layerOverrides.TryGetValue(layer, out var renderOverride))
                {
                    renderOverride(camera, request);
                }
                else if (layerShaders.TryGetValue(layer, out var shaderEntry) && shaderEntry.Shader != null)
                {
                    camera.RenderWithShader(shaderEntry.Shader, shaderEntry.Tag);
                }
                else if (HasBuiltInColorPass(layer))
                {
                    camera.Render();
                }
                else
                {
                    throw new InvalidOperationException(
                        $"CaptureLayer.{layer} has no silent camera.Render() fallback; register {ExplicitPassRequirement(layer)} with SetLayerShader or SetLayerRenderOverride");
                }

                return request.Crop.HasValue ? Frames.Read(target, request.Crop.Value) : Frames.Read(target);
            }
            finally
            {
                camera.cullingMask = origMask;
                camera.depthTextureMode = origDepthMode;
                for (var i = hidden.Count - 1; i >= 0; i--)
                {
                    var entry = hidden[i];
                    if (entry.Target != null) entry.Target.SetActive(entry.WasActive);
                }
            }
        }

        public DogFrameOutput CaptureToDirectory(
            Camera camera,
            CaptureRequest request,
            string outDir,
            int tick,
            CaptureFence fence,
            UnityTelemetryProbe? telemetryProbe = null)
        {
            if (camera == null) throw new ArgumentNullException(nameof(camera));
            if (request == null) throw new ArgumentNullException(nameof(request));
            if (outDir == null) throw new ArgumentNullException(nameof(outDir));
            if (fence == null) throw new ArgumentNullException(nameof(fence));
            if (request.RequireSettled && !fence.IsSettled)
            {
                throw new InvalidOperationException("CaptureFence is not settled");
            }

            Directory.CreateDirectory(outDir);
            for (var i = 0; i < request.Layers.Count; i++)
            {
                var layer = request.Layers[i];
                var hasOverride = layerOverrides.ContainsKey(layer);
                var hasShader = layerShaders.TryGetValue(layer, out var shaderEntry) && shaderEntry.Shader != null;
                if (!hasOverride && !hasShader && !HasBuiltInColorPass(layer))
                {
                    var telemetry = telemetryProbe != null
                        ? telemetryProbe.Sample(tick, fence.IsSettled)
                        : Frames.CreateTelemetry(tick, fence.IsSettled);
                    return DogFrameOutput.Error(
                        telemetry,
                        "unsupported",
                        $"CaptureLayer.{layer} requires {ExplicitPassRequirement(layer)} registered with SetLayerShader or SetLayerRenderOverride");
                }
            }
            if (request.WarmupFrames > 0) Frames.Cut(camera, tick);

            var filesJson = DogJsonValue.Object();
            var layersJson = DogJsonValue.Array();
            telemetryProbe?.BeginFrame();

            for (var i = 0; i < request.Layers.Count; i++)
            {
                var layer = request.Layers[i];
                var layerName = CaptureLayers.ToWireName(layer);
                layersJson.Add(DogJsonValue.FromString(layerName));
                var fileName = $"{layerName}.png";
                var filePath = Path.Combine(outDir, fileName);
                var tex = CaptureLayerTexture(camera, request, layer);
                try
                {
                    var png = ImageConversion.EncodeToPNG(tex);
                    File.WriteAllBytes(filePath, png);
                }
                finally
                {
                    UnityEngine.Object.Destroy(tex);
                }
                filesJson.Set(layerName, DogJsonValue.FromString(filePath));
            }

            var telemetry = telemetryProbe != null
                ? telemetryProbe.EndFrame(tick, fence.IsSettled)
                : Frames.CreateTelemetry(tick, fence.IsSettled);

            var outWidth = request.Crop.HasValue ? request.Crop.Value.Width : request.Width;
            var outHeight = request.Crop.HasValue ? request.Crop.Value.Height : request.Height;
            var telJson = DogJsonValue.Object()
                .Set("tick", DogJsonValue.FromInt64(telemetry.Tick))
                .Set("draw_calls", DogJsonValue.FromInt64(telemetry.DrawCalls))
                .Set("set_pass_calls", DogJsonValue.FromInt64(telemetry.SetPassCalls))
                .Set("triangles", DogJsonValue.FromInt64(telemetry.Triangles))
                .Set("vram_bytes", DogJsonValue.FromInt64(telemetry.VramBytes))
                .Set("frame_time_ns", DogJsonValue.FromInt64(telemetry.FrameTimeNs))
                .Set("settled", DogJsonValue.FromBool(telemetry.Settled));

            var hiddenJson = DogJsonValue.Array();
            for (var i = 0; i < request.HiddenKeys.Count; i++) hiddenJson.Add(DogJsonValue.FromString(request.HiddenKeys[i]));

            var manifestPath = Path.Combine(outDir, "manifest.json");
            var manifest = DogJsonValue.Object()
                .Set("tick", DogJsonValue.FromInt64(tick))
                .Set("width", DogJsonValue.FromInt64(outWidth))
                .Set("height", DogJsonValue.FromInt64(outHeight))
                .Set("layers", layersJson)
                .Set("files", filesJson)
                .Set("hidden_keys", hiddenJson)
                .Set("settled", DogJsonValue.FromBool(fence.IsSettled))
                .Set("telemetry", telJson);
            File.WriteAllText(manifestPath, manifest.ToJson(), new UTF8Encoding(false));

            return new DogFrameOutput(manifestPath, telemetry);
        }
    }

    [SimShell]
    public abstract class SimShellBridge<TState, TCommand, TData> : MonoBehaviour
    {
        private sealed class PendingLine
        {
            public readonly string Line;
            public readonly ManualResetEventSlim Completed = new ManualResetEventSlim(false);
            public string Reply = string.Empty;
            public bool ShouldClose;

            public PendingLine(string line)
            {
                Line = line;
            }
        }

        private sealed class QueuedHandler : IDogBridgeHandler
        {
            private readonly SimShellBridge<TState, TCommand, TData> owner;

            public QueuedHandler(SimShellBridge<TState, TCommand, TData> owner)
            {
                this.owner = owner;
            }

            public string HandleLine(string line, out bool shouldClose)
            {
                if (!owner.accepting)
                {
                    shouldClose = true;
                    return DogJsonValue.Object()
                        .Set("ok", DogJsonValue.False)
                        .Set("error", DogJsonValue.Object()
                            .Set("kind", DogJsonValue.FromString("crash"))
                            .Set("message", DogJsonValue.FromString("bridge is shutting down")))
                        .ToJson();
                }

                var pending = new PendingLine(line);
                owner.pendingQueue.Enqueue(pending);
                pending.Completed.Wait();
                shouldClose = pending.ShouldClose;
                return pending.Reply;
            }
        }

        [SerializeField] private int listenPort = 0;
        [SerializeField] private Camera? captureCamera = null;

        private readonly ConcurrentQueue<PendingLine> pendingQueue = new ConcurrentQueue<PendingLine>();
        private readonly CaptureFence fence = new CaptureFence();
        private UnityCaptureProbe captureProbe = null!;
        private UnityTelemetryProbe? telemetryProbe;
        private UnityCaptureRig captureRig = new UnityCaptureRig();
        private DogBridgeSession<TState, TCommand, TData>? session;
        private DogTcpServer? tcpServer;
        private volatile bool accepting;

        public int Port => tcpServer != null ? tcpServer.Port : 0;
        public Camera? CaptureCamera { get => captureCamera; set => captureCamera = value; }
        public CaptureFence CaptureFence => fence;
        public UnityCaptureProbe CaptureProbe => captureProbe;
        public UnityTelemetryProbe? TelemetryProbe => telemetryProbe;
        public UnityCaptureRig CaptureRig => captureRig;
        public DogBridgeSession<TState, TCommand, TData>? Session => session;

        protected abstract DogGameBridgeAdapter<TState, TCommand, TData> CreateAdapter(
            CaptureFence captureFence,
            Func<CaptureRequest, string, int, TState, CaptureFence, DogFrameOutput> renderFrame);

        protected virtual int PollPendingAssets() => 0;

        protected virtual void OnStateChanged(TState state) { }

        public void StartBridge(int port = 0)
        {
            if (tcpServer != null) return;
            EnsureInitialized();
            accepting = true;
            tcpServer = new DogTcpServer(() => new QueuedHandler(this), port);
            tcpServer.Start();
        }

        public void StopBridge()
        {
            accepting = false;
            DrainAsShutdown();
            if (tcpServer != null)
            {
                tcpServer.Dispose();
                tcpServer = null;
            }
            DrainAsShutdown();
        }

        public void ProcessPendingRequests()
        {
            EnsureInitialized();
            captureProbe.Poll(PollPendingAssets(), stepWarmup: true);
            while (pendingQueue.TryDequeue(out var item))
            {
                try
                {
                    item.Reply = session!.HandleLine(item.Line, out item.ShouldClose);
                    if (session.IsLive) OnStateChanged(session.State);
                }
                catch (Exception ex)
                {
                    item.Reply = DogJsonValue.Object()
                        .Set("ok", DogJsonValue.False)
                        .Set("error", DogJsonValue.Object()
                            .Set("kind", DogJsonValue.FromString("crash"))
                            .Set("message", DogJsonValue.FromString(ex.Message)))
                        .ToJson();
                    item.ShouldClose = false;
                }
                finally
                {
                    item.Completed.Set();
                }
            }
        }

        protected virtual void Awake()
        {
            EnsureInitialized();
            StartBridge(listenPort);
        }

        protected virtual void Update()
        {
            ProcessPendingRequests();
        }

        protected virtual void OnDestroy()
        {
            StopBridge();
            telemetryProbe?.Dispose();
            telemetryProbe = null;
        }

        private void EnsureInitialized()
        {
            if (session != null) return;
            captureProbe = new UnityCaptureProbe(fence);
            telemetryProbe = new UnityTelemetryProbe();
            var adapter = CreateAdapter(fence, DefaultUnityRenderFrame);
            adapter.FrameAvailable = () => captureCamera != null;
            session = new DogBridgeSession<TState, TCommand, TData>(adapter);
        }

        private DogFrameOutput DefaultUnityRenderFrame(
            CaptureRequest req,
            string outDir,
            int tick,
            TState currentState,
            CaptureFence activeFence)
        {
            if (captureCamera != null)
            {
                return captureRig.CaptureToDirectory(captureCamera, req, outDir, tick, activeFence, telemetryProbe);
            }
            var telemetry = telemetryProbe != null
                ? telemetryProbe.Sample(tick, activeFence.IsSettled)
                : Frames.CreateTelemetry(tick, activeFence.IsSettled);
            return DogFrameOutput.Error(telemetry, "unsupported", "Unity frame capture requires CaptureCamera to render real pixels");
        }

        private void DrainAsShutdown()
        {
            while (pendingQueue.TryDequeue(out var item))
            {
                item.ShouldClose = true;
                item.Reply = DogJsonValue.Object()
                    .Set("ok", DogJsonValue.False)
                    .Set("error", DogJsonValue.Object()
                        .Set("kind", DogJsonValue.FromString("crash"))
                        .Set("message", DogJsonValue.FromString("bridge stopped")))
                    .ToJson();
                item.Completed.Set();
            }
        }
    }
}
