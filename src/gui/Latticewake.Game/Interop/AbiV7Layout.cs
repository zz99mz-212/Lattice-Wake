using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// Frozen managed mirror of the additive native v7 D5 campaign boundary.
/// Every value crossing this boundary is a bounded caller-owned POD copy; the
/// native simulation remains the only campaign, topology, and worldgen
/// authority.
/// </summary>
internal static class AbiV7Layout
{
    internal const uint Version = 7;
    internal const int AxisCount = 5;
    internal const int RoutePreviewCount = 2;
    internal const uint CapabilitiesBytes = 40;
    internal const uint CutoverRequestBytes = 24;
    internal const uint CutoverReceiptBytes = 56;
    internal const uint CampaignSnapshotBytes = 160;
    internal const uint RoutePreviewBytes = 88;
    internal const uint RoutePreviewsBytes = 192;
    internal const uint RouteStepPreviewBytes = 152;
    internal const uint SeamPreviewBytes = 128;
    internal const uint IntentBytes = 48;
    internal const uint IntentReceiptBytes = 48;

    internal const ulong RequiredFeatures = 0x8000UL | 0x10000UL | 0x20000UL | 0x40000UL | 0x80000UL | 0x100000UL | 0x200000UL;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeCapabilitiesV7>(CapabilitiesBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("MaximumAbiVersion", 8),
            ("MaximumOperationalDimension", 12), ("FeatureFlags", 16),
            ("RoutePreviewCount", 24), ("MaximumAxesPerCampaignSnapshot", 28),
            ("MaximumSeamPreviewBytes", 32), ("ReservedMustBeZero", 36));
        Verify<NativeD5CutoverRequestV7>(CutoverRequestBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("ExpectedD4CanonicalHash", 8),
            ("CancellationRequested", 16), ("ReservedMustBeZero", 20));
        Verify<NativeD5CutoverReceiptV7>(CutoverReceiptBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Status", 8), ("CampaignPhase", 12),
            ("SourceD4CanonicalHash", 16), ("CampaignHash", 24), ("D4AnchorDigest", 32),
            ("D5CanonicalHead", 40), ("CutoverCommitted", 48), ("ReservedMustBeZero", 52));
        Verify<NativeD5CampaignSnapshotV7>(CampaignSnapshotBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("CampaignPhase", 8), ("D5Active", 12),
            ("ObjectiveComplete", 16), ("TransitPhase", 20), ("CampaignHash", 24),
            ("D4AnchorDigest", 32), ("D4CompletionDigest", 40), ("PolicyDigest", 48),
            ("WorldCandidateDigest", 56), ("WorldAdmissionEvidenceHead", 64), ("Tick", 72),
            ("CanonicalHead", 80), ("NodeId", 88), ("Axes", 96), ("Energy", 136),
            ("SelectedRouteId", 144), ("NextRouteStep", 152), ("ReservedMustBeZero", 156));
        Verify<NativeD5RoutePreviewV7>(RoutePreviewBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Ready", 8), ("RequiredHiddenAxis", 12),
            ("RouteId", 16), ("AuthorityHead", 24), ("StartNodeId", 32), ("ObjectiveNodeId", 40),
            ("EnergyCost", 48), ("TransitTicks", 56), ("CooldownTicks", 64),
            ("MaximumRiskBasisPoints", 72), ("OrdinarySteps", 76), ("AddedAxisSteps", 78),
            ("ReservedMustBeZero", 80));
        Verify<NativeD5RoutePreviewsV7>(RoutePreviewsBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("RouteCount", 8), ("ReservedMustBeZero", 12),
            ("Route0", 16), ("Route1", 104));
        Verify<NativeD5RouteStepPreviewV7>(RouteStepPreviewBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Ready", 8), ("StepIndex", 12),
            ("StepKind", 16), ("TargetDisclosed", 20), ("RequiredHiddenAxis", 24),
            ("ReservedMustBeZero", 28), ("RouteId", 32), ("AuthorityHead", 40),
            ("TransitionId", 48), ("FromNodeId", 56), ("TargetNodeId", 64), ("TargetAxes", 72),
            ("RouteEnergyCost", 112), ("RouteTransitTicks", 120), ("RouteCooldownTicks", 128),
            ("RouteMaximumRiskBasisPoints", 136), ("Reserved2MustBeZero", 140),
            ("ProjectionDisclosureFlags", 144));
        Verify<NativeD5SeamPreviewV7>(SeamPreviewBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Ready", 8), ("TransitStatus", 12),
            ("RouteId", 16), ("AuthorityHead", 24), ("SeamId", 32), ("ObservationTick", 40),
            ("ArrivalTick", 48), ("ExpiresAtTick", 56), ("RemainingEnergy", 64),
            ("CooldownUntilTick", 72), ("DestinationAxes", 80), ("ReturnPolicy", 120),
            ("SourceTransitPhase", 124));
        Verify<NativeD5IntentV7>(IntentBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Kind", 8), ("ReservedMustBeZero", 12),
            ("RouteId", 16), ("TransitionId", 24), ("AuthorityHead", 32), ("TargetTick", 40));
        Verify<NativeD5IntentReceiptV7>(IntentReceiptBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Status", 8), ("Committed", 12),
            ("CanonicalHead", 16), ("CommittedTick", 24), ("CampaignHash", 32),
            ("ReservedMustBeZero", 40));
    }

    private static void Verify<T>(uint expectedSize, params (string Name, int Offset)[] fields)
        where T : struct
    {
        if (Marshal.SizeOf<T>() != expectedSize)
        {
            throw new TypeLoadException($"{typeof(T).Name} has size {Marshal.SizeOf<T>()}, expected {expectedSize}.");
        }

        foreach ((string name, int expectedOffset) in fields)
        {
            int actualOffset = checked((int)Marshal.OffsetOf<T>(name));
            if (actualOffset != expectedOffset)
            {
                throw new TypeLoadException($"{typeof(T).Name}.{name} has offset {actualOffset}, expected {expectedOffset}.");
            }
        }
    }
}

public enum D5CutoverStatusV7 : uint
{
    CutOver = 0,
    AlreadyInD5 = 1,
    Cancelled = 2,
    StaleCanonicalHash = 3,
    CompletionRequired = 4,
    Rejected = 5,
}

public enum D5IntentKindV7 : uint
{
    SelectRoute = 1,
    TraverseOrdinaryEdge = 2,
    CommitSeam = 3,
    SettleTransit = 4,
}

public enum D5RouteStepKindV7 : uint
{
    OrdinaryEdge = 1,
    Seam = 2,
}

public enum D5IntentStatusV7 : uint
{
    Committed = 0,
    NotInD5 = 1,
    ObjectiveComplete = 2,
    StalePreview = 3,
    IllegalRoute = 4,
    IllegalStep = 5,
    IllegalTransit = 6,
    TransitNotDue = 7,
    ArithmeticOverflow = 8,
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeCapabilitiesV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint MaximumAbiVersion;
    internal uint MaximumOperationalDimension;
    internal ulong FeatureFlags;
    internal uint RoutePreviewCount;
    internal uint MaximumAxesPerCampaignSnapshot;
    internal uint MaximumSeamPreviewBytes;
    internal uint ReservedMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5CutoverRequestV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong ExpectedD4CanonicalHash;
    internal uint CancellationRequested;
    internal uint ReservedMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5CutoverReceiptV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal D5CutoverStatusV7 Status;
    internal uint CampaignPhase;
    internal ulong SourceD4CanonicalHash;
    internal ulong CampaignHash;
    internal ulong D4AnchorDigest;
    internal ulong D5CanonicalHead;
    internal uint CutoverCommitted;
    internal uint ReservedMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5CampaignSnapshotV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint CampaignPhase;
    internal uint D5Active;
    internal uint ObjectiveComplete;
    internal uint TransitPhase;
    internal ulong CampaignHash;
    internal ulong D4AnchorDigest;
    internal ulong D4CompletionDigest;
    internal ulong PolicyDigest;
    internal ulong WorldCandidateDigest;
    internal ulong WorldAdmissionEvidenceHead;
    internal ulong Tick;
    internal ulong CanonicalHead;
    internal ulong NodeId;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV7Layout.AxisCount)]
    internal long[] Axes;
    internal ulong Energy;
    internal ulong SelectedRouteId;
    internal uint NextRouteStep;
    internal uint ReservedMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5RoutePreviewV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint Ready;
    internal uint RequiredHiddenAxis;
    internal ulong RouteId;
    internal ulong AuthorityHead;
    internal ulong StartNodeId;
    internal ulong ObjectiveNodeId;
    internal ulong EnergyCost;
    internal ulong TransitTicks;
    internal ulong CooldownTicks;
    internal uint MaximumRiskBasisPoints;
    internal ushort OrdinarySteps;
    internal ushort AddedAxisSteps;
    internal uint ReservedMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5RoutePreviewsV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint RouteCount;
    internal uint ReservedMustBeZero;
    internal NativeD5RoutePreviewV7 Route0;
    internal NativeD5RoutePreviewV7 Route1;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5RouteStepPreviewV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint Ready;
    internal uint StepIndex;
    internal D5RouteStepKindV7 StepKind;
    internal uint TargetDisclosed;
    internal uint RequiredHiddenAxis;
    internal uint ReservedMustBeZero;
    internal ulong RouteId;
    internal ulong AuthorityHead;
    internal ulong TransitionId;
    internal ulong FromNodeId;
    internal ulong TargetNodeId;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV7Layout.AxisCount)]
    internal long[] TargetAxes;
    internal ulong RouteEnergyCost;
    internal ulong RouteTransitTicks;
    internal ulong RouteCooldownTicks;
    internal uint RouteMaximumRiskBasisPoints;
    internal uint Reserved2MustBeZero;
    internal ulong ProjectionDisclosureFlags;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5SeamPreviewV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint Ready;
    internal uint TransitStatus;
    internal ulong RouteId;
    internal ulong AuthorityHead;
    internal ulong SeamId;
    internal ulong ObservationTick;
    internal ulong ArrivalTick;
    internal ulong ExpiresAtTick;
    internal ulong RemainingEnergy;
    internal ulong CooldownUntilTick;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV7Layout.AxisCount)]
    internal long[] DestinationAxes;
    internal uint ReturnPolicy;
    internal uint SourceTransitPhase;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5IntentV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal D5IntentKindV7 Kind;
    internal uint ReservedMustBeZero;
    internal ulong RouteId;
    internal ulong TransitionId;
    internal ulong AuthorityHead;
    internal ulong TargetTick;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD5IntentReceiptV7
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal D5IntentStatusV7 Status;
    internal uint Committed;
    internal ulong CanonicalHead;
    internal ulong CommittedTick;
    internal ulong CampaignHash;
    internal ulong ReservedMustBeZero;
}
