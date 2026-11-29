#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using UnityEngine;

namespace Dog.Sim
{
    public interface IDogCodec<TCommand>
    {
        string Write(IReadOnlyList<TCommand> batch);
        IReadOnlyList<TCommand> Read(string json);
    }

    [Serializable]
    public sealed class ReloadState
    {
        public int Seed;
        public List<string> Batches = new List<string>();
        public List<string> Hashes = new List<string>();
    }

    [Serializable]
    public sealed class ReloadReport
    {
        public int Tick;
        public int DivergedAt;
        public string Head = "";
    }

    [SimShell]
    public static class SimReload
    {
        public static string PathOf(string directory, string name)
        {
            if (string.IsNullOrWhiteSpace(directory)) throw new ArgumentException("directory is required", nameof(directory));
            if (string.IsNullOrWhiteSpace(name)) throw new ArgumentException("name is required", nameof(name));
            return Path.Combine(directory, $"dog-fold-{name}.json");
        }

        public static void Save<TCommand, TCodec>(string directory, string name, int seed, IReadOnlyList<IReadOnlyList<TCommand>> log, IReadOnlyList<string> hashes)
            where TCodec : IDogCodec<TCommand>, new()
        {
            var path = PathOf(directory, name);
            Directory.CreateDirectory(directory);
            var codec = new TCodec();
            var saved = new ReloadState { Seed = seed };
            foreach (var batch in log) saved.Batches.Add(codec.Write(batch));
            saved.Hashes.AddRange(hashes);
            File.WriteAllText(path, JsonUtility.ToJson(saved));
        }

        public static ReloadReport? Refold<TState, TCommand, TData, TCodec>(
            string directory,
            string name,
            int seed,
            ILinearSim<TState, TCommand, TData> sim,
            in TData data,
            Func<TState, string> hash,
            string reportPath)
            where TCodec : IDogCodec<TCommand>, new()
        {
            var path = PathOf(directory, name);
            if (!File.Exists(path)) return null;
            var codec = new TCodec();
            var saved = JsonUtility.FromJson<ReloadState>(File.ReadAllText(path));
            if (saved == null || saved.Seed != seed) return null;
            var state = sim.Init(in data);
            var now = new List<string> { hash(state) };
            foreach (var batch in saved.Batches)
            {
                var read = codec.Read(batch);
                var cmds = new TCommand[read.Count];
                for (var i = 0; i < cmds.Length; i++) cmds[i] = read[i];
                sim.Step(ref state, cmds, in data);
                now.Add(hash(state));
            }
            var divergedAt = -1;
            for (var i = 0; i < now.Count; i++)
            {
                if (i >= saved.Hashes.Count || saved.Hashes[i] != now[i])
                {
                    divergedAt = i;
                    break;
                }
            }
            var report = new ReloadReport { Tick = saved.Batches.Count, DivergedAt = divergedAt, Head = now[now.Count - 1] };
            File.WriteAllText(reportPath, JsonUtility.ToJson(report));
            return report;
        }

        public static ReloadReport? Refold<TState, TCommand, TCodec>(
            string directory,
            string name,
            int seed,
            ILinearSim<TState, TCommand> sim,
            Func<TState, string> hash,
            string reportPath)
            where TCodec : IDogCodec<TCommand>, new()
        {
            var unit = Unit.Value;
            return Refold<TState, TCommand, Unit, TCodec>(directory, name, seed, new LinearSimUnitAdapter<TState, TCommand>(sim), in unit, hash, reportPath);
        }
    }
}
