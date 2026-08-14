using System.Runtime.InteropServices;
using System.Text;

namespace Latticewake.Game.Interop.MixedSeven;

/// <summary>
/// C# supplies only the installed root, session seed, and opt-in. Native code
/// selects and validates the publication, catalog identities, D4 law/world,
/// and canonical startup proposal.
/// </summary>
public sealed record MixedSevenProductionBootstrapConfiguration(
    string AbsoluteContentRoot, ulong SessionId, ulong MasterSeed);

public sealed record MixedSevenProductionBootstrapReceipt(
    uint ContentGeneration, ulong SessionId, ulong MasterSeed, ulong UniverseId,
    ulong WorldId, ulong AxisSchemaDigest, ulong D4LawHead, ulong BootstrapProposalDigest,
    ulong BootstrapReceiptDigest, ulong CanonicalHash, byte[] Msv2TransportSha256);

public sealed class MixedSevenBootstrapException : InvalidOperationException
{
    internal MixedSevenBootstrapException(MixedSevenBootstrapStatusV1 status)
        : base($"Native MixedSeven bootstrap rejected startup: {status}.") => Status = status;

    public MixedSevenBootstrapStatusV1 Status { get; }
}

public sealed class MixedSevenProductionSession : IDisposable
{
    private readonly object gate = new();
    private ArenaSimulationSafeHandle? handle;
    private bool disposed;

    internal MixedSevenProductionSession(ArenaSimulationSafeHandle handle,
        MixedSevenProductionBootstrapReceipt receipt)
    {
        this.handle = handle;
        Receipt = receipt;
    }

    public MixedSevenProductionBootstrapReceipt Receipt { get; }

    /// <summary>
    /// Transfers the one SafeHandle owner to <see cref="NativeArenaSession"/>.
    /// The handle is never exposed as a public raw-handle property. A second
    /// transfer or a transfer after disposal fails closed.
    /// </summary>
    internal ArenaSimulationSafeHandle TransferHandle()
    {
        lock (gate)
        {
            if (disposed || handle is null)
            {
                throw new ObjectDisposedException(nameof(MixedSevenProductionSession));
            }

            ArenaSimulationSafeHandle result = handle;
            handle = null;
            disposed = true;
            return result;
        }
    }

    public void Dispose()
    {
        lock (gate)
        {
            if (disposed) return;
            disposed = true;
            handle?.Dispose();
            handle = null;
        }

        GC.SuppressFinalize(this);
    }
}

public static class MixedSevenProductionBootstrap
{
    private const uint OptInPolicy = 1;
    internal const uint RequiredContentGeneration = 2;

    /// <summary>Fails fast if the managed mirror drifts from the v1 C ABI.</summary>
    public static void VerifyAbiLayout() => AbiMixedSevenBootstrapV1Layout.VerifyManagedLayout();

    public static MixedSevenProductionSession Start(MixedSevenProductionBootstrapConfiguration configuration,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(configuration);
        NativeMixedSevenBootstrapRequestV1 request = CreateRequest(configuration, cancellationToken.IsCancellationRequested);
        // Register the assembly-wide resolver used by every native game ABI
        // call before invoking this additive declaration.
        _ = NativeMethods.arena_simulation_abi_version();
        MixedSevenBootstrapStatusV1 status = MixedSevenNative.arena_simulation_create_mixed_seven_bootstrap_v1(
            ref request, AbiMixedSevenBootstrapV1Layout.RequestBytes, out ulong rawHandle,
            out NativeMixedSevenBootstrapHandoffV1 handoff, AbiMixedSevenBootstrapV1Layout.HandoffBytes);
        if (status != MixedSevenBootstrapStatusV1.Ready)
        {
            throw new MixedSevenBootstrapException(status);
        }

        if (rawHandle == 0 || handoff.StructSize != AbiMixedSevenBootstrapV1Layout.HandoffBytes ||
            handoff.AbiVersion != AbiMixedSevenBootstrapV1Layout.Version ||
            handoff.Status != MixedSevenBootstrapStatusV1.Ready || handoff.ContentGeneration != RequiredContentGeneration ||
            handoff.SessionId != configuration.SessionId || handoff.MasterSeed != configuration.MasterSeed ||
            handoff.UniverseId == 0 || handoff.WorldId == 0 || handoff.AxisSchemaDigest == 0 ||
            handoff.D4LawHead == 0 || handoff.BootstrapProposalDigest == 0 ||
            handoff.BootstrapReceiptDigest == 0 || handoff.CanonicalHash == 0 ||
            handoff.Msv2TransportSha256 is not { Length: AbiMixedSevenBootstrapV1Layout.Sha256Bytes } ||
            handoff.Msv2TransportSha256.All(value => value == 0))
        {
            if (rawHandle != 0) new ArenaSimulationSafeHandle(rawHandle).Dispose();
            throw new MixedSevenBootstrapException(MixedSevenBootstrapStatusV1.ImportRejected);
        }

        var safeHandle = new ArenaSimulationSafeHandle(rawHandle);
        MixedSevenProductionBootstrapReceipt receipt = new(
            handoff.ContentGeneration, handoff.SessionId, handoff.MasterSeed, handoff.UniverseId,
            handoff.WorldId, handoff.AxisSchemaDigest, handoff.D4LawHead,
            handoff.BootstrapProposalDigest, handoff.BootstrapReceiptDigest,
            handoff.CanonicalHash, handoff.Msv2TransportSha256.ToArray());
        try
        {
            NativeArenaSession.VerifyMixedSevenStartupSnapshot(safeHandle, receipt);
            return new MixedSevenProductionSession(safeHandle, receipt);
        }
        catch
        {
            safeHandle.Dispose();
            throw;
        }
    }

    /// <summary>
    /// Starts the generation-2 MixedSeven profile and adopts its native
    /// handle into the ordinary player session. The temporary bootstrap
    /// owner is consumed exactly once; callers receive only the managed
    /// session and copied receipt/profile metadata.
    /// </summary>
    public static NativeArenaSession StartArenaSession(
        MixedSevenProductionBootstrapConfiguration configuration,
        CancellationToken cancellationToken = default)
    {
        MixedSevenProductionSession bootstrap = Start(configuration, cancellationToken);
        try
        {
            ArenaSimulationSafeHandle handle = bootstrap.TransferHandle();
            return NativeArenaSession.AdoptMixedSeven(handle, bootstrap.Receipt);
        }
        catch
        {
            bootstrap.Dispose();
            throw;
        }
    }

    internal static NativeMixedSevenBootstrapRequestV1 CreateRequest(
        MixedSevenProductionBootstrapConfiguration configuration, bool cancelled)
    {
        if (configuration.SessionId == 0 || configuration.MasterSeed == 0 ||
            string.IsNullOrWhiteSpace(configuration.AbsoluteContentRoot) ||
            !Path.IsPathRooted(configuration.AbsoluteContentRoot))
        {
            throw new ArgumentException("MixedSeven needs an absolute installed content root and nonzero session identity.", nameof(configuration));
        }
        byte[] root = Encoding.UTF8.GetBytes(configuration.AbsoluteContentRoot);
        if (root.Length == 0 || root.Length >= AbiMixedSevenBootstrapV1Layout.ContentRootMaxBytes || root.Contains((byte)0))
        {
            throw new ArgumentException("The UTF-8 content root is not ABI-safe.", nameof(configuration));
        }
        NativeMixedSevenBootstrapRequestV1 request = new()
        {
            StructSize = AbiMixedSevenBootstrapV1Layout.RequestBytes,
            AbiVersion = AbiMixedSevenBootstrapV1Layout.Version,
            ContentRootByteCount = checked((uint)root.Length),
            UserPolicy = OptInPolicy,
            SessionId = configuration.SessionId,
            MasterSeed = configuration.MasterSeed,
            CancellationRequested = cancelled ? (byte)1 : (byte)0,
            Reserved0 = new byte[7],
            ContentRootBytes = new byte[AbiMixedSevenBootstrapV1Layout.ContentRootMaxBytes],
        };
        root.CopyTo(request.ContentRootBytes, 0);
        return request;
    }
}

internal static class MixedSevenNative
{
    [DllImport("arena_simulation", ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    internal static extern MixedSevenBootstrapStatusV1 arena_simulation_create_mixed_seven_bootstrap_v1(
        ref NativeMixedSevenBootstrapRequestV1 request, uint requestBytes, out ulong handle,
        out NativeMixedSevenBootstrapHandoffV1 handoff, uint handoffBytes);
}
