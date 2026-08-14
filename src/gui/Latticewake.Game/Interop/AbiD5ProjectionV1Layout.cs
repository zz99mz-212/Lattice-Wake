using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// Managed host-layout mirror for the additive D5 semantic projection copy.
/// It is not a save/replay encoding and never grants managed code authority
/// to construct or modify a D5 campaign.
/// </summary>
internal static class AbiD5ProjectionV1Layout
{
    internal const uint Version = 1;
    internal const int AxisCount = 5;
    internal const int RouteCount = 2;
    internal const uint ProjectionBytes = 528;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeD5AccessibleCueV1>(8, ("Text", 0), ("Shape", 2), ("Tone", 4), ("Haptic", 6));
        Verify<NativeD5AxisDisclosureV1>(24, ("AxisIndex", 0), ("Role", 1), ("HiddenIn3dProjection", 2),
            ("ReservedMustBeZero", 3), ("Coordinate", 8), ("Cue", 16));
        Verify<NativeD5RouteDisclosureV1>(80, ("Ready", 0), ("RequiredHiddenAxis", 4), ("RouteId", 8),
            ("AuthorityHead", 16), ("StartNodeId", 24), ("ObjectiveNodeId", 32), ("EnergyCost", 40),
            ("TransitTicks", 48), ("CooldownTicks", 56), ("MaximumRiskBasisPoints", 64),
            ("OrdinarySteps", 68), ("AddedAxisSteps", 70), ("Cue", 72));
        Verify<NativeD5TransitDisclosureV1>(48, ("Phase", 0), ("InTransit", 4), ("SelectedRouteId", 8),
            ("NextRouteStep", 16), ("ReservedMustBeZero", 20), ("NodeId", 24), ("Energy", 32), ("Cue", 40));
        Verify<NativeD5SeamArrivalDisclosureV1>(112, ("Ready", 0), ("DestinationDimension", 4),
            ("RouteId", 8), ("AuthorityHead", 16), ("SeamId", 24), ("DepartureTick", 32),
            ("ArrivalTick", 40), ("ExpiresAtTick", 48), ("RemainingEnergy", 56),
            ("DestinationAxis0", 64), ("Cue", 104));
        Verify<NativeD5ProjectionV1>(checked((int)ProjectionBytes), ("StructSize", 0), ("AbiVersion", 4),
            ("SourceGeneration", 8), ("CampaignHash", 16), ("D5AuthorityHead", 24), ("Tick", 32),
            ("D4AnchorDigest", 40), ("D4CompletionDigest", 48), ("PolicyDigest", 56),
            ("WorldgenEvidenceHead", 64), ("Dimension", 72), ("DisclosedAxisMask", 76),
            ("ReservedMustBeZero", 78), ("DimensionCue", 80), ("Axis0", 88), ("Route0", 208),
            ("Transit", 368), ("SeamArrival", 416));
    }

    private static void Verify<T>(int expectedSize, params (string Name, int Offset)[] fields) where T : struct
    {
        if (Marshal.SizeOf<T>() != expectedSize) throw new TypeLoadException($"{typeof(T).Name} size mismatch.");
        foreach ((string name, int offset) in fields)
            if (Marshal.OffsetOf<T>(name).ToInt32() != offset) throw new TypeLoadException($"{typeof(T).Name}.{name} offset mismatch.");
    }
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5AccessibleCueV1 { internal ushort Text, Shape, Tone, Haptic; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5AxisDisclosureV1 { internal byte AxisIndex, Role, HiddenIn3dProjection, ReservedMustBeZero; internal long Coordinate; internal NativeD5AccessibleCueV1 Cue; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5RouteDisclosureV1 { internal uint Ready, RequiredHiddenAxis; internal ulong RouteId, AuthorityHead, StartNodeId, ObjectiveNodeId, EnergyCost, TransitTicks, CooldownTicks; internal uint MaximumRiskBasisPoints; internal ushort OrdinarySteps, AddedAxisSteps; internal NativeD5AccessibleCueV1 Cue; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5TransitDisclosureV1 { internal uint Phase, InTransit; internal ulong SelectedRouteId; internal uint NextRouteStep, ReservedMustBeZero; internal ulong NodeId, Energy; internal NativeD5AccessibleCueV1 Cue; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5SeamArrivalDisclosureV1 { internal uint Ready, DestinationDimension; internal ulong RouteId, AuthorityHead, SeamId, DepartureTick, ArrivalTick, ExpiresAtTick, RemainingEnergy; internal long DestinationAxis0, DestinationAxis1, DestinationAxis2, DestinationAxis3, DestinationAxis4; internal NativeD5AccessibleCueV1 Cue;
    internal readonly long GetDestinationAxis(int index) => index switch { 0 => DestinationAxis0, 1 => DestinationAxis1, 2 => DestinationAxis2, 3 => DestinationAxis3, 4 => DestinationAxis4, _ => throw new ArgumentOutOfRangeException(nameof(index)) }; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5ProjectionV1 { internal uint StructSize, AbiVersion; internal ulong SourceGeneration, CampaignHash, D5AuthorityHead, Tick, D4AnchorDigest, D4CompletionDigest, PolicyDigest, WorldgenEvidenceHead; internal uint Dimension; internal ushort DisclosedAxisMask, ReservedMustBeZero; internal NativeD5AccessibleCueV1 DimensionCue; internal NativeD5AxisDisclosureV1 Axis0, Axis1, Axis2, Axis3, Axis4; internal NativeD5RouteDisclosureV1 Route0, Route1; internal NativeD5TransitDisclosureV1 Transit; internal NativeD5SeamArrivalDisclosureV1 SeamArrival;
    internal readonly NativeD5AxisDisclosureV1 GetAxis(int index) => index switch { 0 => Axis0, 1 => Axis1, 2 => Axis2, 3 => Axis3, 4 => Axis4, _ => throw new ArgumentOutOfRangeException(nameof(index)) };
    internal readonly NativeD5RouteDisclosureV1 GetRoute(int index) => index switch { 0 => Route0, 1 => Route1, _ => throw new ArgumentOutOfRangeException(nameof(index)) }; }
