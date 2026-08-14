using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// Frozen managed mirror of the additive native v3 render ABI. These structs
/// are host-layout POD only; pixels and receipts are copied presentation data,
/// never a simulation, save, or replay encoding.
/// </summary>
internal static class AbiV3Layout
{
    internal const uint Version = 3;
    internal const uint SafeWidth = 320;
    internal const uint SafeHeight = 180;
    internal const uint SafeRowBytes = 1280;
    internal const uint SafeRgbaBytes = 230400;
    internal const uint RenderReceiptBytes = 80;

    internal const ulong RequiredD4RenderFeatures =
        (ulong)(ArenaFeature.D4SafeRgbaRender | ArenaFeature.D4RenderCameraFrame | ArenaFeature.D4RenderAtomicOutput);

    internal static void VerifyManagedLayout()
    {
        Verify<NativeD4RenderRequestV3>(48, ("StructSize", 0), ("AbiVersion", 4),
            ("Width", 8), ("Height", 12), ("RowStrideBytes", 16), ("CancellationRequested", 20),
            ("CameraId", 24), ("CameraRevision", 32), ("CameraAxis0", 40), ("CameraSign0", 43),
            ("Reserved0", 46));
        Verify<NativeD4RenderReceiptV3>(80, ("StructSize", 0), ("AbiVersion", 4),
            ("SourceGeneration", 8), ("SimulationTick", 16), ("CanonicalHash", 24),
            ("ProjectionHash", 32), ("RgbaHash", 40), ("Width", 48), ("Height", 52),
            ("RowStrideBytes", 56), ("SegmentCount", 60), ("ActorCount", 64),
            ("PortalPreviewCount", 68), ("DrawRecordCount", 72));
        Verify<NativeCapabilitiesV3>(40, ("StructSize", 0), ("AbiVersion", 4),
            ("MaximumAbiVersion", 8), ("MaximumOperationalDimension", 12), ("FeatureFlags", 16),
            ("SafeWidth", 24), ("SafeHeight", 28), ("SafeRowBytes", 32), ("SafeRgbaBytes", 36));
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

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4RenderRequestV3
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint Width;
    internal uint Height;
    internal uint RowStrideBytes;
    internal uint CancellationRequested;
    internal ulong CameraId;
    internal ulong CameraRevision;
    internal byte CameraAxis0;
    internal byte CameraAxis1;
    internal byte CameraAxis2;
    internal sbyte CameraSign0;
    internal sbyte CameraSign1;
    internal sbyte CameraSign2;
    internal byte Reserved0;
    internal byte Reserved1;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeD4RenderReceiptV3
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal ulong SourceGeneration;
    internal ulong SimulationTick;
    internal ulong CanonicalHash;
    internal ulong ProjectionHash;
    internal ulong RgbaHash;
    internal uint Width;
    internal uint Height;
    internal uint RowStrideBytes;
    internal uint SegmentCount;
    internal uint ActorCount;
    internal uint PortalPreviewCount;
    internal uint DrawRecordCount;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeCapabilitiesV3
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint MaximumAbiVersion;
    internal uint MaximumOperationalDimension;
    internal ulong FeatureFlags;
    internal uint SafeWidth;
    internal uint SafeHeight;
    internal uint SafeRowBytes;
    internal uint SafeRgbaBytes;
}
