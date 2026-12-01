using System;
using System.Collections.Concurrent;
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

internal enum Command : uint
{
    IsAlive, FindActor, DestroyActor, TranslateActor, SetBlocking, RequestScene,
    ReadState, WriteState, SaveCheckpoint, Emit, SetPrompt, RemoveComponent, PrefetchScene, CancelPrefetch
}

[StructLayout(LayoutKind.Sequential)]
internal struct ManagedInput
{
    internal int MoveForward;
    internal int MoveRight;
    internal int LookX;
    internal int LookY;
    internal uint Interact;
    internal uint Reserved;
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

    public bool IsAlive(ActorHandle actor) => Run(Command.IsAlive, actor) != 0;
    public ActorHandle FindActor(string id)
    {
        ActorHandle result = default;
        Run(Command.FindActor, key: id, result: &result);
        return result;
    }

    public bool Destroy(ActorHandle actor) => Run(Command.DestroyActor, actor) != 0;
    public bool Translate(ActorHandle actor, double x, double y, double z) =>
        Run(Command.TranslateActor, actor, x: x, y: y, z: z) != 0;
    public bool SetBlocking(ActorHandle actor, bool enable) =>
        Run(Command.SetBlocking, actor, x: enable ? 1 : 0) != 0;
    public bool RequestScene(string sceneId) => Run(Command.RequestScene, key: sceneId) != 0;
    public bool PrefetchScene(string sceneId) => Run(Command.PrefetchScene, key: sceneId) != 0;
    public bool CancelPrefetch(string sceneId) => Run(Command.CancelPrefetch, key: sceneId) != 0;
    public bool ReadState(string key) => Run(Command.ReadState, key: key) != 0;
    public void WriteState(string key, bool value) => Run(Command.WriteState, key: key, x: value ? 1 : 0);
    public void SaveCheckpoint() => Run(Command.SaveCheckpoint);
    public void Emit(string name, string value = "") => Run(Command.Emit, Owner, name, value);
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
                Type type = typeof(EntryPoint).Assembly.GetType(name, throwOnError: true)!;
                if (!type.IsSubclassOf(typeof(GameComponent)) || type.IsAbstract)
                    throw new InvalidOperationException($"{name} must derive from GameComponent.");
                using var args = JsonDocument.Parse(Marshal.PtrToStringUTF8((IntPtr)call->Arguments)!);
                var script = (GameComponent)Activator.CreateInstance(type, args.RootElement.Clone())!;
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
