using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

internal static class AbiD6V1Layout
{
    internal const uint Version = 1;
    internal const uint SemanticBytes = 728;
    internal const uint CutoverRequestBytes = 24;
    internal const uint AdmissionReceiptBytes = 64;
    internal const uint ImportRequestBytes = 16;
    internal const uint CapabilitiesBytes = 40;
    internal const uint IntentBytes = 48, IntentReceiptBytes = 32;
    internal const int AxisCount = 6;
    internal const int RouteCount = 2;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeD6IdentityV1>(10, ("Text", 0), ("Shape", 2), ("Pattern", 4), ("Audio", 6), ("Haptic", 8));
        Verify<NativeD6AxisV1>(32, ("AxisIndex", 0), ("Role", 1), ("Coordinate", 8), ("Identity", 16));
        Verify<NativeD6RouteV1>(104, ("Ready", 0), ("RequiredAxisMask", 4), ("TouchedAxisMask", 6),
            ("RouteId", 16), ("PolicyExpectedEnergyCost", 48), ("Identity", 88));
        Verify<NativeD6TransitionV1>(96, ("Ready", 0), ("AffectedAxisMask", 4), ("TransitionId", 16),
            ("PolicyExpectedArrivalTick", 56), ("Identity", 80));
        Verify<NativeD6ProjectionV1>(48, ("SourceVersion", 0), ("SchemaId", 8), ("ViewAxis0", 16),
            ("ViewSign0", 19), ("HiddenAxisMask", 22), ("CounterplayWindowTicks", 32), ("DisclosureFlags", 40));
        Verify<NativeD6SemanticV1>((int)SemanticBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("SourceGeneration", 8), ("Tick", 64), ("NextRouteStep", 136), ("PendingTransitionId", 144),
            ("ConsequenceFlags", 160), ("Projection", 168), ("DimensionIdentity", 216),
            ("Axis0", 232), ("Route0", 424), ("TransitionPreview", 632));
        Verify<NativeD6CutoverRequestV1>((int)CutoverRequestBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("ExpectedD5CampaignHash", 8), ("CancellationRequested", 16), ("Reserved", 20));
        Verify<NativeD6AdmissionReceiptV1>((int)AdmissionReceiptBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("AdmissionKind", 8), ("Committed", 12), ("PredecessorCampaignHash", 16),
            ("D6CanonicalHash", 32), ("SampledTick", 56));
        Verify<NativeD6ImportRequestV1>((int)ImportRequestBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("CancellationRequested", 8), ("Reserved", 12));
        Verify<NativeD6CapabilitiesV1>((int)CapabilitiesBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("FeatureFlags", 8), ("Dimension", 16), ("MaximumWireBytes", 32));
        Verify<NativeD6IntentV1>((int)IntentBytes, ("StructSize", 0), ("AbiVersion", 4), ("Kind", 8),
            ("RouteId", 16), ("TransitionId", 24), ("AuthorityHead", 32), ("TargetTick", 40));
        Verify<NativeD6IntentReceiptV1>((int)IntentReceiptBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("Status", 8), ("Committed", 12), ("CanonicalHead", 16), ("CommittedTick", 24));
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
internal struct NativeD6IdentityV1 { internal ushort Text, Shape, Pattern, Audio, Haptic; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6AxisV1 { internal byte AxisIndex, Role; internal ushort Reserved; internal long Coordinate; internal NativeD6IdentityV1 Identity; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6RouteV1
{
    internal uint Ready; internal ushort RequiredAxisMask, TouchedAxisMask; internal byte FoldCount, AddedAxisSteps, DistinctCutsetCount, Reserved0;
    internal ulong RouteId, AuthorityHead, PolicyDigest, ProjectionSchemaId, PolicyExpectedEnergyCost,
        PolicyExpectedTransitTicks, PolicyExpectedCooldownTicks, ExpiresAtTick;
    internal uint PolicyMaximumRiskBasisPoints, Reserved1; internal NativeD6IdentityV1 Identity;
}
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6TransitionV1
{
    internal uint Ready; internal ushort AffectedAxisMask, Reserved0; internal ulong RouteId, TransitionId, AuthorityHead,
        FromNodeId, ToNodeId, PolicyExpectedEnergyCost, PolicyExpectedArrivalTick, PolicyExpectedCooldownTicks;
    internal uint PolicyExpectedRiskBasisPoints, Reserved1; internal NativeD6IdentityV1 Identity;
}
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6ProjectionV1
{
    internal uint SourceVersion, Reserved0; internal ulong SchemaId; internal byte ViewAxis0, ViewAxis1, ViewAxis2;
    internal sbyte ViewSign0, ViewSign1, ViewSign2; internal ushort HiddenAxisMask;
    internal byte RequiredRoutePreviews, MaximumSimultaneousChoices, Counterplay, Reserved1;
    internal ulong CounterplayWindowTicks, DisclosureFlags;
}
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6SemanticV1
{
    internal uint StructSize, AbiVersion; internal ulong SourceGeneration, CapabilityFlags, CanonicalHash, CanonicalHead,
        PredecessorCampaignHash, PredecessorD5ImageDigest, ProposalDigest, Tick, ActorIdentity, NodeId, SelectedRouteId,
        InheritedEnergy, InheritedCooldownUntilTick, TranscriptFinalCanonicalHash;
    internal uint TranscriptEntryCount, Dimension; internal ushort UsedAxisMask;
    internal byte TopologyActive, TopologyObjectiveComplete, TransitPending, ThreatResolutionOperational;
    internal ushort Reserved; internal byte NextRouteStep, ReservedByte0, ReservedByte1, ReservedByte2, ReservedByte3,
        ReservedByte4, ReservedByte5, ReservedByte6;
    internal ulong PendingTransitionId, PendingArrivalTick, ConsequenceFlags; internal NativeD6ProjectionV1 Projection;
    internal NativeD6IdentityV1 DimensionIdentity; internal NativeD6AxisV1 Axis0, Axis1, Axis2, Axis3, Axis4, Axis5;
    internal NativeD6RouteV1 Route0, Route1; internal NativeD6TransitionV1 TransitionPreview;
    internal readonly NativeD6AxisV1 GetAxis(int index) => index switch { 0 => Axis0, 1 => Axis1, 2 => Axis2, 3 => Axis3, 4 => Axis4, 5 => Axis5, _ => throw new ArgumentOutOfRangeException(nameof(index)) };
    internal readonly NativeD6RouteV1 GetRoute(int index) => index switch { 0 => Route0, 1 => Route1, _ => throw new ArgumentOutOfRangeException(nameof(index)) };
}
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6CutoverRequestV1
{
    internal uint StructSize, AbiVersion; internal ulong ExpectedD5CampaignHash; internal uint CancellationRequested, Reserved;
}
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6AdmissionReceiptV1
{
    internal uint StructSize, AbiVersion, AdmissionKind, Committed; internal ulong PredecessorCampaignHash,
        PredecessorD5ImageDigest, D6CanonicalHash, ProposalDigest, AuthorityHead, SampledTick;
}
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6ImportRequestV1 { internal uint StructSize, AbiVersion, CancellationRequested, Reserved; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6CapabilitiesV1
{
    internal uint StructSize, AbiVersion; internal ulong FeatureFlags; internal uint Dimension, AxisCount, RouteCount,
        TranscriptCapacity; internal ulong MaximumWireBytes;
}
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6IntentV1
{ internal uint StructSize, AbiVersion, Kind, Reserved; internal ulong RouteId, TransitionId, AuthorityHead, TargetTick; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD6IntentReceiptV1
{ internal uint StructSize, AbiVersion, Status, Committed; internal ulong CanonicalHead, CommittedTick; }
public enum D6IntentKindV1 : uint { SelectRoute = 1, CommitTransition = 2, SettleTransition = 3, AdvanceToCooldown = 4 }
public enum D6IntentStatusV1 : uint
{
    Committed, NotActive, ObjectiveComplete, StaleAuthority, IllegalRoute,
    IllegalTransition, IllegalTransit, TransitNotDue, ArithmeticOverflow,
    InsufficientEnergy, CooldownActive, IllegalAdvance
}
public readonly record struct D6IntentReceiptV1(D6IntentStatusV1 Status, bool Committed, ulong CanonicalHead, ulong CommittedTick);

public readonly record struct D6AdmissionReceiptV1(bool Committed, ulong PredecessorCampaignHash,
    ulong PredecessorD5ImageDigest, ulong D6CanonicalHash, ulong ProposalDigest, ulong AuthorityHead, ulong SampledTick);
