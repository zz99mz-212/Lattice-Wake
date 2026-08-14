using System.Runtime.InteropServices;

namespace Latticewake.Game.Interop;

/// <summary>
/// Managed host-layout mirror for the additive v5 Scene3D presentation ABI.
/// These values are POD call boundaries only: neither a frame nor a receipt
/// reconstructs, stores, or authorizes canonical simulation state.
/// </summary>
internal static class AbiV5Layout
{
    internal const uint Version = 5;
    internal const uint CapabilitiesBytes = 40;
    internal const uint PersistenceRestoreReceiptBytes = 48;
    internal const uint Scene3dCapabilitiesBytes = 72;
    internal const uint Scene3dRenderRequestBytes = 72;
    internal const uint Scene3dRenderReceiptBytes = 96;

    internal const ulong Scene3dCpuFallbackFeature = 0x0001;
    internal const ulong Scene3dAtomicOutputFeature = 0x0002;
    internal const ulong Scene3dCancellationFeature = 0x0004;
    internal const ulong Scene3dSpirvCertifiedFeature = 0x0008;
    internal const ulong RequiredScene3dFeatures = Scene3dCpuFallbackFeature |
        Scene3dAtomicOutputFeature | Scene3dCancellationFeature;

    internal const ulong ResumableSaveExportFeature = 0x0400;
    internal const ulong ResumableSaveReplaceFeature = 0x0800;
    internal const ulong ReplayExportFeature = 0x1000;
    internal const ulong Scene3dRenderFeature = 0x2000;

    internal static void VerifyManagedLayout()
    {
        Verify<NativeCapabilitiesV5>(CapabilitiesBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("MaximumAbiVersion", 8),
            ("MaximumOperationalDimension", 12), ("FeatureFlags", 16),
            ("MaximumArtifactBytes", 24), ("MaximumReplayTicks", 28),
            ("ReservedMustBeZero", 32), ("ReservedPaddingMustBeZero", 36));
        Verify<NativeSimulationRestoreReceiptV5>(PersistenceRestoreReceiptBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("ArtifactKind", 8),
            ("Restored", 12), ("Tick", 16), ("CanonicalHash", 24),
            ("ArtifactBytes", 32), ("NextIssuer0Sequence", 40));
        Verify<NativeScene3dCapabilitiesV5>(Scene3dCapabilitiesBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("MaximumAbiVersion", 8),
            ("MaximumOperationalDimension", 12), ("FeatureFlags", 16),
            ("MinimumWidth", 24), ("MaximumWidth", 32), ("MaximumRgbaBytes", 40),
            ("SupportedDetailMask", 48), ("MaximumFramesInFlight", 60),
            ("PreferredWidth", 64));
        Verify<NativeScene3dRenderRequestV5>(Scene3dRenderRequestBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("RequestedWidth", 8),
            ("RequestedRowStrideBytes", 16), ("DetailPreference", 20),
            ("CameraProjection", 28), ("FieldOfViewDegrees", 36),
            ("CancellationRequested", 44), ("CameraId", 48),
            ("PresentationRevision", 64));
        Verify<NativeScene3dRenderReceiptV5>(Scene3dRenderReceiptBytes,
            ("StructSize", 0), ("AbiVersion", 4), ("SourceGeneration", 8),
            ("SimulationTick", 16), ("CanonicalHash", 24), ("RgbaHash", 40),
            ("Width", 48), ("RgbaBytes", 60), ("EffectiveDetail", 64),
            ("CueCount", 80), ("ReducedFidelity", 88), ("SpirvDispatched", 92));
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
internal struct NativeCapabilitiesV5
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint MaximumAbiVersion;
    internal uint MaximumOperationalDimension;
    internal ulong FeatureFlags;
    internal uint MaximumArtifactBytes;
    internal uint MaximumReplayTicks;
    internal uint ReservedMustBeZero;
    internal uint ReservedPaddingMustBeZero;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeSimulationRestoreReceiptV5
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint ArtifactKind;
    internal uint Restored;
    internal ulong Tick;
    internal ulong CanonicalHash;
    internal ulong ArtifactBytes;
    internal ulong NextIssuer0Sequence;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeScene3dCapabilitiesV5
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint MaximumAbiVersion;
    internal uint MaximumOperationalDimension;
    internal ulong FeatureFlags;
    internal uint MinimumWidth;
    internal uint MinimumHeight;
    internal uint MaximumWidth;
    internal uint MaximumHeight;
    internal ulong MaximumRgbaBytes;
    internal uint SupportedDetailMask;
    internal uint SupportedCameraMask;
    internal uint SupportedAccessibilityFlags;
    internal uint MaximumFramesInFlight;
    internal uint PreferredWidth;
    internal uint PreferredHeight;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeScene3dRenderRequestV5
{
    internal uint StructSize;
    internal uint AbiVersion;
    internal uint RequestedWidth;
    internal uint RequestedHeight;
    internal uint RequestedRowStrideBytes;
    internal uint DetailPreference;
    internal uint AccessibilityFlags;
    internal uint CameraProjection;
    internal uint CameraView;
    internal ushort FieldOfViewDegrees;
    internal ushort NearPlaneUnits;
    internal ushort FarPlaneUnits;
    internal ushort OrthographicSpanUnits;
    internal uint CancellationRequested;
    internal ulong CameraId;
    internal ulong CameraRevision;
    internal ulong PresentationRevision;
}

[StructLayout(LayoutKind.Sequential, Pack = 8)]
internal struct NativeScene3dRenderReceiptV5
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
    internal uint RgbaBytes;
    internal uint EffectiveDetail;
    internal uint EffectiveAccessibilityFlags;
    internal uint SegmentCount;
    internal uint ActorCount;
    internal uint CueCount;
    internal uint PortalPreviewCount;
    internal uint ReducedFidelity;
    internal uint SpirvDispatched;
}
