using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>Frozen caller-owned POD mirror of replay_player_v1.h.</summary>
internal static class AbiReplayPlayerV1Layout
{
    internal const uint Version = 1;
    internal const uint MaximumArtifactBytes = (8U * 1024U * 1024U) + 256U;
    internal const uint CapabilitiesBytes = 32;
    internal const uint CreateRequestBytes = 32;
    internal const uint OperationRequestBytes = 16;
    internal const uint LoadReceiptBytes = 56;
    internal const uint StepReceiptBytes = 40;
    internal const uint SnapshotBytes = 136;
    internal const uint D4ProjectionBytes = 104;
    internal const ulong RequiredFeatures = 0x0001UL | 0x0002UL | 0x0004UL | 0x0008UL;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeReplayPlayerCapabilitiesV1>(CapabilitiesBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("MaximumArtifactBytes", 8),
            ("MaximumLiveSessions", 12), ("MaximumReplayOperations", 16), ("ReservedMustBeZero", 20), ("FeatureFlags", 24));
        Verify<NativeReplayPlayerCreateRequestV1>(CreateRequestBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("ReplayBytes", 8), ("ReplayByteCount", 16),
            ("CancellationRequested", 20), ("ReservedMustBeZero", 24));
        Verify<NativeReplayPlayerOperationRequestV1>(OperationRequestBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("CancellationRequested", 8), ("ReservedMustBeZero", 12));
        Verify<NativeReplayPlayerLoadReceiptV1>(LoadReceiptBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Status", 8), ("ReservedMustBeZero", 12),
            ("D4TickCount", 16), ("D5IntentCount", 24), ("TerminalCanonicalHash", 32),
            ("AcceptedInputBytes", 40), ("MaximumRetainedReplayBytes", 48));
        Verify<NativeReplayPlayerStepReceiptV1>(StepReceiptBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Status", 8), ("Operation", 12),
            ("OperationIndex", 16), ("CanonicalHash", 24), ("Terminal", 32), ("ReservedMustBeZero", 36));
        Verify<NativeReplayPlayerSnapshotV1>(SnapshotBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Tick", 8), ("CanonicalHash", 16),
            ("Dimension", 24), ("PlayerPhase", 28), ("PlayerAxes", 32), ("GhostAxes", 64),
            ("GhostVitalityMilliunits", 96), ("GhostStatusCount", 100), ("CombatEventCount", 104),
            ("CausalEventCount", 108), ("UniverseTicks", 112), ("ProperSubticks", 120), ("LastCausalObservationTick", 128));
        Verify<NativeReplayPlayerD4ProjectionV1>(D4ProjectionBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("ObservationTick", 8), ("CanonicalHash", 16),
            ("Dimension", 24), ("VisibleActorCount", 28), ("PlayerSpatialAxes", 32),
            ("GhostSpatialAxes", 56), ("PlayerHiddenAxis", 80), ("GhostHiddenAxis", 88), ("DisclosureFlags", 96));
    }

    private static void Verify<T>(uint expectedSize, params (string Name, int Offset)[] fields) where T : struct
    {
        if (Marshal.SizeOf<T>() != expectedSize)
            throw new TypeLoadException($"{typeof(T).Name} has size {Marshal.SizeOf<T>()}, expected {expectedSize}.");
        foreach ((string name, int expectedOffset) in fields)
        {
            if (Marshal.OffsetOf<T>(name) != expectedOffset)
                throw new TypeLoadException($"{typeof(T).Name}.{name} has an unexpected ABI offset.");
        }
    }
}

public enum ReplayPlayerResultV1 : uint { Ok, InvalidArgument, UnsupportedAbiVersion, InvalidStructSize, BufferTooSmall, InvalidHandle, OutputOverlap, HandleCapacityExhausted, Cancelled, ReplayRejected, ReplayDiverged, LimitExceeded, AllocationFailure, D4ProjectionUnavailable, InternalFailure }
public enum ReplayPlayerStatusV1 : uint { Ready, Advanced, Terminal }
public enum ReplayPlayerOperationV1 : uint { None, D4Tick, D5Cutover, D5Intent }

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeReplayPlayerCapabilitiesV1 { internal uint StructSize, AbiVersion, MaximumArtifactBytes, MaximumLiveSessions, MaximumReplayOperations, ReservedMustBeZero; internal ulong FeatureFlags; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeReplayPlayerCreateRequestV1 { internal uint StructSize, AbiVersion; internal IntPtr ReplayBytes; internal uint ReplayByteCount, CancellationRequested; internal ulong ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeReplayPlayerOperationRequestV1 { internal uint StructSize, AbiVersion, CancellationRequested, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeReplayPlayerLoadReceiptV1 { internal uint StructSize, AbiVersion; internal ReplayPlayerStatusV1 Status; internal uint ReservedMustBeZero; internal ulong D4TickCount, D5IntentCount, TerminalCanonicalHash, AcceptedInputBytes, MaximumRetainedReplayBytes; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeReplayPlayerStepReceiptV1 { internal uint StructSize, AbiVersion; internal ReplayPlayerStatusV1 Status; internal ReplayPlayerOperationV1 Operation; internal ulong OperationIndex, CanonicalHash; internal uint Terminal, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeReplayPlayerSnapshotV1 { internal uint StructSize, AbiVersion; internal ulong Tick, CanonicalHash; internal uint Dimension, PlayerPhase; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 4)] internal long[] PlayerAxes; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 4)] internal long[] GhostAxes; internal int GhostVitalityMilliunits; internal uint GhostStatusCount, CombatEventCount, CausalEventCount; internal ulong UniverseTicks, ProperSubticks, LastCausalObservationTick; }
[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeReplayPlayerD4ProjectionV1 { internal uint StructSize, AbiVersion; internal ulong ObservationTick, CanonicalHash; internal uint Dimension, VisibleActorCount; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 3)] internal long[] PlayerSpatialAxes; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 3)] internal long[] GhostSpatialAxes; internal long PlayerHiddenAxis, GhostHiddenAxis; internal ulong DisclosureFlags; }
