using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// Frozen host-layout mirror for the additive live resident-Echo fixed-tick
/// ABI. The request contains only a stale-source guard; policy selection,
/// fallback, command composition, and canonical mutation stay native-owned.
/// </summary>
internal static class AbiV6LiveGhostAiLayout
{
    internal const uint Version = 6;
    internal const uint CapabilitiesBytes = 48;
    internal const uint RequestBytes = 16;
    internal const uint ReceiptBytes = 168;
    internal const int TickPhaseCount = 13;
    internal const ulong LiveGhostAiFixedTickFeature = 0x4000;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeCapabilitiesV6>(CapabilitiesBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("MaximumAbiVersion", 8),
            ("MaximumOperationalDimension", 12), ("FeatureFlags", 16),
            ("MaximumCommandsPerTick", 24), ("MaximumTickPhaseCount", 28),
            ("MaximumWorkBudgetUnits", 32), ("ReservedMustBeZero", 40),
            ("ReservedPaddingMustBeZero", 44));
        Verify<NativeLiveGhostAiTickRequestV6>(RequestBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("ExpectedCanonicalHash", 8));
        Verify<NativeLiveGhostAiTickReceiptV6>(ReceiptBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Status", 8),
            ("PolicyIdentity", 16), ("SourceCanonicalHash", 32),
            ("CallerCommandCount", 72), ("TickCommitted", 88),
            ("TickCommittedTick", 96), ("TickPhases", 116));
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

/// <summary>Copied native v6 live-AI outcome; it is not an AI model result.</summary>
public enum LiveGhostAiTickStatusV6 : uint
{
    PolicyCommandCommitted = 0,
    FallbackCommandCommitted = 1,
    InvalidHandle = 2,
    NotEnabled = 3,
    InvalidConfiguration = 4,
    CanonicalCopyUnavailable = 5,
    StaleExpectedCanonicalHash = 6,
    CommandBatchFull = 7,
    GhostIssuerConflict = 8,
    FallbackUnavailable = 9,
    TickRejected = 10,
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeCapabilitiesV6
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint MaximumAbiVersion;
    internal uint MaximumOperationalDimension;
    internal ulong FeatureFlags;
    internal uint MaximumCommandsPerTick;
    internal uint MaximumTickPhaseCount;
    internal ulong MaximumWorkBudgetUnits;
    internal uint ReservedMustBeZero;
    internal uint ReservedPaddingMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeLiveGhostAiTickRequestV6
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong ExpectedCanonicalHash;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeLiveGhostAiTickReceiptV6
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal LiveGhostAiTickStatusV6 Status;
    internal uint ContractVersion;
    internal ulong PolicyIdentity;
    internal ulong CatalogDigest;
    internal ulong SourceCanonicalHash;
    internal ulong SourceStateDigest;
    internal ulong SourceTick;
    internal ulong WorkBudgetUnits;
    internal ulong OperationsExamined;
    internal uint CallerCommandCount;
    internal uint SubmittedCommandCount;
    internal uint UsedPolicyCommand;
    internal uint UsedWaitFallback;
    internal uint TickCommitted;
    internal uint TickCommandRejection;
    internal ulong TickCommittedTick;
    internal ulong TickCanonicalHash;
    internal uint TickPhaseCount;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiV6LiveGhostAiLayout.TickPhaseCount)]
    internal uint[] TickPhases;
}
