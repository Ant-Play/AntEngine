using System;
using System.Collections.Concurrent;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Threading;

namespace Ant.Managed;

[StructLayout(LayoutKind.Sequential)]
public readonly struct ActorHandle
{
    private readonly ulong scene;
    private readonly uint index;
    private readonly uint generation;

    public bool IsValid => scene != 0 && generation != 0;
    internal ulong CommandResultBits => scene;
}

public abstract class GameComponent
{
    public virtual void OnCreate(GameCall game) { }
    public virtual void OnBeginPlay(GameCall game) { }
    public virtual void OnTick(GameCall game) { }
    public virtual void OnEndPlay(GameCall game) { }
    public virtual void OnDestroy(GameCall game) { }
    public virtual void OnInteract(GameCall game) { }
    public virtual void OnTriggerEnter(GameCall game) { }
    public virtual void OnTriggerLeave(GameCall game) { }
    public virtual void OnPrompt(GameCall game) { }
}

[AttributeUsage(AttributeTargets.Class, Inherited = false)]
public sealed class ComponentAttribute(string id, string displayName = "") : Attribute
{
    public string Id { get; } = id;
    public string DisplayName { get; } = displayName;
}

[AttributeUsage(AttributeTargets.Field, Inherited = false)]
public sealed class FieldAttribute(string id, string displayName = "", object? defaultValue = null) : Attribute
{
    public string Id { get; } = id;
    public string DisplayName { get; } = displayName;
    public object? DefaultValue { get; } = defaultValue;
}

public readonly record struct ActorReference(string? Id)
{
    public ActorHandle Resolve(GameCall game) => string.IsNullOrEmpty(Id) ? default : game.FindActor(Id);
}

public readonly record struct AssetReference(string? Path);

internal static class ComponentMetadata
{
    private sealed record FieldDescription(FieldInfo Field, FieldAttribute Attribute, string Kind, object? Default);

    private sealed record TypeDescription(
        Type Type, string Id, string DisplayName, bool Legacy, FieldDescription[] Fields);

    private static readonly Lazy<TypeDescription[]> descriptions = new(DescribeTypes);

    internal static string WriteSchema() => JsonSerializer.Serialize(new
    {
        version = 1,
        types = descriptions.Value.Select(type => new
        {
            id = type.Id,
            displayName = type.DisplayName,
            clrType = type.Type.FullName,
            legacy = type.Legacy,
            fields = type.Fields.Select(field => new
            {
                id = field.Attribute.Id,
                displayName = DisplayName(field.Attribute.DisplayName, field.Field.Name),
                kind = field.Kind,
                @default = field.Default
            })
        })
    });

    internal static GameComponent Create(string name, JsonElement arguments)
    {
        if (!name.StartsWith('@'))
        {
            // The v1 sidecar API invokes the original CLR type and constructor.
            Type legacy = typeof(GameComponent).Assembly.GetType(name, throwOnError: true)!;
            if (!legacy.IsSubclassOf(typeof(GameComponent)) || legacy.IsAbstract)
                throw new InvalidOperationException($"{name} must derive from GameComponent.");
            return (GameComponent)Activator.CreateInstance(legacy, arguments.Clone())!;
        }

        var type = descriptions.Value.SingleOrDefault(candidate => candidate.Id == name[1..])
            ?? throw new InvalidOperationException($"Managed component ID {name[1..]} is missing.");
        var script = (GameComponent)(type.Type.GetConstructor(Type.EmptyTypes) != null
            ? Activator.CreateInstance(type.Type)!
            : Activator.CreateInstance(type.Type, arguments.Clone())!);
        foreach (var field in type.Fields)
        {
            if (!arguments.TryGetProperty(field.Attribute.Id, out var value))
                throw new InvalidOperationException($"Managed field {field.Attribute.Id} is missing from the instance.");
            field.Field.SetValue(script, ReadField(field.Kind, value));
        }
        return script;
    }

    private static TypeDescription[] DescribeTypes()
    {
        var result = new System.Collections.Generic.List<TypeDescription>();
        foreach (Type type in typeof(GameComponent).Assembly.GetTypes())
        {
            if (type.IsAbstract || !type.IsSubclassOf(typeof(GameComponent)))
                continue;
            var declaration = type.GetCustomAttribute<ComponentAttribute>();
            bool legacy = declaration == null;
            bool hasLegacyConstructor = type.GetConstructor(new[] { typeof(JsonElement) }) != null;
            if (legacy && !hasLegacyConstructor)
                continue;
            if (type.ContainsGenericParameters ||
                (!hasLegacyConstructor && type.GetConstructor(Type.EmptyTypes) == null))
                throw new InvalidOperationException($"{type.FullName} needs a public parameterless or JsonElement constructor.");
            string id = declaration?.Id ?? type.FullName!;
            if (!legacy)
                RequireId(id, type.FullName!);
            var fields = legacy ? Array.Empty<FieldDescription>() : DescribeFields(type);
            result.Add(new(type, id, DisplayName(declaration?.DisplayName ?? "", type.Name), legacy, fields));
        }
        var types = result.OrderBy(type => type.Id, StringComparer.Ordinal).ToArray();
        if (types.Select(type => type.Id).Distinct(StringComparer.Ordinal).Count() != types.Length)
            throw new InvalidOperationException("Component declarations contain a duplicate stable ID.");
        return types;
    }

    private static FieldDescription[] DescribeFields(Type type)
    {
        var result = new System.Collections.Generic.List<FieldDescription>();
        for (Type? current = type; current != typeof(GameComponent); current = current!.BaseType)
        {
            foreach (var field in current!.GetFields(BindingFlags.Instance | BindingFlags.Static |
                BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
            {
                var declaration = field.GetCustomAttribute<FieldAttribute>();
                if (declaration == null)
                    continue;
                string path = $"{type.FullName}.{field.Name}";
                RequireId(declaration.Id, path);
                if (field.IsStatic || field.IsInitOnly)
                    throw new InvalidOperationException($"{path} must be a writable instance field.");
                string kind = Kind(field.FieldType, path);
                result.Add(new(field, declaration, kind, FieldDefault(kind, declaration.DefaultValue, path)));
            }
        }
        var fields = result.OrderBy(field => field.Attribute.Id, StringComparer.Ordinal).ToArray();
        if (fields.Select(field => field.Attribute.Id).Distinct(StringComparer.Ordinal).Count() != fields.Length)
            throw new InvalidOperationException($"{type.FullName} declares a duplicate stable field ID.");
        return fields;
    }

    private static void RequireId(string id, string context)
    {
        if (string.IsNullOrEmpty(id) || id.Length > 128 || id.Any(c => !char.IsAsciiLetterOrDigit(c) &&
            c != '_' && c != '-' && c != '.'))
            throw new InvalidOperationException($"{context} needs a stable ID using letters, digits, '.', '-' or '_'.");
    }

    private static string DisplayName(string name, string fallback) => string.IsNullOrEmpty(name) ? fallback : name;

    private static string Kind(Type type, string path) =>
        type == typeof(bool) ? "bool" :
        type == typeof(int) ? "int32" :
        type == typeof(long) ? "int64" :
        type == typeof(float) ? "float32" :
        type == typeof(double) ? "float64" :
        type == typeof(string) ? "string" :
        type == typeof(ActorReference) ? "actor" :
        type == typeof(AssetReference) ? "asset" :
        throw new InvalidOperationException($"{path} has unsupported field type {type}.");

    private static object? FieldDefault(string kind, object? value, string path)
    {
        return (kind, value) switch
        {
            ("bool", null) => false,
            ("bool", bool flag) => flag,
            ("int32", null) => 0,
            ("int32", int number) => number,
            ("int64", null) => 0L,
            ("int64", int number) => (long)number,
            ("int64", long number) => number,
            ("float32", null) => 0f,
            ("float32", int number) => (float)number,
            ("float32", float number) when float.IsFinite(number) => number,
            ("float64", null) => 0d,
            ("float64", int number) => (double)number,
            ("float64", long number) => (double)number,
            ("float64", float number) when float.IsFinite(number) => (double)number,
            ("float64", double number) when double.IsFinite(number) => number,
            ("string", null) => "",
            ("string", string text) => text,
            ("actor" or "asset", null) => null,
            _ => throw new InvalidOperationException($"{path} has an incompatible default value for {kind}.")
        };
    }

    private static object ReadField(string kind, JsonElement value)
    {
        return kind switch
        {
            "bool" => value.GetBoolean(),
            "int32" => value.GetInt32(),
            "int64" => value.GetInt64(),
            "float32" => value.GetSingle(),
            "float64" => value.GetDouble(),
            "string" => value.GetString()!,
            "actor" => new ActorReference(value.GetString()),
            "asset" => new AssetReference(value.GetString()),
            _ => throw new InvalidOperationException($"Unknown managed field kind {kind}.")
        };
    }
}

public enum LocalAxis { X, Y, Z }

internal enum Command : uint
{
    IsAlive, FindActor, DestroyActor, TranslateActor, SetBlocking, RequestScene,
    ReadState, WriteState, SaveCheckpoint, Emit, SetPrompt, RemoveComponent, PrefetchScene, CancelPrefetch,
    SpawnPrefab, ReadInt32, WriteInt32, ReadDouble, WriteDouble, ReadObjectReference, WriteObjectReference,
    PlayAnimation, SetHeading, Player, ReadPosition, SeekAnimation, BeginView, EndView, HasView, QueueCheckpoint,
    SetLocalMeshRotation, PrepareForMotion, ShowMessage
}

[StructLayout(LayoutKind.Sequential)]
internal struct ManagedInput
{
    internal int MoveForward;
    internal int MoveRight;
    internal int LookX;
    internal int LookY;
    internal uint Interact;
    internal uint MotionFlags;
}

[StructLayout(LayoutKind.Sequential)]
internal unsafe struct Call
{
    internal uint Version;
    internal uint Size;
    internal uint Event;
    internal uint Begun;
    internal ulong Component;
    internal ActorHandle Owner;
    internal ActorHandle Other;
    internal ManagedInput Input;
    internal double DeltaSeconds;
    internal byte* Type;
    internal byte* Arguments;
    internal byte* StableActorId;
    internal void* Context;
    internal delegate* unmanaged[Cdecl]<void*, uint, ActorHandle, byte*, byte*, double, double, double, ActorHandle*, int>
        NativeCommand;
    internal byte* Error;
    internal uint ErrorCapacity;
}

public sealed unsafe class GameCall
{
    private Call* call;
    private readonly int threadId = Environment.CurrentManagedThreadId;

    internal GameCall(Call* value)
    {
        call = value;
        Owner = value->Owner;
        Other = value->Other;
        StableActorId = Marshal.PtrToStringUTF8((IntPtr)value->StableActorId)!;
        DeltaSeconds = value->DeltaSeconds;
        MoveForward = value->Input.MoveForward;
        MoveRight = value->Input.MoveRight;
        LookX = value->Input.LookX;
        LookY = value->Input.LookY;
        InteractPressed = value->Input.Interact != 0;
        JumpPressed = (value->Input.MotionFlags & 1) != 0;
        SprintHeld = (value->Input.MotionFlags & 2) != 0;
        PlayerGrounded = (value->Input.MotionFlags & 4) != 0;
    }

    public ActorHandle Owner { get; }
    public ActorHandle Other { get; }
    public string StableActorId { get; }
    public double DeltaSeconds { get; }
    public int MoveForward { get; }
    public int MoveRight { get; }
    public int LookX { get; }
    public int LookY { get; }
    public bool InteractPressed { get; }
    public bool JumpPressed { get; }
    public bool SprintHeld { get; }
    public bool PlayerGrounded { get; }

    public ActorHandle Player
    {
        get
        {
            ActorHandle value = default;
            Run(Command.Player, result: &value);
            return value;
        }
    }

    public bool TryGetPosition(ActorHandle actor, out double x, out double y, out double z)
    {
        // The bridge has a fixed-size return slot. Do not pass a managed
        // object or a larger struct through the established callback ABI.
        ActorHandle first = default, second = default, third = default;
        bool ok = Run(Command.ReadPosition, actor, x: 0, result: &first) != 0 &&
                  Run(Command.ReadPosition, actor, x: 1, result: &second) != 0 &&
                  Run(Command.ReadPosition, actor, x: 2, result: &third) != 0;
        x = BitConverter.UInt64BitsToDouble(first.CommandResultBits);
        y = BitConverter.UInt64BitsToDouble(second.CommandResultBits);
        z = BitConverter.UInt64BitsToDouble(third.CommandResultBits);
        return ok;
    }

    public bool SeekAnimation(ActorHandle actor, string clip, double seconds, bool hold = false) =>
        Run(Command.SeekAnimation, actor, key: clip, x: seconds, y: hold ? 1 : 0) != 0;

    public bool BeginView(ActorHandle eye, double yawDegrees, double pitchDegrees, double duration = .28) =>
        Run(Command.BeginView, eye, x: yawDegrees, y: pitchDegrees, z: duration) != 0;
    public bool EndView(ActorHandle eye) => Run(Command.EndView, eye) != 0;
    public bool HasView(ActorHandle eye) => Run(Command.HasView, eye) != 0;

    public bool IsAlive(ActorHandle actor) => Run(Command.IsAlive, actor) != 0;
    public ActorHandle FindActor(string id)
    {
        ActorHandle result = default;
        Run(Command.FindActor, key: id, result: &result);
        return result;
    }

    public bool Destroy(ActorHandle actor) => Run(Command.DestroyActor, actor) != 0;
    public ActorHandle SpawnPrefab(string prefabAsset, double x = 0, double y = 0, double z = 0)
    {
        ActorHandle result = default;
        Run(Command.SpawnPrefab, key: prefabAsset, x: x, y: y, z: z, result: &result);
        return result;
    }

    public ActorHandle SpawnPrefab(string prefabAsset, ActorHandle anchor, double x = 0,
        double y = 0, double z = 0)
    {
        if (!anchor.IsValid)
            return default;
        ActorHandle result = default;
        Run(Command.SpawnPrefab, actor: anchor, key: prefabAsset, x: x, y: y, z: z, result: &result);
        return result;
    }

    public bool TryReadInt32(string key, out int value)
    {
        ActorHandle result = default;
        bool found = Run(Command.ReadInt32, key: key, result: &result) != 0;
        value = unchecked((int)result.CommandResultBits);
        return found;
    }

    public bool WriteInt32(string key, int value) => Run(Command.WriteInt32, key: key, x: value) != 0;

    public bool TryReadDouble(string key, out double value)
    {
        ActorHandle result = default;
        bool found = Run(Command.ReadDouble, key: key, result: &result) != 0;
        value = BitConverter.Int64BitsToDouble(unchecked((long)result.CommandResultBits));
        return found;
    }

    public bool WriteDouble(string key, double value) => Run(Command.WriteDouble, key: key, x: value) != 0;

    public ActorHandle ReadObjectReference(string key)
    {
        ActorHandle result = default;
        Run(Command.ReadObjectReference, key: key, result: &result);
        return result;
    }

    public bool WriteObjectReference(string key, ActorHandle actor) =>
        Run(Command.WriteObjectReference, actor, key: key) != 0;

    public bool Translate(ActorHandle actor, double x, double y, double z) =>
        Run(Command.TranslateActor, actor, x: x, y: y, z: z) != 0;
    public bool PlayAnimation(ActorHandle actor, string clip, double fadeSeconds = 0.16) =>
        Run(Command.PlayAnimation, actor, key: clip, x: fadeSeconds) != 0;
    /// <summary>
    /// Set the absolute parent-space rotation of a leaf mesh owned by this actor.
    /// The component ID is the one in the authored scene. Position and scale are preserved.
    /// </summary>
    public bool SetLocalMeshRotation(string componentId, LocalAxis axis, double degrees) =>
        Run(Command.SetLocalMeshRotation, Owner, key: componentId, x: (int)axis, y: degrees) != 0;

    /// <summary>Declare all owner meshes as movable before the first rendered frame.</summary>
    public bool PrepareForMotion() => Run(Command.PrepareForMotion, Owner) != 0;

    public bool SetHeading(ActorHandle actor, double yawDegrees) =>
        Run(Command.SetHeading, actor, x: yawDegrees) != 0;
    public bool SetBlocking(ActorHandle actor, bool enable) =>
        Run(Command.SetBlocking, actor, x: enable ? 1 : 0) != 0;
    public bool RequestScene(string sceneId) => Run(Command.RequestScene, key: sceneId) != 0;
    public bool PrefetchScene(string sceneId) => Run(Command.PrefetchScene, key: sceneId) != 0;
    public bool CancelPrefetch(string sceneId) => Run(Command.CancelPrefetch, key: sceneId) != 0;
    public bool ReadState(string key) => Run(Command.ReadState, key: key) != 0;
    public void WriteState(string key, bool value) => Run(Command.WriteState, key: key, x: value ? 1 : 0);
    public void SaveCheckpoint() => Run(Command.SaveCheckpoint);

    // Snapshot at the end of the fixed tick. CheckpointSaved and
    // CheckpointFailed are delivered only after the file transaction finishes.
    public bool QueueCheckpoint() => Run(Command.QueueCheckpoint) != 0;
    public void Emit(string name, string value = "") => Run(Command.Emit, Owner, name, value);
    // Show a timed message outside interaction callbacks. Time advances on simulation steps.
    public void ShowMessage(string text, double seconds = 2.5) => Run(Command.ShowMessage, value: text, x: seconds);
    public void SetPrompt(string text) => Run(Command.SetPrompt, value: text);
    public bool RemoveThisComponent() => Run(Command.RemoveComponent, Owner, key: GetCallId()) != 0;

    internal void Close() => call = null;

    private string GetCallId()
    {
        EnsureActive();
        return call->Component.ToString(System.Globalization.CultureInfo.InvariantCulture);
    }

    private void EnsureActive()
    {
        if (Environment.CurrentManagedThreadId != threadId || call == null)
            throw new InvalidOperationException("The native game call has ended or is on another thread.");
    }

    private int Run(Command command, ActorHandle actor = default, string? key = null, string? value = null,
        double x = 0, double y = 0, double z = 0, ActorHandle* result = null)
    {
        EnsureActive();
        if (key?.Contains('\0') == true || value?.Contains('\0') == true)
            throw new ArgumentException("Native command strings cannot contain NUL.");
        byte[]? keyBytes = key == null ? null : Encoding.UTF8.GetBytes(key + '\0');
        byte[]? valueBytes = value == null ? null : Encoding.UTF8.GetBytes(value + '\0');
        fixed (byte* nativeKey = keyBytes, nativeValue = valueBytes)
        {
            int status = call->NativeCommand(call->Context, (uint)command, actor, nativeKey, nativeValue,
                x, y, z, result);
            return status >= 0 ? status : throw new InvalidOperationException($"Native command {command} failed.");
        }
    }
}

public static unsafe class EntryPoint
{
    private const uint AbiVersion = 1;
    private static readonly ConcurrentDictionary<ulong, GameComponent> components = new();
    private static int liveCount;

    public static int Main(string[] arguments)
    {
        try
        {
            if (arguments.Length != 2 || arguments[0] != "--ant-managed-schema")
                throw new ArgumentException("Expected --ant-managed-schema followed by the schema output path.");
            File.WriteAllText(arguments[1], ComponentMetadata.WriteSchema(), new UTF8Encoding(false));
            return 0;
        }
        catch (Exception exception)
        {
            Console.Error.WriteLine(exception.GetBaseException().Message);
            return 1;
        }
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int DescribeRuntime(byte* buffer, uint capacity)
    {
        try
        {
            string description = RuntimeInformation.FrameworkDescription;
            if (buffer == null || capacity == 0 || capacity > int.MaxValue ||
                Encoding.UTF8.GetByteCount(description) >= capacity)
                return -1;
            int count = Encoding.UTF8.GetBytes(description, new Span<byte>(buffer, (int)capacity));
            buffer[count] = 0;
            return 0;
        }
        catch (Exception)
        {
            return -1;
        }
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int Dispatch(void* nativeCall)
    {
        Call* call = (Call*)nativeCall;
        if (call == null || call->Version != AbiVersion || call->Size != sizeof(Call))
            return -2;
        if (call->Event == 9)
            return Volatile.Read(ref liveCount);

        GameCall? context = null;
        try
        {
            context = new GameCall(call);
            if (call->Event == 0)
            {
                string name = Marshal.PtrToStringUTF8((IntPtr)call->Type)!;
                using var args = JsonDocument.Parse(Marshal.PtrToStringUTF8((IntPtr)call->Arguments)!);
                var script = ComponentMetadata.Create(name, args.RootElement);
                script.OnCreate(context);
                if (!components.TryAdd(call->Component, script))
                    throw new InvalidOperationException("Managed instance ID is already registered.");
                Interlocked.Increment(ref liveCount);
                return 0;
            }

            if (!components.TryGetValue(call->Component, out GameComponent? component))
                return call->Event == 4 ? 0 : -3;

            switch (call->Event)
            {
                case 1: component.OnBeginPlay(context); break;
                case 2: component.OnTick(context); break;
                case 3: component.OnEndPlay(context); break;
                case 4:
                    if (components.TryRemove(call->Component, out _))
                        Interlocked.Decrement(ref liveCount);
                    component.OnDestroy(context);
                    break;
                case 5: component.OnInteract(context); break;
                case 6: component.OnTriggerEnter(context); break;
                case 7: component.OnTriggerLeave(context); break;
                case 8: component.OnPrompt(context); break;
                default: throw new InvalidOperationException($"Unknown managed event {call->Event}.");
            }
            return 0;
        }
        catch (Exception exception)
        {
            try { WriteError(call, exception.GetBaseException().Message); }
            catch (Exception)
            {
                if (call->Error != null && call->ErrorCapacity > 0)
                    call->Error[0] = 0;
            }
            return -1;
        }
        finally
        {
            context?.Close();
        }
    }

    private static void WriteError(Call* call, string message)
    {
        if (call->Error == null || call->ErrorCapacity == 0)
            return;
        var buffer = new Span<byte>(call->Error, (int)call->ErrorCapacity);
        Encoding.UTF8.GetEncoder().Convert(message, buffer[..^1], true, out _, out int count, out _);
        buffer[count] = 0;
    }
}
