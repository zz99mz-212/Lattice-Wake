using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// Frozen managed mirror of the additive native v4 semantic-action ABI.
/// Commands contain no gameplay payload: the native handle derives every
/// edge, seam, and target fact from its current canonical state.
/// </summary>
internal static class AbiV4Layout
{
    internal const uint Version = 4;
    internal const uint SemanticCommandBytes = 64;
    internal const uint SemanticPreviewBytes = 64;
    internal const uint CapabilitiesBytes = 40;

    internal const ulong RequiredSemanticFeatures =
        (ulong)(ArenaFeature.SemanticActionsV4 | ArenaFeature.SemanticPreviewsV4 | ArenaFeature.SemanticCancelV4);

    internal static void VerifyManagedLayout()
    {
        Verify<NativeSemanticCommandV4>(SemanticCommandBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("SessionId", 8), ("TargetTick", 16), ("IssuerId", 24), ("ActorId", 28),
            ("IssuerSequence", 32), ("ActionKind", 40), ("TickPipelineVersion", 44),
            ("RulesetGeneration", 48), ("ContentCompatibilityGeneration", 56));
        Verify<NativeSemanticActionPreviewV4>(SemanticPreviewBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("SessionId", 8), ("ObservationTick", 16), ("CanonicalHash", 24), ("ActionKind", 32),
            ("Ready", 36), ("PrimaryId", 40), ("SecondaryId", 48), ("ReservedMustBeZero", 56),
            ("ReservedPaddingMustBeZero", 60));
        Verify<NativeCapabilitiesV4>(CapabilitiesBytes, ("StructSize", 0), ("AbiVersion", 4),
            ("MaximumAbiVersion", 8), ("MaximumOperationalDimension", 12), ("FeatureFlags", 16),
            ("MaximumCommandsPerTick", 24), ("SemanticPreviewBytes", 28), ("ReservedMustBeZero", 32),
            ("ReservedPaddingMustBeZero", 36));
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

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeSemanticCommandV4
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
internal struct NativeSemanticActionPreviewV4
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong SessionId;
    internal ulong ObservationTick;
    internal ulong CanonicalHash;
    internal uint ActionKind;
    internal uint Ready;
    internal ulong PrimaryId;
    internal ulong SecondaryId;
    internal uint ReservedMustBeZero;
    internal uint ReservedPaddingMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeCapabilitiesV4
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint MaximumAbiVersion;
    internal uint MaximumOperationalDimension;
    internal ulong FeatureFlags;
    internal uint MaximumCommandsPerTick;
    internal uint SemanticPreviewBytes;
    internal uint ReservedMustBeZero;
    internal uint ReservedPaddingMustBeZero;
}

/// <summary>Only these v4 actions have executable native contracts today.</summary>
public enum SemanticActionV4 : uint
{
    MovePositiveAxis0 = 1,
    MoveNegativeAxis0 = 2,
    Wait = 4,
    TraverseObservedEdge = 5,
    TransitionObservedSeam = 6,
    TargetedQStrike = 7,
    RoutePulse = 8,
    CausalBandage = 9,
    GuardObjective = 12,
}
