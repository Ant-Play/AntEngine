using System;
using Ant.Managed;

namespace AlderCreek;

[Component("alder.booth", "Redbird window booth")]
public sealed class RedbirdBooth : GameComponent
{
    private bool seated;

    public override void OnBeginPlay(GameCall game)
    {
        // A restored checkpoint contains only stable state. Reacquire the
        // nearby seat in this newly activated scene, or leave the aisle clear.
        if (!game.ReadState(Coffee.Seated)) return;
        seated=game.BeginView(game.Owner,153,-24,0);
        if (!seated)game.WriteState(Coffee.Seated,false);
    }
    public override void OnTick(GameCall game)
    {
        if (seated && !game.HasView(game.Owner))
        {
            seated=false;
            game.WriteState(Coffee.Seated,false);
            game.Emit("BoothLeft");
        }
    }
    public override void OnPrompt(GameCall game)
    {
        string text=!seated ? "在靠窗卡座坐下" : Coffee.Phase(game) switch
        {
            ServicePhase.Free => "点咖啡并存档",
            ServicePhase.Ready => "喝咖啡并存档",
            _ => "起身"
        };
        game.SetPrompt("{interact}  ·  "+text);
    }
    public override void OnInteract(GameCall game)
    {
        if (!seated)
        {
            if (!game.BeginView(game.Owner,153,-24))return;
            game.WriteState(Coffee.Seated,true);
            seated=true;
            game.Emit("BoothSeated");
            return;
        }
        if (Coffee.Accept(game) || Coffee.Order(game))return;
        game.EndView(game.Owner);
        game.WriteState(Coffee.Seated,false);
        seated=false;
        game.Emit("BoothLeft");
    }
}

public sealed partial class Resident
{
    private const string PrintStart="alder/darkroom/shutter";
    private const string Exposed="alder/darkroom/exposed";
    private const string PrintNo="alder/darkroom/prints";
    private bool framing;

    private void RequestPhotograph(GameCall game,double time)
    {
        if (framing)return;
        game.WriteDouble(PrintStart,time);
        game.WriteState("alder/darkroom/busy",true);
        game.WriteDouble("alder/darkroom/mark",trackPosition);
        game.WriteState(Exposed,false);
        game.Emit("FrameRequested");
    }

    private bool Photograph(GameCall game,bool entering,double time)
    {
        if (!game.ReadState("alder/darkroom/busy") || !game.TryReadDouble(PrintStart,out double start))
            return false;
        double age=Math.Max(0,time-start);
        if (age>=2.75)
        {
            if (!game.ReadState(Exposed))game.Emit("PortraitCancelled");
            framing=false;
            game.WriteState("alder/darkroom/busy",false);
            return false;
        }
        if (entering && game.TryReadDouble("alder/darkroom/mark",out var mark))
            Travel(game,Math.Clamp(mark,0,1),Math.Sqrt(WalkX*WalkX+WalkY*WalkY),true,0);
        bool visible=NearPlayer(game,out double x,out double y) && x*x+y*y<16;
        if (visible)Face(game,180+Math.Atan2(y,x)*180/Math.PI,entering);
        if (!framing || entering)
        {
            Act(game,WorkClip,time,Math.Max(0,age-.35),seek:entering || currentClip==WorkClip);
            framing=true;
        }
        if (age>=1.042 && !game.ReadState(Exposed) && visible)
        {
            game.WriteState(Exposed,true);
            game.TryReadInt32(PrintNo,out var count);
            game.WriteInt32(PrintNo,count+1);
            game.Emit("PhotoShutter",(count+1).ToString(System.Globalization.CultureInfo.InvariantCulture));
        }
        return true;
    }
}

internal static class Picture
{
    internal const string Ticket="alder/cinema/admission";
    internal const string Running="alder/cinema/running";
    internal const string Elapsed="alder/cinema/seconds";
    internal const double Duration=12;
    internal static double Time(GameCall game)
    {
        game.TryReadDouble(Elapsed,out double t);
        return Math.Clamp(t,0,Duration);
    }
}

[Component("alder.show", "Orpheum mechanical theatre")]
public sealed class Matinee : GameComponent
{
    private bool whistle;
    public override void OnBeginPlay(GameCall game)
    {
        whistle=Picture.Time(game)>=5.478;
    }
    public override void OnTick(GameCall game)
    {
        if (!game.ReadState(Picture.Running))return;
        double t=Picture.Time(game)+game.DeltaSeconds;
        game.WriteDouble(Picture.Elapsed,Math.Min(Picture.Duration,t));
        if (!whistle && t>=5.478)
        {
            whistle=true;
            game.Emit("TrainWhistle");
        }
        if (t<Picture.Duration)return;
        game.WriteState(Picture.Running,false);
        game.TryReadInt32("alder/cinema/shows",out int total);
        game.WriteInt32("alder/cinema/shows",total+1);
        game.Emit("ShowCompleted");
    }
    public override void OnPrompt(GameCall game)
    {
        string label=game.ReadState(Picture.Running) ? "列车正在进站" :
            game.ReadState(Picture.Ticket) ? "放映《桤木溪夜车》" : "向 Tess 领票";
        game.SetPrompt("{interact}  ·  "+label);
    }
    public override void OnInteract(GameCall game)
    {
        if (game.ReadState(Picture.Running))return;
        if (!game.ReadState(Picture.Ticket))
        {
            game.Emit("AdmissionRequired");
            return;
        }
        whistle=false;
        game.WriteDouble(Picture.Elapsed,0);
        game.WriteState(Picture.Running,true);
        game.WriteState(Picture.Ticket,false);
        game.Emit("ShowStarted");
    }
}

[Component("alder.automaton", "Mechanical theatre drive")]
public sealed class TheatreDrive : GameComponent
{
    [Field("part","Moving part")] public string Part="";
    private double lastY,lastZ;
    public override void OnBeginPlay(GameCall game)=>Move(game);
    public override void OnTick(GameCall game)=>Move(game);
    private void Move(GameCall game)
    {
        double f=Picture.Time(game)/Picture.Duration;
        // Each crank returns to its mechanical origin. Inertial acceleration
        // and return are continuous even when the region is loaded mid-show.
        double travel=.5-.5*Math.Cos(2*Math.PI*f);
        double y=0,z=0;
        if (Part=="rail")
        {
            y=-1.435*travel;
            z=.0022*Math.Sin(48*Math.PI*f)*travel;
        }
        else if (Part=="moon")
        {
            y=-.754*travel;
            z=.286*travel;
        }
        else if (Part=="flock")
        {
            y=1.255*travel;
            z=(.063*Math.Sin(f*12*Math.PI)+.108)*travel;
        }
        if ((Math.Abs(y-lastY)+Math.Abs(z-lastZ)>1e-7) && game.Translate(game.Owner,0,y-lastY,z-lastZ))
        {
            lastY=y;lastZ=z;
        }
    }
}

