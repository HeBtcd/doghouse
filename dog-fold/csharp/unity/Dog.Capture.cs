#nullable enable
using System;
using System.Collections.Generic;

namespace Dog.Sim
{
    public enum CaptureLayer
    {
        Color = 0,
        Ui = 1,
        Gameplay = 2,
        Albedo = 3,
        Normal = 4,
        Roughness = 5,
        Depth = 6,
        Linear = 7,
        Overdraw = 8,
        Collider = 9,
        Id = 10,
        Emission = 11
    }

    public static class CaptureLayers
    {
        public static string ToWireName(CaptureLayer layer)
        {
            switch (layer)
            {
                case CaptureLayer.Color: return "color";
                case CaptureLayer.Ui: return "ui";
                case CaptureLayer.Gameplay: return "gameplay";
                case CaptureLayer.Albedo: return "albedo";
                case CaptureLayer.Normal: return "normal";
                case CaptureLayer.Roughness: return "roughness";
                case CaptureLayer.Depth: return "depth";
                case CaptureLayer.Linear: return "linear";
                case CaptureLayer.Overdraw: return "overdraw";
                case CaptureLayer.Collider: return "collider";
                case CaptureLayer.Id: return "id";
                case CaptureLayer.Emission: return "emission";
                default: throw new ArgumentOutOfRangeException(nameof(layer), layer, "Unknown capture layer");
            }
        }

        public static bool TryParse(string? value, out CaptureLayer layer)
        {
            switch (value)
            {
                case "color": layer = CaptureLayer.Color; return true;
                case "ui": layer = CaptureLayer.Ui; return true;
                case "gameplay": layer = CaptureLayer.Gameplay; return true;
                case "albedo": layer = CaptureLayer.Albedo; return true;
                case "normal": layer = CaptureLayer.Normal; return true;
                case "roughness": layer = CaptureLayer.Roughness; return true;
                case "depth": layer = CaptureLayer.Depth; return true;
                case "linear": layer = CaptureLayer.Linear; return true;
                case "overdraw": layer = CaptureLayer.Overdraw; return true;
                case "collider": layer = CaptureLayer.Collider; return true;
                case "id": layer = CaptureLayer.Id; return true;
                case "emission": layer = CaptureLayer.Emission; return true;
                default:
                    layer = CaptureLayer.Color;
                    return false;
            }
        }
    }

    [Flags]
    public enum CaptureBlockerFlags
    {
        None = 0,
        PendingAssets = 1 << 0,
        PendingMips = 1 << 1,
        PendingShaders = 1 << 2,
        TemporalWarmup = 1 << 3
    }

    public readonly struct CaptureReadiness : IEquatable<CaptureReadiness>
    {
        public CaptureReadiness(
            int pendingAssets,
            int pendingMips,
            int pendingShaders,
            int temporalWarmupRemaining)
        {
            if (pendingAssets < 0) throw new ArgumentOutOfRangeException(nameof(pendingAssets));
            if (pendingMips < 0) throw new ArgumentOutOfRangeException(nameof(pendingMips));
            if (pendingShaders < 0) throw new ArgumentOutOfRangeException(nameof(pendingShaders));
            if (temporalWarmupRemaining < 0) throw new ArgumentOutOfRangeException(nameof(temporalWarmupRemaining));

            PendingAssets = pendingAssets;
            PendingMips = pendingMips;
            PendingShaders = pendingShaders;
            TemporalWarmupRemaining = temporalWarmupRemaining;

            var flags = CaptureBlockerFlags.None;
            if (pendingAssets > 0) flags |= CaptureBlockerFlags.PendingAssets;
            if (pendingMips > 0) flags |= CaptureBlockerFlags.PendingMips;
            if (pendingShaders > 0) flags |= CaptureBlockerFlags.PendingShaders;
            if (temporalWarmupRemaining > 0) flags |= CaptureBlockerFlags.TemporalWarmup;
            BlockingFlags = flags;
        }

        public int PendingAssets { get; }
        public int PendingMips { get; }
        public int PendingShaders { get; }
        public int TemporalWarmupRemaining { get; }
        public CaptureBlockerFlags BlockingFlags { get; }
        public bool IsSettled => BlockingFlags == CaptureBlockerFlags.None;

        public bool Equals(CaptureReadiness other) =>
            PendingAssets == other.PendingAssets &&
            PendingMips == other.PendingMips &&
            PendingShaders == other.PendingShaders &&
            TemporalWarmupRemaining == other.TemporalWarmupRemaining;

        public override bool Equals(object? obj) => obj is CaptureReadiness other && Equals(other);

        public override int GetHashCode() =>
            HashCode.Combine(PendingAssets, PendingMips, PendingShaders, TemporalWarmupRemaining);
    }

    public sealed class CaptureFence
    {
        private int pendingAssets;
        private int pendingMips;
        private int pendingShaders;
        private int temporalWarmupRemaining;

        public int PendingAssets
        {
            get => pendingAssets;
            set
            {
                if (value < 0) throw new ArgumentOutOfRangeException(nameof(value));
                pendingAssets = value;
            }
        }

        public int PendingMips
        {
            get => pendingMips;
            set
            {
                if (value < 0) throw new ArgumentOutOfRangeException(nameof(value));
                pendingMips = value;
            }
        }

        public int PendingShaders
        {
            get => pendingShaders;
            set
            {
                if (value < 0) throw new ArgumentOutOfRangeException(nameof(value));
                pendingShaders = value;
            }
        }

        public int TemporalWarmupRemaining
        {
            get => temporalWarmupRemaining;
            set
            {
                if (value < 0) throw new ArgumentOutOfRangeException(nameof(value));
                temporalWarmupRemaining = value;
            }
        }

        public CaptureReadiness Readiness =>
            new CaptureReadiness(pendingAssets, pendingMips, pendingShaders, temporalWarmupRemaining);

        public bool IsSettled =>
            pendingAssets == 0 &&
            pendingMips == 0 &&
            pendingShaders == 0 &&
            temporalWarmupRemaining == 0;

        public void UpdatePending(int assets, int mips, int shaders)
        {
            PendingAssets = assets;
            PendingMips = mips;
            PendingShaders = shaders;
        }

        public void SyncFromReconciler<TKey, TAsset, THandle, TInstance>(
            Reconciler<TKey, TAsset, THandle, TInstance> reconciler)
            where TKey : notnull
            where TAsset : notnull
            where THandle : notnull
        {
            if (reconciler == null) throw new ArgumentNullException(nameof(reconciler));
            PendingAssets = reconciler.PendingLoads;
        }

        public void BeginWarmup(int frames)
        {
            if (frames < 0) throw new ArgumentOutOfRangeException(nameof(frames));
            temporalWarmupRemaining = frames;
        }

        public void StepWarmup(int frames = 1)
        {
            if (frames < 0) throw new ArgumentOutOfRangeException(nameof(frames));
            temporalWarmupRemaining = Math.Max(0, temporalWarmupRemaining - frames);
        }

        public void Reset()
        {
            pendingAssets = 0;
            pendingMips = 0;
            pendingShaders = 0;
            temporalWarmupRemaining = 0;
        }
    }

    public readonly struct CropRect : IEquatable<CropRect>
    {
        public CropRect(int x, int y, int width, int height)
        {
            if (x < 0) throw new ArgumentOutOfRangeException(nameof(x));
            if (y < 0) throw new ArgumentOutOfRangeException(nameof(y));
            if (width <= 0) throw new ArgumentOutOfRangeException(nameof(width));
            if (height <= 0) throw new ArgumentOutOfRangeException(nameof(height));
            X = x;
            Y = y;
            Width = width;
            Height = height;
        }

        public int X { get; }
        public int Y { get; }
        public int Width { get; }
        public int Height { get; }

        public bool FitsIn(int imageWidth, int imageHeight) =>
            imageWidth > 0 &&
            imageHeight > 0 &&
            X >= 0 &&
            Y >= 0 &&
            Width > 0 &&
            Height > 0 &&
            (long)X + Width <= imageWidth &&
            (long)Y + Height <= imageHeight;

        public byte[] CropRgba(ReadOnlySpan<byte> sourceRgba, int imageWidth, int imageHeight)
        {
            var output = new byte[checked(Width * Height * 4)];
            CropRgba(sourceRgba, imageWidth, imageHeight, output);
            return output;
        }

        public int CropRgba(ReadOnlySpan<byte> sourceRgba, int imageWidth, int imageHeight, Span<byte> destinationRgba)
        {
            if (imageWidth <= 0) throw new ArgumentOutOfRangeException(nameof(imageWidth));
            if (imageHeight <= 0) throw new ArgumentOutOfRangeException(nameof(imageHeight));
            var expectedSourceBytes = checked(imageWidth * imageHeight * 4);
            if (sourceRgba.Length != expectedSourceBytes)
            {
                throw new ArgumentException($"Expected {expectedSourceBytes} RGBA bytes, got {sourceRgba.Length}", nameof(sourceRgba));
            }
            if (!FitsIn(imageWidth, imageHeight))
            {
                throw new ArgumentOutOfRangeException(nameof(imageWidth), $"CropRect ({X},{Y},{Width},{Height}) exceeds image ({imageWidth},{imageHeight})");
            }
            var requiredOutBytes = checked(Width * Height * 4);
            if (destinationRgba.Length < requiredOutBytes)
            {
                throw new ArgumentException("Destination span is too small", nameof(destinationRgba));
            }
            var rowBytes = Width * 4;
            var srcStride = imageWidth * 4;
            for (var row = 0; row < Height; row++)
            {
                var srcOffset = (Y + row) * srcStride + X * 4;
                var dstOffset = row * rowBytes;
                sourceRgba.Slice(srcOffset, rowBytes).CopyTo(destinationRgba.Slice(dstOffset, rowBytes));
            }
            return requiredOutBytes;
        }

        public RgbaImage Crop(in RgbaImage image) =>
            new RgbaImage(Width, Height, CropRgba(image.Pixels, image.Width, image.Height));

        public bool Equals(CropRect other) =>
            X == other.X && Y == other.Y && Width == other.Width && Height == other.Height;

        public override bool Equals(object? obj) => obj is CropRect other && Equals(other);
        public override int GetHashCode() => HashCode.Combine(X, Y, Width, Height);
    }

    public readonly struct RgbaImage
    {
        public RgbaImage(int width, int height, byte[] pixels)
        {
            if (width <= 0) throw new ArgumentOutOfRangeException(nameof(width));
            if (height <= 0) throw new ArgumentOutOfRangeException(nameof(height));
            if (pixels == null) throw new ArgumentNullException(nameof(pixels));
            var expected = checked(width * height * 4);
            if (pixels.Length != expected)
            {
                throw new ArgumentException($"Expected {expected} RGBA bytes, got {pixels.Length}", nameof(pixels));
            }
            Width = width;
            Height = height;
            Pixels = pixels;
        }

        public int Width { get; }
        public int Height { get; }
        public byte[] Pixels { get; }
    }

    public sealed class CaptureRequest
    {
        private readonly CaptureLayer[] layers;
        private readonly string[] hiddenKeys;

        public CaptureRequest(
            IReadOnlyList<CaptureLayer>? layers = null,
            int width = 640,
            int height = 360,
            int warmupFrames = 0,
            IReadOnlyList<string>? hiddenKeys = null,
            CropRect? crop = null,
            bool requireSettled = false)
        {
            if (width <= 0) throw new ArgumentOutOfRangeException(nameof(width));
            if (height <= 0) throw new ArgumentOutOfRangeException(nameof(height));
            if (warmupFrames < 0) throw new ArgumentOutOfRangeException(nameof(warmupFrames));
            if (crop.HasValue && !crop.Value.FitsIn(width, height))
            {
                throw new ArgumentOutOfRangeException(nameof(crop), "CropRect exceeds CaptureRequest dimensions");
            }

            if (layers == null || layers.Count == 0)
            {
                this.layers = new[] { CaptureLayer.Color };
            }
            else
            {
                this.layers = new CaptureLayer[layers.Count];
                for (var i = 0; i < layers.Count; i++) this.layers[i] = layers[i];
            }

            if (hiddenKeys == null || hiddenKeys.Count == 0)
            {
                this.hiddenKeys = Array.Empty<string>();
            }
            else
            {
                this.hiddenKeys = new string[hiddenKeys.Count];
                for (var i = 0; i < hiddenKeys.Count; i++)
                {
                    this.hiddenKeys[i] = hiddenKeys[i] ?? throw new ArgumentNullException(nameof(hiddenKeys));
                }
            }

            Width = width;
            Height = height;
            WarmupFrames = warmupFrames;
            Crop = crop;
            RequireSettled = requireSettled;
        }

        public IReadOnlyList<CaptureLayer> Layers => layers;
        public int Width { get; }
        public int Height { get; }
        public int WarmupFrames { get; }
        public IReadOnlyList<string> HiddenKeys => hiddenKeys;
        public CropRect? Crop { get; }
        public bool RequireSettled { get; }
    }

    public readonly struct FrameTelemetry : IEquatable<FrameTelemetry>
    {
        public FrameTelemetry(
            int tick,
            int drawCalls,
            int setPassCalls,
            long triangles,
            long vramBytes,
            long frameTimeNs,
            bool settled)
        {
            if (tick < 0) throw new ArgumentOutOfRangeException(nameof(tick));
            if (drawCalls < 0) throw new ArgumentOutOfRangeException(nameof(drawCalls));
            if (setPassCalls < 0) throw new ArgumentOutOfRangeException(nameof(setPassCalls));
            if (triangles < 0) throw new ArgumentOutOfRangeException(nameof(triangles));
            if (vramBytes < 0) throw new ArgumentOutOfRangeException(nameof(vramBytes));
            if (frameTimeNs < 0) throw new ArgumentOutOfRangeException(nameof(frameTimeNs));
            Tick = tick;
            DrawCalls = drawCalls;
            SetPassCalls = setPassCalls;
            Triangles = triangles;
            VramBytes = vramBytes;
            FrameTimeNs = frameTimeNs;
            Settled = settled;
        }

        public int Tick { get; }
        public int DrawCalls { get; }
        public int SetPassCalls { get; }
        public long Triangles { get; }
        public long VramBytes { get; }
        public long FrameTimeNs { get; }
        public bool Settled { get; }

        public bool Equals(FrameTelemetry other) =>
            Tick == other.Tick &&
            DrawCalls == other.DrawCalls &&
            SetPassCalls == other.SetPassCalls &&
            Triangles == other.Triangles &&
            VramBytes == other.VramBytes &&
            FrameTimeNs == other.FrameTimeNs &&
            Settled == other.Settled;

        public override bool Equals(object? obj) => obj is FrameTelemetry other && Equals(other);

        public override int GetHashCode() =>
            HashCode.Combine(Tick, DrawCalls, SetPassCalls, Triangles, VramBytes, FrameTimeNs, Settled);
    }
}
