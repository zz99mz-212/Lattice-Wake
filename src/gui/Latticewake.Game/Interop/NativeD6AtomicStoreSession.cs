using System.Runtime.InteropServices;
using System.Text;

namespace Latticewake.Game.Interop;

/// <summary>Opaque LWD6 durable transport. Canonical admission occurs later on a fresh native arena session.</summary>
public sealed class NativeD6AtomicStoreSession : IDisposable
{
    private readonly object gate = new();
    private ulong handle;
    private bool disposed;

    private NativeD6AtomicStoreSession(ulong handle) => this.handle = handle;
    ~NativeD6AtomicStoreSession() => ReleaseNative();

    public static D6AtomicStoreCapabilitiesV1 GetCapabilities()
    {
        AbiD6AtomicStoreV1Layout.VerifyManagedLayout();
        NativeD6AtomicStoreCapabilitiesV1 native = default;
        uint required = 0;
        ThrowOnFailure(Calls.arena_d6_atomic_store_get_capabilities_v1(ref native,
            AbiD6AtomicStoreV1Layout.CapabilitiesBytes, ref required), "query D6 AtomicStore capabilities");
        if (required != AbiD6AtomicStoreV1Layout.CapabilitiesBytes || native.StructSize != required ||
            native.AbiVersion != AbiD6AtomicStoreV1Layout.Version || native.ReservedMustBeZero != 0 ||
            native.MaximumArtifactBytes != AbiD6AtomicStoreV1Layout.MaximumArtifactBytes ||
            native.MaximumPathBytes is 0 or > AbiD6AtomicStoreV1Layout.MaximumPathBytes ||
            native.MaximumLiveSessions is 0 or > 16 ||
            (native.FeatureFlags & AbiD6AtomicStoreV1Layout.RequiredFeatures) != AbiD6AtomicStoreV1Layout.RequiredFeatures)
            throw new InvalidOperationException("Native D6 AtomicStore capabilities did not satisfy the v1 contract.");
        return new(native.MaximumArtifactBytes, native.MaximumPathBytes, native.MaximumLiveSessions, native.FeatureFlags);
    }

    public static NativeD6AtomicStoreSession Open(string absoluteDirectory,
        bool cancellationRequested = false, bool createFinalDirectoryIfMissing = false)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(absoluteDirectory);
        if (!Path.IsPathFullyQualified(absoluteDirectory))
            throw new ArgumentException("D6 AtomicStore requires an explicit absolute directory.", nameof(absoluteDirectory));
        if (!createFinalDirectoryIfMissing && !Directory.Exists(absoluteDirectory))
            throw new DirectoryNotFoundException("The explicit D6 AtomicStore directory does not exist.");
        D6AtomicStoreCapabilitiesV1 capabilities = GetCapabilities();
        if (!OperatingSystem.IsLinux() ||
            (capabilities.FeatureFlags & AbiD6AtomicStoreV1Layout.LinuxSecureDirectoryFeature) == 0)
            throw new PlatformNotSupportedException("Native D6 AtomicStore durability is unavailable on this platform.");
        byte[] utf8 = Encoding.UTF8.GetBytes(absoluteDirectory);
        if (utf8.Length == 0 || utf8.Length > capabilities.MaximumPathBytes || utf8.Contains((byte)0))
            throw new ArgumentOutOfRangeException(nameof(absoluteDirectory));
        GCHandle pin = GCHandle.Alloc(utf8, GCHandleType.Pinned);
        try
        {
            var request = new NativeD6AtomicStoreOpenRequestV1
            {
                StructSize = AbiD6AtomicStoreV1Layout.OpenRequestBytes,
                AbiVersion = AbiD6AtomicStoreV1Layout.Version,
                AbsolutePathUtf8 = pin.AddrOfPinnedObject(),
                AbsolutePathByteCount = checked((uint)utf8.Length),
                CancellationRequested = cancellationRequested ? 1U : 0U,
                Flags = createFinalDirectoryIfMissing ? AbiD6AtomicStoreV1Layout.CreateFinalDirectoryFlag : 0U,
            };
            ThrowOnFailure(Calls.arena_d6_atomic_store_open_v1(ref request, out ulong value),
                "open D6 AtomicStore directory");
            if (value == 0) throw new InvalidOperationException("Native D6 AtomicStore returned a zero handle.");
            return new(value);
        }
        finally { pin.Free(); }
    }

    public D6AtomicStoreRecoveryReceiptV1 Recover(bool cancellationRequested = false) => WithHandle(value =>
    {
        var request = Operation(cancellationRequested);
        NativeD6AtomicStoreRecoveryReceiptV1 native = default;
        uint required = 0;
        D6AtomicStoreResultV1 result = Calls.arena_d6_atomic_store_recover_v1(value, ref request,
            ref native, AbiD6AtomicStoreV1Layout.RecoveryReceiptBytes, ref required);
        if (result is not D6AtomicStoreResultV1.Ok and not D6AtomicStoreResultV1.Empty)
            ThrowOnFailure(result, "recover D6 AtomicStore");
        if (required != AbiD6AtomicStoreV1Layout.RecoveryReceiptBytes || native.StructSize != required ||
            native.AbiVersion != AbiD6AtomicStoreV1Layout.Version || !Enum.IsDefined(native.Action) ||
            native.PreviousRetained > 1 || native.ReservedMustBeZero != 0)
            throw new InvalidOperationException("Native D6 AtomicStore returned a malformed recovery receipt.");
        return new D6AtomicStoreRecoveryReceiptV1(native.Action, native.PreviousRetained != 0, native.SelectedDigest,
            result == D6AtomicStoreResultV1.Empty);
    });

    public D6AtomicStoreCommitReceiptV1 Persist(byte[] lwd6, bool cancellationRequested = false)
    {
        ArgumentNullException.ThrowIfNull(lwd6);
        if (lwd6.Length == 0 || lwd6.Length > AbiD6AtomicStoreV1Layout.MaximumArtifactBytes)
            throw new ArgumentOutOfRangeException(nameof(lwd6));
        GCHandle pin = GCHandle.Alloc(lwd6, GCHandleType.Pinned);
        try { return WithHandle(value => PersistPinned(value, pin.AddrOfPinnedObject(), checked((uint)lwd6.Length), cancellationRequested)); }
        finally { pin.Free(); }
    }

    public D6AtomicStoreCurrentV1 CopyCurrent(bool cancellationRequested = false) => WithHandle(value =>
    {
        var request = Operation(cancellationRequested);
        byte[] empty = Array.Empty<byte>();
        NativeD6AtomicStoreLoadReceiptV1 native = default;
        uint requiredArtifact = 0, requiredReceipt = 0;
        D6AtomicStoreResultV1 result = Calls.arena_d6_atomic_store_copy_current_v1(value, ref request,
            empty, 0, ref native, 0, ref requiredArtifact, ref requiredReceipt);
        if (result != D6AtomicStoreResultV1.BufferTooSmall)
        {
            ThrowOnFailure(result, "negotiate D6 AtomicStore current artifact");
            throw new InvalidOperationException("D6 AtomicStore did not negotiate the current artifact.");
        }
        if (requiredArtifact == 0 || requiredArtifact > AbiD6AtomicStoreV1Layout.MaximumArtifactBytes ||
            requiredReceipt != AbiD6AtomicStoreV1Layout.LoadReceiptBytes)
            throw new InvalidOperationException("D6 AtomicStore returned invalid size negotiation.");
        byte[] artifact = GC.AllocateUninitializedArray<byte>(checked((int)requiredArtifact));
        native = default;
        uint copiedArtifact = 0, copiedReceipt = 0;
        ThrowOnFailure(Calls.arena_d6_atomic_store_copy_current_v1(value, ref request, artifact,
            requiredArtifact, ref native, AbiD6AtomicStoreV1Layout.LoadReceiptBytes,
            ref copiedArtifact, ref copiedReceipt), "copy D6 AtomicStore current artifact");
        if (copiedArtifact != requiredArtifact || copiedReceipt != AbiD6AtomicStoreV1Layout.LoadReceiptBytes ||
            native.StructSize != copiedReceipt || native.AbiVersion != AbiD6AtomicStoreV1Layout.Version ||
            native.ReservedMustBeZero != 0 || native.ArtifactBytes != copiedArtifact || native.D6CanonicalHash == 0)
            throw new InvalidOperationException("Native D6 AtomicStore returned a malformed load receipt.");
        return new D6AtomicStoreCurrentV1(artifact,
            new D6AtomicStoreLoadReceiptV1(native.D6CanonicalHash, native.ArtifactBytes));
    });

    public void Dispose() { ReleaseNative(); GC.SuppressFinalize(this); }

    private D6AtomicStoreCommitReceiptV1 PersistPinned(ulong value, IntPtr bytes, uint count, bool cancelled)
    {
        var request = new NativeD6AtomicStorePersistRequestV1
        {
            StructSize = AbiD6AtomicStoreV1Layout.PersistRequestBytes,
            AbiVersion = AbiD6AtomicStoreV1Layout.Version,
            ArtifactBytes = bytes,
            ArtifactByteCount = count,
            CancellationRequested = cancelled ? 1U : 0U,
        };
        NativeD6AtomicStoreCommitReceiptV1 native = default;
        uint required = 0;
        ThrowOnFailure(Calls.arena_d6_atomic_store_persist_v1(value, ref request, ref native,
            AbiD6AtomicStoreV1Layout.CommitReceiptBytes, ref required), "persist LWD6");
        if (required != AbiD6AtomicStoreV1Layout.CommitReceiptBytes || native.StructSize != required ||
            native.AbiVersion != AbiD6AtomicStoreV1Layout.Version || native.CancellationDeferred > 1 ||
            native.ReservedMustBeZero != 0 || native.BytesWritten < count)
            throw new InvalidOperationException("Native D6 AtomicStore returned a malformed commit receipt.");
        return new(native.Transaction, native.NewDigest, native.PreviousDigest, native.BytesWritten,
            native.CancellationDeferred != 0);
    }

    private T WithHandle<T>(Func<ulong, T> operation)
    {
        lock (gate)
        {
            if (disposed || handle == 0) throw new ObjectDisposedException(nameof(NativeD6AtomicStoreSession));
            return operation(handle);
        }
    }
    private void ReleaseNative()
    {
        lock (gate)
        {
            if (disposed) return;
            disposed = true;
            ulong value = handle;
            handle = 0;
            if (value == 0) return;
            try { _ = Calls.arena_d6_atomic_store_destroy_v1(value); }
            catch { }
        }
    }
    private static NativeD6AtomicStoreOperationRequestV1 Operation(bool cancelled) => new()
    {
        StructSize = AbiD6AtomicStoreV1Layout.OperationRequestBytes,
        AbiVersion = AbiD6AtomicStoreV1Layout.Version,
        CancellationRequested = cancelled ? 1U : 0U,
    };
    private static void ThrowOnFailure(D6AtomicStoreResultV1 result, string operation)
    {
        if (result != D6AtomicStoreResultV1.Ok)
            throw new D6AtomicStoreNativeException(result, $"Native D6 AtomicStore failed to {operation}: {result}.");
    }

    private static class Calls
    {
        private const string LibraryName = "arena_simulation";
        [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
        internal static extern D6AtomicStoreResultV1 arena_d6_atomic_store_get_capabilities_v1(ref NativeD6AtomicStoreCapabilitiesV1 buffer, uint bufferBytes, ref uint required);
        [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
        internal static extern D6AtomicStoreResultV1 arena_d6_atomic_store_open_v1(ref NativeD6AtomicStoreOpenRequestV1 request, out ulong handle);
        [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
        internal static extern D6AtomicStoreResultV1 arena_d6_atomic_store_destroy_v1(ulong handle);
        [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
        internal static extern D6AtomicStoreResultV1 arena_d6_atomic_store_persist_v1(ulong handle, ref NativeD6AtomicStorePersistRequestV1 request, ref NativeD6AtomicStoreCommitReceiptV1 receipt, uint receiptBytes, ref uint required);
        [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
        internal static extern D6AtomicStoreResultV1 arena_d6_atomic_store_recover_v1(ulong handle, ref NativeD6AtomicStoreOperationRequestV1 request, ref NativeD6AtomicStoreRecoveryReceiptV1 receipt, uint receiptBytes, ref uint required);
        [DllImport(LibraryName, ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
        internal static extern D6AtomicStoreResultV1 arena_d6_atomic_store_copy_current_v1(ulong handle, ref NativeD6AtomicStoreOperationRequestV1 request, [Out] byte[] artifact, uint artifactBytes, ref NativeD6AtomicStoreLoadReceiptV1 receipt, uint receiptBytes, ref uint requiredArtifact, ref uint requiredReceipt);
    }
}

public sealed record D6AtomicStoreCapabilitiesV1(uint MaximumArtifactBytes, uint MaximumPathBytes, uint MaximumLiveSessions, ulong FeatureFlags);
public sealed record D6AtomicStoreCommitReceiptV1(ulong Transaction, ulong NewDigest, ulong PreviousDigest, ulong BytesWritten, bool CancellationDeferred);
public sealed record D6AtomicStoreRecoveryReceiptV1(D6AtomicStoreRecoveryActionV1 Action, bool PreviousRetained, ulong SelectedDigest, bool WasEmpty);
public sealed record D6AtomicStoreLoadReceiptV1(ulong D6CanonicalHash, ulong ArtifactBytes);
public sealed record D6AtomicStoreCurrentV1(byte[] OpaqueArtifact, D6AtomicStoreLoadReceiptV1 Receipt);
public sealed class D6AtomicStoreNativeException(D6AtomicStoreResultV1 result, string message) : InvalidOperationException(message) { public D6AtomicStoreResultV1 Result { get; } = result; }
