using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop.MixedSeven;

internal static class AbiMixedSevenSemanticV1Layout
{
    internal const uint Version = 1, LaneBytes = 168, SemanticBytes = 1_248;
    internal const int LaneCount = 7;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeMixedSevenLaneSemanticV1>((int)LaneBytes,
            ("StableIdentity", 0), ("Axes0", 80), ("Role", 124),
            ("BossParentIdentity", 128), ("BossPhaseGeneration", 144),
            ("ContentSemanticId", 152), ("MoralTensionSemanticId", 164));
        Verify<NativeMixedSevenSemanticV1>((int)SemanticBytes,
            ("StructSize", 0), ("SourceGeneration", 8), ("Tick", 24),
            ("ActiveLaneCount", 64), ("Lane0", 72), ("Lane6", 1_080));
    }

    private static void Verify<T>(int size, params (string Name, int Offset)[] fields) where T : struct
    {
        if (Marshal.SizeOf<T>() != size) throw new TypeLoadException($"{typeof(T).Name} size mismatch.");
        foreach ((string name, int offset) in fields)
            if (Marshal.OffsetOf<T>(name).ToInt32() != offset)
                throw new TypeLoadException($"{typeof(T).Name}.{name} offset mismatch.");
    }
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeMixedSevenLaneSemanticV1
{
    internal ulong StableIdentity, FactionBindingIdentity, ContentBindingHead, FactionBindingHead,
        DoctrineBindingHead, EmbodimentBindingHead, IssuerSequence, IssuerSequenceHead,
        CoordinateHead, ReferenceFrameId;
    internal long Axes0, Axes1, Axes2, Axes3;
    internal uint CurrentHealth, MaximumHealth, StatusMask;
    internal byte Role, Team, Lane, BossComponentOrdinal;
    internal ulong BossParentIdentity, BossPhaseHead;
    internal uint BossPhaseGeneration;
    internal byte BossActive, BossRetired, Reserved0, Reserved1;
    internal ushort ContentSemanticId, FactionSemanticId, DoctrineSemanticId,
        PrimaryActionSemanticId, PrimaryTellSemanticId, CounterplaySemanticId,
        MoralTensionSemanticId, SemanticReserved;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeMixedSevenSemanticV1
{
    internal uint StructSize, AbiVersion;
    internal ulong SourceGeneration, CanonicalHash, Tick, ResidentStateDigest,
        BootstrapProposalDigest, BootstrapReceiptDigest, LawIdentity;
    internal uint ActiveLaneCount, Reserved;
    internal NativeMixedSevenLaneSemanticV1 Lane0, Lane1, Lane2, Lane3, Lane4, Lane5, Lane6;
    internal readonly NativeMixedSevenLaneSemanticV1 GetLane(int index) => index switch
    {
        0 => Lane0, 1 => Lane1, 2 => Lane2, 3 => Lane3, 4 => Lane4, 5 => Lane5, 6 => Lane6,
        _ => throw new ArgumentOutOfRangeException(nameof(index)),
    };
}

public enum MixedSevenRoleV1 : byte
{
    Wayfarer, AlliedChampion, OrdinaryHostile, EnemyChampion, Echo, BossComponentA, BossComponentB,
}

public enum MixedSevenTeamV1 : byte { Wayfarer = 1, Allied, Hostile, Boss }

public enum MixedSevenContentSemanticV1 : ushort
{
    Pathfinder = 1, Ora, GardenRaider, PrismHerald, Counterfold,
    CounterfoldJudgeForecastDais, CounterfoldJudgeReturnWard,
}
public enum MixedSevenFactionSemanticV1 : ushort
{
    RouteSong = 1, Foldwardens, UnmooredCourt, PrismCourt,
}
public enum MixedSevenDoctrineSemanticV1 : ushort
{
    PublicRiskWitness = 1, ReturnDebt, AnchorExclusion, ForecastOwnership,
    ReturnWitness, ForecastAudit, ReturnVerdict,
}
public enum MixedSevenActionSemanticV1 : ushort
{
    SpectralStrike = 1, ReturnWard, GardenPress, PrismShear,
}
public enum MixedSevenTellSemanticV1 : ushort
{
    SpectralStrike = 1, ReturnWard, GardenPress, PrismShear,
}
public enum MixedSevenCounterplaySemanticV1 : ushort
{
    NameRisk = 1, PreserveReturn, LeaveFountainRing, VerifyForecast,
    InspectReturnEdge, InterruptForecastDais, ChallengeReturnVerdict,
}
public enum MixedSevenMoralTensionSemanticV1 : ushort
{
    WitnessExclusion = 1, RetreatAbandonment, AnchorOutsiderCost,
    WithheldForecast, ReturnDebt, ForecastAsLaw, AbandonedBeyondReturn,
}

public readonly record struct MixedSevenLaneSemanticV1(
    ulong StableIdentity, ulong FactionBindingIdentity, ulong ContentBindingHead,
    ulong FactionBindingHead, ulong DoctrineBindingHead, ulong EmbodimentBindingHead,
    ulong IssuerSequence, ulong IssuerSequenceHead, ulong CoordinateHead, ulong ReferenceFrameId,
    long Axis0, long Axis1, long Axis2, long Axis3, uint CurrentHealth, uint MaximumHealth,
    uint StatusMask, MixedSevenRoleV1 Role, MixedSevenTeamV1 Team, byte Lane,
    byte BossComponentOrdinal, ulong BossParentIdentity, ulong BossPhaseHead,
    uint BossPhaseGeneration, bool BossActive, bool BossRetired,
    MixedSevenContentSemanticV1 Content, MixedSevenFactionSemanticV1 Faction,
    MixedSevenDoctrineSemanticV1 Doctrine, MixedSevenActionSemanticV1 PrimaryAction,
    MixedSevenTellSemanticV1 PrimaryTell, MixedSevenCounterplaySemanticV1 Counterplay,
    MixedSevenMoralTensionSemanticV1 MoralTension);

public sealed class MixedSevenSemanticSnapshotV1
{
    private readonly MixedSevenLaneSemanticV1[] lanes = new MixedSevenLaneSemanticV1[AbiMixedSevenSemanticV1Layout.LaneCount];
    public ulong SourceGeneration { get; private set; }
    public ulong CanonicalHash { get; private set; }
    public ulong Tick { get; private set; }
    public ulong ResidentStateDigest { get; private set; }
    public ulong BootstrapProposalDigest { get; private set; }
    public ulong BootstrapReceiptDigest { get; private set; }
    public ulong LawIdentity { get; private set; }
    public IReadOnlyList<MixedSevenLaneSemanticV1> Lanes => lanes;

    internal void Overwrite(NativeMixedSevenSemanticV1 source)
    {
        Validate(source);
        for (int index = 0; index < lanes.Length; index++)
        {
            NativeMixedSevenLaneSemanticV1 lane = source.GetLane(index);
            lanes[index] = new(lane.StableIdentity, lane.FactionBindingIdentity, lane.ContentBindingHead,
                lane.FactionBindingHead, lane.DoctrineBindingHead, lane.EmbodimentBindingHead,
                lane.IssuerSequence, lane.IssuerSequenceHead, lane.CoordinateHead, lane.ReferenceFrameId,
                lane.Axes0, lane.Axes1, lane.Axes2, lane.Axes3, lane.CurrentHealth, lane.MaximumHealth,
                lane.StatusMask, (MixedSevenRoleV1)lane.Role, (MixedSevenTeamV1)lane.Team, lane.Lane,
                lane.BossComponentOrdinal, lane.BossParentIdentity, lane.BossPhaseHead,
                lane.BossPhaseGeneration, lane.BossActive != 0, lane.BossRetired != 0,
                (MixedSevenContentSemanticV1)lane.ContentSemanticId,
                (MixedSevenFactionSemanticV1)lane.FactionSemanticId,
                (MixedSevenDoctrineSemanticV1)lane.DoctrineSemanticId,
                (MixedSevenActionSemanticV1)lane.PrimaryActionSemanticId,
                (MixedSevenTellSemanticV1)lane.PrimaryTellSemanticId,
                (MixedSevenCounterplaySemanticV1)lane.CounterplaySemanticId,
                (MixedSevenMoralTensionSemanticV1)lane.MoralTensionSemanticId);
        }
        SourceGeneration = source.SourceGeneration; CanonicalHash = source.CanonicalHash; Tick = source.Tick;
        ResidentStateDigest = source.ResidentStateDigest; BootstrapProposalDigest = source.BootstrapProposalDigest;
        BootstrapReceiptDigest = source.BootstrapReceiptDigest; LawIdentity = source.LawIdentity;
    }

    private static void Validate(NativeMixedSevenSemanticV1 source)
    {
        if (source.StructSize != AbiMixedSevenSemanticV1Layout.SemanticBytes ||
            source.AbiVersion != AbiMixedSevenSemanticV1Layout.Version || source.Tick == ulong.MaxValue ||
            source.SourceGeneration != source.Tick + 1 || source.CanonicalHash == 0 ||
            source.ResidentStateDigest == 0 || source.BootstrapProposalDigest == 0 ||
            source.BootstrapReceiptDigest == 0 || source.LawIdentity == 0 ||
            source.ActiveLaneCount != AbiMixedSevenSemanticV1Layout.LaneCount || source.Reserved != 0)
            throw new InvalidOperationException("Native MixedSeven semantic header was malformed.");
        ulong bossParent = 0;
        for (int index = 0; index < AbiMixedSevenSemanticV1Layout.LaneCount; index++)
        {
            NativeMixedSevenLaneSemanticV1 lane = source.GetLane(index);
            if (lane.Lane != index || lane.Role != index || lane.Team is < 1 or > 4 ||
                lane.StableIdentity == 0 || lane.FactionBindingIdentity == 0 || lane.ContentBindingHead == 0 ||
                lane.FactionBindingHead == 0 || lane.DoctrineBindingHead == 0 || lane.EmbodimentBindingHead == 0 ||
                lane.IssuerSequenceHead == 0 || lane.CoordinateHead == 0 || lane.ReferenceFrameId == 0 ||
                lane.MaximumHealth == 0 || lane.CurrentHealth > lane.MaximumHealth || lane.BossActive > 1 ||
                lane.BossRetired > 1 || lane.Reserved0 != 0 || lane.Reserved1 != 0 ||
                lane.SemanticReserved != 0 || lane.ContentSemanticId != index + 1 ||
                lane.DoctrineSemanticId != index + 1 || lane.CounterplaySemanticId != index + 1 ||
                lane.MoralTensionSemanticId != index + 1 ||
                lane.FactionSemanticId != ExpectedFaction(index) ||
                lane.PrimaryActionSemanticId != ExpectedAction(index) ||
                lane.PrimaryTellSemanticId != ExpectedTell(index))
                throw new InvalidOperationException("Native MixedSeven lane was malformed.");
            bool boss = index >= 5;
            if (boss != (lane.Team == (byte)MixedSevenTeamV1.Boss) ||
                (!boss && (lane.BossParentIdentity != 0 || lane.BossPhaseHead != 0 || lane.BossPhaseGeneration != 0)) ||
                (boss && (lane.BossParentIdentity == 0 || lane.BossPhaseHead == 0 ||
                 lane.BossPhaseGeneration == 0 || lane.BossComponentOrdinal != index - 5)))
                throw new InvalidOperationException("Native MixedSeven boss witness was malformed.");
            if (boss) { if (bossParent != 0 && bossParent != lane.BossParentIdentity) throw new InvalidOperationException("Boss parent mismatch."); bossParent = lane.BossParentIdentity; }
        }
    }

    private static ushort ExpectedFaction(int lane) => lane switch
    {
        0 => 1, 1 => 2, 2 => 3, 3 => 4, 4 => 2, 5 => 4, 6 => 2,
        _ => 0,
    };
    private static ushort ExpectedAction(int lane) => lane switch
    {
        0 => 1, 1 => 2, 2 => 3, 3 => 4, 4 => 2, 5 => 4, 6 => 2,
        _ => 0,
    };
    private static ushort ExpectedTell(int lane) => ExpectedAction(lane);
}
