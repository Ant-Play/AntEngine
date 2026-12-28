using System;
using System.Text.Json;
using Ant.Managed;

namespace SortingRoom;

[Component("sorting.sorter", "Sorter")]
public sealed class Sorter : GameComponent
{
    [Field("destination", "Destination")]
    public ActorReference Destination;

    [Field("capacity", "Capacity", 3)]
    public int Capacity = 3;

    [Field("parcel", "Parcel prefab")]
    public AssetReference ParcelPrefab;

    internal static string LastParcelKey(string sorterId) => $"sorting/sorter/{sorterId}/lastParcel";

    private static string SorterCountKey(string sorterId) => $"sorting/sorter/{sorterId}/count";
    private static string DestinationCountKey(string destinationId) => $"sorting/destination/{destinationId}/count";
    private static string DestinationMassKey(string destinationId) => $"sorting/destination/{destinationId}/mass";

    public override void OnBeginPlay(GameCall game)
    {
        game.TryReadInt32(SorterCountKey(game.StableActorId), out int sorterCount);
        game.Emit("SorterReady", JsonSerializer.Serialize(new
        {
            destination = Destination.Id,
            capacity = Capacity,
            sorterCount,
            restoredParcel = game.IsAlive(game.ReadObjectReference(LastParcelKey(game.StableActorId)))
        }));
    }

    public override void OnPrompt(GameCall game)
    {
        game.TryReadInt32(SorterCountKey(game.StableActorId), out int sorterCount);
        game.SetPrompt($"按 E 分拣包裹（{sorterCount}/{Capacity}）");
    }

    public override void OnInteract(GameCall game)
    {
        string sorterKey = SorterCountKey(game.StableActorId);
        game.TryReadInt32(sorterKey, out int sorterCount);
        string? destination = Destination.Id;
        if (destination is null || !game.IsAlive(Destination.Resolve(game)) || ParcelPrefab.Path is null)
        {
            game.Emit("SortRejected", JsonSerializer.Serialize(new { reason = "configuration", destination }));
            return;
        }

        string destinationKey = DestinationCountKey(destination);
        game.TryReadInt32(destinationKey, out int destinationCount);
        if (sorterCount >= Capacity)
        {
            game.Emit("SortRejected", JsonSerializer.Serialize(new
            {
                reason = "capacity", destination, capacity = Capacity, sorterCount, destinationCount
            }));
            return;
        }

        const double parcelMass = 1.25;
        string massKey = DestinationMassKey(destination);
        game.TryReadDouble(massKey, out double destinationMass);
        ActorHandle parcel = game.SpawnPrefab(ParcelPrefab.Path, Destination.Resolve(game),
            x: 0.15, y: 0.42 * destinationCount, z: 0.18);
        if (!game.IsAlive(parcel))
        {
            game.Emit("SortRejected", JsonSerializer.Serialize(new { reason = "spawn", destination }));
            return;
        }

        ++sorterCount;
        ++destinationCount;
        destinationMass += parcelMass;
        if (!game.WriteInt32(sorterKey, sorterCount) || !game.WriteInt32(destinationKey, destinationCount) ||
            !game.WriteDouble(massKey, destinationMass) ||
            !game.WriteObjectReference(LastParcelKey(game.StableActorId), parcel))
            throw new InvalidOperationException("Could not write the sorting checkpoint state.");
        game.Emit("SortAdmitted", JsonSerializer.Serialize(new
        {
            destination, capacity = Capacity, sorterCount, destinationCount, destinationMass
        }));
        game.SaveCheckpoint();
    }
}

[Component("sorting.parcel", "Parcel")]
public sealed class Parcel : GameComponent
{
    public override void OnCreate(GameCall game) => game.Emit("ParcelCreated");
    public override void OnBeginPlay(GameCall game) => game.Emit("ParcelBegun");
    public override void OnEndPlay(GameCall game) => game.Emit("ParcelEnded");
    public override void OnDestroy(GameCall game) => game.Emit("ParcelDestroyed");
}

[Component("sorting.return", "Return station")]
public sealed class ReturnStation : GameComponent
{
    [Field("sorter", "Sorter")]
    public ActorReference SourceSorter;

    public override void OnPrompt(GameCall game) => game.SetPrompt("按 E 回收 A 台最近的包裹");

    public override void OnInteract(GameCall game)
    {
        if (SourceSorter.Id is not string sorter)
            return;
        string key = Sorter.LastParcelKey(sorter);
        ActorHandle parcel = game.ReadObjectReference(key);
        if (!game.IsAlive(parcel) || !game.Destroy(parcel))
        {
            game.Emit("ParcelReturnEmpty");
            return;
        }
        game.WriteObjectReference(key, default);
        game.Emit("ParcelReturned", sorter);
        game.SaveCheckpoint();
    }
}
