#nullable enable
using System;
using System.Buffers;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Dog.Sim;

namespace Dogpark.Bridge
{
    internal sealed class DogparkSession
    {
        private static readonly string[] Caps = { "seek", "snapshot", "state", "assert", "cell", "cost", "data" };
        private static readonly string[] Assertions =
        {
            "state.valid",
            "dynamics.camera_finite",
            "arena.channel_uninterrupted",
            "arena.barrier_unblocked",
            "sim.synctest_ok",
            "goal.crossed_door",
        };
        private static readonly string[] Goals = { "goal.crossed_door" };

        private readonly ArenaSim sim = new();
        private readonly List<Checkpoint> checkpoints = new();
        private readonly List<string> hashAt = new();

        private Log<ArenaCommand> log = Log<ArenaCommand>.Empty;
        private ArenaData data = ArenaData.Default;
        private ArenaState current;
        private ArenaCameraLayer? cameraLayer;
        private CameraMemory cameraMemory;
        private uint seed;
        private int checkpointEvery = 64;
        private bool live;
        private JsonElement? rawData;

        private readonly struct Checkpoint
        {
            public Checkpoint(int tick, ArenaState state)
            {
                Tick = tick;
                State = state;
            }

            public int Tick { get; }
            public ArenaState State { get; }
        }

        public string HandleLine(string line, out bool shouldExit)
        {
            shouldExit = false;
            JsonDocument doc;
            try
            {
                doc = JsonDocument.Parse(line);
            }
            catch (JsonException ex)
            {
                return WriteError("usage", $"line is not JSON: {ex.Message}");
            }

            using (doc)
            {
                var root = doc.RootElement;
                if (root.ValueKind != JsonValueKind.Object)
                {
                    return WriteError("usage", "request must be an object");
                }
                if (!root.TryGetProperty("op", out var opEl) || opEl.ValueKind != JsonValueKind.String)
                {
                    return WriteError("usage", "missing string op");
                }
                var op = opEl.GetString()!;

                return op switch
                {
                    "hello" => HandleHello(),
                    "reset" => HandleReset(root),
                    "step" => HandleStep(root),
                    "run" => HandleRun(root),
                    "seek" => HandleSeek(root),
                    "snapshot" => HandleSnapshot(),
                    "restore" => HandleRestore(root),
                    "state" => HandleState(),
                    "assert" => HandleAssert(root),
                    "bye" => HandleBye(out shouldExit),
                    "slice" or "frame" or "reload" => WriteError("unsupported", $"op '{op}' is not supported by dogpark bridge"),
                    _ => WriteError("usage", $"unknown op \"{op}\""),
                };
            }
        }

        private static string HandleHello()
        {
            return WriteJson(w =>
            {
                w.WriteStartObject();
                w.WriteBoolean("ok", true);
                w.WriteString("protocol", "dog.game");
                w.WriteStartObject("game");
                w.WriteString("id", "dogpark-arena");
                w.WriteString("version", "1");
                w.WriteEndObject();

                w.WriteStartArray("caps");
                foreach (var c in Caps) w.WriteStringValue(c);
                w.WriteEndArray();

                w.WriteNumber("steps_per_second", 10);

                w.WriteStartArray("actions");
                WriteAction(w, "move", "e");
                WriteAction(w, "move", "w");
                WriteAction(w, "toggle_door");
                WriteAction(w, "buffer_attack");
                WriteAction(w, "trigger_aura");
                WriteAction(w, "start_channel");
                WriteAction(w, "interrupt_channel");
                WriteAction(w, "swap_skin", arg: 1);
                w.WriteEndArray();

                w.WriteStartArray("assertions");
                foreach (var a in Assertions) w.WriteStringValue(a);
                w.WriteEndArray();

                w.WriteStartArray("goals");
                foreach (var g in Goals) w.WriteStringValue(g);
                w.WriteEndArray();

                w.WriteEndObject();
            });
        }

        private string HandleReset(JsonElement root)
        {
            if (!root.TryGetProperty("seed", out var seedEl) || !seedEl.TryGetInt64(out var seedVal) || seedVal < 0 || seedVal > uint.MaxValue)
            {
                return WriteError("usage", "seed must be an integer in 0..4294967295");
            }

            var every = 64;
            if (root.TryGetProperty("checkpoint_every", out var cpEl))
            {
                if (!cpEl.TryGetInt32(out every) || every < 1)
                {
                    return WriteError("usage", "checkpoint_every must be an integer >= 1");
                }
            }

            ArenaData nextData;
            JsonElement? nextRawData = null;
            if (root.TryGetProperty("data", out var dataEl) && dataEl.ValueKind != JsonValueKind.Undefined && dataEl.ValueKind != JsonValueKind.Null)
            {
                if (!TryLoadArenaData(dataEl, out nextData, out nextRawData, out var err))
                {
                    return WriteError("usage", err);
                }
            }
            else
            {
                nextData = ArenaData.Default;
            }

            seed = (uint)seedVal;
            checkpointEvery = every;
            data = nextData;
            rawData = nextRawData;
            log = Log<ArenaCommand>.Empty;
            current = sim.Init(in data);
            ResetProjectionLayer();

            hashAt.Clear();
            hashAt.Add(ComputeHash(in current));
            checkpoints.Clear();
            checkpoints.Add(new Checkpoint(0, current));
            live = true;

            return WriteTickReply(log.Count, hashAt[0], CellOf(in current));
        }

        private string HandleStep(JsonElement root)
        {
            if (!live) return WriteError("usage", "reset first");
            if (!root.TryGetProperty("commands", out var cmdsEl) || cmdsEl.ValueKind != JsonValueKind.Array)
            {
                return WriteError("usage", "step needs commands array");
            }
            if (!TryParseBatch(cmdsEl, out var cmds, out var parseErr))
            {
                return WriteError("usage", parseErr);
            }

            try
            {
                StepInternal(cmds, out var simNs, out var projNs, out var totalNs);
                return WriteTickReply(log.Count, hashAt[log.Count], CellOf(in current), (simNs, projNs, totalNs));
            }
            catch (Exception ex)
            {
                return WriteError("crash", ex.Message, log.Count);
            }
        }

        private string HandleRun(JsonElement root)
        {
            if (!live) return WriteError("usage", "reset first");
            if (!root.TryGetProperty("ticks", out var ticksEl) || ticksEl.ValueKind != JsonValueKind.Array)
            {
                return WriteError("usage", "run needs ticks array");
            }

            var batches = new List<ArenaCommand[]>(ticksEl.GetArrayLength());
            foreach (var item in ticksEl.EnumerateArray())
            {
                if (!TryParseBatch(item, out var cmds, out var parseErr))
                {
                    return WriteError("usage", parseErr);
                }
                batches.Add(cmds);
            }

            var hashes = new List<string>(batches.Count);
            var cells = new List<string>(batches.Count);
            var costs = new List<(long simNs, long projNs, long totalNs)>(batches.Count);

            try
            {
                foreach (var cmds in batches)
                {
                    StepInternal(cmds, out var simNs, out var projNs, out var totalNs);
                    hashes.Add(hashAt[log.Count]);
                    cells.Add(CellOf(in current));
                    costs.Add((simNs, projNs, totalNs));
                }
            }
            catch (Exception ex)
            {
                return WriteError("crash", ex.Message, log.Count);
            }

            return WriteJson(w =>
            {
                w.WriteStartObject();
                w.WriteBoolean("ok", true);
                w.WriteNumber("tick", log.Count);
                w.WriteStartArray("hashes");
                foreach (var h in hashes) w.WriteStringValue(h);
                w.WriteEndArray();
                w.WriteStartArray("cells");
                foreach (var c in cells) w.WriteStringValue(c);
                w.WriteEndArray();
                w.WriteStartArray("costs");
                foreach (var cost in costs)
                {
                    WriteCostObject(w, cost.simNs, cost.projNs, cost.totalNs);
                }
                w.WriteEndArray();
                w.WriteEndObject();
            });
        }

        private string HandleSeek(JsonElement root)
        {
            if (!live) return WriteError("usage", "reset first");
            if (!root.TryGetProperty("tick", out var tickEl) || !tickEl.TryGetInt32(out var targetTick) || targetTick < 0 || targetTick > log.Count)
            {
                return WriteError("usage", $"tick must be an integer in 0..{log.Count}");
            }

            log = log.Prefix(targetTick);

            var cpIndex = checkpoints.Count - 1;
            while (cpIndex > 0 && checkpoints[cpIndex].Tick > targetTick)
            {
                cpIndex--;
            }
            var baseCp = checkpoints[cpIndex];
            if (cpIndex + 1 < checkpoints.Count)
            {
                checkpoints.RemoveRange(cpIndex + 1, checkpoints.Count - (cpIndex + 1));
            }
            if (baseCp.Tick + 1 < hashAt.Count)
            {
                hashAt.RemoveRange(baseCp.Tick + 1, hashAt.Count - (baseCp.Tick + 1));
            }

            var state = baseCp.State;
            for (var t = baseCp.Tick; t < targetTick; t++)
            {
                sim.Step(ref state, log[t] as IReadOnlyList<ArenaCommand> is { } list ? CopyToSpanArray(list) : Array.Empty<ArenaCommand>(), in data);
                var digest = ComputeHash(in state);
                hashAt.Add(digest);
                if ((t + 1) % checkpointEvery == 0 && (t + 1) != baseCp.Tick)
                {
                    checkpoints.Add(new Checkpoint(t + 1, state));
                }
            }

            current = state;
            ResetProjectionLayer();
            if (cameraLayer != null)
            {
                cameraMemory = cameraLayer.Step(cameraMemory, current);
            }
            return WriteTickReply(log.Count, hashAt[log.Count], CellOf(in current));
        }

        private string HandleSnapshot()
        {
            if (!live) return WriteError("usage", "reset first");
            var stateBytes = FlatSnapshot.Write(in current);
            var stateB64 = Convert.ToBase64String(stateBytes);

            return WriteJson(w =>
            {
                w.WriteStartObject();
                w.WriteBoolean("ok", true);
                w.WriteNumber("tick", log.Count);
                w.WriteString("hash", hashAt[log.Count]);

                w.WriteStartObject("snapshot");
                w.WriteNumber("seed", seed);
                w.WriteNumber("checkpoint_every", checkpointEvery);
                w.WriteString("state_b64", stateB64);
                if (rawData.HasValue)
                {
                    w.WritePropertyName("data");
                    rawData.Value.WriteTo(w);
                }
                w.WriteStartArray("hashAt");
                foreach (var h in hashAt) w.WriteStringValue(h);
                w.WriteEndArray();
                w.WriteStartArray("log");
                for (var t = 0; t < log.Count; t++)
                {
                    w.WriteStartArray();
                    foreach (var cmd in log[t]) WriteCommand(w, cmd);
                    w.WriteEndArray();
                }
                w.WriteEndArray();
                w.WriteEndObject();

                w.WriteEndObject();
            });
        }

        private string HandleRestore(JsonElement root)
        {
            if (!live) return WriteError("usage", "reset first");
            if (!root.TryGetProperty("snapshot", out var snapEl) || snapEl.ValueKind != JsonValueKind.Object)
            {
                return WriteError("usage", "snapshot is not one this host made");
            }
            if (!snapEl.TryGetProperty("seed", out var seedEl) || !seedEl.TryGetInt64(out var seedVal) ||
                !snapEl.TryGetProperty("state_b64", out var b64El) || b64El.ValueKind != JsonValueKind.String ||
                !snapEl.TryGetProperty("log", out var logEl) || logEl.ValueKind != JsonValueKind.Array ||
                !snapEl.TryGetProperty("hashAt", out var hashAtEl) || hashAtEl.ValueKind != JsonValueKind.Array)
            {
                return WriteError("usage", "snapshot is not one this host made");
            }

            ArenaState restoredState;
            try
            {
                var bytes = Convert.FromBase64String(b64El.GetString()!);
                restoredState = FlatSnapshot.Read<ArenaState>(bytes);
            }
            catch (Exception ex)
            {
                return WriteError("usage", $"invalid snapshot bytes: {ex.Message}");
            }

            var nextData = ArenaData.Default;
            JsonElement? nextRawData = null;
            if (snapEl.TryGetProperty("data", out var dataEl) && dataEl.ValueKind != JsonValueKind.Null && dataEl.ValueKind != JsonValueKind.Undefined)
            {
                if (!TryLoadArenaData(dataEl, out nextData, out nextRawData, out var err))
                {
                    return WriteError("usage", err);
                }
            }

            var nextLog = Log<ArenaCommand>.Empty;
            foreach (var tickEl in logEl.EnumerateArray())
            {
                if (!TryParseBatch(tickEl, out var cmds, out var parseErr))
                {
                    return WriteError("usage", parseErr);
                }
                nextLog = nextLog.AppendSpan(cmds);
            }

            var nextHashes = new List<string>(hashAtEl.GetArrayLength());
            foreach (var hEl in hashAtEl.EnumerateArray())
            {
                if (hEl.ValueKind != JsonValueKind.String) return WriteError("usage", "invalid hashAt entry");
                nextHashes.Add(hEl.GetString()!);
            }

            if (nextHashes.Count != nextLog.Count + 1 || ComputeHash(in restoredState) != nextHashes[nextLog.Count])
            {
                return WriteError("usage", "snapshot hash mismatch");
            }

            seed = (uint)seedVal;
            if (snapEl.TryGetProperty("checkpoint_every", out var cpEl) && cpEl.TryGetInt32(out var every) && every >= 1)
            {
                checkpointEvery = every;
            }
            data = nextData;
            rawData = nextRawData;
            log = nextLog;
            current = restoredState;
            hashAt.Clear();
            hashAt.AddRange(nextHashes);
            checkpoints.Clear();
            checkpoints.Add(new Checkpoint(0, sim.Init(in data)));
            if (log.Count > 0)
            {
                checkpoints.Add(new Checkpoint(log.Count, current));
            }
            ResetProjectionLayer();
            if (cameraLayer != null)
            {
                cameraMemory = cameraLayer.Step(cameraMemory, current);
            }

            return WriteTickReply(log.Count, hashAt[log.Count], CellOf(in current));
        }

        private string HandleState()
        {
            if (!live) return WriteError("usage", "reset first");
            return WriteJson(w =>
            {
                w.WriteStartObject();
                w.WriteBoolean("ok", true);
                w.WriteNumber("tick", log.Count);
                w.WriteStartObject("state");
                w.WriteNumber("tick", current.Tick);
                w.WriteNumber("heroX", current.HeroX);
                w.WriteNumber("heroZ", current.HeroZ);
                w.WriteNumber("heroVelX", current.HeroVelX);
                w.WriteNumber("heroVelZ", current.HeroVelZ);
                w.WriteNumber("doorOpen", current.DoorOpen);
                w.WriteNumber("doorBlockedCount", current.DoorBlockedCount);
                w.WriteNumber("heroHp", current.HeroHp);
                w.WriteNumber("dummyHp", current.DummyHp);
                w.WriteNumber("totalDamageDealt", current.TotalDamageDealt);
                w.WriteNumber("comboHits", current.ComboHits);
                w.WriteString("phase", current.Phase.ToString());
                w.WriteNumber("phaseElapsed", current.PhaseElapsed);
                w.WriteNumber("cooldownRemaining", current.CooldownRemaining);
                w.WriteNumber("auraActive", current.AuraActive);
                w.WriteNumber("auraRemaining", current.AuraRemaining);
                w.WriteNumber("channelActive", current.ChannelActive);
                w.WriteNumber("channelRemaining", current.ChannelRemaining);
                w.WriteNumber("pulseCount", current.PulseCount);
                w.WriteNumber("transitionCount", current.TransitionCount);
                w.WriteNumber("completedCount", current.CompletedCount);
                w.WriteNumber("interruptedCount", current.InterruptedCount);
                w.WriteNumber("barrierBlockedCount", current.BarrierBlockedCount);
                w.WriteNumber("cameraX", current.CameraX);
                w.WriteNumber("cameraVelX", current.CameraVelX);
                w.WriteNumber("cameraTargetX", current.CameraTargetX);
                w.WriteNumber("cameraSettled", current.CameraSettled);
                w.WriteNumber("skinTier", current.SkinTier);
                w.WriteNumber("checksum", current.Checksum);
                w.WriteEndObject();
                w.WriteEndObject();
            });
        }

        private string HandleAssert(JsonElement root)
        {
            if (!live) return WriteError("usage", "reset first");
            if (!root.TryGetProperty("ids", out var idsEl) || idsEl.ValueKind != JsonValueKind.Array)
            {
                return WriteError("usage", "assert needs ids array");
            }

            var ids = new List<string>();
            foreach (var idEl in idsEl.EnumerateArray())
            {
                if (idEl.ValueKind != JsonValueKind.String) return WriteError("usage", "ids must be strings");
                var id = idEl.GetString()!;
                if (Array.IndexOf(Assertions, id) < 0)
                {
                    return WriteError("usage", $"unknown assertion {id}");
                }
                ids.Add(id);
            }

            return WriteJson(w =>
            {
                w.WriteStartObject();
                w.WriteBoolean("ok", true);
                w.WriteNumber("tick", log.Count);
                w.WriteStartArray("results");
                foreach (var id in ids)
                {
                    WriteAssertResult(w, id);
                }
                w.WriteEndArray();
                w.WriteEndObject();
            });
        }

        private string HandleBye(out bool shouldExit)
        {
            shouldExit = true;
            var tick = log.Count;
            var hash = tick < hashAt.Count ? hashAt[tick] : ComputeHash(in current);
            live = false;
            return WriteJson(w =>
            {
                w.WriteStartObject();
                w.WriteBoolean("ok", true);
                w.WriteNumber("tick", tick);
                w.WriteString("hash", hash);
                w.WriteEndObject();
            });
        }

        private void StepInternal(ArenaCommand[] cmds, out long simNs, out long projNs, out long totalNs)
        {
            var tTotalStart = Stopwatch.GetTimestamp();

            var tSimStart = Stopwatch.GetTimestamp();
            sim.Step(ref current, cmds, in data);
            var tSimEnd = Stopwatch.GetTimestamp();

            var tProjStart = Stopwatch.GetTimestamp();
            if (cameraLayer != null)
            {
                cameraMemory = cameraLayer.Step(cameraMemory, current);
                _ = cameraLayer.Out(cameraMemory);
            }
            _ = ArenaProjection.DesiredForState(in current);
            var tProjEnd = Stopwatch.GetTimestamp();

            log = log.AppendSpan(cmds);
            var digest = ComputeHash(in current);
            hashAt.Add(digest);
            if (log.Count % checkpointEvery == 0)
            {
                checkpoints.Add(new Checkpoint(log.Count, current));
            }

            var tTotalEnd = Stopwatch.GetTimestamp();

            simNs = TicksToNs(tSimEnd - tSimStart);
            projNs = TicksToNs(tProjEnd - tProjStart);
            totalNs = Math.Max(TicksToNs(tTotalEnd - tTotalStart), simNs + projNs);
        }

        private void ResetProjectionLayer()
        {
            cameraLayer = new ArenaCameraLayer(data.CameraFrequency, data.CameraDamping, data.CameraResponse, data.CameraPrecision, data.Dt);
            cameraMemory = cameraLayer.Step(cameraLayer.Init, current);
        }

        private void WriteAssertResult(Utf8JsonWriter w, string id)
        {
            w.WriteStartObject();
            w.WriteString("id", id);
            switch (id)
            {
                case "state.valid":
                {
                    var roundtrip = FlatSnapshot.Read<ArenaState>(FlatSnapshot.Write(in current));
                    bool inBounds = current.HeroX >= data.ArenaMinX && current.HeroX <= data.ArenaMaxX &&
                                    Math.Abs(current.HeroZ) <= data.ArenaHalfZ &&
                                    current.HeroHp >= 0 && current.DummyHp >= 0;
                    bool pass = inBounds && roundtrip.Equals(current);
                    w.WriteBoolean("pass", pass);
                    if (!pass)
                    {
                        w.WriteString("message", "state out of bounds or FlatSnapshot mismatch");
                    }
                    break;
                }
                case "dynamics.camera_finite":
                {
                    bool pass = double.IsFinite(current.CameraX) && double.IsFinite(current.CameraVelX) &&
                                (current.CameraSettled == 0 || current.CameraSettled == 1);
                    w.WriteBoolean("pass", pass);
                    if (!pass)
                    {
                        w.WriteString("message", "camera dynamics state is non-finite");
                    }
                    break;
                }
                case "arena.channel_uninterrupted":
                {
                    bool pass = current.InterruptedCount == 0;
                    w.WriteBoolean("pass", pass);
                    if (!pass)
                    {
                        w.WriteString("message", "channel was interrupted");
                        w.WriteNumber("expected", 0);
                        w.WriteNumber("actual", current.InterruptedCount);
                    }
                    break;
                }
                case "arena.barrier_unblocked":
                {
                    bool pass = current.BarrierBlockedCount == 0;
                    w.WriteBoolean("pass", pass);
                    if (!pass)
                    {
                        w.WriteString("message", "aura pulse collided with active channel barrier");
                        w.WriteNumber("expected", 0);
                        w.WriteNumber("actual", current.BarrierBlockedCount);
                    }
                    break;
                }
                case "sim.synctest_ok":
                {
                    var sync = Run.Synctest(
                        sim,
                        in data,
                        log,
                        s => FlatSnapshot.Write(in s),
                        bytes => FlatSnapshot.Read<ArenaState>(bytes));
                    bool pass = sync.Ok && sync.FirstDivergentTick == -1 && sync.Direct.Equals(current);
                    w.WriteBoolean("pass", pass);
                    if (!pass)
                    {
                        w.WriteString("message", $"Synctest diverged at tick {sync.FirstDivergentTick}");
                        w.WriteNumber("expected", -1);
                        w.WriteNumber("actual", sync.FirstDivergentTick);
                    }
                    break;
                }
                case "goal.crossed_door":
                {
                    bool pass = current.DoorOpen != 0 && current.HeroX >= 6.0;
                    w.WriteBoolean("pass", pass);
                    if (!pass)
                    {
                        w.WriteString("message", "hero has not opened door and reached x >= 6.0");
                        w.WriteNumber("expected", 6.0);
                        w.WriteNumber("actual", current.HeroX);
                    }
                    break;
                }
            }
            w.WriteEndObject();
        }

        private static long TicksToNs(long ticks)
        {
            if (ticks <= 0) return 0;
            return (long)Math.Round(ticks * 1_000_000_000.0 / Stopwatch.Frequency);
        }

        private static ArenaCommand[] CopyToSpanArray(IReadOnlyList<ArenaCommand> list)
        {
            if (list.Count == 0) return Array.Empty<ArenaCommand>();
            var arr = new ArenaCommand[list.Count];
            for (var i = 0; i < arr.Length; i++) arr[i] = list[i];
            return arr;
        }

        private static string CellOf(in ArenaState s)
        {
            return string.Format(
                CultureInfo.InvariantCulture,
                "{0:F1},{1:F1}|d={2}|hit={3}",
                s.HeroX,
                s.HeroZ,
                s.DoorOpen,
                s.ComboHits > 0 ? 1 : 0);
        }

        private static string ComputeHash(in ArenaState s)
        {
            Span<byte> buf = stackalloc byte[224];
            var o = 0;
            WriteI32(buf, ref o, s.Tick);
            WriteF64(buf, ref o, s.HeroX);
            WriteF64(buf, ref o, s.HeroZ);
            WriteF64(buf, ref o, s.HeroVelX);
            WriteF64(buf, ref o, s.HeroVelZ);
            WriteI32(buf, ref o, s.DoorOpen);
            WriteI32(buf, ref o, s.DoorBlockedCount);
            WriteI32(buf, ref o, s.HeroHp);
            WriteI32(buf, ref o, s.DummyHp);
            WriteF64(buf, ref o, s.TotalDamageDealt);
            WriteI32(buf, ref o, s.ComboHits);
            WriteI32(buf, ref o, (int)s.Phase);
            WriteI32(buf, ref o, s.PhaseElapsed);
            WriteI32(buf, ref o, s.CooldownRemaining);
            WriteI32(buf, ref o, s.AuraActive);
            WriteI32(buf, ref o, s.AuraRemaining);
            WriteI32(buf, ref o, s.AuraPeriodCounter);
            WriteI32(buf, ref o, s.ChannelActive);
            WriteI32(buf, ref o, s.ChannelRemaining);
            WriteI32(buf, ref o, s.BufAttackExpire);
            WriteI32(buf, ref o, s.BufChannelExpire);
            WriteI32(buf, ref o, s.PulseCount);
            WriteI32(buf, ref o, s.TransitionCount);
            WriteI32(buf, ref o, s.CompletedCount);
            WriteI32(buf, ref o, s.InterruptedCount);
            WriteI32(buf, ref o, s.BarrierBlockedCount);
            WriteF64(buf, ref o, s.CameraX);
            WriteF64(buf, ref o, s.CameraVelX);
            WriteF64(buf, ref o, s.CameraTargetX);
            WriteI32(buf, ref o, s.CameraSettled);
            WriteI32(buf, ref o, s.SkinTier);
            WriteU32(buf, ref o, s.Checksum);

            Span<byte> digest = stackalloc byte[32];
            SHA256.HashData(buf.Slice(0, o), digest);
            return "sha256:" + Convert.ToHexString(digest).ToLowerInvariant();
        }

        private static void WriteI32(Span<byte> buf, ref int o, int v)
        {
            BinaryPrimitives.WriteInt32LittleEndian(buf.Slice(o, 4), v);
            o += 4;
        }

        private static void WriteU32(Span<byte> buf, ref int o, uint v)
        {
            BinaryPrimitives.WriteUInt32LittleEndian(buf.Slice(o, 4), v);
            o += 4;
        }

        private static void WriteF64(Span<byte> buf, ref int o, double v)
        {
            BinaryPrimitives.WriteDoubleLittleEndian(buf.Slice(o, 8), v);
            o += 8;
        }

        private static bool TryParseBatch(JsonElement arrEl, out ArenaCommand[] cmds, out string error)
        {
            cmds = Array.Empty<ArenaCommand>();
            error = string.Empty;
            if (arrEl.ValueKind != JsonValueKind.Array)
            {
                error = "batch must be an array";
                return false;
            }
            var len = arrEl.GetArrayLength();
            if (len == 0) return true;

            var list = new ArenaCommand[len];
            var idx = 0;
            foreach (var cmdEl in arrEl.EnumerateArray())
            {
                if (cmdEl.ValueKind != JsonValueKind.Object ||
                    !cmdEl.TryGetProperty("kind", out var kindEl) ||
                    kindEl.ValueKind != JsonValueKind.String)
                {
                    error = "command must be an object with string kind";
                    return false;
                }
                var kind = kindEl.GetString()!;
                switch (kind)
                {
                    case "move":
                    {
                        var dir = cmdEl.TryGetProperty("dir", out var dirEl) && dirEl.ValueKind == JsonValueKind.String
                            ? dirEl.GetString()
                            : null;
                        list[idx++] = dir switch
                        {
                            "e" => new ArenaCommand(CommandKind.Move, 1.0, 0.0),
                            "w" => new ArenaCommand(CommandKind.Move, -1.0, 0.0),
                            "n" => new ArenaCommand(CommandKind.Move, 0.0, 1.0),
                            "s" => new ArenaCommand(CommandKind.Move, 0.0, -1.0),
                            _ => new ArenaCommand(
                                CommandKind.Move,
                                cmdEl.TryGetProperty("dx", out var dx) && dx.TryGetDouble(out var dxv) ? dxv : 0.0,
                                cmdEl.TryGetProperty("dz", out var dz) && dz.TryGetDouble(out var dzv) ? dzv : 0.0),
                        };
                        break;
                    }
                    case "toggle_door":
                        list[idx++] = new ArenaCommand(CommandKind.ToggleDoor);
                        break;
                    case "buffer_attack":
                        list[idx++] = new ArenaCommand(CommandKind.BufferAttack);
                        break;
                    case "trigger_aura":
                        list[idx++] = new ArenaCommand(CommandKind.TriggerAura);
                        break;
                    case "start_channel":
                        list[idx++] = new ArenaCommand(CommandKind.StartChannel);
                        break;
                    case "interrupt_channel":
                        list[idx++] = new ArenaCommand(CommandKind.InterruptChannel);
                        break;
                    case "swap_skin":
                    {
                        var arg = cmdEl.TryGetProperty("arg", out var argEl) && argEl.TryGetInt32(out var av) ? av : 1;
                        list[idx++] = new ArenaCommand(CommandKind.SwapSkin, arg: arg);
                        break;
                    }
                    default:
                        error = $"unknown command kind '{kind}'";
                        return false;
                }
            }
            cmds = list;
            return true;
        }

        private static bool TryLoadArenaData(JsonElement dataEl, out ArenaData result, out JsonElement? clonedRaw, out string error)
        {
            result = ArenaData.Default;
            clonedRaw = null;
            error = string.Empty;

            JsonDocument? loadedDoc = null;
            JsonElement obj;
            try
            {
                if (dataEl.ValueKind == JsonValueKind.String)
                {
                    var path = dataEl.GetString()!;
                    if (!File.Exists(path))
                    {
                        error = $"data file not found: {path}";
                        return false;
                    }
                    loadedDoc = JsonDocument.Parse(File.ReadAllText(path, Encoding.UTF8));
                    obj = loadedDoc.RootElement;
                }
                else if (dataEl.ValueKind == JsonValueKind.Object)
                {
                    obj = dataEl;
                }
                else
                {
                    error = "data must be a file path or dog.data object";
                    return false;
                }

                if (!obj.TryGetProperty("protocol", out var protoEl) || protoEl.GetString() != "dog.data")
                {
                    error = "data.protocol must be \"dog.data\"";
                    return false;
                }

                var d = ArenaData.Default;
                int initHeroHp = d.InitHeroHp;
                int initDummyHp = d.InitDummyHp;
                double baseAttackPower = d.BaseAttackPower;
                double flatBonus = d.FlatBonus;
                double powerScale = d.PowerScale;
                double armorMitigation = d.ArmorMitigation;
                double damageCap = d.DamageCap;
                double moveSpeed = d.MoveSpeed;
                double arenaMinX = d.ArenaMinX;
                double arenaMaxX = d.ArenaMaxX;
                double arenaHalfZ = d.ArenaHalfZ;
                double doorX = d.DoorX;
                double doorHalfZ = d.DoorHalfZ;
                int windupTicks = d.WindupTicks;
                int activeTicks = d.ActiveTicks;
                int recoverTicks = d.RecoverTicks;
                int cooldownTicks = d.CooldownTicks;
                int bufferWindowTicks = d.BufferWindowTicks;
                int auraDurationTicks = d.AuraDurationTicks;
                int auraPeriodTicks = d.AuraPeriodTicks;
                int channelDurationTicks = d.ChannelDurationTicks;
                double cameraFrequency = d.CameraFrequency;
                double cameraDamping = d.CameraDamping;
                double cameraResponse = d.CameraResponse;
                double cameraPrecision = d.CameraPrecision;
                double dt = d.Dt;

                if (obj.TryGetProperty("params", out var paramsEl) && paramsEl.ValueKind == JsonValueKind.Object)
                {
                    foreach (var prop in paramsEl.EnumerateObject())
                    {
                        switch (prop.Name)
                        {
                            case "initHeroHp": if (prop.Value.TryGetInt32(out var ihh)) initHeroHp = ihh; break;
                            case "initDummyHp": if (prop.Value.TryGetInt32(out var idh)) initDummyHp = idh; break;
                            case "baseAttackPower": if (prop.Value.TryGetDouble(out var bap)) baseAttackPower = bap; break;
                            case "flatBonus": if (prop.Value.TryGetDouble(out var fb)) flatBonus = fb; break;
                            case "powerScale": if (prop.Value.TryGetDouble(out var ps)) powerScale = ps; break;
                            case "armorMitigation": if (prop.Value.TryGetDouble(out var am)) armorMitigation = am; break;
                            case "damageCap": if (prop.Value.TryGetDouble(out var dc)) damageCap = dc; break;
                            case "moveSpeed": if (prop.Value.TryGetDouble(out var ms)) moveSpeed = ms; break;
                            case "arenaMinX": if (prop.Value.TryGetDouble(out var aminx)) arenaMinX = aminx; break;
                            case "arenaMaxX": if (prop.Value.TryGetDouble(out var amaxx)) arenaMaxX = amaxx; break;
                            case "arenaHalfZ": if (prop.Value.TryGetDouble(out var ahz)) arenaHalfZ = ahz; break;
                            case "doorX": if (prop.Value.TryGetDouble(out var dx)) doorX = dx; break;
                            case "doorHalfZ": if (prop.Value.TryGetDouble(out var dhz)) doorHalfZ = dhz; break;
                            case "windupTicks": if (prop.Value.TryGetInt32(out var wt)) windupTicks = wt; break;
                            case "activeTicks": if (prop.Value.TryGetInt32(out var at)) activeTicks = at; break;
                            case "recoverTicks": if (prop.Value.TryGetInt32(out var rt)) recoverTicks = rt; break;
                            case "cooldownTicks": if (prop.Value.TryGetInt32(out var ct)) cooldownTicks = ct; break;
                            case "bufferWindowTicks": if (prop.Value.TryGetInt32(out var bwt)) bufferWindowTicks = bwt; break;
                            case "auraDurationTicks": if (prop.Value.TryGetInt32(out var adt)) auraDurationTicks = adt; break;
                            case "auraPeriodTicks": if (prop.Value.TryGetInt32(out var apt)) auraPeriodTicks = apt; break;
                            case "channelDurationTicks": if (prop.Value.TryGetInt32(out var cdt)) channelDurationTicks = cdt; break;
                            case "cameraFrequency": if (prop.Value.TryGetDouble(out var cf)) cameraFrequency = cf; break;
                            case "cameraDamping": if (prop.Value.TryGetDouble(out var cd)) cameraDamping = cd; break;
                            case "cameraResponse": if (prop.Value.TryGetDouble(out var cr)) cameraResponse = cr; break;
                            case "cameraPrecision": if (prop.Value.TryGetDouble(out var cp)) cameraPrecision = cp; break;
                            case "dt": if (prop.Value.TryGetDouble(out var dtv)) dt = dtv; break;
                        }
                    }
                }

                result = new ArenaData(
                    initHeroHp, initDummyHp, baseAttackPower, flatBonus, powerScale, armorMitigation, damageCap,
                    moveSpeed, arenaMinX, arenaMaxX, arenaHalfZ, doorX, doorHalfZ,
                    windupTicks, activeTicks, recoverTicks, cooldownTicks, bufferWindowTicks,
                    auraDurationTicks, auraPeriodTicks, channelDurationTicks,
                    cameraFrequency, cameraDamping, cameraResponse, cameraPrecision, dt);
                clonedRaw = obj.Clone();
                return true;
            }
            catch (Exception ex)
            {
                error = ex.Message;
                return false;
            }
            finally
            {
                loadedDoc?.Dispose();
            }
        }

        private static void WriteAction(Utf8JsonWriter w, string kind, string? dir = null, int? arg = null)
        {
            w.WriteStartObject();
            w.WriteString("kind", kind);
            if (dir != null) w.WriteString("dir", dir);
            if (arg.HasValue) w.WriteNumber("arg", arg.Value);
            w.WriteEndObject();
        }

        private static void WriteCommand(Utf8JsonWriter w, ArenaCommand cmd)
        {
            w.WriteStartObject();
            switch (cmd.Kind)
            {
                case CommandKind.Move:
                    w.WriteString("kind", "move");
                    if (cmd.DirX > 0.5) w.WriteString("dir", "e");
                    else if (cmd.DirX < -0.5) w.WriteString("dir", "w");
                    else if (cmd.DirZ > 0.5) w.WriteString("dir", "n");
                    else if (cmd.DirZ < -0.5) w.WriteString("dir", "s");
                    else
                    {
                        w.WriteNumber("dx", cmd.DirX);
                        w.WriteNumber("dz", cmd.DirZ);
                    }
                    break;
                case CommandKind.ToggleDoor:
                    w.WriteString("kind", "toggle_door");
                    break;
                case CommandKind.BufferAttack:
                    w.WriteString("kind", "buffer_attack");
                    break;
                case CommandKind.TriggerAura:
                    w.WriteString("kind", "trigger_aura");
                    break;
                case CommandKind.StartChannel:
                    w.WriteString("kind", "start_channel");
                    break;
                case CommandKind.InterruptChannel:
                    w.WriteString("kind", "interrupt_channel");
                    break;
                case CommandKind.SwapSkin:
                    w.WriteString("kind", "swap_skin");
                    w.WriteNumber("arg", cmd.Arg);
                    break;
            }
            w.WriteEndObject();
        }

        private static void WriteCostObject(Utf8JsonWriter w, long simNs, long projNs, long totalNs)
        {
            w.WriteStartObject();
            w.WriteNumber("total_ns", totalNs);
            w.WriteStartObject("parts");
            w.WriteNumber("sim", simNs);
            w.WriteNumber("projection", projNs);
            w.WriteEndObject();
            w.WriteEndObject();
        }

        private static string WriteTickReply(int tick, string hash, string cell, (long simNs, long projNs, long totalNs)? cost = null)
        {
            return WriteJson(w =>
            {
                w.WriteStartObject();
                w.WriteBoolean("ok", true);
                w.WriteNumber("tick", tick);
                w.WriteString("hash", hash);
                w.WriteString("cell", cell);
                if (cost.HasValue)
                {
                    w.WritePropertyName("cost");
                    WriteCostObject(w, cost.Value.simNs, cost.Value.projNs, cost.Value.totalNs);
                }
                w.WriteEndObject();
            });
        }

        private static string WriteError(string kind, string message, int? tick = null)
        {
            return WriteJson(w =>
            {
                w.WriteStartObject();
                w.WriteBoolean("ok", false);
                w.WriteStartObject("error");
                w.WriteString("kind", kind);
                w.WriteString("message", message);
                if (tick.HasValue) w.WriteNumber("tick", tick.Value);
                w.WriteEndObject();
                w.WriteEndObject();
            });
        }

        private static string WriteJson(Action<Utf8JsonWriter> write)
        {
            var buf = new ArrayBufferWriter<byte>(512);
            using (var w = new Utf8JsonWriter(buf))
            {
                write(w);
            }
            return Encoding.UTF8.GetString(buf.WrittenSpan);
        }
    }

    internal static class Program
    {
        public static int Main()
        {
            Console.InputEncoding = new UTF8Encoding(false);
            Console.OutputEncoding = new UTF8Encoding(false);

            var session = new DogparkSession();
            string? line;
            while ((line = Console.ReadLine()) != null)
            {
                if (string.IsNullOrWhiteSpace(line)) continue;
                var reply = session.HandleLine(line, out var shouldExit);
                Console.WriteLine(reply);
                Console.Out.Flush();
                if (shouldExit) break;
            }
            return 0;
        }
    }
}
