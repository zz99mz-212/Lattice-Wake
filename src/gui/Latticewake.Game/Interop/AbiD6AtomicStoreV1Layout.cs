using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

internal static class AbiD6AtomicStoreV1Layout
{
    internal const uint Version = 1;
    internal const uint MaximumArtifactBytes = 14_745_856;
    internal const uint MaximumPathBytes = 4096;
    internal const uint CapabilitiesBytes = 32, OpenRequestBytes = 32, OperationRequestBytes = 16,
        PersistRequestBytes = 32, CommitReceiptBytes = 48, RecoveryReceiptBytes = 32, LoadReceiptBytes = 32;
    internal const ulong RequiredFeatures = 0x0001UL | 0x0002UL | 0x0004UL | 0x0008UL;
    internal const ulong LinuxSecureDirectoryFeature = 0x0010UL;
    internal const uint CreateFinalDirectoryFlag = 0x0001U;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeD6AtomicStoreCapabilitiesV1>(CapabilitiesBytes, ("StructSize", 0), ("AbiVersion", 4), ("MaximumArtifactBytes", 8), ("MaximumPathBytes", 12), ("MaximumLiveSessions", 16), ("ReservedMustBeZero", 20), ("FeatureFlags", 24));
        Verify<NativeD6AtomicStoreOpenRequestV1>(OpenRequestBytes, ("StructSize", 0), ("AbiVersion", 4), ("AbsolutePathUtf8", 8), ("AbsolutePathByteCount", 16), ("CancellationRequested", 20), ("Flags", 24), ("ReservedMustBeZero", 28));
        Verify<NativeD6AtomicStoreOperationRequestV1>(OperationRequestBytes, ("StructSize", 0), ("AbiVersion", 4), ("CancellationRequested", 8), ("ReservedMustBeZero", 12));
        Verify<NativeD6AtomicStorePersistRequestV1>(PersistRequestBytes, ("StructSize", 0), ("AbiVersion", 4), ("ArtifactBytes", 8), ("ArtifactByteCount", 16), ("CancellationRequested", 20), ("ReservedMustBeZero", 24));
        Verify<NativeD6AtomicStoreCommitReceiptV1>(CommitReceiptBytes, ("StructSize", 0), ("AbiVersion", 4), ("Transaction", 8), ("NewDigest", 16), ("PreviousDigest", 24), ("BytesWritten", 32), ("CancellationDeferred", 40), ("ReservedMustBeZero", 44));
        Verify<NativeD6AtomicStoreRecoveryReceiptV1>(RecoveryReceiptBytes, ("StructSize", 0), ("AbiVersion", 4), ("Action", 8), ("PreviousRetained", 12), ("SelectedDigest", 16), ("ReservedMustBeZero", 24));
        Verify<NativeD6AtomicStoreLoadReceiptV1>(LoadReceiptBytes, ("StructSize", 0), ("AbiVersion", 4), ("D6CanonicalHash", 8), ("ArtifactBytes", 16), ("ReservedMustBeZero", 24));
    }

    private static void Verify<T>(uint size, params (string Name, int Offset)[] fields) where T : struct
    {
        if (Marshal.SizeOf<T>() != size) throw new TypeLoadException($"{typeof(T).Name} has an unexpected ABI size.");
        foreach ((string name, int offset) in fields)
            if (Marshal.OffsetOf<T>(name) != offset) throw new TypeLoadException($"{typeof(T).Name}.{name} has an unexpected ABI offset.");
    }
}

public enum D6AtomicStoreResultV1 : uint { Ok, InvalidArgument, UnsupportedAbiVersion, InvalidStructSize, BufferTooSmall, InvalidHandle, OutputOverlap, HandleCapacityExhausted, Cancelled, Empty, Busy, PermissionDenied, NoSpace, UnsafeEntry, IoFailure, VerificationFailed, RecoveryRequired, Unrecoverable, AllocationFailure, UnsupportedPlatform, InternalFailure }
public enum D6AtomicStoreRecoveryActionV1 : uint { None, FinalizedNew, PublishedPending, RestoredPrevious, RolledBackOldCurrent, RemovedOrphan }

[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeD6AtomicStoreCapabilitiesV1 { internal uint StructSize, AbiVersion, MaximumArtifactBytes, MaximumPathBytes, MaximumLiveSessions, ReservedMustBeZero; internal ulong FeatureFlags; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeD6AtomicStoreOpenRequestV1 { internal uint StructSize, AbiVersion; internal IntPtr AbsolutePathUtf8; internal uint AbsolutePathByteCount, CancellationRequested, Flags, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeD6AtomicStoreOperationRequestV1 { internal uint StructSize, AbiVersion, CancellationRequested, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeD6AtomicStorePersistRequestV1 { internal uint StructSize, AbiVersion; internal IntPtr ArtifactBytes; internal uint ArtifactByteCount, CancellationRequested; internal ulong ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeD6AtomicStoreCommitReceiptV1 { internal uint StructSize, AbiVersion; internal ulong Transaction, NewDigest, PreviousDigest, BytesWritten; internal uint CancellationDeferred, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeD6AtomicStoreRecoveryReceiptV1 { internal uint StructSize, AbiVersion; internal D6AtomicStoreRecoveryActionV1 Action; internal uint PreviousRetained; internal ulong SelectedDigest, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeD6AtomicStoreLoadReceiptV1 { internal uint StructSize, AbiVersion; internal ulong D6CanonicalHash, ArtifactBytes, ReservedMustBeZero; }
