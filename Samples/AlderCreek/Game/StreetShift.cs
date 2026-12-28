using System;
using Ant.Managed;

namespace AlderCreek;

[Component("alder.streetcar", "Electric street railway")]
public sealed class Streetcar : GameComponent
{
    [Field("front", "Leading axle mesh component")] public string Front = "";
    [Field("rear", "Trailing axle mesh component")] public string Rear = "";
    [Field("radius", "Wheel radius (m)", .317)] public double Radius = .317;
    [Field("speed", "Line speed (m/s)", 3.85)] public double Speed = 3.85;

    // Displacements from the eastern limit. There is a passenger stop at
    // the diner in both directions. Neither end reverses over a crosswalk.
    private static readonly double[] Stops = { -14.46, -54.80, -14.46, 0.0 };
    private const double HalfLength = 3.38, Braking = 2.64;
    private const string Key = "alder/street/rail/";
    private double along, velocity, dwell, origin, centre;
    private int next;
    private bool waiting, failed;

    public override void OnBeginPlay(GameCall game)
    {
        if (!double.IsFinite(Radius) || Radius < .05 || !double.IsFinite(Speed) ||
            Speed <= 0 || Speed > 6 || Front == Rear ||
            !game.TryGetPosition(game.Owner, out centre, out origin, out _))
            throw new InvalidOperationException("Invalid streetcar configuration");

        if (!game.PrepareForMotion())
            throw new InvalidOperationException("Cannot prepare the railway assembly");
        dwell = 2.70;
        if (game.TryReadDouble(Key + "along", out var saved) &&
            game.TryReadInt32(Key + "next", out var index) && index >= 0 && index < Stops.Length &&
            double.IsFinite(saved) && saved >= Stops[1] && saved <= 0)
        {
            double start = Stops[(index + Stops.Length - 1) % Stops.Length];
            if (saved >= Math.Min(start, Stops[index]) && saved <= Math.Max(start, Stops[index]))
            {
                next = index;
                along = saved;
                if (!game.Translate(game.Owner, 0, along, 0))
                    throw new InvalidOperationException("Unable to restore railway position");
                if (game.TryReadDouble(Key + "dwell", out var delay) && double.IsFinite(delay))
                    dwell = Math.Clamp(delay, 0, 7.5);
                if (game.TryReadDouble(Key + "speed", out var rate) && double.IsFinite(rate))
                    velocity = Math.Clamp(rate, 0, Speed);
            }
        }
        Spin(game);
    }

    private void Spin(GameCall game)
    {
        double degrees = -along / Radius * (180 / Math.PI);
        if (!game.SetLocalMeshRotation(Front, LocalAxis.X, degrees) ||
            !game.SetLocalMeshRotation(Rear, LocalAxis.X, degrees))
            throw new InvalidOperationException("Missing railway axle");
    }

    public override void OnTick(GameCall game)
    {
        if (failed) return;
        double dt = game.DeltaSeconds;
        if (dwell > 0)
        {
            dwell = Math.Max(0, dwell - dt);
            if (dwell == 0) game.Emit("RailDeparture");
        }
        else
        {
            double remaining = Math.Abs(Stops[next] - along);
            double sign = Math.Sign(Stops[next] - along);
            double clearance = remaining;
            if (game.TryGetPosition(game.Player, out var x, out var y, out var z) && z < 3.08)
            {
                double ahead = (y - origin - along) * sign;
                // Start braking a pavement-width before a pedestrian can step onto
                // the rail. Clamp travel as well as velocity for a sudden turn.
                // Leave the crossing clear when a person is waiting at the
                // side of a car whose leading edge has already passed them.
                if (ahead >= HalfLength && Math.Abs(x - centre) < (waiting ? 2.12 : 1.92))
                    clearance = Math.Min(remaining, Math.Max(0, ahead - HalfLength - .89));
            }
            double requested = Math.Min(Speed, Math.Sqrt(2 * Braking * clearance));
            double rate = velocity + Math.Clamp(requested - velocity, -Braking * dt, 1.32 * dt);
            double travel = Math.Min(clearance, .5 * (rate + velocity) * dt);
            bool blocked = clearance < remaining && clearance < .002;
            if (blocked != waiting)
            {
                game.Emit(blocked ? "RailYield" : "RailClear");
                waiting = blocked;
            }
            velocity = blocked ? 0 : rate;
            if (travel > 0)
            {
                if (!game.Translate(game.Owner, 0, travel * sign, 0))
                {
                    failed = true;
                    game.Emit("RailMotionFailed");
                    return;
                }
                along += travel * sign;
                Spin(game);
            }
            if (remaining <= travel + .000001)
            {
                along = Stops[next];
                velocity = 0;
                dwell = (next & 1) == 0 ? 2.95 : 6.85;
                game.Emit("RailStop", next switch {1 => "Mill", 3 => "Cedar", _ => "Redbird"});
                next = (next + 1) % Stops.Length;
            }
        }
        game.WriteDouble(Key + "along", along);
        game.WriteDouble(Key + "speed", velocity);
        game.WriteDouble(Key + "dwell", dwell);
        game.WriteInt32(Key + "next", next);
    }
}

[Component("alder.stroll", "Shop window walk")]
public sealed class Stroll : GameComponent
{
    [Field("distance", "Signed path along the block (m)")] public double PathLength;
    [Field("pause", "Pause at each shop (s)", 3.0)] public double Pause = 3.0;
    [Field("offset", "Initial travel (m)", 0.0)] public double Offset;
    [Field("look", "Window heading (degrees)", 180.0)] public double Look = 180.0;
    private int direction;
    private double distance, heading, pause, x, y;
    private string motion = "", key = "";

    public override void OnBeginPlay(GameCall game)
    {
        if (!game.TryGetPosition(game.Owner, out x, out y, out _) ||
            !double.IsFinite(PathLength) || Math.Abs(PathLength) < 1 ||
            !double.IsFinite(Offset) || !double.IsFinite(Pause) || !double.IsFinite(Look))
            throw new InvalidOperationException("Invalid promenade path");
        key = "alder/street/" + game.StableActorId + "/";
        distance = Math.Clamp(Offset, 0, Math.Abs(PathLength));
        if (game.TryReadDouble(key + "metres", out double old) && double.IsFinite(old))
            distance = Math.Clamp(old, 0, Math.Abs(PathLength));
        direction = game.TryReadInt32(key + "direction", out int sign) && sign < 0 ? -1 : 1;
        if (game.TryReadDouble(key + "pause", out double rest) && double.IsFinite(rest))
            pause = Math.Clamp(rest, 0, 14);
        heading = pause > 0 ? Look : direction * Math.Sign(PathLength) * -90;
        if (!game.Translate(game.Owner, 0, distance * Math.Sign(PathLength), 0) || !game.SetHeading(game.Owner, heading))
            throw new InvalidOperationException("Cannot place promenade actor");
    }

    public override void OnTick(GameCall game)
    {
        double dt = game.DeltaSeconds;
        int forward = direction * Math.Sign(PathLength);
        double goal = pause > .54 ? Look : -90 * forward;
        double turn = Math.IEEERemainder(goal - heading, 360);
        if (Math.Abs(turn) > 1e-5)
        {
            heading = Math.IEEERemainder(heading + Math.Clamp(turn, -188*dt, 188*dt), 360);
            game.SetHeading(game.Owner, heading);
        }
        bool moving = pause <= 0 && Math.Abs(turn) < 12;
        if (moving && game.TryGetPosition(game.Player, out var u, out var v, out var z))
        {
            double ahead = (v-y-distance*Math.Sign(PathLength))*forward;
            if (ahead >= 0 && ahead < .93 && Math.Abs(u-x) < .6 && Math.Abs(z) < 1.0) moving=false;
        }
        if (moving)
        {
            double delta=Math.Min(1.05*dt, direction>0 ? Math.Abs(PathLength)-distance : distance);
            if (delta>0 && !game.Translate(game.Owner, 0, delta * forward, 0))
                throw new InvalidOperationException("Promenade motion failed");
            distance += delta * direction;
            if (distance < 1.0e-5 || distance > Math.Abs(PathLength)-1.0e-5)
            {
                direction = -direction;
                pause = Math.Clamp(Pause, 1.5, 14);
                game.Emit("WindowStop");
            }
        }
        else pause = Math.Max(0,pause-dt);
        string clip = moving ? "WalkInPlace" : "Idle";
        if (clip != motion)
        {
            if (!game.PlayAnimation(game.Owner,clip,motion.Length==0?0:.16))
                throw new InvalidOperationException("Missing walk clip");
            motion=clip;
        }
        game.WriteDouble(key+"metres",distance);
        game.WriteInt32(key+"direction",direction);
        game.WriteDouble(key+"pause",pause);
    }
}

