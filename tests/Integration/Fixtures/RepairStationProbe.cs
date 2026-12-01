using System;
using System.Text.Json;
using Ant.Managed;

namespace RepairStation.Validation;

public sealed class Probe(JsonElement args) : GameComponent
{
    private readonly string mode = args.GetProperty("mode").GetString()!;
    private static ActorHandle retiredActor;
    private int ticks;

    public override void OnBeginPlay(GameCall game)
    {
        if (mode == "remember")
        {
            if (!game.IsAlive(game.Owner))
                throw new InvalidOperationException("The original scene handle should resolve.");
            retiredActor = game.Owner;
        }
        if (mode == "validate")
        {
            if (!retiredActor.IsValid || game.IsAlive(retiredActor) || game.Translate(retiredActor, 0, 0, 0))
                throw new InvalidOperationException("A handle from the previous scene must be stale.");
            game.Emit("ProbeStaleHandleRejected");
        }
    }

    public override void OnTick(GameCall game)
    {
        if (mode == "remove")
        {
            if (!game.RemoveThisComponent())
                throw new InvalidOperationException("The component could not queue its own removal.");
            game.Emit("ProbeRemovalQueued");
        }
        if (mode == "fault")
            throw new InvalidOperationException("Gameplay validation fault");
        if (mode == "cycle" && ++ticks == args.GetProperty("steps").GetInt32())
        {
            if (!game.RequestScene(args.GetProperty("target").GetString()!))
                throw new InvalidOperationException("The soak scene request was rejected.");
            game.Emit("ProbeCycle");
        }
    }

    public override void OnTriggerEnter(GameCall game)
    {
        if (mode != "trigger")
            return;
        if (!game.IsAlive(game.Other) || !game.Destroy(game.Owner) || game.IsAlive(game.Owner))
            throw new InvalidOperationException("A destroyed trigger handle remained valid.");
        game.Emit("ProbeTriggerDestroyed");
    }

    public override void OnEndPlay(GameCall game) => game.Emit("ProbeEnded", mode);
    public override void OnDestroy(GameCall game) => game.Emit("ProbeUnregistered", mode);
}
