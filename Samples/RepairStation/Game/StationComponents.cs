using System;
using System.Text.Json;
using Ant.Managed;

namespace RepairStation;

public abstract class StationComponent(JsonElement args) : GameComponent
{
    protected string GetString(string name, string fallback = "") =>
        args.TryGetProperty(name, out var value) ? value.GetString() ?? fallback : fallback;

    protected double GetNumber(string name, double fallback) =>
        args.TryGetProperty(name, out var value) ? value.GetDouble() : fallback;

    protected bool GetBool(string name, bool fallback) =>
        args.TryGetProperty(name, out var value) ? value.GetBoolean() : fallback;

    protected static string[] ReadStateKeys(JsonElement arguments, string field)
    {
        if (!arguments.TryGetProperty(field, out var entries))
            return Array.Empty<string>();
        var keys = new string[entries.GetArrayLength()];
        int index = 0;
        foreach (var entry in entries.EnumerateArray())
            keys[index++] = RequireStateKey(entry.GetString(), field);
        return keys;
    }

    protected static string RequireStateKey(string? key, string field)
    {
        if (string.IsNullOrWhiteSpace(key) || System.Text.Encoding.UTF8.GetByteCount(key) > 256 || key.Contains('\0'))
            throw new ArgumentException($"{field} needs a nonempty state key of at most 256 UTF-8 bytes.");
        return key;
    }

    protected static bool HasAllStates(GameCall game, string[] keys)
    {
        foreach (string key in keys)
        {
            if (!game.ReadState(key))
                return false;
        }
        return true;
    }
}

[Component("RepairStation.Part", "Replacement part")]
public sealed class Part(JsonElement args) : StationComponent(args)
{
    public override void OnBeginPlay(GameCall game)
    {
        if (game.ReadState($"collected/{game.StableActorId}"))
            game.Destroy(game.Owner);
    }

    public override void OnPrompt(GameCall game) => game.SetPrompt(GetString("prompt", "按 E 拾取零件"));

    public override void OnInteract(GameCall game)
    {
        string key = $"collected/{game.StableActorId}";
        if (game.ReadState(key))
            return;
        game.WriteState(key, true);
        game.Emit("PartCollected");
        game.Destroy(game.Owner);
    }
}

public abstract class GatedComponent : StationComponent
{
    [Field("requires", "Required part")]
    public ActorReference RequiredPart;

    protected GatedComponent(JsonElement args) : base(args) => RequiredPart = new(GetString("requires"));
    protected bool RequirementMet(GameCall game) =>
        string.IsNullOrEmpty(RequiredPart.Id) || game.ReadState($"collected/{RequiredPart.Id}");
}

[Component("RepairStation.Door", "Pressure door")]
public sealed class Door : GatedComponent
{
    [Field("openX", "Open offset X")] public double OpenX;
    [Field("openY", "Open offset Y")] public double OpenY;
    [Field("openZ", "Open offset Z", 2.4)] public double OpenZ;

    public Door(JsonElement args) : base(args)
    {
        OpenX = GetNumber("openX", 0);
        OpenY = GetNumber("openY", 0);
        OpenZ = GetNumber("openZ", 2.4);
    }

    private static string Key(GameCall game) => $"opened/{game.StableActorId}";

    private void MoveDoor(GameCall game)
    {
        if (!game.Translate(game.Owner, OpenX, OpenY, OpenZ)
            || !game.SetBlocking(game.Owner, false))
            throw new InvalidOperationException("The door needs a root transform and a blocking collider.");
    }

    public override void OnBeginPlay(GameCall game)
    {
        if (game.ReadState(Key(game)))
            MoveDoor(game);
    }

    public override void OnPrompt(GameCall game)
    {
        if (!game.ReadState(Key(game)))
            game.SetPrompt(RequirementMet(game) ? GetString("prompt", "按 E 开门")
                : GetString("blockedPrompt", "需要先拾取零件"));
    }

    public override void OnInteract(GameCall game)
    {
        if (!RequirementMet(game) || game.ReadState(Key(game)))
            return;
        MoveDoor(game);
        game.WriteState(Key(game), true);
        game.Emit("DoorOpened");
    }
}

public sealed class Checkpoint(JsonElement args) : StationComponent(args)
{
    public override void OnPrompt(GameCall game) => game.SetPrompt(GetString("prompt", "按 E 保存检查点"));

    private void Prefetch(GameCall game)
    {
        string scene = GetString("prefetch");
        if (scene.Length > 0)
            game.PrefetchScene(scene);
    }

    public override void OnInteract(GameCall game)
    {
        Prefetch(game);
        game.SaveCheckpoint();
    }

    public override void OnTriggerEnter(GameCall game)
    {
        Prefetch(game);
        if (GetBool("onEnter", true))
            game.SaveCheckpoint();
    }

    public override void OnTriggerLeave(GameCall game)
    {
        string scene = GetString("prefetch");
        if (scene.Length > 0 && GetBool("cancelPrefetchOnLeave", false))
            game.CancelPrefetch(scene);
    }
}

[Component("RepairStation.ServicePanel", "Service panel")]
public sealed class ServicePanel(JsonElement args) : GatedComponent(args)
{
    private readonly string[] requiredStates = ReadStateKeys(args, "requiresState");
    private string state = "";

    public override void OnCreate(GameCall game) =>
        state = RequireStateKey(GetString("stateKey", $"serviced/{game.StableActorId}"), "stateKey");

    private bool CanService(GameCall game) => RequirementMet(game) && HasAllStates(game, requiredStates);

    public override void OnPrompt(GameCall game)
    {
        if (game.ReadState(state))
        {
            game.SetPrompt(GetString("successPrompt", "已完成检修"));
            return;
        }
        game.SetPrompt(CanService(game) ? GetString("prompt", "按 E 检修")
            : GetString("blockedPrompt", "请先完成前置检查"));
    }

    public override void OnInteract(GameCall game)
    {
        if (game.ReadState(state) || !CanService(game))
            return;
        game.WriteState(state, true);
        game.Emit("PanelServiced", GetString("notice", "检修完成"));
    }
}

[Component("RepairStation.Exit", "Exit")]
public sealed class Exit(JsonElement args) : GatedComponent(args)
{
    private readonly string[] endingRequirements = ReadStateKeys(args, "endingRequires");

    private void ExitArea(GameCall game)
    {
        if (!RequirementMet(game))
            return;
        string target = GetString("target");
        if (target.Length != 0)
        {
            if (game.RequestScene(target))
                game.Emit("AreaRequested", target);
            return;
        }

        const string key = "completed";
        bool fullyServiced = endingRequirements.Length > 0 && HasAllStates(game, endingRequirements);
        if (game.ReadState(key))
        {
            if (fullyServiced && !game.ReadState("ending/fullyServiced"))
            {
                game.WriteState("ending/fullyServiced", true);
                game.SaveCheckpoint();
                game.Emit("EndingFullyServiced", GetString("fullyServicedNotice", "维修站全部检修完成"));
            }
            return;
        }
        if (endingRequirements.Length > 0)
            game.WriteState("ending/fullyServiced", fullyServiced);
        game.WriteState(key, true);
        game.SaveCheckpoint();
        game.Emit("LevelCompleted");
        if (endingRequirements.Length > 0)
        {
            game.Emit(fullyServiced ? "EndingFullyServiced" : "EndingMainRoute",
                fullyServiced ? GetString("fullyServicedNotice", "维修站全部检修完成")
                    : GetString("mainRouteNotice", "主线路已恢复"));
        }
    }

    public override void OnPrompt(GameCall game) => game.SetPrompt(RequirementMet(game)
        ? GetString("prompt", "按 E 继续") : GetString("blockedPrompt", "需要先拾取零件"));
    public override void OnInteract(GameCall game) => ExitArea(game);
    public override void OnTriggerEnter(GameCall game)
    {
        if (GetBool("onEnter", false))
            ExitArea(game);
    }
}
