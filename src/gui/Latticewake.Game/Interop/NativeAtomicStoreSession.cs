using System.Runtime.InteropServices;
using System.Text;

namespace Latticewake.Game.Interop;

/// <summary>Opaque native durable-store consumer; C# transports no parsed save content.</summary>
public sealed class NativeAtomicStoreSession : IDisposable
{
    private readonly object gate = new();
    private ulong handle;
    private bool disposed;

    private NativeAtomicStoreSession(ulong handle) => this.handle = handle;
    ~NativeAtomicStoreSession() => ReleaseNative();

    public static AtomicStoreCapabilitiesV1 GetCapabilities()
    {
        AbiAtomicStoreV1Layout.VerifyManagedLayout();
        NativeAtomicStoreCapabilitiesV1 native = default; uint required = 0;
        ThrowOnFailure(NativeMethods.arena_atomic_store_get_capabilities_v1(ref native, AbiAtomicStoreV1Layout.CapabilitiesBytes, ref required), "query AtomicStore capabilities");
        if (required != AbiAtomicStoreV1Layout.CapabilitiesBytes || native.StructSize != required || native.AbiVersion != AbiAtomicStoreV1Layout.Version || native.ReservedMustBeZero != 0 || native.MaximumArtifactBytes is 0 or > AbiAtomicStoreV1Layout.MaximumArtifactBytes || native.MaximumPathBytes is 0 or > AbiAtomicStoreV1Layout.MaximumPathBytes || native.MaximumLiveSessions is 0 or > 16 || (native.FeatureFlags & AbiAtomicStoreV1Layout.RequiredFeatures) != AbiAtomicStoreV1Layout.RequiredFeatures)
            throw new InvalidOperationException("Native AtomicStore capabilities did not satisfy the v1 copied contract.");
        return new(native.MaximumArtifactBytes, native.MaximumPathBytes, native.MaximumLiveSessions, native.FeatureFlags);
    }

    public static NativeAtomicStoreSession Open(
        string absoluteDirectory,
        bool cancellationRequested = false,
        bool createFinalDirectoryIfMissing = false)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(absoluteDirectory);
        if (!Path.IsPathFullyQualified(absoluteDirectory))
            throw new ArgumentException("AtomicStore requires an explicit absolute directory.", nameof(absoluteDirectory));
        if (!createFinalDirectoryIfMissing && !Directory.Exists(absoluteDirectory))
            throw new DirectoryNotFoundException("The explicit AtomicStore directory does not exist.");
        AtomicStoreCapabilitiesV1 capabilities = GetCapabilities();
        if (!OperatingSystem.IsLinux() || (capabilities.FeatureFlags & AbiAtomicStoreV1Layout.LinuxSecureDirectoryFeature) == 0)
            throw new PlatformNotSupportedException("Native AtomicStore secure-directory durability is unavailable on this platform.");
        byte[] utf8 = Encoding.UTF8.GetBytes(absoluteDirectory);
        if (utf8.Length == 0 || utf8.Length > capabilities.MaximumPathBytes || utf8.Contains((byte)0)) throw new ArgumentOutOfRangeException(nameof(absoluteDirectory));
        GCHandle pin = GCHandle.Alloc(utf8, GCHandleType.Pinned);
        try
        {
            var request = new NativeAtomicStoreOpenRequestV1 { StructSize = AbiAtomicStoreV1Layout.OpenRequestBytes, AbiVersion = AbiAtomicStoreV1Layout.Version, AbsolutePathUtf8 = pin.AddrOfPinnedObject(), AbsolutePathByteCount = checked((uint)utf8.Length), CancellationRequested = cancellationRequested ? 1U : 0U, Flags = createFinalDirectoryIfMissing ? AbiAtomicStoreV1Layout.CreateFinalDirectoryFlag : 0U };
            ThrowOnFailure(NativeMethods.arena_atomic_store_open_v1(ref request, out ulong handle), "open AtomicStore directory");
            if (handle == 0) throw new InvalidOperationException("Native AtomicStore returned a zero opaque handle.");
            return new(handle);
        }
        finally { pin.Free(); }
    }

    public AtomicStoreRecoveryReceiptV1 Recover(bool cancellationRequested = false) => WithHandle(value =>
    {
        var request = Operation(cancellationRequested); NativeAtomicStoreRecoveryReceiptV1 native = default; uint required = 0;
        AtomicStoreResultV1 result = NativeMethods.arena_atomic_store_recover_v1(value, ref request, ref native, AbiAtomicStoreV1Layout.RecoveryReceiptBytes, ref required);
        if (result is not AtomicStoreResultV1.Ok and not AtomicStoreResultV1.Empty) ThrowOnFailure(result, "recover AtomicStore");
        if (required != AbiAtomicStoreV1Layout.RecoveryReceiptBytes || native.StructSize != required || native.AbiVersion != AbiAtomicStoreV1Layout.Version || !Enum.IsDefined(native.Action) || native.PreviousRetained > 1 || native.ReservedMustBeZero != 0) throw new InvalidOperationException("Native AtomicStore recovery receipt did not satisfy the v1 copied contract.");
        return new AtomicStoreRecoveryReceiptV1(native.Action, native.PreviousRetained != 0, native.SelectedDigest, result == AtomicStoreResultV1.Empty);
    });

    public AtomicStoreCommitReceiptV1 Persist(byte[] opaqueArtifact, bool cancellationRequested = false)
    {
        ArgumentNullException.ThrowIfNull(opaqueArtifact);
        if (opaqueArtifact.Length == 0 || opaqueArtifact.Length > AbiAtomicStoreV1Layout.MaximumArtifactBytes) throw new ArgumentOutOfRangeException(nameof(opaqueArtifact));
        GCHandle pin = GCHandle.Alloc(opaqueArtifact, GCHandleType.Pinned);
        try { return WithHandle(value => PersistPinned(value, pin.AddrOfPinnedObject(), checked((uint)opaqueArtifact.Length), cancellationRequested)); }
        finally { pin.Free(); }
    }

    public AtomicStoreCurrentV1 CopyCurrent(bool cancellationRequested = false) => WithHandle(value =>
    {
        var request = Operation(cancellationRequested); var empty = Array.Empty<byte>(); NativeAtomicStoreLoadReceiptV1 receipt = default; uint requiredArtifact = 0, requiredReceipt = 0;
        AtomicStoreResultV1 result = NativeMethods.arena_atomic_store_copy_current_v1(value, ref request, empty, 0, ref receipt, 0, ref requiredArtifact, ref requiredReceipt);
        if (result != AtomicStoreResultV1.BufferTooSmall) { ThrowOnFailure(result, "negotiate AtomicStore current artifact"); throw new InvalidOperationException("AtomicStore did not return size negotiation for an empty caller buffer."); }
        if (requiredArtifact == 0 || requiredArtifact > AbiAtomicStoreV1Layout.MaximumArtifactBytes || requiredReceipt != AbiAtomicStoreV1Layout.LoadReceiptBytes) throw new InvalidOperationException("AtomicStore returned invalid current-artifact size negotiation.");
        byte[] artifact = GC.AllocateUninitializedArray<byte>(checked((int)requiredArtifact)); receipt = default; uint copiedArtifact = 0, copiedReceipt = 0;
        ThrowOnFailure(NativeMethods.arena_atomic_store_copy_current_v1(value, ref request, artifact, requiredArtifact, ref receipt, AbiAtomicStoreV1Layout.LoadReceiptBytes, ref copiedArtifact, ref copiedReceipt), "copy AtomicStore current artifact");
        if (copiedArtifact != requiredArtifact || copiedReceipt != AbiAtomicStoreV1Layout.LoadReceiptBytes || receipt.StructSize != copiedReceipt || receipt.AbiVersion != AbiAtomicStoreV1Layout.Version || receipt.ReservedMustBeZero != 0 || receipt.ArtifactBytes != copiedArtifact) throw new InvalidOperationException("Native AtomicStore current-artifact receipt did not satisfy the v1 copied contract.");
        return new AtomicStoreCurrentV1(artifact, new AtomicStoreLoadReceiptV1(receipt.ArtifactIdentity, receipt.ArtifactBytes));
    });

    public void Dispose() { ReleaseNative(); GC.SuppressFinalize(this); }

    private AtomicStoreCommitReceiptV1 PersistPinned(ulong value, IntPtr bytes, uint count, bool cancelled)
    {
        var request = new NativeAtomicStorePersistRequestV1 { StructSize = AbiAtomicStoreV1Layout.PersistRequestBytes, AbiVersion = AbiAtomicStoreV1Layout.Version, ArtifactBytes = bytes, ArtifactByteCount = count, CancellationRequested = cancelled ? 1U : 0U };
        NativeAtomicStoreCommitReceiptV1 native = default; uint required = 0;
        ThrowOnFailure(NativeMethods.arena_atomic_store_persist_v1(value, ref request, ref native, AbiAtomicStoreV1Layout.CommitReceiptBytes, ref required), "persist opaque AtomicStore artifact");
        if (required != AbiAtomicStoreV1Layout.CommitReceiptBytes || native.StructSize != required || native.AbiVersion != AbiAtomicStoreV1Layout.Version || native.CancellationDeferred > 1 || native.ReservedMustBeZero != 0 || native.BytesWritten < count) throw new InvalidOperationException("Native AtomicStore commit receipt did not satisfy the v1 copied contract.");
        return new(native.Transaction, native.NewDigest, native.PreviousDigest, native.BytesWritten, native.CancellationDeferred != 0);
    }
    private T WithHandle<T>(Func<ulong, T> operation) { lock (gate) { if (disposed || handle == 0) throw new ObjectDisposedException(nameof(NativeAtomicStoreSession)); return operation(handle); } }
    private void ReleaseNative()
    {
        lock (gate)
        {
            if (disposed) return;
            disposed = true; ulong value = handle; handle = 0;
            if (value == 0) return;
            try { _ = NativeMethods.arena_atomic_store_destroy_v1(value); }
            catch { /* Finalizer/dispose must not mask an owning operation. */ }
        }
    }
    private static NativeAtomicStoreOperationRequestV1 Operation(bool cancelled) => new() { StructSize = AbiAtomicStoreV1Layout.OperationRequestBytes, AbiVersion = AbiAtomicStoreV1Layout.Version, CancellationRequested = cancelled ? 1U : 0U };
    private static void ThrowOnFailure(AtomicStoreResultV1 result, string operation) { if (result != AtomicStoreResultV1.Ok) throw new AtomicStoreNativeException(result, $"Native AtomicStore failed to {operation}: {result}."); }
}

public sealed record AtomicStoreCapabilitiesV1(uint MaximumArtifactBytes, uint MaximumPathBytes, uint MaximumLiveSessions, ulong FeatureFlags);
public sealed record AtomicStoreCommitReceiptV1(ulong Transaction, ulong NewDigest, ulong PreviousDigest, ulong BytesWritten, bool CancellationDeferred);
public sealed record AtomicStoreRecoveryReceiptV1(AtomicStoreRecoveryActionV1 Action, bool PreviousRetained, ulong SelectedDigest, bool WasEmpty);
public sealed record AtomicStoreLoadReceiptV1(ulong ArtifactIdentity, ulong ArtifactBytes);
public sealed record AtomicStoreCurrentV1(byte[] OpaqueArtifact, AtomicStoreLoadReceiptV1 Receipt);
public sealed class AtomicStoreNativeException(AtomicStoreResultV1 result, string message) : InvalidOperationException(message) { public AtomicStoreResultV1 Result { get; } = result; }
