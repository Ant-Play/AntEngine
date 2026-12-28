using System;
using System.Buffers;
using System.Text;
using System.Text.Json;
using Ant.Managed;

namespace AlderCreek;

[Component("alder.clock", "Town clock")]
public sealed class TownClock : GameComponent
{
    internal const string SavedClock = "alder/time";
    private double elapsed;

    public override void OnBeginPlay(GameCall game) => game.TryReadDouble(SavedClock, out elapsed);

    public override void OnTick(GameCall game)
    {
        elapsed += game.DeltaSeconds;
        game.WriteDouble(SavedClock, elapsed);
    }
}

[Component("alder.resident", "Town resident")]
public sealed partial class Resident : GameComponent
{
    [Field("name", "Resident name")] public string ResidentName = "";
    [Field("work", "Occupation animation")] public string WorkClip = "";
    [Field("greeting", "Greeting")] public string Greeting = "";
    [Field("walkX", "Route X (m)")] public double WalkX;
    [Field("walkY", "Route Y (m)")] public double WalkY;
    [Field("speed", "Walking speed (m/s)", 1.05)] public double Speed = 1.05;
    [Field("phase", "Initial schedule offset (s)")] public double Phase;
    [Field("heading", "Resting heading (degrees)")] public double WorkHeading;
    [Field("workTurn", "Turn to workstation (degrees)", 0.0)] public double WorkTurn;
    [Field("restSeconds", "Idle duration (s)", 3.5)] public double RestSeconds = 3.5;
    [Field("workSeconds", "Occupation duration (s)", 5.0)] public double WorkSeconds = 5.0;

    private double trackPosition, heading, greetingUntil;
    private string currentClip = "";

    public override void OnBeginPlay(GameCall game)
    {
        heading = WorkHeading;
        game.TryReadDouble(TownClock.SavedClock, out double time);
        Update(game, time, true);
    }

    public override void OnTick(GameCall game)
    {
        game.TryReadDouble(TownClock.SavedClock, out double time);
        Update(game, time, false);
    }

    private void Update(GameCall game, double time, bool entering)
    {
        if (WorkClip == "FramePhotograph" && Photograph(game, entering, time)) return;
        double townTime = time;
        if (WorkClip == "ServeTray")
        {
            if (UpdateOrder(game, entering, time)) return;
            if (game.TryReadDouble(Coffee.Shift, out var start)) time -= start;
        }
        double length = Math.Sqrt(WalkX * WalkX + WalkY * WalkY);
        if (length <= 0.001 || Speed <= 0 || WorkClip.Length == 0) return;
        double walking = length / Speed;
        double rest = Math.Max(.1, RestSeconds), working = Math.Max(.1, WorkSeconds);
        double cycle = 2 * walking + rest + working;
        double t = ((time + Phase) % cycle + cycle) % cycle;
        string clip;
        double target, facing;
        double along = Math.Atan2(WalkY, WalkX) * 180 / Math.PI;
        // The imported rig's authored forward is -X in Ant.
        if (t < rest)
            (clip, target, facing) = ("Idle", 0, WorkHeading);
        else if (t < rest + walking)
            (clip, target, facing) = ("WalkInPlace", (t - rest) / walking, along + 180);
        else if (t < rest + walking + working)
            (clip, target, facing) = (WorkClip, 1, WorkHeading + WorkTurn);
        else
            (clip, target, facing) = ("WalkInPlace", 1 - (t - rest - walking - working) / walking, along);
        // Keep the tray planted during the set-down, even on an interaction.
        if (townTime < greetingUntil && !(clip == WorkClip && WorkTurn != 0))
            (clip, target, facing) = ("Talk", trackPosition, WorkHeading);
        if (!entering && clip == "WalkInPlace" && WouldCrowdPlayer(game, target, length, .555))
        {
            target = trackPosition;
            clip = "Idle";
        }
        if (!entering && clip == WorkClip && (trackPosition < .998 || Math.Abs(sideStep) > .002))
        {
            // A missed appointment after yielding cannot start a work pose
            // partway down the aisle.
            clip = WouldCrowdPlayer(game, target, length, .555) ? "Idle" : "WalkInPlace";
            facing = along + 180;
            if (clip == "Idle") target = trackPosition;
        }
        Travel(game, target, length, entering, 0);
        double turn = Math.IEEERemainder(facing - heading, 360);
        if (entering || Math.Abs(turn) > 1e-5)
        {
            heading = entering ? facing : heading + Math.Clamp(turn, -160 * game.DeltaSeconds, 160 * game.DeltaSeconds);
            game.SetHeading(game.Owner, heading);
        }
        if (currentClip == clip) return;
        bool played = game.PlayAnimation(game.Owner, clip, entering ? 0.0 : 0.18);
        currentClip = clip;
        clipStartedAt = townTime;
        game.Emit(played ? "ResidentActivity" : "ResidentAnimationMissing",
            WriteActivity(clip, townTime));
    }

    private string WriteActivity(string clip, double time)
    {
        var bytes = new ArrayBufferWriter<byte>(256);
        using var json = new Utf8JsonWriter(bytes);
        json.WriteStartObject();
        json.WriteString("resident", ResidentName);
        json.WriteString("clip", clip);
        json.WriteNumber("time", time);
        json.WriteNumber("trackPosition", trackPosition);
        json.WriteEndObject();
        json.Flush();
        return Encoding.UTF8.GetString(bytes.WrittenSpan);
    }

    public override void OnPrompt(GameCall game)
    {
        string prompt = WorkClip switch
        {
            "ServeTray" => Coffee.Phase(game) switch
            {
                ServicePhase.Free => "向 Nora 点咖啡并存档",
                ServicePhase.Ready => "接过咖啡并存档",
                _ => "和 Nora 说话"
            },
            "FramePhotograph" => "请 June 拍照",
            "Welcome" => "向 Tess 取票",
            _ => ResidentName
        };
        game.SetPrompt("{interact}  ·  " + prompt);
    }

    public override void OnInteract(GameCall game)
    {
        game.TryReadDouble(TownClock.SavedClock, out double time);
        game.Emit("TownGreeting", ResidentName + " — " + Greeting);
        if (WorkClip == "ServeTray")
        {
            if (Coffee.Phase(game) == ServicePhase.Free)
            {
                if (Coffee.Order(game))
                {
                    if (currentClip==WorkClip && trackPosition>.999)
                    {
                        Change(game,ServicePhase.FinishService);
                        serviceSeconds=Math.Clamp(time-clipStartedAt,0,4.985);
                        lastStage=ServicePhase.FinishService;
                    }
                    Remember(game);
                }
            }
            else if (!Coffee.Accept(game)) game.Emit("CoffeePending");
            return;
        }
        if (WorkClip == "Welcome")
        {
            if (!game.ReadState("alder/cinema/admission"))
            {
                game.WriteState("alder/cinema/admission", true);
                game.Emit("TicketIssued");
            }
            else game.Emit("TicketHeld");
        }
        if (WorkClip == "FramePhotograph")
        {
            RequestPhotograph(game, time);
            return;
        }
        greetingUntil = time + 2.0;
    }
}

[Component("alder.door", "Swing door")]
public sealed class SwingDoor : GameComponent
{
    [Field("closed", "Closed heading", 0.0)] public double Closed;
    [Field("travel", "Opening angle", -95.0)] public double Travel = -95.0;
    private bool open;
    private double angle;
    private string StateKey(GameCall game) => "alder/door/" + game.StableActorId;

    public override void OnBeginPlay(GameCall game)
    {
        open = game.ReadState(StateKey(game));
        angle = open ? Travel : 0.0;
        game.SetHeading(game.Owner, Closed + angle);
    }

    public override void OnTick(GameCall game)
    {
        double difference = (open ? Travel : 0.0) - angle;
        if (Math.Abs(difference) <= .001) return;
        angle += Math.Clamp(difference, -120 * game.DeltaSeconds, 120 * game.DeltaSeconds);
        game.SetHeading(game.Owner, Closed + angle);
    }

    public override void OnPrompt(GameCall game) => game.SetPrompt(open ? "{interact}  ·  关门" : "{interact}  ·  推门");

    public override void OnInteract(GameCall game)
    {
        open = !open;
        game.WriteState(StateKey(game), open);
        game.Emit("SwingDoor", open ? "open" : "closed");
    }
}

[Component("alder.register", "Lookout guest book")]
public sealed class LookoutRegister : GameComponent
{
    public override void OnPrompt(GameCall game) => game.SetPrompt("{interact}  ·  在观景台留言并存档");
    public override void OnInteract(GameCall game)
    {
        game.WriteState("alder/visited/overlook", true);
        game.Emit("LookoutSigned", "Cedar Heights");
        game.SaveCheckpoint();
    }
}
