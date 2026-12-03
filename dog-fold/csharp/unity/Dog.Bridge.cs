#nullable enable
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

namespace Dog.Sim
{
    public enum DogJsonKind
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    }

    public sealed class DogJsonValue
    {
        public static readonly DogJsonValue Null = new DogJsonValue(DogJsonKind.Null, false, 0.0, false, null, null, null);
        public static readonly DogJsonValue True = new DogJsonValue(DogJsonKind.Bool, true, 1.0, true, null, null, null);
        public static readonly DogJsonValue False = new DogJsonValue(DogJsonKind.Bool, false, 0.0, true, null, null, null);

        private readonly bool boolVal;
        private readonly double numVal;
        private readonly long intVal;
        private readonly bool isInt;
        private readonly string? strVal;
        private readonly List<DogJsonValue>? arrVal;
        private readonly Dictionary<string, DogJsonValue>? objVal;
        private readonly List<string>? objOrder;

        private DogJsonValue(
            DogJsonKind kind,
            bool boolVal,
            double numVal,
            bool isInt,
            string? strVal,
            List<DogJsonValue>? arrVal,
            Dictionary<string, DogJsonValue>? objVal,
            long intVal = 0,
            List<string>? objOrder = null)
        {
            Kind = kind;
            this.boolVal = boolVal;
            this.numVal = numVal;
            this.isInt = isInt;
            this.strVal = strVal;
            this.arrVal = arrVal;
            this.objVal = objVal;
            this.intVal = intVal;
            this.objOrder = objOrder;
        }

        public DogJsonKind Kind { get; }
        public bool IsNull => Kind == DogJsonKind.Null;
        public bool IsBool => Kind == DogJsonKind.Bool;
        public bool IsNumber => Kind == DogJsonKind.Number;
        public bool IsInteger => Kind == DogJsonKind.Number && isInt;
        public bool IsString => Kind == DogJsonKind.String;
        public bool IsArray => Kind == DogJsonKind.Array;
        public bool IsObject => Kind == DogJsonKind.Object;

        public static DogJsonValue FromBool(bool value) => value ? True : False;

        public static DogJsonValue FromInt64(long value) =>
            new DogJsonValue(DogJsonKind.Number, false, value, true, null, null, null, value);

        public static DogJsonValue FromDouble(double value)
        {
            if (double.IsNaN(value) || double.IsInfinity(value))
            {
                throw new ArgumentOutOfRangeException(nameof(value), "JSON does not support NaN or Infinity");
            }
            return new DogJsonValue(DogJsonKind.Number, false, value, false, null, null, null);
        }

        public static DogJsonValue FromString(string? value) =>
            value == null ? Null : new DogJsonValue(DogJsonKind.String, false, 0.0, false, value, null, null);

        public static DogJsonValue Array() =>
            new DogJsonValue(DogJsonKind.Array, false, 0.0, false, null, new List<DogJsonValue>(), null);

        public static DogJsonValue Array(IEnumerable<DogJsonValue> items)
        {
            var list = new List<DogJsonValue>(items);
            return new DogJsonValue(DogJsonKind.Array, false, 0.0, false, null, list, null);
        }

        public static DogJsonValue Object() =>
            new DogJsonValue(
                DogJsonKind.Object,
                false,
                0.0,
                false,
                null,
                null,
                new Dictionary<string, DogJsonValue>(StringComparer.Ordinal),
                0,
                new List<string>());

        public bool AsBool() =>
            Kind == DogJsonKind.Bool ? boolVal : throw new InvalidOperationException("JSON value is not a bool");

        public long AsInt64()
        {
            if (Kind != DogJsonKind.Number) throw new InvalidOperationException("JSON value is not a number");
            if (isInt) return intVal;
            if (numVal >= long.MinValue && numVal <= long.MaxValue && Math.Floor(numVal) == numVal) return (long)numVal;
            throw new InvalidOperationException("JSON number is not an integer");
        }

        public int AsInt32() => checked((int)AsInt64());

        public double AsDouble() =>
            Kind == DogJsonKind.Number ? (isInt ? intVal : numVal) : throw new InvalidOperationException("JSON value is not a number");

        public string AsString() =>
            Kind == DogJsonKind.String ? strVal! : throw new InvalidOperationException("JSON value is not a string");

        public IReadOnlyList<DogJsonValue> AsArray() =>
            Kind == DogJsonKind.Array ? arrVal! : throw new InvalidOperationException("JSON value is not an array");

        public IReadOnlyDictionary<string, DogJsonValue> AsObject() =>
            Kind == DogJsonKind.Object ? objVal! : throw new InvalidOperationException("JSON value is not an object");

        public DogJsonValue Add(DogJsonValue item)
        {
            if (Kind != DogJsonKind.Array || arrVal == null) throw new InvalidOperationException("Not a JSON array");
            arrVal.Add(item ?? Null);
            return this;
        }

        public DogJsonValue Set(string key, DogJsonValue value)
        {
            if (Kind != DogJsonKind.Object || objVal == null || objOrder == null) throw new InvalidOperationException("Not a JSON object");
            if (!objVal.ContainsKey(key)) objOrder.Add(key);
            objVal[key] = value ?? Null;
            return this;
        }

        public bool TryGet(string key, out DogJsonValue value)
        {
            if (Kind == DogJsonKind.Object && objVal != null && objVal.TryGetValue(key, out var found))
            {
                value = found;
                return true;
            }
            value = Null;
            return false;
        }

        public string ToJson()
        {
            var sb = new StringBuilder();
            WriteTo(sb, false);
            return sb.ToString();
        }

        public string ToCanonicalJson()
        {
            var sb = new StringBuilder();
            WriteTo(sb, true);
            return sb.ToString();
        }

        public void WriteTo(StringBuilder sb)
        {
            WriteTo(sb, false);
        }

        private void WriteTo(StringBuilder sb, bool sortKeys)
        {
            switch (Kind)
            {
                case DogJsonKind.Null:
                    sb.Append("null");
                    break;
                case DogJsonKind.Bool:
                    sb.Append(boolVal ? "true" : "false");
                    break;
                case DogJsonKind.Number:
                    sb.Append(isInt
                        ? intVal.ToString(CultureInfo.InvariantCulture)
                        : numVal.ToString("G17", CultureInfo.InvariantCulture));
                    break;
                case DogJsonKind.String:
                    WriteEscapedString(sb, strVal!);
                    break;
                case DogJsonKind.Array:
                    sb.Append('[');
                    for (var i = 0; i < arrVal!.Count; i++)
                    {
                        if (i > 0) sb.Append(',');
                        arrVal[i].WriteTo(sb, sortKeys);
                    }
                    sb.Append(']');
                    break;
                case DogJsonKind.Object:
                    sb.Append('{');
                    IEnumerable<string> keys = objOrder!;
                    if (sortKeys)
                    {
                        var sorted = new List<string>(objOrder!);
                        sorted.Sort(StringComparer.Ordinal);
                        keys = sorted;
                    }
                    var first = true;
                    foreach (var key in keys)
                    {
                        if (!first) sb.Append(',');
                        first = false;
                        WriteEscapedString(sb, key);
                        sb.Append(':');
                        objVal![key].WriteTo(sb, sortKeys);
                    }
                    sb.Append('}');
                    break;
            }
        }

        public static void WriteEscapedString(StringBuilder sb, string value)
        {
            sb.Append('"');
            for (var i = 0; i < value.Length; i++)
            {
                var c = value[i];
                switch (c)
                {
                    case '"': sb.Append("\\\""); break;
                    case '\\': sb.Append("\\\\"); break;
                    case '\b': sb.Append("\\b"); break;
                    case '\f': sb.Append("\\f"); break;
                    case '\n': sb.Append("\\n"); break;
                    case '\r': sb.Append("\\r"); break;
                    case '\t': sb.Append("\\t"); break;
                    default:
                        if (c < 0x20)
                        {
                            sb.Append("\\u");
                            sb.Append(((int)c).ToString("x4", CultureInfo.InvariantCulture));
                        }
                        else
                        {
                            sb.Append(c);
                        }
                        break;
                }
            }
            sb.Append('"');
        }

        public static bool TryParse(string text, out DogJsonValue value)
        {
            value = Null;
            if (text == null) return false;
            var pos = 0;
            SkipWhitespace(text, ref pos);
            if (!TryParseValue(text, ref pos, out value, 0)) return false;
            SkipWhitespace(text, ref pos);
            return pos == text.Length;
        }

        public static DogJsonValue Parse(string text)
        {
            if (!TryParse(text, out var value)) throw new FormatException("Invalid JSON");
            return value;
        }

        private static void SkipWhitespace(string s, ref int pos)
        {
            while (pos < s.Length)
            {
                var c = s[pos];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') pos++;
                else break;
            }
        }

        private static bool TryParseValue(string s, ref int pos, out DogJsonValue value, int depth)
        {
            value = Null;
            if (depth > 128) return false;
            SkipWhitespace(s, ref pos);
            if (pos >= s.Length) return false;
            var c = s[pos];
            if (c == '{') return TryParseObject(s, ref pos, out value, depth + 1);
            if (c == '[') return TryParseArray(s, ref pos, out value, depth + 1);
            if (c == '"')
            {
                if (!TryParseString(s, ref pos, out var str)) return false;
                value = FromString(str);
                return true;
            }
            if (c == 't' && pos + 4 <= s.Length && string.CompareOrdinal(s, pos, "true", 0, 4) == 0)
            {
                pos += 4;
                value = True;
                return true;
            }
            if (c == 'f' && pos + 5 <= s.Length && string.CompareOrdinal(s, pos, "false", 0, 5) == 0)
            {
                pos += 5;
                value = False;
                return true;
            }
            if (c == 'n' && pos + 4 <= s.Length && string.CompareOrdinal(s, pos, "null", 0, 4) == 0)
            {
                pos += 4;
                value = Null;
                return true;
            }
            if (c == '-' || (c >= '0' && c <= '9')) return TryParseNumber(s, ref pos, out value);
            return false;
        }

        private static bool TryParseObject(string s, ref int pos, out DogJsonValue value, int depth)
        {
            value = Object();
            pos++;
            SkipWhitespace(s, ref pos);
            if (pos < s.Length && s[pos] == '}')
            {
                pos++;
                return true;
            }
            while (pos < s.Length)
            {
                SkipWhitespace(s, ref pos);
                if (pos >= s.Length || s[pos] != '"') return false;
                if (!TryParseString(s, ref pos, out var key)) return false;
                SkipWhitespace(s, ref pos);
                if (pos >= s.Length || s[pos] != ':') return false;
                pos++;
                if (!TryParseValue(s, ref pos, out var elem, depth)) return false;
                value.Set(key, elem);
                SkipWhitespace(s, ref pos);
                if (pos >= s.Length) return false;
                if (s[pos] == '}')
                {
                    pos++;
                    return true;
                }
                if (s[pos] != ',') return false;
                pos++;
            }
            return false;
        }

        private static bool TryParseArray(string s, ref int pos, out DogJsonValue value, int depth)
        {
            value = Array();
            pos++;
            SkipWhitespace(s, ref pos);
            if (pos < s.Length && s[pos] == ']')
            {
                pos++;
                return true;
            }
            while (pos < s.Length)
            {
                if (!TryParseValue(s, ref pos, out var elem, depth)) return false;
                value.Add(elem);
                SkipWhitespace(s, ref pos);
                if (pos >= s.Length) return false;
                if (s[pos] == ']')
                {
                    pos++;
                    return true;
                }
                if (s[pos] != ',') return false;
                pos++;
            }
            return false;
        }

        private static bool TryParseString(string s, ref int pos, out string result)
        {
            result = string.Empty;
            if (pos >= s.Length || s[pos] != '"') return false;
            pos++;
            var sb = new StringBuilder();
            while (pos < s.Length)
            {
                var c = s[pos++];
                if (c == '"')
                {
                    result = sb.ToString();
                    return true;
                }
                if (c < 0x20) return false;
                if (c == '\\')
                {
                    if (pos >= s.Length) return false;
                    var esc = s[pos++];
                    switch (esc)
                    {
                        case '"': sb.Append('"'); break;
                        case '\\': sb.Append('\\'); break;
                        case '/': sb.Append('/'); break;
                        case 'b': sb.Append('\b'); break;
                        case 'f': sb.Append('\f'); break;
                        case 'n': sb.Append('\n'); break;
                        case 'r': sb.Append('\r'); break;
                        case 't': sb.Append('\t'); break;
                        case 'u':
                            if (pos + 4 > s.Length) return false;
                            if (!int.TryParse(s.Substring(pos, 4), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var code)) return false;
                            sb.Append((char)code);
                            pos += 4;
                            break;
                        default:
                            return false;
                    }
                }
                else
                {
                    sb.Append(c);
                }
            }
            return false;
        }

        private static bool TryParseNumber(string s, ref int pos, out DogJsonValue value)
        {
            value = Null;
            var start = pos;
            if (s[pos] == '-') pos++;
            if (pos >= s.Length) return false;
            if (s[pos] == '0')
            {
                pos++;
            }
            else if (s[pos] >= '1' && s[pos] <= '9')
            {
                while (pos < s.Length && s[pos] >= '0' && s[pos] <= '9') pos++;
            }
            else
            {
                return false;
            }
            var isFloating = false;
            if (pos < s.Length && s[pos] == '.')
            {
                isFloating = true;
                pos++;
                if (pos >= s.Length || s[pos] < '0' || s[pos] > '9') return false;
                while (pos < s.Length && s[pos] >= '0' && s[pos] <= '9') pos++;
            }
            if (pos < s.Length && (s[pos] == 'e' || s[pos] == 'E'))
            {
                isFloating = true;
                pos++;
                if (pos < s.Length && (s[pos] == '+' || s[pos] == '-')) pos++;
                if (pos >= s.Length || s[pos] < '0' || s[pos] > '9') return false;
                while (pos < s.Length && s[pos] >= '0' && s[pos] <= '9') pos++;
            }
            var slice = s.Substring(start, pos - start);
            if (!isFloating && long.TryParse(slice, NumberStyles.Integer, CultureInfo.InvariantCulture, out var iv))
            {
                value = FromInt64(iv);
                return true;
            }
            if (double.TryParse(slice, NumberStyles.Float, CultureInfo.InvariantCulture, out var dv) &&
                !double.IsNaN(dv) && !double.IsInfinity(dv))
            {
                value = FromDouble(dv);
                return true;
            }
            return false;
        }
    }

    public readonly struct DogAssertionResult
    {
        public DogAssertionResult(bool pass, string? message = null, DogJsonValue? expected = null, DogJsonValue? actual = null)
        {
            Pass = pass;
            Message = message;
            Expected = expected;
            Actual = actual;
        }

        public bool Pass { get; }
        public string? Message { get; }
        public DogJsonValue? Expected { get; }
        public DogJsonValue? Actual { get; }
    }

    public sealed class DogAssertion<TState>
    {
        public DogAssertion(string id, Func<TState, DogAssertionResult> check)
        {
            Id = id ?? throw new ArgumentNullException(nameof(id));
            Check = check ?? throw new ArgumentNullException(nameof(check));
        }

        public string Id { get; }
        public Func<TState, DogAssertionResult> Check { get; }
    }

    public sealed class DogFrameOutput
    {
        public DogFrameOutput(string manifestPath, FrameTelemetry telemetry)
        {
            ManifestPath = manifestPath ?? throw new ArgumentNullException(nameof(manifestPath));
            Telemetry = telemetry;
        }

        private DogFrameOutput(FrameTelemetry telemetry, string errorKind, string errorMessage)
        {
            ManifestPath = string.Empty;
            Telemetry = telemetry;
            ErrorKind = errorKind;
            ErrorMessage = errorMessage;
        }

        public static DogFrameOutput Error(FrameTelemetry telemetry, string errorKind, string errorMessage) =>
            new DogFrameOutput(telemetry, errorKind, errorMessage);

        public string ManifestPath { get; }
        public FrameTelemetry Telemetry { get; }
        public string? ErrorKind { get; }
        public string? ErrorMessage { get; }
        public bool HasError => ErrorKind != null;
    }

    public sealed class DogGameBridgeAdapter<TState, TCommand, TData>
    {
        public DogGameBridgeAdapter(
            string gameId,
            string gameVersion,
            ILinearSim<TState, TCommand, TData> sim,
            Func<int, DogJsonValue?, TData> resolveData,
            Func<DogJsonValue, TCommand> decodeCommand,
            Func<TCommand, DogJsonValue> encodeCommand,
            Func<TState, DogJsonValue> encodeState,
            Func<DogJsonValue, TState> decodeState,
            IReadOnlyList<DogJsonValue>? actions = null,
            IReadOnlyList<DogAssertion<TState>>? assertions = null,
            Func<TState, string>? hashState = null,
            CaptureFence? fence = null,
            Func<CaptureRequest, string, int, TState, CaptureFence, DogFrameOutput>? renderFrame = null,
            Func<bool>? frameAvailable = null)
        {
            GameId = gameId ?? throw new ArgumentNullException(nameof(gameId));
            GameVersion = gameVersion ?? throw new ArgumentNullException(nameof(gameVersion));
            Sim = sim ?? throw new ArgumentNullException(nameof(sim));
            ResolveData = resolveData ?? throw new ArgumentNullException(nameof(resolveData));
            DecodeCommand = decodeCommand ?? throw new ArgumentNullException(nameof(decodeCommand));
            EncodeCommand = encodeCommand ?? throw new ArgumentNullException(nameof(encodeCommand));
            EncodeState = encodeState ?? throw new ArgumentNullException(nameof(encodeState));
            DecodeState = decodeState ?? throw new ArgumentNullException(nameof(decodeState));
            Actions = actions ?? Array.Empty<DogJsonValue>();
            Assertions = assertions ?? Array.Empty<DogAssertion<TState>>();
            HashState = hashState;
            Fence = fence ?? new CaptureFence();
            RenderFrame = renderFrame;
            FrameAvailable = frameAvailable;
        }

        public string GameId { get; }
        public string GameVersion { get; }
        public ILinearSim<TState, TCommand, TData> Sim { get; }
        public Func<int, DogJsonValue?, TData> ResolveData { get; }
        public Func<DogJsonValue, TCommand> DecodeCommand { get; }
        public Func<TCommand, DogJsonValue> EncodeCommand { get; }
        public Func<TState, DogJsonValue> EncodeState { get; }
        public Func<DogJsonValue, TState> DecodeState { get; }
        public IReadOnlyList<DogJsonValue> Actions { get; }
        public IReadOnlyList<DogAssertion<TState>> Assertions { get; }
        public Func<TState, string>? HashState { get; }
        public CaptureFence Fence { get; }
        public Func<CaptureRequest, string, int, TState, CaptureFence, DogFrameOutput>? RenderFrame { get; }
        public Func<bool>? FrameAvailable { get; set; }
    }

    public interface IDogBridgeHandler
    {
        string HandleLine(string line, out bool shouldClose);
    }

    public sealed class DogBridgeSession<TState, TCommand, TData> : IDogBridgeHandler
    {
        private static readonly char[] HexChars = "0123456789abcdef".ToCharArray();

        private readonly DogGameBridgeAdapter<TState, TCommand, TData> adapter;
        private readonly Dictionary<string, DogAssertion<TState>> assertionMap = new Dictionary<string, DogAssertion<TState>>(StringComparer.Ordinal);
        private readonly List<string> hashAt = new List<string>();
        private CheckpointLog<TState, TCommand> checkpoints = new CheckpointLog<TState, TCommand>();
        private TData data = default!;
        private TState state = default!;
        private DogJsonValue? dataArg;
        private long seed;
        private bool live;

        public DogBridgeSession(DogGameBridgeAdapter<TState, TCommand, TData> adapter)
        {
            this.adapter = adapter ?? throw new ArgumentNullException(nameof(adapter));
            for (var i = 0; i < adapter.Assertions.Count; i++)
            {
                var a = adapter.Assertions[i];
                assertionMap[a.Id] = a;
            }
        }

        public int Tick => checkpoints.Count;
        public bool IsLive => live;
        public TState State => state;
        public CheckpointLog<TState, TCommand> Checkpoints => checkpoints;

        public string HandleLine(string line, out bool shouldClose)
        {
            shouldClose = false;
            if (!DogJsonValue.TryParse(line, out var req))
            {
                return ErrorReply("usage", "line is not JSON").ToJson();
            }
            var reply = Handle(req, out shouldClose);
            return reply.ToJson();
        }

        public DogJsonValue Handle(DogJsonValue request, out bool shouldClose)
        {
            shouldClose = false;
            if (request == null || !request.IsObject)
            {
                return ErrorReply("usage", "request must be an object");
            }
            if (!request.TryGet("op", out var opVal) || !opVal.IsString)
            {
                return ErrorReply("usage", "request must include string op");
            }
            var op = opVal.AsString();
            switch (op)
            {
                case "hello":
                    return HandleHello(request);
                case "reset":
                    return HandleReset(request);
                case "step":
                    return HandleStep(request);
                case "run":
                    return HandleRun(request);
                case "seek":
                    return HandleSeek(request);
                case "snapshot":
                    return HandleSnapshot(request);
                case "restore":
                    return HandleRestore(request);
                case "state":
                    return HandleState(request);
                case "assert":
                    return HandleAssert(request);
                case "frame":
                    return HandleFrame(request);
                case "bye":
                    return HandleBye(request, out shouldClose);
                default:
                    return ErrorReply("usage", $"unknown op {op}");
            }
        }

        private DogJsonValue HandleHello(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "hello");
            if (err != null) return err;
            var caps = DogJsonValue.Array(new[]
            {
                DogJsonValue.FromString("seek"),
                DogJsonValue.FromString("snapshot"),
                DogJsonValue.FromString("state"),
                DogJsonValue.FromString("assert")
            });
            if (adapter.RenderFrame != null && (adapter.FrameAvailable?.Invoke() ?? true)) caps.Add(DogJsonValue.FromString("frame"));
            var assertionIds = DogJsonValue.Array();
            for (var i = 0; i < adapter.Assertions.Count; i++)
            {
                assertionIds.Add(DogJsonValue.FromString(adapter.Assertions[i].Id));
            }
            var game = DogJsonValue.Object()
                .Set("id", DogJsonValue.FromString(adapter.GameId))
                .Set("version", DogJsonValue.FromString(adapter.GameVersion));
            return DogJsonValue.Object()
                .Set("ok", DogJsonValue.True)
                .Set("protocol", DogJsonValue.FromString("dog.game"))
                .Set("game", game)
                .Set("caps", caps)
                .Set("steps_per_second", DogJsonValue.FromInt64(Math.Max(1, adapter.Sim.StepsPerSecond)))
                .Set("actions", DogJsonValue.Array(adapter.Actions))
                .Set("assertions", assertionIds);
        }

        private DogJsonValue HandleReset(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "reset", "seed", "checkpoint_every", "data");
            if (err != null) return err;
            if (!request.TryGet("seed", out var seedVal) || !seedVal.IsInteger)
            {
                return ErrorReply("usage", "reset needs integer seed");
            }
            var nextSeed = seedVal.AsInt64();
            if (nextSeed < 0 || nextSeed > 0xffffffffL)
            {
                return ErrorReply("usage", "seed must be an integer in 0..4294967295");
            }
            var stride = CheckpointLog<TState, TCommand>.DefaultStride;
            if (request.TryGet("checkpoint_every", out var everyVal))
            {
                if (!everyVal.IsInteger || everyVal.AsInt64() < 1)
                {
                    return ErrorReply("usage", "checkpoint_every must be an integer >= 1");
                }
                stride = checked((int)everyVal.AsInt64());
            }
            DogJsonValue? nextDataArg = null;
            if (request.TryGet("data", out var rawData) && !rawData.IsNull)
            {
                if (!rawData.IsString && !rawData.IsObject)
                {
                    return ErrorReply("usage", "data must be a string or object");
                }
                nextDataArg = rawData;
            }
            try
            {
                var resolved = adapter.ResolveData((int)nextSeed, nextDataArg);
                var initState = adapter.Sim.Init(in resolved);
                seed = nextSeed;
                dataArg = nextDataArg;
                data = resolved;
                state = initState;
                checkpoints = new CheckpointLog<TState, TCommand>(stride);
                checkpoints.Reset(adapter.Sim, in data, in state);
                hashAt.Clear();
                hashAt.Add(ComputeHash(in state));
                live = true;
                return DogJsonValue.Object()
                    .Set("ok", DogJsonValue.True)
                    .Set("tick", DogJsonValue.FromInt64(0))
                    .Set("hash", DogJsonValue.FromString(hashAt[0]));
            }
            catch (Exception ex)
            {
                return ErrorReply("crash", ex.Message);
            }
        }

        private DogJsonValue HandleStep(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "step", "commands");
            if (err != null) return err;
            if (!live) return ErrorReply("usage", "reset first");
            if (!request.TryGet("commands", out var cmdsVal) || !cmdsVal.IsArray)
            {
                return ErrorReply("usage", "step needs commands array");
            }
            try
            {
                var cmds = DecodeBatch(cmdsVal);
                checkpoints.Step(adapter.Sim, ref state, cmds, in data);
                var digest = ComputeHash(in state);
                hashAt.Add(digest);
                return DogJsonValue.Object()
                    .Set("ok", DogJsonValue.True)
                    .Set("tick", DogJsonValue.FromInt64(Tick))
                    .Set("hash", DogJsonValue.FromString(digest));
            }
            catch (Exception ex)
            {
                return ErrorReply("crash", ex.Message);
            }
        }

        private DogJsonValue HandleRun(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "run", "ticks");
            if (err != null) return err;
            if (!live) return ErrorReply("usage", "reset first");
            if (!request.TryGet("ticks", out var ticksVal) || !ticksVal.IsArray)
            {
                return ErrorReply("usage", "run needs ticks array");
            }
            var hashes = DogJsonValue.Array();
            try
            {
                var tickArr = ticksVal.AsArray();
                for (var i = 0; i < tickArr.Count; i++)
                {
                    if (!tickArr[i].IsArray) return ErrorReply("usage", "every tick must be a batch");
                    var cmds = DecodeBatch(tickArr[i]);
                    checkpoints.Step(adapter.Sim, ref state, cmds, in data);
                    var digest = ComputeHash(in state);
                    hashAt.Add(digest);
                    hashes.Add(DogJsonValue.FromString(digest));
                }
                return DogJsonValue.Object()
                    .Set("ok", DogJsonValue.True)
                    .Set("tick", DogJsonValue.FromInt64(Tick))
                    .Set("hashes", hashes);
            }
            catch (Exception ex)
            {
                return ErrorReply("crash", ex.Message);
            }
        }

        private DogJsonValue HandleSeek(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "seek", "tick");
            if (err != null) return err;
            if (!live) return ErrorReply("usage", "reset first");
            if (!request.TryGet("tick", out var tickVal) || !tickVal.IsInteger)
            {
                return ErrorReply("usage", "seek needs integer tick");
            }
            var targetTick = tickVal.AsInt64();
            if (targetTick < 0 || targetTick > Tick)
            {
                return ErrorReply("usage", $"tick must be an integer in 0..{Tick}");
            }
            var t = (int)targetTick;
            checkpoints.Truncate(t);
            state = checkpoints.Seek(adapter.Sim, in data, t);
            if (hashAt.Count > t + 1) hashAt.RemoveRange(t + 1, hashAt.Count - (t + 1));
            var digest = hashAt[t];
            return DogJsonValue.Object()
                .Set("ok", DogJsonValue.True)
                .Set("tick", DogJsonValue.FromInt64(t))
                .Set("hash", DogJsonValue.FromString(digest));
        }

        private DogJsonValue HandleSnapshot(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "snapshot");
            if (err != null) return err;
            if (!live) return ErrorReply("usage", "reset first");
            var logJson = DogJsonValue.Array();
            var rawLog = checkpoints.Log;
            for (var t = 0; t < rawLog.Count; t++)
            {
                var batch = rawLog[t];
                var batchJson = DogJsonValue.Array();
                for (var c = 0; c < batch.Count; c++) batchJson.Add(adapter.EncodeCommand(batch[c]));
                logJson.Add(batchJson);
            }
            var hashesJson = DogJsonValue.Array();
            for (var i = 0; i < hashAt.Count; i++) hashesJson.Add(DogJsonValue.FromString(hashAt[i]));
            var snap = DogJsonValue.Object()
                .Set("seed", DogJsonValue.FromInt64(seed))
                .Set("stride", DogJsonValue.FromInt64(checkpoints.Stride))
                .Set("log", logJson)
                .Set("hashAt", hashesJson)
                .Set("state", adapter.EncodeState(state));
            if (dataArg != null) snap.Set("data", dataArg);
            return DogJsonValue.Object()
                .Set("ok", DogJsonValue.True)
                .Set("tick", DogJsonValue.FromInt64(Tick))
                .Set("hash", DogJsonValue.FromString(hashAt[Tick]))
                .Set("snapshot", snap);
        }

        private DogJsonValue HandleRestore(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "restore", "snapshot");
            if (err != null) return err;
            if (!live) return ErrorReply("usage", "reset first");
            if (!request.TryGet("snapshot", out var snap) || !snap.IsObject)
            {
                return ErrorReply("usage", "snapshot is not one this host made");
            }
            if (!snap.TryGet("seed", out var seedVal) || !seedVal.IsInteger ||
                !snap.TryGet("log", out var logVal) || !logVal.IsArray ||
                !snap.TryGet("hashAt", out var hashesVal) || !hashesVal.IsArray ||
                !snap.TryGet("state", out var stateVal))
            {
                return ErrorReply("usage", "snapshot is not one this host made");
            }
            try
            {
                var nextSeed = seedVal.AsInt64();
                DogJsonValue? nextDataArg = null;
                if (snap.TryGet("data", out var dVal) && !dVal.IsNull) nextDataArg = dVal;
                var nextData = adapter.ResolveData((int)nextSeed, nextDataArg);
                var nextState = adapter.DecodeState(stateVal);
                var logItems = logVal.AsArray();
                var hashItems = hashesVal.AsArray();
                if (hashItems.Count != logItems.Count + 1)
                {
                    return ErrorReply("usage", "snapshot hash mismatch");
                }
                var computed = ComputeHash(in nextState);
                if (!hashItems[logItems.Count].IsString || !string.Equals(computed, hashItems[logItems.Count].AsString(), StringComparison.Ordinal))
                {
                    return ErrorReply("usage", "snapshot hash mismatch");
                }
                var nextStride = checkpoints.Stride;
                if (snap.TryGet("stride", out var strideVal) && strideVal.IsInteger && strideVal.AsInt64() >= 1)
                {
                    nextStride = checked((int)strideVal.AsInt64());
                }
                var rebuiltLog = Log<TCommand>.Empty;
                for (var t = 0; t < logItems.Count; t++)
                {
                    if (!logItems[t].IsArray) return ErrorReply("usage", "snapshot log batch is invalid");
                    rebuiltLog = rebuiltLog.Append(DecodeBatch(logItems[t]));
                }
                var nextCheckpoints = new CheckpointLog<TState, TCommand>(nextStride);
                nextCheckpoints.Load(rebuiltLog, adapter.Sim, in nextData);
                seed = nextSeed;
                dataArg = nextDataArg;
                data = nextData;
                state = nextState;
                checkpoints = nextCheckpoints;
                hashAt.Clear();
                for (var i = 0; i < hashItems.Count; i++)
                {
                    if (!hashItems[i].IsString) return ErrorReply("usage", "snapshot hash is invalid");
                    hashAt.Add(hashItems[i].AsString());
                }
                return DogJsonValue.Object()
                    .Set("ok", DogJsonValue.True)
                    .Set("tick", DogJsonValue.FromInt64(Tick))
                    .Set("hash", DogJsonValue.FromString(hashAt[Tick]));
            }
            catch (Exception ex)
            {
                return ErrorReply("usage", ex.Message);
            }
        }

        private DogJsonValue HandleState(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "state");
            if (err != null) return err;
            if (!live) return ErrorReply("usage", "reset first");
            return DogJsonValue.Object()
                .Set("ok", DogJsonValue.True)
                .Set("tick", DogJsonValue.FromInt64(Tick))
                .Set("state", adapter.EncodeState(state));
        }

        private DogJsonValue HandleAssert(DogJsonValue request)
        {
            var err = CheckAllowedFields(request, "assert", "ids");
            if (err != null) return err;
            if (!live) return ErrorReply("usage", "reset first");
            if (!request.TryGet("ids", out var idsVal) || !idsVal.IsArray)
            {
                return ErrorReply("usage", "assert needs ids array");
            }
            var ids = idsVal.AsArray();
            var results = DogJsonValue.Array();
            for (var i = 0; i < ids.Count; i++)
            {
                if (!ids[i].IsString) return ErrorReply("usage", "ids must be strings");
                var id = ids[i].AsString();
                if (!assertionMap.TryGetValue(id, out var assertion))
                {
                    return ErrorReply("usage", $"unknown assertion {id}");
                }
                var verdict = assertion.Check(state);
                var item = DogJsonValue.Object()
                    .Set("id", DogJsonValue.FromString(id))
                    .Set("pass", DogJsonValue.FromBool(verdict.Pass));
                if (verdict.Message != null) item.Set("message", DogJsonValue.FromString(verdict.Message));
                if (verdict.Expected != null) item.Set("expected", verdict.Expected);
                if (verdict.Actual != null) item.Set("actual", verdict.Actual);
                results.Add(item);
            }
            return DogJsonValue.Object()
                .Set("ok", DogJsonValue.True)
                .Set("tick", DogJsonValue.FromInt64(Tick))
                .Set("results", results);
        }

        private DogJsonValue HandleFrame(DogJsonValue request)
        {
            if (adapter.RenderFrame == null)
            {
                return ErrorReply("unsupported", "adapter has no RenderFrame implementation");
            }
            var err = CheckAllowedFields(
                request,
                "frame",
                "layers",
                "out_dir",
                "width",
                "height",
                "warm",
                "hidden_ids",
                "hide_primary_ids",
                "crop",
                "require_settled",
                "camera");
            if (err != null) return err;
            if (!live) return ErrorReply("usage", "reset first");
            if (!request.TryGet("layers", out var layersVal) || !layersVal.IsArray ||
                !request.TryGet("out_dir", out var outDirVal) || !outDirVal.IsString)
            {
                return ErrorReply("usage", "frame requires layers and out_dir");
            }
            var layerItems = layersVal.AsArray();
            var layers = new List<CaptureLayer>(layerItems.Count);
            for (var i = 0; i < layerItems.Count; i++)
            {
                if (!layerItems[i].IsString || !CaptureLayers.TryParse(layerItems[i].AsString(), out var parsedLayer))
                {
                    return ErrorReply("usage", "invalid frame layer");
                }
                layers.Add(parsedLayer);
            }
            var width = 640;
            var height = 360;
            if (request.TryGet("width", out var widthVal))
            {
                if (!widthVal.IsInteger || widthVal.AsInt64() < 1) return ErrorReply("usage", "width must be >= 1");
                width = checked((int)widthVal.AsInt64());
            }
            if (request.TryGet("height", out var heightVal))
            {
                if (!heightVal.IsInteger || heightVal.AsInt64() < 1) return ErrorReply("usage", "height must be >= 1");
                height = checked((int)heightVal.AsInt64());
            }
            var warm = 0;
            if (request.TryGet("warm", out var warmVal))
            {
                if (!warmVal.IsInteger || warmVal.AsInt64() < 0) return ErrorReply("usage", "warm must be >= 0");
                warm = checked((int)warmVal.AsInt64());
            }
            var hiddenKeys = new List<string>();
            if (request.TryGet("hidden_ids", out var hiddenVal))
            {
                if (!hiddenVal.IsArray) return ErrorReply("usage", "hidden_ids must be an array");
                foreach (var item in hiddenVal.AsArray())
                {
                    if (!item.IsString) return ErrorReply("usage", "hidden_ids entries must be strings");
                    hiddenKeys.Add(item.AsString());
                }
            }
            if (request.TryGet("hide_primary_ids", out var hidePrimaryVal))
            {
                if (!hidePrimaryVal.IsArray) return ErrorReply("usage", "hide_primary_ids must be an array");
                foreach (var item in hidePrimaryVal.AsArray())
                {
                    if (!item.IsString) return ErrorReply("usage", "hide_primary_ids entries must be strings");
                    hiddenKeys.Add(item.AsString());
                }
            }
            CropRect? crop = null;
            if (request.TryGet("crop", out var cropVal))
            {
                if (!cropVal.IsObject ||
                    !cropVal.TryGet("x", out var cx) || !cx.IsInteger ||
                    !cropVal.TryGet("y", out var cy) || !cy.IsInteger ||
                    !cropVal.TryGet("width", out var cw) || !cw.IsInteger ||
                    !cropVal.TryGet("height", out var ch) || !ch.IsInteger)
                {
                    return ErrorReply("usage", "crop must be {x, y, width, height}");
                }
                var x = cx.AsInt64();
                var y = cy.AsInt64();
                var w = cw.AsInt64();
                var h = ch.AsInt64();
                if (x < 0 || y < 0 || w < 1 || h < 1)
                {
                    return ErrorReply("usage", "crop coordinates out of range");
                }
                var rect = new CropRect((int)x, (int)y, (int)w, (int)h);
                if (!rect.FitsIn(width, height))
                {
                    return ErrorReply("usage", "crop exceeds frame bounds");
                }
                crop = rect;
            }
            var requireSettled = false;
            if (request.TryGet("require_settled", out var reqSettledVal))
            {
                if (!reqSettledVal.IsBool) return ErrorReply("usage", "require_settled must be boolean");
                requireSettled = reqSettledVal.AsBool();
            }
            if (requireSettled && !adapter.Fence.IsSettled)
            {
                var readiness = adapter.Fence.Readiness;
                return ErrorReply(
                    "usage",
                    $"capture fence not settled: flags={readiness.BlockingFlags}, assets={readiness.PendingAssets}, mips={readiness.PendingMips}, shaders={readiness.PendingShaders}, warmup={readiness.TemporalWarmupRemaining}");
            }
            var outDir = outDirVal.AsString();
            var captureRequest = new CaptureRequest(layers, width, height, warm, hiddenKeys, crop, requireSettled);
            try
            {
                var output = adapter.RenderFrame!(captureRequest, outDir, Tick, state, adapter.Fence);
                if (output.HasError)
                {
                    return ErrorReply(output.ErrorKind ?? "crash", output.ErrorMessage ?? "frame capture failed");
                }
                var tel = output.Telemetry;
                var telJson = DogJsonValue.Object()
                    .Set("tick", DogJsonValue.FromInt64(tel.Tick))
                    .Set("draw_calls", DogJsonValue.FromInt64(tel.DrawCalls))
                    .Set("set_pass_calls", DogJsonValue.FromInt64(tel.SetPassCalls))
                    .Set("triangles", DogJsonValue.FromInt64(tel.Triangles))
                    .Set("vram_bytes", DogJsonValue.FromInt64(tel.VramBytes))
                    .Set("frame_time_ns", DogJsonValue.FromInt64(tel.FrameTimeNs))
                    .Set("settled", DogJsonValue.FromBool(tel.Settled));
                return DogJsonValue.Object()
                    .Set("ok", DogJsonValue.True)
                    .Set("tick", DogJsonValue.FromInt64(Tick))
                    .Set("manifest", DogJsonValue.FromString(output.ManifestPath))
                    .Set("telemetry", telJson);
            }
            catch (Exception ex)
            {
                return ErrorReply("crash", ex.Message);
            }
        }

        private DogJsonValue HandleBye(DogJsonValue request, out bool shouldClose)
        {
            shouldClose = false;
            var err = CheckAllowedFields(request, "bye");
            if (err != null) return err;
            shouldClose = true;
            var tick = Tick;
            var digest = tick < hashAt.Count ? hashAt[tick] : Sha256Prefixed("null");
            live = false;
            return DogJsonValue.Object()
                .Set("ok", DogJsonValue.True)
                .Set("tick", DogJsonValue.FromInt64(tick))
                .Set("hash", DogJsonValue.FromString(digest));
        }

        private List<TCommand> DecodeBatch(DogJsonValue batchVal)
        {
            var items = batchVal.AsArray();
            var list = new List<TCommand>(items.Count);
            for (var i = 0; i < items.Count; i++)
            {
                list.Add(adapter.DecodeCommand(items[i]));
            }
            return list;
        }

        private string ComputeHash(in TState s)
        {
            if (adapter.HashState != null) return adapter.HashState(s);
            return Sha256Prefixed(adapter.EncodeState(s).ToCanonicalJson());
        }

        public static string Sha256Prefixed(string input)
        {
            var bytes = Encoding.UTF8.GetBytes(input);
            using var sha = SHA256.Create();
            var hash = sha.ComputeHash(bytes);
            var chars = new char[7 + hash.Length * 2];
            "sha256:".CopyTo(0, chars, 0, 7);
            for (var i = 0; i < hash.Length; i++)
            {
                var b = hash[i];
                chars[7 + i * 2] = HexChars[b >> 4];
                chars[7 + i * 2 + 1] = HexChars[b & 0x0f];
            }
            return new string(chars);
        }

        private DogJsonValue? CheckAllowedFields(DogJsonValue request, string op, params string[] allowed)
        {
            var map = request.AsObject();
            foreach (var key in map.Keys)
            {
                if (string.Equals(key, "op", StringComparison.Ordinal)) continue;
                var found = false;
                for (var i = 0; i < allowed.Length; i++)
                {
                    if (string.Equals(key, allowed[i], StringComparison.Ordinal))
                    {
                        found = true;
                        break;
                    }
                }
                if (!found) return ErrorReply("usage", $"{op} takes no field {key}");
            }
            return null;
        }

        private DogJsonValue ErrorReply(string kind, string message)
        {
            var err = DogJsonValue.Object()
                .Set("kind", DogJsonValue.FromString(kind))
                .Set("message", DogJsonValue.FromString(message));
            if (live) err.Set("tick", DogJsonValue.FromInt64(Tick));
            return DogJsonValue.Object()
                .Set("ok", DogJsonValue.False)
                .Set("error", err);
        }
    }

    public sealed class DogTcpServer : IDisposable
    {
        private readonly Func<IDogBridgeHandler> createHandler;
        private readonly TcpListener listener;
        private readonly List<TcpClient> clients = new List<TcpClient>();
        private readonly object gate = new object();
        private Thread? acceptThread;
        private volatile bool running;

        public DogTcpServer(Func<IDogBridgeHandler> createHandler, int port = 0)
        {
            this.createHandler = createHandler ?? throw new ArgumentNullException(nameof(createHandler));
            listener = new TcpListener(IPAddress.Loopback, port);
        }

        public int Port { get; private set; }

        public void Start()
        {
            if (running) return;
            running = true;
            listener.Start();
            Port = ((IPEndPoint)listener.LocalEndpoint).Port;
            acceptThread = new Thread(AcceptLoop) { IsBackground = true };
            acceptThread.Start();
        }

        public static void ServeStream(Stream stream, IDogBridgeHandler handler)
        {
            if (stream == null) throw new ArgumentNullException(nameof(stream));
            if (handler == null) throw new ArgumentNullException(nameof(handler));
            var utf8NoBom = new UTF8Encoding(false);
            using var reader = new StreamReader(stream, utf8NoBom, false, 4096, leaveOpen: true);
            using var writer = new StreamWriter(stream, utf8NoBom, 4096, leaveOpen: true) { NewLine = "\n", AutoFlush = true };
            ServeText(reader, writer, handler);
        }

        public static void ServeText(TextReader reader, TextWriter writer, IDogBridgeHandler handler)
        {
            if (reader == null) throw new ArgumentNullException(nameof(reader));
            if (writer == null) throw new ArgumentNullException(nameof(writer));
            if (handler == null) throw new ArgumentNullException(nameof(handler));
            while (true)
            {
                var line = reader.ReadLine();
                if (line == null) break;
                var trimmed = line.Trim();
                if (trimmed.Length == 0) continue;
                var reply = handler.HandleLine(trimmed, out var shouldClose);
                writer.Write(reply);
                writer.Write('\n');
                writer.Flush();
                if (shouldClose) break;
            }
        }

        private void AcceptLoop()
        {
            while (running)
            {
                TcpClient client;
                try
                {
                    client = listener.AcceptTcpClient();
                }
                catch (SocketException)
                {
                    break;
                }
                catch (ObjectDisposedException)
                {
                    break;
                }
                lock (gate)
                {
                    if (!running)
                    {
                        client.Dispose();
                        break;
                    }
                    clients.Add(client);
                }
                var worker = new Thread(() => HandleClient(client)) { IsBackground = true };
                worker.Start();
            }
        }

        private void HandleClient(TcpClient client)
        {
            try
            {
                using var stream = client.GetStream();
                ServeStream(stream, createHandler());
            }
            catch (IOException)
            {
            }
            catch (SocketException)
            {
            }
            catch (ObjectDisposedException)
            {
            }
            finally
            {
                lock (gate)
                {
                    clients.Remove(client);
                }
                client.Dispose();
            }
        }

        public void Stop()
        {
            if (!running) return;
            running = false;
            try
            {
                listener.Stop();
            }
            catch (SocketException)
            {
            }
            List<TcpClient> snapshot;
            lock (gate)
            {
                snapshot = new List<TcpClient>(clients);
                clients.Clear();
            }
            for (var i = 0; i < snapshot.Count; i++)
            {
                snapshot[i].Dispose();
            }
            acceptThread?.Join(2000);
        }

        public void Dispose() => Stop();
    }
}
