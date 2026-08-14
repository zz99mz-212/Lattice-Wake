using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop.MixedSeven;

/// <summary>Host-layout mirror for the additive native MixedSeven startup ABI.</summary>
internal static class AbiMixedSevenBootstrapV1Layout
{
    internal const uint Version = 1;
    internal const uint RequestBytes = 4_136;
    internal const uint HandoffBytes = 120;
    internal const int ContentRootMaxBytes = 4_096;
    internal const int Sha256Bytes = 32;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeMixedSevenBootstrapRequestV1>(RequestBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("ContentRootByteCount", 8),
            ("UserPolicy", 12), ("SessionId", 16), ("MasterSeed", 24),
            ("CancellationRequested", 32), ("ContentRootBytes", 40));
        Verify<NativeMixedSevenBootstrapHandoffV1>(HandoffBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("Status", 8),
            ("ContentGeneration", 12), ("SessionId", 16), ("UniverseId", 32),
            ("AxisSchemaDigest", 48), ("D4LawHead", 56),
            ("BootstrapProposalDigest", 64), ("CanonicalHash", 80),
            ("Msv2TransportSha256", 88));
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
            if (Marshal.OffsetOf<T>(name).ToInt32() != expectedOffset)
            {
                throw new TypeLoadException($"{typeof(T).Name}.{name} offset changed.");
            }
        }
    }
}

public enum MixedSevenBootstrapStatusV1 : uint
{
    Ready = 0,
    InvalidRequest = 1,
    Cancelled = 2,
    ContentRootRejected = 3,
    PublicationRejected = 4,
    ContentTampered = 5,
    ReaderRejected = 6,
    BindingRejected = 7,
    EnvironmentRejected = 8,
    AssemblyRejected = 9,
    ImportRejected = 10,
    AllocationFailure = 11,
    HandleCapacity = 12,
    HandlePublicationRejected = 13,
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeMixedSevenBootstrapRequestV1
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint ContentRootByteCount;
    internal uint UserPolicy;
    internal ulong SessionId;
    internal ulong MasterSeed;
    internal byte CancellationRequested;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = 7)] internal byte[] Reserved0;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiMixedSevenBootstrapV1Layout.ContentRootMaxBytes)]
    internal byte[] ContentRootBytes;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeMixedSevenBootstrapHandoffV1
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal MixedSevenBootstrapStatusV1 Status;
    internal uint ContentGeneration;
    internal ulong SessionId;
    internal ulong MasterSeed;
    internal ulong UniverseId;
    internal ulong WorldId;
    internal ulong AxisSchemaDigest;
    internal ulong D4LawHead;
    internal ulong BootstrapProposalDigest;
    internal ulong BootstrapReceiptDigest;
    internal ulong CanonicalHash;
    [MarshalAs(UnmanagedType.ByValArray, SizeConst = AbiMixedSevenBootstrapV1Layout.Sha256Bytes)]
    internal byte[] Msv2TransportSha256;
}
