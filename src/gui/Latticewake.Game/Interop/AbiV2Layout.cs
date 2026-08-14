using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// Frozen managed mirror of the native v2 C ABI.  These host-layout structs
/// are deliberately not save, replay, or network encodings.
/// </summary>
internal static class AbiV2Layout
{
    // Creation deliberately remains on the stable v1 configuration contract.
    internal const uint ConfigurationVersion = 1;
    internal const uint Version = 2;
    internal const uint TickRateHz = 60;
    internal const uint TickPipelineVersion = 1;
    internal const uint MaxCommandsPerTick = 8;

    internal const uint RequiredD4Features =
        (uint)(ArenaFeature.D4SemanticActions | ArenaFeature.D4TransitionPreview |
               ArenaFeature.D4Projection | ArenaFeature.D4DisclosureSnapshot);

    internal static void VerifyManagedLayout()
    {
        Verify<NativeSimulationConfig>(48, ("StructSize", 0), ("AbiVersion", 4),
            ("SessionId", 8), ("MasterSeed", 16), ("RulesetGeneration", 24),
            ("ContentCompatibilityGeneration", 32), ("TickPipelineVersion", 40),
            ("ReservedMustBeZero", 44));
        Verify<NativeCommandV2>(64, ("StructSize", 0), ("AbiVersion", 4),
            ("SessionId", 8), ("TargetTick", 16), ("IssuerId", 24), ("ActorId", 28),
            ("IssuerSequence", 32), ("ActionKind", 40), ("TickPipelineVersion", 44),
            ("RulesetGeneration", 48), ("ContentCompatibilityGeneration", 56));
        Verify<NativeTransitionPreviewV2>(112, ("StructSize", 0), ("AbiVersion", 4),
            ("SessionId", 8), ("ObservationTick", 16), ("CanonicalHash", 24),
            ("SeamId", 32), ("ActorStateHead", 40), ("ExpiresAtTick", 48),
            ("ArrivalTick", 56), ("DestinationAxis0", 64), ("DestinationAxis1", 72),
            ("DestinationAxis2", 80), ("DestinationAxis3", 88), ("Dimension", 96),
            ("PlayerPhase", 100), ("Ready", 104), ("ReservedMustBeZero", 108));
        Verify<NativeTickReceiptV2>(96, ("StructSize", 0), ("AbiVersion", 4),
            ("Committed", 8), ("CommandRejection", 12), ("CommittedTick", 16),
            ("CanonicalHash", 24), ("PhaseCount", 32), ("Phase0", 36),
            ("D4Rejection", 88), ("ReservedMustBeZero", 92));
        Verify<NativeSnapshotV2>(144, ("StructSize", 0), ("AbiVersion", 4), ("Tick", 8),
            ("CanonicalHash", 16), ("Dimension", 24), ("PlayerPhase", 28),
            ("PlayerAxis0", 32), ("GhostAxis0", 64), ("GhostVitalityMilliunits", 96),
            ("GhostStatusCount", 100), ("CombatEventCount", 104), ("CausalEventCount", 108),
            ("DisclosureFlags", 112), ("UniverseTicks", 120), ("ProperSubticks", 128),
            ("LastCausalObservationTick", 136));
        Verify<NativeProjectionV2>(104, ("StructSize", 0), ("AbiVersion", 4),
            ("ObservationTick", 8), ("CanonicalHash", 16), ("Dimension", 24),
            ("VisibleActorCount", 28), ("PlayerSpatialAxis0", 32),
            ("GhostSpatialAxis0", 56), ("PlayerHiddenAxis", 80),
            ("GhostHiddenAxis", 88), ("DisclosureFlags", 96));
        Verify<NativeCapabilitiesV2>(32, ("StructSize", 0), ("AbiVersion", 4),
            ("MaximumAbiVersion", 8), ("MaximumOperationalDimension", 12),
            ("FeatureFlags", 16), ("MaximumCommandsPerTick", 24),
            ("ReservedMustBeZero", 28));
    }

    private static void Verify<T>(int expectedSize, params (string Name, int Offset)[] fields)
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

[Flags]
public enum ArenaFeature : ulong
{
    None = 0,
    D4SemanticActions = 0x0001,
    D4TransitionPreview = 0x0002,
    D4Projection = 0x0004,
    D4DisclosureSnapshot = 0x0008,
    D4SafeRgbaRender = 0x0010,
    D4RenderCameraFrame = 0x0020,
    D4RenderAtomicOutput = 0x0040,
    SemanticActionsV4 = 0x0080,
    SemanticPreviewsV4 = 0x0100,
    SemanticCancelV4 = 0x0200,
}

public enum ArenaResult : uint
{
    Ok = 0,
    InvalidArgument = 1,
    UnsupportedAbiVersion = 2,
    InvalidStructSize = 3,
    BufferTooSmall = 4,
    InvalidHandle = 5,
    CommandLimitExceeded = 6,
    InvalidEnum = 7,
    InvalidPayload = 8,
    UnsupportedPipelineVersion = 9,
    AllocationFailure = 10,
    InternalFailure = 11,
    OutputOverlap = 12,
    HandleCapacityExhausted = 13,
    D4PreviewUnavailable = 14,
    D4PreviewWrongSession = 15,
    D4PreviewStale = 16,
    D4PreviewTampered = 17,
    RenderCancelled = 18,
    RenderSourceChanged = 19,
    RenderRejected = 20,
    SemanticPreviewUnavailable = 21,
    SemanticPreviewWrongSession = 22,
    SemanticPreviewStale = 23,
    SemanticPreviewTampered = 24,
    SemanticActionUnsupported = 25,
    PersistenceUnavailable = 26,
    PersistenceRejected = 27,
    ReplayUnavailable = 28,
    Scene3dUnavailable = 29,
    D5CutoverCompletionRequired = 30,
    D5CutoverStale = 31,
    D5CutoverCancelled = 32,
    D5CutoverRejected = 33,
    D5NotActive = 34,
    D5PreviewStale = 35,
    D5PreviewTampered = 36,
    D5IntentRejected = 37,
    D6Cancelled = 38,
    D6D5Required = 39,
    D6D5ObjectiveRequired = 40,
    D6Stale = 41,
    D6AlreadyActive = 42,
    D6NotActive = 43,
    D6AdmissionRejected = 44,
    D6PersistenceUnavailable = 45,
    D6PersistenceRejected = 46,
    D6IntentRejected = 47,
    D5AftermathRejected = 48,
    D5ConfrontationRejected = 49,
    MixedSevenNotActive = 50,
}

public enum SemanticAction : uint
{
    MovePositiveAxis0 = 1,
    MoveNegativeAxis0 = 2,
    QSpectralStrike = 3,
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeSimulationConfig
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong SessionId;
    internal ulong MasterSeed;
    internal ulong RulesetGeneration;
    internal ulong ContentCompatibilityGeneration;
    internal uint TickPipelineVersion;
    internal uint ReservedMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeCommandV2
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong SessionId;
    internal ulong TargetTick;
    internal uint IssuerId;
    internal uint ActorId;
    internal ulong IssuerSequence;
    internal uint ActionKind;
    internal uint TickPipelineVersion;
    internal ulong RulesetGeneration;
    internal ulong ContentCompatibilityGeneration;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeTransitionPreviewV2
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong SessionId;
    internal ulong ObservationTick;
    internal ulong CanonicalHash;
    internal ulong SeamId;
    internal ulong ActorStateHead;
    internal ulong ExpiresAtTick;
    internal ulong ArrivalTick;
    internal long DestinationAxis0;
    internal long DestinationAxis1;
    internal long DestinationAxis2;
    internal long DestinationAxis3;
    internal uint Dimension;
    internal uint PlayerPhase;
    internal uint Ready;
    internal uint ReservedMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeTickReceiptV2
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint Committed;
    internal uint CommandRejection;
    internal ulong CommittedTick;
    internal ulong CanonicalHash;
    internal uint PhaseCount;
    internal uint Phase0;
    internal uint Phase1;
    internal uint Phase2;
    internal uint Phase3;
    internal uint Phase4;
    internal uint Phase5;
    internal uint Phase6;
    internal uint Phase7;
    internal uint Phase8;
    internal uint Phase9;
    internal uint Phase10;
    internal uint Phase11;
    internal uint Phase12;
    internal uint D4Rejection;
    internal uint ReservedMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeSnapshotV2
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong Tick;
    internal ulong CanonicalHash;
    internal uint Dimension;
    internal uint PlayerPhase;
    internal long PlayerAxis0;
    internal long PlayerAxis1;
    internal long PlayerAxis2;
    internal long PlayerAxis3;
    internal long GhostAxis0;
    internal long GhostAxis1;
    internal long GhostAxis2;
    internal long GhostAxis3;
    internal int GhostVitalityMilliunits;
    internal uint GhostStatusCount;
    internal uint CombatEventCount;
    internal uint CausalEventCount;
    internal ulong DisclosureFlags;
    internal ulong UniverseTicks;
    internal ulong ProperSubticks;
    internal ulong LastCausalObservationTick;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeProjectionV2
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong ObservationTick;
    internal ulong CanonicalHash;
    internal uint Dimension;
    internal uint VisibleActorCount;
    internal long PlayerSpatialAxis0;
    internal long PlayerSpatialAxis1;
    internal long PlayerSpatialAxis2;
    internal long GhostSpatialAxis0;
    internal long GhostSpatialAxis1;
    internal long GhostSpatialAxis2;
    internal long PlayerHiddenAxis;
    internal long GhostHiddenAxis;
    internal ulong DisclosureFlags;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeCapabilitiesV2
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint MaximumAbiVersion;
    internal uint MaximumOperationalDimension;
    internal ulong FeatureFlags;
    internal uint MaximumCommandsPerTick;
    internal uint ReservedMustBeZero;
}
