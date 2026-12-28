using System;
using Ant.Managed;

namespace AlderCreek;

internal enum ServicePhase
{
    Free, Requested, FinishService, Acknowledge, AtCounter, Preparing,
    Carrying, Turning, Lowering, Ready, Drinking, Collecting, Returning
}

// Durable order data belongs to the world. Region-local script instances
// can disappear at any time. No actor handle or wall-clock timestamp is saved.
internal static class Coffee
{
    internal const string Root = "alder/diner/";
    internal const string Shift = Root + "nextShift";
    internal const string Seated = Root + "boothOccupied";
    internal const string Progress = Root + "elapsed";

    internal static int Count(GameCall game, string field)
    {
        game.TryReadInt32(Root + field, out int n);
        return n;
    }
    internal static ServicePhase Phase(GameCall game)
    {
        int n = Count(game, "stage");
        return n is >= 0 and <= (int)ServicePhase.Returning ? (ServicePhase)n : ServicePhase.Free;
    }
    internal static void Set(GameCall game, ServicePhase stage)
    {
        game.WriteInt32(Root + "stage", (int)stage);
        game.WriteDouble(Progress, 0);
        game.Emit("CoffeeStage", stage.ToString());
    }
    internal static bool Order(GameCall game)
    {
        if (Phase(game) != ServicePhase.Free) return false;
        game.WriteInt32(Root + "orders", Count(game, "orders") + 1);
        Set(game, ServicePhase.Requested);
        game.Emit("CoffeeOrdered");
        game.QueueCheckpoint();
        return true;
    }
    internal static bool Accept(GameCall game)
    {
        if (Phase(game) != ServicePhase.Ready) return false;
        Set(game, ServicePhase.Drinking);
        game.WriteInt32(Root + "collected", Count(game, "collected") + 1);
        game.Emit("CoffeeCollected");
        game.QueueCheckpoint();
        return true;
    }
}

public sealed partial class Resident
{
    private double sideStep, clipStartedAt, serviceSeconds;
    private bool waitingForPlayer;
    private ServicePhase lastStage;
    private const double Release = 2.51;

    private void Remember(GameCall game)
    {
        game.WriteDouble(Coffee.Root + "track",trackPosition);
        game.WriteDouble(Coffee.Root + "offset",sideStep);
        game.WriteDouble(Coffee.Root + "heading",heading);
        game.WriteDouble(Coffee.Progress,serviceSeconds);
    }

    private void Travel(GameCall game, double target, double length, bool entering, double side)
    {
        if (length < 1e-5) return;
        double along = (target - trackPosition) * length;
        double across = side - sideStep;
        double distance = Math.Sqrt(along * along + across * across);
        if (distance < 1e-8) return;
        double weight = entering ? 1 : Math.Min(1, Speed * game.DeltaSeconds / distance);
        double advance = along / length * weight, slip = across / length * weight;
        if (!game.Translate(game.Owner, WalkX * advance - WalkY * slip, WalkY * advance + WalkX * slip, 0))
            return;
        trackPosition += advance;
        sideStep += across * weight;
    }

    private bool NearPlayer(GameCall game, out double dx, out double dy)
    {
        dx = dy = 0;
        if (!game.TryGetPosition(game.Player,out var x,out var y,out var z) ||
            !game.TryGetPosition(game.Owner,out var u,out var v,out var w) || Math.Abs(z-w)>1.32) return false;
        dx=x-u; dy=y-v;
        return true;
    }

    private bool WouldCrowdPlayer(GameCall game,double target,double length,double radius)
    {
        if (!NearPlayer(game,out double dx,out double dy))return false;
        double x=(dx*WalkX+dy*WalkY)/length*Math.Sign(target-trackPosition);
        double y=(dy*WalkX-dx*WalkY)/length;
        return x>0 && Math.Abs(y)<radius && x*x+y*y < (radius+.115)*(radius+.115);
    }

    private void Face(GameCall game,double facing,bool exact=false)
    {
        double turn=Math.IEEERemainder(facing-heading,360);
        double amount=exact ? turn : Math.Clamp(turn,-176*game.DeltaSeconds,176*game.DeltaSeconds);
        if (Math.Abs(amount)<1e-7 && !exact)return;
        heading=Math.IEEERemainder(heading+amount,360);
        game.SetHeading(game.Owner,heading);
    }

    private void Act(GameCall game,string clip,double clock,double start=0,bool hold=false,bool seek=false)
    {
        bool change=clip!=currentClip;
        if (!change && !seek)return;
        bool ok=seek || hold ? game.SeekAnimation(game.Owner,clip,start,hold) :
            game.PlayAnimation(game.Owner,clip,.174);
        if (!ok)
        {
            game.Emit("ResidentAnimationMissing",clip);
            return;
        }
        clipStartedAt=clock-start;
        currentClip=clip;
        if (change)game.Emit("ResidentActivity",WriteActivity(clip,clock));
    }

    private void Change(GameCall game,ServicePhase phase)
    {
        Coffee.Set(game,phase);
        serviceSeconds=0;
    }

    private bool WalkWithTray(GameCall game,double time,double goal,double length,bool entering)
    {
        double dir=goal>.5?1:-1;
        double along=Math.Atan2(WalkY,WalkX)*180/Math.PI+(dir>0?180:0);
        double offset=0;
        bool wait=false;
        if (NearPlayer(game,out double dx,out double dy))
        {
            double forward=(dx*WalkX+dy*WalkY)/length*dir;
            double lateral=(dy*WalkX-dx*WalkY)/length+sideStep;
            double remaining=Math.Abs(goal-trackPosition)*length;
            // A short sidestep on the side of the open aisle. Do not cut
            // around the player through a booth or through the counter.
            if (forward>-.31 && forward<1.115 && forward<remaining+.47 && Math.Abs(lateral)<.752)
            {
                double side=Math.Abs(sideStep)>.082?Math.Sign(sideStep):lateral<.05?1:-1;
                double clearance=side>0?.496:.325;
                offset=side*Math.Min(clearance,Math.Min(remaining*.65,.802-Math.Abs(lateral)));
                double d=lateral-sideStep;
                wait=forward>-.03 && forward<.789 && forward*forward+d*d<.66*.66;
                if (wait && Math.Abs(offset-lateral)>.69 && Math.Abs(d)>.05)
                    Travel(game,trackPosition,length,false,offset);
            }
            if (remaining<.42 && Math.Sqrt(dx*dx+dy*dy)<.746)wait=true;
        }
        if (wait!=waitingForPlayer)
        {
            waitingForPlayer=wait;
            game.Emit(wait?"YieldingAisle":"AisleClear",ResidentName);
        }
        Face(game,along);
        bool turn=Math.Abs(Math.IEEERemainder(along-heading,360))>40;
        string clip=wait||turn?"Idle":"WalkInPlace";
        Act(game,clip,time,serviceSeconds,seek:entering);
        if (!wait && !turn)Travel(game,goal,length,false,offset);
        return !wait && Math.Abs(trackPosition-goal)<.0001 && Math.Abs(sideStep)<.002;
    }

    private bool UpdateOrder(GameCall game,bool entering,double time)
    {
        var phase=Coffee.Phase(game);
        if (phase==ServicePhase.Free)
        {
            lastStage=phase;
            return false;
        }
        double length=Math.Sqrt(WalkX*WalkX+WalkY*WalkY);
        if (length<.001 || Speed<.001)return false;
        if (entering)
        {
            game.TryReadDouble(Coffee.Root+"track",out double pos);
            game.TryReadDouble(Coffee.Root+"offset",out double offset);
            game.TryReadDouble(Coffee.Root+"heading",out double rotation);
            game.TryReadDouble(Coffee.Progress,out serviceSeconds);
            Travel(game,Math.Clamp(pos,0,1),length,true,Math.Clamp(offset,-.325,.496));
            Face(game,rotation,true);
            game.Emit("CoffeeResumed",phase.ToString());
        }
        else if (phase!=lastStage)serviceSeconds=0;
        double dt=entering?0:game.DeltaSeconds;
        serviceSeconds+=dt;
        bool first=lastStage!=phase;
        lastStage=phase;
        switch (phase)
        {
            case ServicePhase.Requested:
                // An existing place setting must be collected before the next
                // order starts. Never teleport the carrier out from the table.
                if (currentClip==WorkClip && !entering && trackPosition>.999)
                {
                    Change(game,ServicePhase.FinishService);
                    serviceSeconds=Math.Clamp(time-clipStartedAt,0,4.985);
                }
                else Change(game,ServicePhase.Acknowledge);
                break;
            case ServicePhase.FinishService:
                Face(game,WorkHeading+WorkTurn,true);
                Act(game,WorkClip,time,serviceSeconds,seek:entering);
                if (serviceSeconds>=4.966)Change(game,ServicePhase.Acknowledge);
                break;
            case ServicePhase.Acknowledge:
                if (NearPlayer(game,out var dx,out var dy))Face(game,180+Math.Atan2(dy,dx)*180/Math.PI);
                Act(game,"Talk",time,serviceSeconds,seek:entering);
                if (serviceSeconds>=1.841)Change(game,ServicePhase.AtCounter);
                break;
            case ServicePhase.AtCounter:
                if (WalkWithTray(game,time,0,length,entering))
                    Change(game,ServicePhase.Preparing);
                break;
            case ServicePhase.Preparing:
                Face(game,WorkHeading);
                Act(game,"Idle",time,serviceSeconds,seek:entering);
                if (serviceSeconds>=1.371)
                {
                    game.Emit("CoffeePoured");
                    Change(game,ServicePhase.Carrying);
                }
                break;
            case ServicePhase.Carrying:
                if (WalkWithTray(game,time,1,length,entering))
                    Change(game,ServicePhase.Turning);
                break;
            case ServicePhase.Turning:
                Face(game,WorkHeading+WorkTurn);
                Act(game,"Idle",time,serviceSeconds,seek:entering);
                if (Math.Abs(Math.IEEERemainder(WorkHeading+WorkTurn-heading,360))<.01 && serviceSeconds>.28)
                    Change(game,ServicePhase.Lowering);
                break;
            case ServicePhase.Lowering:
                Face(game,WorkHeading+WorkTurn,true);
                Act(game,WorkClip,time,serviceSeconds,seek:entering);
                if (serviceSeconds>=Release)
                {
                    Act(game,WorkClip,time,Release,true,true);
                    Change(game,ServicePhase.Ready);
                    game.WriteInt32(Coffee.Root+"delivered",Coffee.Count(game,"delivered")+1);
                    game.Emit("TrayServed");
                    game.QueueCheckpoint();
                }
                break;
            case ServicePhase.Ready:
                // A subtle idle drawn only from the authored planted interval.
                // Both palms stay clear of the serving rail through this beat.
                if (entering || first || (int)(serviceSeconds*10)!=(int)((serviceSeconds-dt)*10))
                    Act(game,WorkClip,time,Release+.102*Math.Sin(2.18*serviceSeconds),true,true);
                break;
            case ServicePhase.Drinking:
                if (entering || first)Act(game,WorkClip,time,Release,true,true);
                if (serviceSeconds>=2.15)Change(game,ServicePhase.Collecting);
                break;
            case ServicePhase.Collecting:
                if (entering || first)Act(game,WorkClip,time,Release+serviceSeconds,false,true);
                if (serviceSeconds+Release>=4.972)
                {
                    game.Emit("TrayRemoved");
                    Change(game,ServicePhase.Returning);
                }
                break;
            case ServicePhase.Returning:
                if (WalkWithTray(game,time,0,length,entering))
                {
                    game.WriteDouble(Coffee.Shift,time+Phase);
                    game.WriteInt32(Coffee.Root+"completed",Coffee.Count(game,"completed")+1);
                    Change(game,ServicePhase.Free);
                    game.Emit("CoffeeComplete");
                    game.QueueCheckpoint();
                }
                break;
        }
        Remember(game);
        return true;
    }
}

