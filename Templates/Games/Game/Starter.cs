using System;
using Ant.Managed;

namespace Starter;

// Only the controller moves the player. This script observes the result of the fixed step.
[Component("starter.courier", "Courier animation")]
public sealed class Courier : GameComponent
{
    private double x, y;
    private string pose = "";

    public override void OnBeginPlay(GameCall game)
    {
        game.TryGetPosition(game.Owner, out x, out y, out _);
        ChangePose(game, "Idle");
    }

    public override void OnTick(GameCall game)
    {
        if (!game.TryGetPosition(game.Owner, out var nx, out var ny, out _)) return;
        var dt = Math.Max(0.0001, game.DeltaSeconds);
        var speed = Math.Sqrt((nx-x)*(nx-x) + (ny-y)*(ny-y)) / dt;
        var next = !game.PlayerGrounded ? "Jump" :
                   speed > 4.7 ? "Run" : speed > 0.18 ? "Walk" : "Idle";
        ChangePose(game, next);
        x = nx;
        y = ny;
    }

    private void ChangePose(GameCall game, string next)
    {
        if (pose == next || !game.PlayAnimation(game.Owner, next, 0.12)) return;
        pose = next;
        game.Emit("CourierPose", pose);
    }
}

// Walk through the illuminated arch to complete a lap.
[Component("starter.finish", "Finish gate")]
public sealed class Finish : GameComponent
{
    public override void OnTriggerEnter(GameCall game)
    {
        game.TryReadInt32("course/laps", out var laps);
        game.WriteInt32("course/laps", ++laps);
        game.ShowMessage($"Lap {laps} complete", 3);
        game.Emit("LapCompleted", laps.ToString());
    }
}
