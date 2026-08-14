using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>Frozen caller-owned POD mirror of atomic_store_v1.h.</summary>
internal static class AbiAtomicStoreV1Layout
{
    internal const uint Version = 1;
    internal const uint MaximumArtifactBytes = (8U * 1024U * 1024U) + 256U;
    internal const uint MaximumPathBytes = 4096;
    internal const uint CapabilitiesBytes = 32, OpenRequestBytes = 32, OperationRequestBytes = 16, PersistRequestBytes = 32, CommitReceiptBytes = 48, RecoveryReceiptBytes = 32, LoadReceiptBytes = 32;
    internal const ulong RequiredFeatures = 0x0001UL | 0x0002UL | 0x0004UL | 0x0008UL;
    internal const ulong LinuxSecureDirectoryFeature = 0x0010UL;
    internal const uint CreateFinalDirectoryFlag = 0x0001U;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeAtomicStoreCapabilitiesV1>(CapabilitiesBytes, ("StructSize", 0), ("AbiVersion", 4), ("MaximumArtifactBytes", 8), ("MaximumPathBytes", 12), ("MaximumLiveSessions", 16), ("ReservedMustBeZero", 20), ("FeatureFlags", 24));
        Verify<NativeAtomicStoreOpenRequestV1>(OpenRequestBytes, ("StructSize", 0), ("AbiVersion", 4), ("AbsolutePathUtf8", 8), ("AbsolutePathByteCount", 16), ("CancellationRequested", 20), ("Flags", 24), ("ReservedMustBeZero", 28));
        Verify<NativeAtomicStoreOperationRequestV1>(OperationRequestBytes, ("StructSize", 0), ("AbiVersion", 4), ("CancellationRequested", 8), ("ReservedMustBeZero", 12));
        Verify<NativeAtomicStorePersistRequestV1>(PersistRequestBytes, ("StructSize", 0), ("AbiVersion", 4), ("ArtifactBytes", 8), ("ArtifactByteCount", 16), ("CancellationRequested", 20), ("ReservedMustBeZero", 24));
        Verify<NativeAtomicStoreCommitReceiptV1>(CommitReceiptBytes, ("StructSize", 0), ("AbiVersion", 4), ("Transaction", 8), ("NewDigest", 16), ("PreviousDigest", 24), ("BytesWritten", 32), ("CancellationDeferred", 40), ("ReservedMustBeZero", 44));
        Verify<NativeAtomicStoreRecoveryReceiptV1>(RecoveryReceiptBytes, ("StructSize", 0), ("AbiVersion", 4), ("Action", 8), ("PreviousRetained", 12), ("SelectedDigest", 16), ("ReservedMustBeZero", 24));
        Verify<NativeAtomicStoreLoadReceiptV1>(LoadReceiptBytes, ("StructSize", 0), ("AbiVersion", 4), ("ArtifactIdentity", 8), ("ArtifactBytes", 16), ("ReservedMustBeZero", 24));
    }

    private static void Verify<T>(uint size, params (string Name, int Offset)[] fields) where T : struct
    {
        if (Marshal.SizeOf<T>() != size) throw new TypeLoadException($"{typeof(T).Name} has an unexpected ABI size.");
        foreach ((string name, int offset) in fields) if (Marshal.OffsetOf<T>(name) != offset) throw new TypeLoadException($"{typeof(T).Name}.{name} has an unexpected ABI offset.");
    }
}

public enum AtomicStoreResultV1 : uint { Ok, InvalidArgument, UnsupportedAbiVersion, InvalidStructSize, BufferTooSmall, InvalidHandle, OutputOverlap, HandleCapacityExhausted, Cancelled, Empty, Busy, PermissionDenied, NoSpace, UnsafeEntry, IoFailure, VerificationFailed, RecoveryRequired, Unrecoverable, AllocationFailure, UnsupportedPlatform, InternalFailure }
public enum AtomicStoreRecoveryActionV1 : uint { None, FinalizedNew, PublishedPending, RestoredPrevious, RolledBackOldCurrent, RemovedOrphan }

[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeAtomicStoreCapabilitiesV1 { internal uint StructSize, AbiVersion, MaximumArtifactBytes, MaximumPathBytes, MaximumLiveSessions, ReservedMustBeZero; internal ulong FeatureFlags; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeAtomicStoreOpenRequestV1 { internal uint StructSize, AbiVersion; internal IntPtr AbsolutePathUtf8; internal uint AbsolutePathByteCount, CancellationRequested, Flags, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeAtomicStoreOperationRequestV1 { internal uint StructSize, AbiVersion, CancellationRequested, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeAtomicStorePersistRequestV1 { internal uint StructSize, AbiVersion; internal IntPtr ArtifactBytes; internal uint ArtifactByteCount, CancellationRequested; internal ulong ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeAtomicStoreCommitReceiptV1 { internal uint StructSize, AbiVersion; internal ulong Transaction, NewDigest, PreviousDigest, BytesWritten; internal uint CancellationDeferred, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeAtomicStoreRecoveryReceiptV1 { internal uint StructSize, AbiVersion; internal AtomicStoreRecoveryActionV1 Action; internal uint PreviousRetained; internal ulong SelectedDigest, ReservedMustBeZero; }
[StructLayout(LayoutKind.Sequential, Pack = 8)] internal struct NativeAtomicStoreLoadReceiptV1 { internal uint StructSize, AbiVersion; internal ulong ArtifactIdentity, ArtifactBytes, ReservedMustBeZero; }
